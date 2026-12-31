/*
* Copyright (C) 2014-2020 The OmniROM Project
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program. If not, see <http://www.gnu.org/licenses/>.
*
*/
package org.lineageos.settings.device;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.os.StatFs;
import android.os.SystemClock;
import android.os.SystemProperties;
import android.provider.Settings;
import android.text.format.Formatter;
import android.widget.Toast;

import androidx.appcompat.app.AlertDialog;

import lineageos.health.HealthInterface;

import androidx.preference.ListPreference;
import androidx.preference.Preference;
import androidx.preference.PreferenceFragmentCompat;
import androidx.preference.SeekBarPreference;
import androidx.preference.SwitchPreferenceCompat;

import java.util.ArrayList;
import java.util.List;

public class DeviceSettings extends PreferenceFragmentCompat implements
        Preference.OnPreferenceChangeListener {
    private static final String TAG = "DeviceSettings";

    private static final String KEY_CPU_GOVERNOR = "cpu_governor";
    private static final String KEY_CPU_MAX_FREQ = "cpu_max_Freq";
    private static final String KEY_CPU_OVERCLOCK = "cpu_overclock";
    private static final String KEY_TOP_APP_BIG_CORES = "top_app_big_cores";

    private static final String KEY_GPU_GOVERNOR = "gpu_governor";
    private static final String KEY_GPU_MAX_FREQ = "gpu_max_Freq";
    private static final String KEY_GPU_MIN_FREQ = "gpu_min_Freq";

    private static final String CPU_GOVERNOR_PROPERTY = "persist.sys.max3pro.cpufreq.governor";
    private static final String CPU_MAX_FREQ_PROPERTY = "persist.sys.max3pro.cpufreq.max_freq";
    private static final String CPU_OVERCLOCK_PROPERTY = "sys.max3pro.cpufreq.overclock";
    private static final String CPU_OVERCLOCK_APPLIED = "vendor.max3pro.cpufreq.overclock.applied";
    private static final String TOP_APP_BIG_CORES_PROPERTY = "persist.sys.max3pro.top_app_big_cores";
    private static final String CPUFREQ_SYSFS = "/sys/devices/system/cpu/cpufreq";

    private static final String KEY_DMC_GOVERNOR = "dmc_governor";
    private static final String KEY_DMC_MAX_FREQ = "dmc_max_Freq";

    private static final String GPU_GOVERNOR_PROPERTY = "persist.sys.max3pro.gpufreq.governor";
    private static final String GPU_MAX_FREQ_PROPERTY = "persist.sys.max3pro.gpufreq.max_freq";
    private static final String GPU_MIN_FREQ_PROPERTY = "persist.sys.max3pro.gpufreq.min_freq";

    private static final String DMC_GOVERNOR_PROPERTY = "persist.sys.max3pro.dmcfreq.governor";
    private static final String DMC_MAX_FREQ_PROPERTY = "persist.sys.max3pro.dmcfreq.max_freq";

    private static final String CPU_SYSFS_GOVERNORS = "/sys/devices/system/cpu/cpu0/cpufreq/scaling_available_governors";
    private static final String CPU_SYSFS_GOVERNOR = "/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor";

    // One "Maximum frequency" setting per CPU cluster (cpufreq policy), stored
    // in <property>.policyN: policy0 (2x Cortex-A53) and policy2 (4x
    // Cortex-A73) on the A311D. The governor setting applies to every cluster
    // (init.g12b.handheld.rc writes them all).
    private static final String KEY_CATEGORY_CPU = "category_cpu";

    private static final class CpuCluster {
        final ListPreference pref;
        final String property;

        CpuCluster(ListPreference pref, String property) {
            this.pref = pref;
            this.property = property;
        }
    }

    private final List<CpuCluster> mCpuClusters = new ArrayList<>();
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private SwitchPreferenceCompat mCpuOverclock;
    private String mOverclockFrequencies;
    private String mOverclockRequest;
    private long mOverclockDeadline;
    private final Runnable mCheckOverclock = this::checkOverclock;

    // The GPU's devfreq node differs per SoC (fde60000.gpu on the RK3566,
    // fb000000.gpu on the RK3588), so it is looked up at runtime.
    private static final String GPU_DEVFREQ = Utils.findGpuDevfreq();
    private static final String GPU_SYSFS_GOVERNORS = gpuPath("available_governors");
    private static final String GPU_SYSFS_GOVERNOR = gpuPath("governor");
    private static final String GPU_SYSFS_FREQUENCIES = gpuPath("available_frequencies");
    private static final String GPU_SYSFS_MAX_FREQ = gpuPath("max_freq");
    private static final String GPU_SYSFS_MIN_FREQ = gpuPath("min_freq");

    private static String gpuPath(String node) {
        return GPU_DEVFREQ != null ? GPU_DEVFREQ + "/" + node : null;
    }

    // Memory controller (DDR) devfreq
    private static final String DMC_SYSFS_GOVERNORS = "/sys/class/devfreq/dmc/available_governors";
    private static final String DMC_SYSFS_GOVERNOR = "/sys/class/devfreq/dmc/governor";
    private static final String DMC_SYSFS_FREQUENCIES = "/sys/class/devfreq/dmc/available_frequencies";
    private static final String DMC_SYSFS_MAX_FREQ = "/sys/class/devfreq/dmc/max_freq";

    // RAM extension: zram writeback file on /data. At boot completed
    // init.g12b.handheld.rc runs
    // swapon_all /vendor/etc/fstab.zram.${persist.sys.max3pro.ext_ram}
    // (default 512, set in device.mk) and records the size in
    // vendor.max3pro.ext_ram.active.
    private static final String KEY_RAM_EXTENSION = "ram_extension";
    private static final String RAM_EXTENSION_PROPERTY = "persist.sys.max3pro.ext_ram";
    private static final String RAM_EXTENSION_ACTIVE_PROPERTY = "vendor.max3pro.ext_ram.active";
    // What this boot actually uses: zram's backing device and its file.
    private static final String ZRAM_BACKING_DEV = "/sys/block/zram0/backing_dev";
    private static final String ZRAM_BACKING_FILE = "/data/per_boot/zram_swap";
    private static final String RAM_EXTENSION_NONE = "none";
    private static final long MIN_STORAGE_REMAIN = 1024L * 1024 * 1024; // 1 GB

    private ListPreference mRamExtension;

    // What closing the lid does. Settings.Global.LID_BEHAVIOR ("lid_behavior"),
    // read by PhoneWindowManager: 0 = nothing, 1 = sleep, 3 = screen off but
    // stay awake (losrock frameworks/base patch). Default comes from
    // config_lidControlsSleep (sleep).
    private static final String KEY_LID_ACTION = "lid_action";
    private static final String KEY_CATEGORY_LID = "category_lid";
    private static final String LID_BEHAVIOR_SETTING = "lid_behavior";
    private static final int LID_BEHAVIOR_SLEEP = 1;

    private ListPreference mLidAction;

    // Right-stick mouse (/vendor/bin/joyMouse reads these properties live).
    private static final String KEY_JOYMOUSE_ENABLED = "joymouse_enabled";
    private static final String KEY_JOYMOUSE_SPEED = "joymouse_speed";
    private static final String KEY_JOYMOUSE_DEADZONE = "joymouse_deadzone";
    static final String JOYMOUSE_ENABLED_PROPERTY = "persist.sys.max3pro.joymouse.enabled";
    private static final String JOYMOUSE_SPEED_PROPERTY = "persist.sys.max3pro.joymouse.speed";
    private static final String JOYMOUSE_DEADZONE_PROPERTY = "persist.sys.max3pro.joymouse.deadzone";
    private static final int JOYMOUSE_SPEED_DEFAULT = 4;     // pixels per 8 ms poll at full tilt
    private static final int JOYMOUSE_DEADZONE_DEFAULT = 28; // % of stick travel (500 of 1800)
    private static final String KEY_CATEGORY_CONTROLS = "category_controls";
    private static final String JOYMOUSE_BINARY = "/vendor/bin/joyMouse";
    private SwitchPreferenceCompat mJoyMouse;

    // Audio: the HAL reads the property when an output opens; bumping the
    // apply property makes init.g12b.handheld.rc restart the audio HAL (and
    // audioserver with it) so the change takes effect now.
    private static final String KEY_LOW_LATENCY_AUDIO = "low_latency_audio";
    private static final String LOW_LATENCY_AUDIO_PROPERTY =
            "persist.sys.max3pro.audio.low_latency";
    private static final String AUDIO_APPLY_PROPERTY = "sys.max3pro.audio.apply";
    private SwitchPreferenceCompat mLowLatencyAudio;
    private SeekBarPreference mJoyMouseSpeed;
    private SeekBarPreference mJoyMouseDeadzone;


    // Battery charge limit: LineageOS charging control in "limit" mode. The
    // lineage health HAL writes the RK818 charger's charge_behaviour node;
    // Settings > Battery > Charging control shows the same setting.
    private static final String KEY_CATEGORY_BATTERY = "category_battery";
    private static final String KEY_CHARGE_LIMIT = "charge_limit";
    private static final String CHARGE_LIMIT_OFF = "off";

    private ListPreference mChargeLimit;
    private HealthInterface mHealth;

    // Performance profile: sets the CPU, GPU and memory (DMC) settings below in
    // one go. Not stored; the selection shown is worked out from the current
    // settings, so changing any of them by hand shows "Custom".
    private static final String KEY_PERF_PROFILE = "perf_profile";
    private static final String PROFILE_CUSTOM = "custom";

    // Frequencies are fractions of the top frequency each cluster / the GPU
    // offers, so the same profiles fit every SoC. The highest available
    // frequency at or below the result is used. On the RK3566 (CPU 1992 MHz,
    // GPU 800 MHz) these give exactly the old fixed values: 1416 / 1800 /
    // 1992 MHz and 400 / 800 MHz.
    private static final class Profile {
        final String key;
        final String cpuGovernor;
        final double cpuMaxFreq; // fraction of each cluster's top frequency
        final String gpuGovernor;
        final double gpuMaxFreq; // fraction of the GPU's top frequency
        final double gpuMinFreq; // same (0 = lowest available)
        final String dmcGovernor;

        Profile(String key, String cpuGovernor, double cpuMaxFreq, String gpuGovernor,
                double gpuMaxFreq, double gpuMinFreq, String dmcGovernor) {
            this.key = key;
            this.cpuGovernor = cpuGovernor;
            this.cpuMaxFreq = cpuMaxFreq;
            this.gpuGovernor = gpuGovernor;
            this.gpuMaxFreq = gpuMaxFreq;
            this.gpuMinFreq = gpuMinFreq;
            this.dmcGovernor = dmcGovernor;
        }
    }

    private static final Profile[] PROFILES = {
        // conservative ramps the CPU up in small steps and only under sustained
        // load, so short bursts don't jump straight to a high-voltage OPP.
        new Profile("battery", "conservative", 0.72, "simple_ondemand", 0.5, 0,
                "dmc_ondemand"),
        new Profile("balanced", "schedutil", 0.91, "simple_ondemand", 1.0, 0,
                "dmc_ondemand"),
        // schedutil still reaches the top frequency under load but idles down,
        // so the CPU doesn't sit at its top voltage all the time.
        new Profile("performance", "schedutil", 1.0, "performance", 1.0, 1.0,
                "performance"),
    };

    private ListPreference mPerfProfile;

    private SwitchPreferenceCompat mStatusOverlay;
    private static final String KEY_STATUS_OVERLAY_ITEMS = "status_overlay_items";
    private Preference mStatusOverlayItems;

    private ListPreference mCPUGovernor;
    private ListPreference mCPUMaxFreq;

    private ListPreference mGPUGovernor;
    private ListPreference mGPUMaxFreq;
    private ListPreference mGPUMinFreq;

    private ListPreference mDMCGovernor;
    private ListPreference mDMCMaxFreq;

    @Override
    public void onResume() {
        super.onResume();
        // Back from the status line items page: restore the title, refresh summary.
        requireActivity().setTitle(R.string.advanced_settings);
        updateStatusOverlayItemsSummary();
        updateOverclockPreferences();
    }

    @Override
    public void onDestroy() {
        mHandler.removeCallbacks(mCheckOverclock);
        super.onDestroy();
    }

    /** Lists the status line items that are turned on, e.g. "CPU, GPU, RAM". */
    private void updateStatusOverlayItemsSummary() {
        if (mStatusOverlayItems == null) {
            return;
        }
        android.content.SharedPreferences prefs = getPreferenceManager().getSharedPreferences();
        List<String> items = new ArrayList<>();
        if (prefs.getBoolean(StatusOverlayService.PREF_SHOW_CPU, true)) {
            items.add(getString(R.string.status_overlay_item_cpu));
        }
        if (prefs.getBoolean(StatusOverlayService.PREF_SHOW_GPU, true)) {
            items.add(getString(R.string.status_overlay_item_gpu));
        }
        if (prefs.getBoolean(StatusOverlayService.PREF_SHOW_RAM, true)) {
            items.add(getString(R.string.status_overlay_item_ram));
        }
        if (prefs.getBoolean(StatusOverlayService.PREF_SHOW_TEMP, true)) {
            items.add(getString(R.string.status_overlay_item_temp));
        }
        mStatusOverlayItems.setSummary(items.isEmpty()
                ? getString(R.string.status_overlay_items_none)
                : String.join(", ", items));
    }

    @Override
    public void onCreatePreferences(Bundle savedInstanceState, String rootKey) {
        setPreferencesFromResource(R.xml.main, rootKey);
        if (!Utils.hasHdmi(requireContext())) {
            Preference hdmi = findPreference("category_hdmi");
            if (hdmi != null) {
                getPreferenceScreen().removePreference(hdmi);
            }
        }

        mCPUGovernor = setupList(KEY_CPU_GOVERNOR, CPU_SYSFS_GOVERNORS, CPU_SYSFS_GOVERNOR);
        mCPUMaxFreq = findPreference(KEY_CPU_MAX_FREQ);
        setupCpuClusters();
        SwitchPreferenceCompat topAppBigCores = findPreference(KEY_TOP_APP_BIG_CORES);
        topAppBigCores.setChecked(SystemProperties.getBoolean(TOP_APP_BIG_CORES_PROPERTY, false));
        topAppBigCores.setOnPreferenceChangeListener((preference, value) -> {
            SystemProperties.set(TOP_APP_BIG_CORES_PROPERTY, value.toString());
            return true;
        });
        mGPUGovernor = setupList(KEY_GPU_GOVERNOR, GPU_SYSFS_GOVERNORS, GPU_SYSFS_GOVERNOR);
        mGPUMaxFreq = setupList(KEY_GPU_MAX_FREQ, GPU_SYSFS_FREQUENCIES, GPU_SYSFS_MAX_FREQ);
        mGPUMinFreq = setupList(KEY_GPU_MIN_FREQ, GPU_SYSFS_FREQUENCIES, GPU_SYSFS_MIN_FREQ);
        mDMCGovernor = setupList(KEY_DMC_GOVERNOR, DMC_SYSFS_GOVERNORS, DMC_SYSFS_GOVERNOR);
        mDMCMaxFreq = setupList(KEY_DMC_MAX_FREQ, DMC_SYSFS_FREQUENCIES, DMC_SYSFS_MAX_FREQ);

        mStatusOverlayItems = findPreference(KEY_STATUS_OVERLAY_ITEMS);

        mStatusOverlay = findPreference(StatusOverlayService.PREF_KEY);
        if (mStatusOverlay != null) {
            mStatusOverlay.setOnPreferenceChangeListener(this);
        }

        mPerfProfile = findPreference(KEY_PERF_PROFILE);
        if (mPerfProfile != null) {
            mPerfProfile.setOnPreferenceChangeListener(this);
            updateProfileSummary();
        }
        setupOverclock();

        mRamExtension = findPreference(KEY_RAM_EXTENSION);
        if (mRamExtension != null) {
            mRamExtension.setOnPreferenceChangeListener(this);
            mRamExtension.setValue(SystemProperties.get(RAM_EXTENSION_PROPERTY, RAM_EXTENSION_NONE));
            updateRamExtensionSummary();
        }

        // Only devices with a lid (config_lidControlsSleep in their framework
        // overlay, e.g. the Miyoo Flip) get the lid setting.
        if (!deviceHasLid()) {
            removeCategory(KEY_CATEGORY_LID);
        }
        // The right-stick mouse needs the joyMouse daemon (installed per device).
        if (!new java.io.File(JOYMOUSE_BINARY).exists()) {
            removeCategory(KEY_CATEGORY_CONTROLS);
        }
        setupChargeLimit();
        setupJoyMouse();
        setupLowLatencyAudio();

        mLidAction = findPreference(KEY_LID_ACTION);
        if (mLidAction != null) {
            mLidAction.setOnPreferenceChangeListener(this);
            mLidAction.setValue(Integer.toString(Settings.Global.getInt(
                    requireContext().getContentResolver(), LID_BEHAVIOR_SETTING,
                    LID_BEHAVIOR_SLEEP)));
            mLidAction.setSummary(mLidAction.getEntry());
        }
    }

    private void removeCategory(String key) {
        Preference category = findPreference(key);
        if (category != null) {
            getPreferenceScreen().removePreference(category);
        }
    }

    private static boolean deviceHasLid() {
        android.content.res.Resources res = android.content.res.Resources.getSystem();
        int id = res.getIdentifier("config_lidControlsSleep", "bool", "android");
        return id != 0 && res.getBoolean(id);
    }

    /** One "Maximum frequency" list per CPU cluster. */
    private void setupCpuClusters() {
        List<String> policies = Utils.findCpuPolicies();
        if (policies.isEmpty()) {
            // No policy directories: fall back to cpu0 as before.
            policies.add("/sys/devices/system/cpu/cpu0/cpufreq");
        }
        androidx.preference.PreferenceCategory category = findPreference(KEY_CATEGORY_CPU);
        boolean multi = policies.size() > 1;
        for (int i = 0; i < policies.size(); i++) {
            String dir = policies.get(i);
            ListPreference pref;
            String property;
            if (i == 0) {
                pref = mCPUMaxFreq;
                property = CPU_MAX_FREQ_PROPERTY + "." + new java.io.File(dir).getName();
            } else {
                if (category == null) {
                    break;
                }
                String name = new java.io.File(dir).getName(); // policyN
                pref = new ListPreference(requireContext());
                pref.setKey(KEY_CPU_MAX_FREQ + "_" + name);
                pref.setPersistent(false);
                pref.setOrder(mCPUMaxFreq != null ? mCPUMaxFreq.getOrder() + i : i);
                category.addPreference(pref);
                property = CPU_MAX_FREQ_PROPERTY + "." + name;
            }
            if (pref == null) {
                continue;
            }
            if (multi) {
                String title = getString(R.string.cpu_max_freq_cluster_title,
                        Utils.policyCpus(dir));
                pref.setTitle(title);
                pref.setDialogTitle(title);
            }
            fillList(pref, dir + "/scaling_available_frequencies", dir + "/scaling_max_freq");
            mCpuClusters.add(new CpuCluster(pref, property));
        }
    }

    private void setupLowLatencyAudio() {
        mLowLatencyAudio = findPreference(KEY_LOW_LATENCY_AUDIO);
        if (mLowLatencyAudio != null) {
            mLowLatencyAudio.setChecked(
                    SystemProperties.getBoolean(LOW_LATENCY_AUDIO_PROPERTY, false));
            mLowLatencyAudio.setOnPreferenceChangeListener(this);
        }
    }

    private void setupJoyMouse() {
        mJoyMouse = findPreference(KEY_JOYMOUSE_ENABLED);
        if (mJoyMouse != null) {
            mJoyMouse.setChecked(SystemProperties.getBoolean(JOYMOUSE_ENABLED_PROPERTY, true));
            mJoyMouse.setOnPreferenceChangeListener(this);
        }
        mJoyMouseSpeed = findPreference(KEY_JOYMOUSE_SPEED);
        if (mJoyMouseSpeed != null) {
            mJoyMouseSpeed.setValue(SystemProperties.getInt(JOYMOUSE_SPEED_PROPERTY,
                    JOYMOUSE_SPEED_DEFAULT));
            mJoyMouseSpeed.setOnPreferenceChangeListener(this);
        }
        mJoyMouseDeadzone = findPreference(KEY_JOYMOUSE_DEADZONE);
        if (mJoyMouseDeadzone != null) {
            mJoyMouseDeadzone.setValue(SystemProperties.getInt(JOYMOUSE_DEADZONE_PROPERTY,
                    JOYMOUSE_DEADZONE_DEFAULT));
            mJoyMouseDeadzone.setOnPreferenceChangeListener(this);
        }
    }

    private void setupOverclock() {
        mCpuOverclock = findPreference(KEY_CPU_OVERCLOCK);
        if (mCpuOverclock == null) {
            return;
        }
        String little = boostFrequenciesMhz("policy0");
        String big = boostFrequenciesMhz("policy2");
        if (!"max3pro".equals(Build.DEVICE) || little == null || big == null
                || Utils.readLine(CPUFREQ_SYSFS + "/boost") == null) {
            mCpuOverclock.getParent().removePreference(mCpuOverclock);
            mCpuOverclock = null;
            return;
        }
        mOverclockFrequencies = getString(R.string.cpu_overclock_frequencies, little, big);
        mCpuOverclock.setSummary(getString(R.string.cpu_overclock_summary, mOverclockFrequencies));
        mCpuOverclock.setOnPreferenceChangeListener(this);
        updateOverclockPreferences();
    }

    private static String boostFrequenciesMhz(String policy) {
        List<String> frequencies = Utils.readLineAsArray(
                CPUFREQ_SYSFS + "/" + policy + "/scaling_boost_frequencies");
        if (frequencies == null) {
            return null;
        }
        List<Integer> rates = new ArrayList<>();
        for (String frequency : frequencies) {
            rates.add(Integer.parseInt(frequency) / 1000);
        }
        rates.sort(Integer::compare);
        return android.text.TextUtils.join(", ", rates);
    }

    private void updateOverclockPreferences() {
        if (mCpuOverclock == null) {
            return;
        }
        boolean enabled = "1".equals(Utils.readLine(CPUFREQ_SYSFS + "/boost"));
        boolean canEditCaps = !enabled && mOverclockRequest == null;
        mCpuOverclock.setChecked(enabled);
        mCpuOverclock.setEnabled(mOverclockRequest == null);
        for (CpuCluster cluster : mCpuClusters) {
            // When reopening Settings during boost, keep showing the normal cap.
            if (cluster.pref.findIndexOfValue(cluster.pref.getValue()) < 0) {
                String normalCap = SystemProperties.get(cluster.property);
                if (cluster.pref.findIndexOfValue(normalCap) < 0) {
                    normalCap = pickFreq(cluster.pref, 1.0);
                }
                if (normalCap != null) {
                    cluster.pref.setValue(normalCap);
                    cluster.pref.setSummary(normalCap);
                }
            }
            cluster.pref.setEnabled(canEditCaps && cluster.pref.getEntryValues() != null);
        }
        if (mPerfProfile != null) {
            mPerfProfile.setEnabled(canEditCaps);
        }
        updateProfileSummary();
    }

    private void requestOverclock(boolean enable) {
        String request = enable ? "1" : "0";
        try {
            SystemProperties.set(CPU_OVERCLOCK_PROPERTY, request);
        } catch (RuntimeException e) {
            android.util.Log.e(TAG, "Could not request CPU overclock state " + request, e);
            Toast.makeText(requireContext(), R.string.cpu_overclock_failed, Toast.LENGTH_LONG).show();
            return;
        }
        mOverclockRequest = request;
        mOverclockDeadline = SystemClock.uptimeMillis() + 2000;
        updateOverclockPreferences();
        checkOverclock();
    }

    private void checkOverclock() {
        boolean applied = mOverclockRequest.equals(SystemProperties.get(CPU_OVERCLOCK_APPLIED))
                && mOverclockRequest.equals(Utils.readLine(CPUFREQ_SYSFS + "/boost"))
                && mOverclockRequest.equals(Utils.readLine(CPUFREQ_SYSFS + "/policy0/boost"))
                && mOverclockRequest.equals(Utils.readLine(CPUFREQ_SYSFS + "/policy2/boost"));
        if (!applied && SystemClock.uptimeMillis() < mOverclockDeadline) {
            mHandler.postDelayed(mCheckOverclock, 50);
            return;
        }
        boolean rollBack = !applied && "1".equals(mOverclockRequest);
        mOverclockRequest = null;
        updateOverclockPreferences();
        if (!applied) {
            Toast.makeText(requireContext(), R.string.cpu_overclock_failed, Toast.LENGTH_LONG).show();
        }
        if (rollBack) {
            requestOverclock(false);
        }
    }

    private void confirmPerformanceProfile(Profile p) {
        new AlertDialog.Builder(requireContext())
                .setTitle(R.string.perf_warning_title)
                .setMessage(R.string.perf_warning_message)
                .setPositiveButton(R.string.perf_warning_confirm, (dialog, which) -> {
                    applyProfile(p);
                    updateProfileSummary();
                })
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    /** Value of pref's list that a profile asks for, or null if it isn't available. */
    private static String pickGovernor(ListPreference pref, String governor) {
        if (pref == null || !pref.isEnabled() || pref.findIndexOfValue(governor) < 0) {
            return null;
        }
        return governor;
    }

    /**
     * Highest frequency in pref's list at or below fraction x the list's top
     * frequency (else the lowest one).
     */
    private static String pickFreq(ListPreference pref, double fraction) {
        if (pref == null || !pref.isEnabled() || pref.getEntryValues() == null) {
            return null;
        }
        long top = 0;
        for (CharSequence v : pref.getEntryValues()) {
            try {
                top = Math.max(top, Long.parseLong(v.toString()));
            } catch (NumberFormatException e) {
                // skip
            }
        }
        long target = Math.round(top * fraction);
        String best = null;
        long bestFreq = -1;
        String lowest = null;
        long lowestFreq = Long.MAX_VALUE;
        for (CharSequence v : pref.getEntryValues()) {
            long f;
            try {
                f = Long.parseLong(v.toString());
            } catch (NumberFormatException e) {
                continue;
            }
            if (f <= target && f > bestFreq) {
                best = v.toString();
                bestFreq = f;
            }
            if (f < lowestFreq) {
                lowest = v.toString();
                lowestFreq = f;
            }
        }
        return best != null ? best : lowest;
    }

    private void applyValue(ListPreference pref, String property, String value) {
        if (pref == null || value == null) {
            return;
        }
        SystemProperties.set(property, value);
        pref.setValue(value);
        pref.setSummary(value);
    }

    private void applyProfile(Profile p) {
        applyValue(mCPUGovernor, CPU_GOVERNOR_PROPERTY, pickGovernor(mCPUGovernor, p.cpuGovernor));
        for (CpuCluster c : mCpuClusters) {
            applyValue(c.pref, c.property, pickFreq(c.pref, p.cpuMaxFreq));
        }
        applyValue(mGPUGovernor, GPU_GOVERNOR_PROPERTY, pickGovernor(mGPUGovernor, p.gpuGovernor));
        applyValue(mGPUMaxFreq, GPU_MAX_FREQ_PROPERTY, pickFreq(mGPUMaxFreq, p.gpuMaxFreq));
        applyValue(mGPUMinFreq, GPU_MIN_FREQ_PROPERTY, pickFreq(mGPUMinFreq, p.gpuMinFreq));
        applyValue(mDMCGovernor, DMC_GOVERNOR_PROPERTY, pickGovernor(mDMCGovernor, p.dmcGovernor));
    }

    private static boolean matches(ListPreference pref, String wanted) {
        // A setting that isn't available (or a governor the kernel lacks) doesn't count.
        return wanted == null || pref == null || wanted.equals(pref.getValue());
    }

    private boolean profileActive(Profile p) {
        for (CpuCluster c : mCpuClusters) {
            if (!matches(c.pref, pickFreq(c.pref, p.cpuMaxFreq))) {
                return false;
            }
        }
        return matches(mCPUGovernor, pickGovernor(mCPUGovernor, p.cpuGovernor))
                && matches(mGPUGovernor, pickGovernor(mGPUGovernor, p.gpuGovernor))
                && matches(mGPUMaxFreq, pickFreq(mGPUMaxFreq, p.gpuMaxFreq))
                && matches(mGPUMinFreq, pickFreq(mGPUMinFreq, p.gpuMinFreq))
                && matches(mDMCGovernor, pickGovernor(mDMCGovernor, p.dmcGovernor));
    }

    private void updateProfileSummary() {
        if (mPerfProfile == null) {
            return;
        }
        String active = PROFILE_CUSTOM;
        if (mPerfProfile.isEnabled()) {
            for (Profile p : PROFILES) {
                if (profileActive(p)) {
                    active = p.key;
                    break;
                }
            }
        }
        mPerfProfile.setValue(active);
        int index = mPerfProfile.findIndexOfValue(active);
        mPerfProfile.setSummary(index >= 0 ? mPerfProfile.getEntries()[index]
                : getString(R.string.perf_profile_custom));
    }

    private void setupChargeLimit() {
        Preference category = findPreference(KEY_CATEGORY_BATTERY);
        if (!HealthInterface.isChargingControlSupported(requireContext())) {
            if (category != null) {
                getPreferenceScreen().removePreference(category);
            }
            return;
        }
        mHealth = HealthInterface.getInstance(requireContext());
        mChargeLimit = findPreference(KEY_CHARGE_LIMIT);
        if (mChargeLimit == null) {
            return;
        }
        mChargeLimit.setOnPreferenceChangeListener(this);
        String value = CHARGE_LIMIT_OFF;
        if (mHealth.getEnabled() && mHealth.getMode() == HealthInterface.MODE_LIMIT) {
            value = Integer.toString(mHealth.getLimit());
        }
        mChargeLimit.setValue(value);
        updateChargeLimitSummary(value);
    }

    private void updateChargeLimitSummary(String value) {
        int index = mChargeLimit.findIndexOfValue(value);
        CharSequence entry = index >= 0 ? mChargeLimit.getEntries()[index] : value + "%";
        CharSequence summary = CHARGE_LIMIT_OFF.equals(value) ? entry
                : getString(R.string.charge_limit_summary, entry);
        // ListPreference runs its summary through String.format(), so a
        // literal "%" (e.g. "80%") has to be escaped or it crashes.
        mChargeLimit.setSummary(summary.toString().replace("%", "%%"));
    }

    private boolean onChargeLimitChange(String value) {
        boolean ok;
        if (CHARGE_LIMIT_OFF.equals(value)) {
            ok = mHealth.setEnabled(false);
        } else {
            ok = mHealth.setMode(HealthInterface.MODE_LIMIT)
                    && mHealth.setLimit(Integer.parseInt(value))
                    && mHealth.setEnabled(true);
        }
        if (ok) {
            updateChargeLimitSummary(value);
        }
        return ok;
    }

    private static long ramExtensionMb(String value) {
        if (value == null || RAM_EXTENSION_NONE.equals(value)) {
            return 0;
        }
        try {
            return Long.parseLong(value);
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    private CharSequence ramExtensionEntry(String value) {
        int index = mRamExtension.findIndexOfValue(value);
        return index >= 0 ? mRamExtension.getEntries()[index] : value;
    }

    /** Size in use this boot, as a ram_extension value ("none", "256", ...). */
    private static String activeRamExtension() {
        String dev = Utils.readLine(ZRAM_BACKING_DEV);
        if (dev == null || dev.trim().isEmpty() || dev.trim().equals("none")) {
            return RAM_EXTENSION_NONE;
        }
        // Set by init.g12b.handheld.rc right after swapon. The backing file's size
        // can't be used: init deletes /data/per_boot at boot_completed, and an
        // open, deleted file reports a length of 0.
        return SystemProperties.get(RAM_EXTENSION_ACTIVE_PROPERTY, RAM_EXTENSION_NONE);
    }

    /** Shows the selected size, and the size in use if a restart is still pending. */
    private void updateRamExtensionSummary() {
        String selected = SystemProperties.get(RAM_EXTENSION_PROPERTY, RAM_EXTENSION_NONE);
        String active = activeRamExtension();
        if (selected.equals(active)) {
            mRamExtension.setSummary(ramExtensionEntry(selected));
        } else {
            mRamExtension.setSummary(getString(R.string.ram_extension_pending,
                    ramExtensionEntry(selected), ramExtensionEntry(active)));
        }
    }

    /** Returns false (and keeps the old value) if the change was refused or cancelled. */
    private boolean onRamExtensionChange(String value) {
        String current = SystemProperties.get(RAM_EXTENSION_PROPERTY, RAM_EXTENSION_NONE);
        if (value.equals(current)) {
            return false;
        }
        final Context context = requireContext();

        // The swap file is created on /data at the next boot; only the growth needs room.
        long growthBytes = (ramExtensionMb(value) - ramExtensionMb(current)) * 1024L * 1024;
        if (growthBytes > 0) {
            long free = new StatFs("/data").getAvailableBytes();
            if (free - growthBytes < MIN_STORAGE_REMAIN) {
                Toast.makeText(context, getString(R.string.ram_extension_no_space,
                        Formatter.formatFileSize(context, MIN_STORAGE_REMAIN)),
                        Toast.LENGTH_LONG).show();
                return false;
            }
        }

        String message = ramExtensionMb(value) == 0
                ? getString(R.string.ram_extension_dialog_message_off)
                : getString(R.string.ram_extension_dialog_message, ramExtensionEntry(value));
        new AlertDialog.Builder(context)
                .setTitle(R.string.ram_extension_dialog_title)
                .setMessage(message)
                .setPositiveButton(R.string.ram_extension_restart_now, (d, w) -> {
                    applyRamExtension(value);
                    context.getSystemService(PowerManager.class).reboot(null);
                })
                .setNeutralButton(R.string.ram_extension_restart_later,
                        (d, w) -> applyRamExtension(value))
                .setNegativeButton(android.R.string.cancel, null)
                .show();
        // The value is applied from the dialog buttons.
        return false;
    }

    private void applyRamExtension(String value) {
        SystemProperties.set(RAM_EXTENSION_PROPERTY, value);
        mRamExtension.setValue(value);
        updateRamExtensionSummary();
    }

    /**
     * Fills a ListPreference with the values listed in availablePath and selects the
     * value currently in currentPath. Disables the preference if the list can't be read.
     */
    private ListPreference setupList(String key, String availablePath, String currentPath) {
        ListPreference pref = findPreference(key);
        if (pref == null) {
            return null;
        }
        fillList(pref, availablePath, currentPath);
        return pref;
    }

    private void fillList(ListPreference pref, String availablePath, String currentPath) {
        pref.setOnPreferenceChangeListener(this);

        List<String> values = Utils.readLineAsArray(availablePath);
        if (values == null || values.isEmpty()) {
            pref.setEnabled(false);
            return;
        }
        String[] v = values.toArray(new String[0]);
        pref.setEntries(v);
        pref.setEntryValues(v);

        String current = Utils.readLine(currentPath);
        if (current != null) {
            current = current.trim();
            pref.setValue(current);
            pref.setSummary(current);
        }
    }

    @Override
    public boolean onPreferenceChange(Preference preference, Object newValue) {
        if (preference == mCpuOverclock) {
            if ((Boolean) newValue) {
                new AlertDialog.Builder(requireContext())
                        .setTitle(R.string.cpu_overclock_title)
                        .setMessage(getString(R.string.cpu_overclock_warning, mOverclockFrequencies))
                        .setPositiveButton(R.string.cpu_overclock_confirm,
                                (dialog, which) -> requestOverclock(true))
                        .setNegativeButton(android.R.string.cancel, null)
                        .show();
            } else {
                requestOverclock(false);
            }
            return false;
        }
        if (preference == mStatusOverlay) {
            StatusOverlayService.update(requireContext(), (Boolean) newValue);
            return true;
        }
        if (preference == mLowLatencyAudio) {
            SystemProperties.set(LOW_LATENCY_AUDIO_PROPERTY, (Boolean) newValue ? "1" : "0");
            // A new value each time, so the init trigger always fires.
            SystemProperties.set(AUDIO_APPLY_PROPERTY,
                    String.valueOf(android.os.SystemClock.elapsedRealtime()));
            return true;
        }
        if (preference == mJoyMouse) {
            SystemProperties.set(JOYMOUSE_ENABLED_PROPERTY, (Boolean) newValue ? "1" : "0");
            return true;
        }
        if (preference == mJoyMouseSpeed) {
            SystemProperties.set(JOYMOUSE_SPEED_PROPERTY, String.valueOf(newValue));
            return true;
        }
        if (preference == mJoyMouseDeadzone) {
            SystemProperties.set(JOYMOUSE_DEADZONE_PROPERTY, String.valueOf(newValue));
            return true;
        }

        String value = (String) newValue;
        if (preference == mRamExtension) {
            return onRamExtensionChange(value);
        }
        if (preference == mPerfProfile) {
            for (Profile p : PROFILES) {
                if (p.key.equals(value)) {
                    if (p.key.equals("performance") && !profileActive(p)) {
                        confirmPerformanceProfile(p); // applies it if confirmed
                    } else {
                        applyProfile(p);
                        updateProfileSummary();
                    }
                    return false; // value and summary already set
                }
            }
            return false;
        }
        if (preference == mChargeLimit) {
            return onChargeLimitChange(value);
        }
        if (preference == mLidAction) {
            Settings.Global.putInt(requireContext().getContentResolver(),
                    LID_BEHAVIOR_SETTING, Integer.parseInt(value));
            int index = mLidAction.findIndexOfValue(value);
            mLidAction.setSummary(index >= 0 ? mLidAction.getEntries()[index] : value);
            return true;
        }
        CpuCluster cluster = null;
        for (CpuCluster c : mCpuClusters) {
            if (c.pref == preference) {
                cluster = c;
            }
        }
        if (preference == mCPUGovernor) {
            SystemProperties.set(CPU_GOVERNOR_PROPERTY, value);
        } else if (cluster != null) {
            SystemProperties.set(cluster.property, value);
        } else if (preference == mGPUGovernor) {
            SystemProperties.set(GPU_GOVERNOR_PROPERTY, value);
        } else if (preference == mGPUMaxFreq) {
            SystemProperties.set(GPU_MAX_FREQ_PROPERTY, value);
        } else if (preference == mGPUMinFreq) {
            SystemProperties.set(GPU_MIN_FREQ_PROPERTY, value);
        } else if (preference == mDMCGovernor) {
            SystemProperties.set(DMC_GOVERNOR_PROPERTY, value);
        } else if (preference == mDMCMaxFreq) {
            SystemProperties.set(DMC_MAX_FREQ_PROPERTY, value);
        } else {
            return false;
        }
        ((ListPreference) preference).setValue(value);
        preference.setSummary(value);
        updateProfileSummary();
        return true;
    }
}
