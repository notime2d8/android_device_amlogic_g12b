/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */
package org.lineageos.settings.device;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.TextView;

import androidx.preference.PreferenceManager;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;

/**
 * Live status line with CPU and GPU frequency, RAM use and SoC temperature. It is an
 * overlay, so it stays visible in fullscreen games. Stops while the screen is off.
 */
public class StatusOverlayService extends Service {
    static final String PREF_KEY = "status_overlay";
    static final String PREF_FAHRENHEIT = "status_overlay_fahrenheit";
    // Items shown (StatusOverlaySettings); all default to on.
    static final String PREF_SHOW_CPU = "status_overlay_cpu";
    static final String PREF_SHOW_GPU = "status_overlay_gpu";
    static final String PREF_SHOW_RAM = "status_overlay_ram";
    static final String PREF_SHOW_TEMP = "status_overlay_temp";

    private static final String CHANNEL_ID = "status_overlay";
    private static final int NOTIFICATION_ID = 1;
    private static final long UPDATE_MS = 1000;

    // scaling_cur_freq (kHz) of each CPU cluster; one value on the RK3566,
    // three (A55 / A76 / A76) on the RK3588, shown as "CPU 1416/2256/2256MHz".
    private static final java.util.List<String> CPU_CUR_FREQS = cpuCurFreqPaths();
    private static final String GPU_DEVFREQ = Utils.findGpuDevfreq();
    private static final String GPU_CUR_FREQ =
            GPU_DEVFREQ != null ? GPU_DEVFREQ + "/cur_freq" : null; // Hz

    private static java.util.List<String> cpuCurFreqPaths() {
        java.util.List<String> paths = new java.util.ArrayList<>();
        for (String policy : Utils.findCpuPolicies()) {
            paths.add(policy + "/scaling_cur_freq");
        }
        if (paths.isEmpty()) {
            paths.add("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq");
        }
        return paths;
    }
    private static final String THERMAL_DIR = "/sys/class/thermal";
    private static final String MEMINFO = "/proc/meminfo";

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private WindowManager mWindowManager;
    private TextView mView;
    private String mSocTempPath;

    private final Runnable mUpdate = new Runnable() {
        @Override
        public void run() {
            String text = buildText();
            mView.setText(text);
            mView.setVisibility(text.isEmpty() ? android.view.View.GONE
                    : android.view.View.VISIBLE);
            mHandler.postDelayed(this, UPDATE_MS);
        }
    };

