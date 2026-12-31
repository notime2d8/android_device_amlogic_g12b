/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */
package org.lineageos.settings.device;

import android.app.ActivityManager;
import android.app.Service;
import android.app.role.RoleManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.hardware.display.DisplayManager;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Process;
import android.os.UEventObserver;
import android.os.UserHandle;
import android.util.Log;
import android.view.Display;

import androidx.preference.PreferenceManager;

import java.io.File;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.function.Consumer;

/**
 * Switches the home app while an HDMI display is connected and puts the
 * previous one back when it is unplugged ("Launcher on HDMI" in Handheld
 * Settings). Also handles the display settings used only while docked.
 *
 * HDMI state comes from the DRM connector in sysfs, so mirroring is detected too.
 */
public class DockService extends Service {
    private static final String TAG = "DockService";

    static final String PREF_HDMI_LAUNCHER = "hdmi_launcher";
    // Home app to restore on unplug ("" = none was set). Present only while switched.
    private static final String PREF_RESTORE_HOME = "hdmi_launcher_restore";

    private static final String DRM_DIR = "/sys/class/drm";

    // HDMI must stay in the same state this long before the home app is switched,
    // so a flaky cable or adapter doesn't flip launchers back and forth.
    private static final long SETTLE_MS = 2000;

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final Runnable mEvaluate = this::evaluate;
    private HdmiDisplayController mDisplayController;

    private final UEventObserver mDrmObserver = new UEventObserver() {
        @Override
        public void onUEvent(UEventObserver.UEvent event) {
            scheduleEvaluate();
        }
    };

    private final DisplayManager.DisplayListener mDisplayListener =
            new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int displayId) { scheduleEvaluate(); }
        @Override public void onDisplayRemoved(int displayId) { scheduleEvaluate(); }
        @Override public void onDisplayChanged(int displayId) { scheduleEvaluate(); }
    };

    /** Starts the service if the option is set or a restore is pending, else stops it. */
    static void update(Context context) {
        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(context);
        boolean needed = !prefs.getString(PREF_HDMI_LAUNCHER, "").isEmpty()
                || prefs.contains(PREF_RESTORE_HOME)
                || HdmiDisplayController.configured(prefs)
                || HdmiDisplayController.needsRestore(prefs);
        Intent intent = new Intent(context, DockService.class);
        if (needed) {
            context.startService(intent);
        } else {
            context.stopService(intent);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        mDisplayController = new HdmiDisplayController(this);
        mDrmObserver.startObserving("SUBSYSTEM=drm");
        getSystemService(DisplayManager.class).registerDisplayListener(mDisplayListener, mHandler);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        evaluate();
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        mHandler.removeCallbacks(mEvaluate);
        mDisplayController.close(PreferenceManager.getDefaultSharedPreferences(this));
        mDrmObserver.stopObserving();
        getSystemService(DisplayManager.class).unregisterDisplayListener(mDisplayListener);
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    /** Re-checks once HDMI has been stable for SETTLE_MS; each new event restarts the wait. */
    private void scheduleEvaluate() {
        mHandler.removeCallbacks(mEvaluate);
        mHandler.postDelayed(mEvaluate, SETTLE_MS);
    }

    private void evaluate() {
        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(this);
        mDisplayController.apply(prefs);
        String launcher = prefs.getString(PREF_HDMI_LAUNCHER, "");
        boolean docked = isHdmiConnected();

        if (docked && !launcher.isEmpty()) {
            String current = currentHome();
            if (!prefs.contains(PREF_RESTORE_HOME)) {
                prefs.edit().putString(PREF_RESTORE_HOME, current).apply();
            }
            if (!launcher.equals(current)) {
                Log.i(TAG, "HDMI connected: home " + current + " -> " + launcher);
                setHome(launcher, current);
            }
        } else if (prefs.contains(PREF_RESTORE_HOME)) {
            String restore = prefs.getString(PREF_RESTORE_HOME, "");
            prefs.edit().remove(PREF_RESTORE_HOME).apply();
            String current = currentHome();
            if (!restore.equals(current)) {
                Log.i(TAG, "HDMI disconnected: home " + current + " -> "
                        + (restore.isEmpty() ? "(default)" : restore));
                setHome(restore, current);
            }
        }

        if (launcher.isEmpty() && !prefs.contains(PREF_RESTORE_HOME)
                && !HdmiDisplayController.configured(prefs)
                && !HdmiDisplayController.needsRestore(prefs)) {
            stopSelf();
        }
    }

    /** True if any DRM HDMI connector reports "connected" or Android has an external display. */
    private boolean isHdmiConnected() {
        File[] connectors = new File(DRM_DIR).listFiles((dir, name) -> name.contains("-HDMI-"));
        if (connectors != null) {
            for (File connector : connectors) {
                String status = Utils.readLine(new File(connector, "status").getPath());
                if (status != null && status.trim().equals("connected")) {
                    return true;
                }
            }
        }
        for (Display display : getSystemService(DisplayManager.class).getDisplays()) {
            if (display.getType() == Display.TYPE_EXTERNAL) {
                return true;
            }
        }
        return false;
    }

    private String currentHome() {
        List<String> holders = getSystemService(RoleManager.class)
                .getRoleHoldersAsUser(RoleManager.ROLE_HOME, Process.myUserHandle());
        return holders.isEmpty() ? "" : holders.get(0);
    }

    /** Makes pkg the home app ("" = clear, back to the system default). */
    private void setHome(String pkg, String previous) {
        // If a launcher is on screen, show the new one right away; otherwise
        // (e.g. a game is running) leave the screen alone until Home is pressed.
        // Checks for any launcher, not just the previous role holder: the one on
        // screen can be an older launcher when the setting changed while docked.
        final boolean launcherOnTop = isLauncherOnTop();
        RoleManager rm = getSystemService(RoleManager.class);
        UserHandle user = Process.myUserHandle();
        Consumer<Boolean> done = ok -> {
            if (!ok) {
                Log.w(TAG, "Failed to change the home app to " + pkg);
            } else if (launcherOnTop) {
                startActivity(new Intent(Intent.ACTION_MAIN)
                        .addCategory(Intent.CATEGORY_HOME)
                        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            }
        };
        if (pkg.isEmpty()) {
            rm.clearRoleHoldersAsUser(RoleManager.ROLE_HOME, 0, user, getMainExecutor(), done);
        } else {
            rm.addRoleHolderAsUser(RoleManager.ROLE_HOME, pkg, 0, user, getMainExecutor(), done);
        }
    }

    /** True if the top task belongs to any app that can be the home app. */
    private boolean isLauncherOnTop() {
        List<ActivityManager.RunningTaskInfo> tasks =
                getSystemService(ActivityManager.class).getRunningTasks(1);
        if (tasks.isEmpty() || tasks.get(0).topActivity == null) {
            return false;
        }
        String top = tasks.get(0).topActivity.getPackageName();

        Set<String> launchers = new HashSet<>();
        List<ResolveInfo> homes = getPackageManager().queryIntentActivities(
                new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME),
                PackageManager.MATCH_ALL);
        for (ResolveInfo info : homes) {
            launchers.add(info.activityInfo.packageName);
        }
        // Settings' FallbackHome is a HOME activity but not a real launcher.
        launchers.remove("com.android.settings");
        return launchers.contains(top);
    }
}
