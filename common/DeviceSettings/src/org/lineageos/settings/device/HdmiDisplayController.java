/* Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */
package org.lineageos.settings.device;

import android.content.Context;
import android.content.SharedPreferences;
import android.hardware.display.DisplayManager;
import android.hardware.display.DisplayManagerGlobal;
import android.os.PowerManager;
import android.os.RemoteException;
import android.util.Log;
import android.view.Display;
import android.view.WindowManagerGlobal;

/** Dock-only controls. Never puts the whole device to sleep to blank the panel. */
final class HdmiDisplayController {
    static final String SCREEN_OFF = "hdmi_screen_off";
    static final String KEEP_AWAKE = "hdmi_keep_awake";
    static final String ROTATION = "hdmi_rotation";
    /** Preferred HDMI colour encoding: auto, yuv444, yuv422 or yuv420. */
    static final String COLOR_FORMAT_PROPERTY = "persist.sys.max3pro.hdmi.color_format";
    static final String COLOR_FORMAT_NODE = "/sys/module/meson_drm/parameters/hdmi_color_format";
    /** The format the kernel is sending, e.g. yuv422-10, or off. */
    static final String OUTPUT_FORMAT_NODE = "/sys/module/meson_drm/parameters/hdmi_output_format";
    private static final String BLANKED_PANEL = "hdmi_blanked_panel";
    private final Context mContext;
    private final PowerManager.WakeLock mWakeLock;
    private int mRotationDisplay = Display.INVALID_DISPLAY;
    private String mRotation;

    @SuppressWarnings("deprecation")
    HdmiDisplayController(Context context) {
        mContext = context;
        mWakeLock = context.getSystemService(PowerManager.class).newWakeLock(
                PowerManager.SCREEN_BRIGHT_WAKE_LOCK, "HandheldSettings:Hdmi");
        mWakeLock.setReferenceCounted(false);
    }

    static Display externalDisplay(Context context) {
        for (Display display : context.getSystemService(DisplayManager.class).getDisplays()) {
            if (display.getType() == Display.TYPE_EXTERNAL && display.isValid()) return display;
        }
        return null;
    }

    static boolean applyRotation(Context context, String rotation) {
        Display external = externalDisplay(context);
        if (external == null) return false;
        try {
            if (rotation.equals("-1")) {
                WindowManagerGlobal.getWindowManagerService()
                        .thawDisplayRotation(external.getDisplayId(), "HandheldSettings");
            } else {
                WindowManagerGlobal.getWindowManagerService().freezeDisplayRotation(
                        external.getDisplayId(), Integer.parseInt(rotation), "HandheldSettings");
            }
            return true;
        } catch (RemoteException | RuntimeException e) {
            Log.w("HdmiSettings", "Cannot set HDMI rotation", e);
            return false;
        }
    }

    static boolean configured(SharedPreferences prefs) {
        return prefs.getBoolean(SCREEN_OFF, false) || prefs.getBoolean(KEEP_AWAKE, false)
                || !prefs.getString(ROTATION, "-1").equals("-1");
    }

    static boolean needsRestore(SharedPreferences prefs) {
        return prefs.contains(BLANKED_PANEL);
    }

    void apply(SharedPreferences prefs) {
        Display external = externalDisplay(mContext);
        boolean active = external != null && external.getState() == Display.STATE_ON;
        boolean awake = active && prefs.getBoolean(KEEP_AWAKE, false);
        if (awake && !mWakeLock.isHeld()) mWakeLock.acquire();
        if (!awake && mWakeLock.isHeld()) mWakeLock.release();

        if (active) {
            String rotation = prefs.getString(ROTATION, "-1");
            int id = external.getDisplayId();
            if (id != mRotationDisplay || !rotation.equals(mRotation)) {
                if (applyRotation(mContext, rotation)) {
                    mRotationDisplay = id;
                    mRotation = rotation;
                }
            }
        } else {
            mRotationDisplay = Display.INVALID_DISPLAY;
        }

        if (active && prefs.getBoolean(SCREEN_OFF, false)) {
            for (Display panel : mContext.getSystemService(DisplayManager.class).getDisplays()) {
                if (panel.getType() != Display.TYPE_INTERNAL) continue;
                if (!needsRestore(prefs) || panel.getState() == Display.STATE_ON) {
                    // Commit the restore marker before changing hardware state.
                    prefs.edit().putInt(BLANKED_PANEL, panel.getDisplayId()).commit();
                    if (!DisplayManagerGlobal.getInstance().requestDisplayPower(
                            panel.getDisplayId(), Display.STATE_OFF)) {
                        restorePanel(prefs);
                    }
                }
                break;
            }
        } else {
            restorePanel(prefs);
        }
    }

    static void restorePanel(SharedPreferences prefs) {
        if (!needsRestore(prefs)) return;
        int id = prefs.getInt(BLANKED_PANEL, Display.DEFAULT_DISPLAY);
        // UNKNOWN restores the state required by Android's power policy. It
        // does not wake a device that the user deliberately put to sleep.
        DisplayManagerGlobal.getInstance().requestDisplayPower(id, Display.STATE_UNKNOWN);
        // A false result can also mean the panel is already restored or gone.
        prefs.edit().remove(BLANKED_PANEL).commit();
    }

    void close(SharedPreferences prefs) {
        restorePanel(prefs);
        if (mWakeLock.isHeld()) mWakeLock.release();
        if (mRotationDisplay != Display.INVALID_DISPLAY && mRotation != null
                && !mRotation.equals("-1")) {
            try {
                WindowManagerGlobal.getWindowManagerService()
                        .thawDisplayRotation(mRotationDisplay, "HandheldSettings");
            } catch (RemoteException | RuntimeException e) {
                Log.w("HdmiSettings", "Cannot release HDMI rotation", e);
            }
        }
    }
}