    private final BroadcastReceiver mScreenReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (Intent.ACTION_SCREEN_OFF.equals(intent.getAction())) {
                mHandler.removeCallbacks(mUpdate);
            } else {
                mHandler.removeCallbacks(mUpdate);
                mHandler.post(mUpdate);
            }
        }
    };

    /** Starts or stops the overlay to match the setting. */
    static void update(Context context) {
        update(context,
                PreferenceManager.getDefaultSharedPreferences(context).getBoolean(PREF_KEY, false));
    }

    static void update(Context context, boolean enabled) {
        Intent intent = new Intent(context, StatusOverlayService.class);
        if (enabled) {
            context.startForegroundService(intent);
        } else {
            context.stopService(intent);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        startForeground(NOTIFICATION_ID, buildNotification(),
                ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);

        mSocTempPath = findSocTempPath();

        mView = new TextView(this);
        mView.setTextColor(Color.WHITE);
        mView.setBackgroundColor(0x99000000);
        mView.setTypeface(Typeface.MONOSPACE);
        mView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        int pad = Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, 3,
                getResources().getDisplayMetrics()));
        mView.setPadding(pad * 2, pad, pad * 2, pad);

        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.TYPE_SECURE_SYSTEM_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.END;
        lp.layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        lp.setTitle("StatusOverlay");

        mWindowManager = getSystemService(WindowManager.class);
        mWindowManager.addView(mView, lp);

        IntentFilter filter = new IntentFilter(Intent.ACTION_SCREEN_ON);
        filter.addAction(Intent.ACTION_SCREEN_OFF);
        registerReceiver(mScreenReceiver, filter, Context.RECEIVER_NOT_EXPORTED);

        if (getSystemService(PowerManager.class).isInteractive()) {
            mHandler.post(mUpdate);
        }
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        mHandler.removeCallbacks(mUpdate);
        unregisterReceiver(mScreenReceiver);
        if (mView != null) {
            mWindowManager.removeView(mView);
            mView = null;
        }
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    private String buildText() {
        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(this);
        StringBuilder sb = new StringBuilder();
        if (prefs.getBoolean(PREF_SHOW_CPU, true)) {
            StringBuilder cpu = new StringBuilder();
            for (String path : CPU_CUR_FREQS) {
                long f = readLong(path);
                if (cpu.length() > 0) {
                    cpu.append('/');
                }
                cpu.append(f > 0 ? Long.toString(f / 1000) : "--");
            }
            append(sb, "CPU " + cpu + "MHz");
        }
        if (prefs.getBoolean(PREF_SHOW_GPU, true)) {
            long gpu = readLong(GPU_CUR_FREQ);
            append(sb, "GPU " + (gpu > 0 ? (gpu / 1000000) + "MHz" : "--"));
        }
        if (prefs.getBoolean(PREF_SHOW_RAM, true)) {
            int ram = readRamUsedPercent();
            append(sb, "RAM " + (ram >= 0 ? ram + "%" : "--"));
        }
        if (prefs.getBoolean(PREF_SHOW_TEMP, true)) {
            long temp = mSocTempPath != null ? readLong(mSocTempPath) : -1; // millidegrees C
            if (temp <= 0) {
                append(sb, "--");
            } else if (prefs.getBoolean(PREF_FAHRENHEIT, false)) {
                append(sb, Math.round(temp * 9 / 5000.0 + 32) + "°F");
            } else {
                append(sb, Math.round(temp / 1000.0) + "°C");
            }
        }
        return sb.toString();
    }

    private static void append(StringBuilder sb, String item) {
        if (sb.length() > 0) {
            sb.append("  ");
        }
        sb.append(item);
    }

    /**
     * RAM in use as a percentage: (MemTotal - MemAvailable) / MemTotal, the same
     * measure Android's memory screens use (page cache that can be dropped counts
     * as free). -1 if /proc/meminfo can't be read.
     */
    private static int readRamUsedPercent() {
        long total = -1, available = -1;
        try (BufferedReader reader = new BufferedReader(new FileReader(MEMINFO))) {
            String line;
            while ((line = reader.readLine()) != null && (total < 0 || available < 0)) {
                if (line.startsWith("MemTotal:")) {
                    total = parseKb(line);
                } else if (line.startsWith("MemAvailable:")) {
                    available = parseKb(line);
                }
            }
        } catch (IOException e) {
            return -1;
        }
        if (total <= 0 || available < 0) {
            return -1;
        }
        return (int) Math.round((total - available) * 100.0 / total);
    }

    /** The number in a /proc/meminfo line such as "MemTotal:  7849420 kB". */
    private static long parseKb(String line) {
        String[] parts = line.trim().split("\\s+");
        if (parts.length < 2) {
            return -1;
        }
        try {
            return Long.parseLong(parts[1]);
        } catch (NumberFormatException e) {
            return -1;
        }
    }

    /** The temp file of the SoC thermal zone, else the first zone that reads. */
    private static String findSocTempPath() {
        File[] zones = new File(THERMAL_DIR).listFiles(
                (dir, name) -> name.startsWith("thermal_zone"));
        if (zones == null) {
            return null;
        }
        String fallback = null;
        for (File zone : zones) {
            String temp = new File(zone, "temp").getPath();
            if (readLong(temp) <= 0) {
                continue;
            }
            String type = Utils.readLine(new File(zone, "type").getPath());
            // soc-thermal on Rockchip, cpu-thermal on Amlogic (A311D)
            if ("soc-thermal".equals(type) || "cpu-thermal".equals(type)) {
                return temp;
            }
            if (fallback == null) {
                fallback = temp;
            }
        }
        return fallback;
    }

    private static long readLong(String path) {
        String line = Utils.readLine(path);
        if (line == null) {
            return -1;
        }
        try {
            return Long.parseLong(line.trim());
        } catch (NumberFormatException e) {
            return -1;
        }
    }

    private Notification buildNotification() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        NotificationChannel channel = new NotificationChannel(CHANNEL_ID,
                getString(R.string.status_overlay_title), NotificationManager.IMPORTANCE_MIN);
        channel.setShowBadge(false);
        nm.createNotificationChannel(channel);

        PendingIntent open = PendingIntent.getActivity(this, 0,
                new Intent(this, DeviceSettingsActivity.class),
                PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this, CHANNEL_ID)
                .setSmallIcon(R.drawable.ic_settings_additional_buttons)
                .setContentTitle(getString(R.string.status_overlay_title))
                .setContentText(getString(R.string.status_overlay_notification))
                .setContentIntent(open)
                .setOngoing(true)
                .build();
    }
}
