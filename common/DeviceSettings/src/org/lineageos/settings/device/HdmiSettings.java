/* Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */
package org.lineageos.settings.device;

import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.hardware.display.DisplayManager;
import android.hardware.display.DisplayManagerGlobal;
import android.hardware.hdmi.HdmiControlManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemProperties;
import android.view.Display;
import android.widget.Toast;

import androidx.preference.ListPreference;
import androidx.preference.MultiSelectListPreference;
import androidx.preference.Preference;
import androidx.preference.PreferenceFragmentCompat;
import androidx.preference.PreferenceManager;
import androidx.preference.SwitchPreferenceCompat;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

public class HdmiSettings extends PreferenceFragmentCompat implements
        SharedPreferences.OnSharedPreferenceChangeListener, DisplayManager.DisplayListener {
    /**
     * Read by the audio HAL when HDMI connects: "auto" (the sink's ELD),
     * "stereo", or "manual:" and a comma list of the format values in
     * arrays.xml. Setting AUDIO_APPLY_PROPERTY restarts the HAL to apply it.
     */
    private static final String AUDIO_FORMATS_PROPERTY = "persist.sys.max3pro.audio.hdmi_formats";
    private static final String AUDIO_APPLY_PROPERTY = "sys.max3pro.audio.apply";
    private static final String MANUAL_PREFIX = "manual:";
    /** The manual list, kept while another mode is selected. */
    private static final String PREF_MANUAL_FORMATS = "hdmi_audio_manual_formats";

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private DisplayManager mDisplays;
    private HdmiControlManager mCec;
    private AlertDialog mConfirm;
    private int mPreviewDisplay = Display.INVALID_DISPLAY;
    private Display.Mode mPreviousMode;
    private Display.Mode mPreviewMode;
    /** The colour format to go back to while a new one is on trial, else null. */
    private String mPreviousFormat;
    private int mSeconds;
    private final Runnable mCountdown = new Runnable() {
        @Override public void run() {
            if (mConfirm == null) return;
            if (mSeconds <= 0) {
                revertPreview();
                return;
            }
            mConfirm.setMessage(getString(R.string.hdmi_mode_confirm_message, mSeconds--));
            if (mPreviousFormat != null) refreshColorFormat();
            mHandler.postDelayed(this, 1000);
        }
    };

    @Override public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.hdmi, rootKey);
        mDisplays = requireContext().getSystemService(DisplayManager.class);
        mCec = requireContext().getSystemService(HdmiControlManager.class);
        setupLauncher();
        ListPreference modes = findPreference("hdmi_mode");
        modes.setOnPreferenceChangeListener((preference, value) -> {
            previewMode(value.toString());
            return false; // Only commit a mode after the confirmation.
        });
        ListPreference format = findPreference("hdmi_color_format");
        format.setOnPreferenceChangeListener((preference, value) -> {
            previewColorFormat(value.toString());
            return false; // Shown from the property once it is set.
        });
        setupCec();
        setupAudioFormats();
    }

    @Override public void onResume() {
        super.onResume();
        requireActivity().setTitle(R.string.hdmi_settings_title);
        getPreferenceManager().getSharedPreferences()
                .registerOnSharedPreferenceChangeListener(this);
        mDisplays.registerDisplayListener(this, mHandler);
        refreshDisplay();
        setupCec();
    }

    @Override public void onPause() {
        revertPreview();
        mDisplays.unregisterDisplayListener(this);
        getPreferenceManager().getSharedPreferences()
                .unregisterOnSharedPreferenceChangeListener(this);
        super.onPause();
    }

    @Override public void onSharedPreferenceChanged(SharedPreferences prefs, String key) {
        if (HdmiDisplayController.ROTATION.equals(key)) {
            HdmiDisplayController.applyRotation(requireContext(), prefs.getString(key, "-1"));
        }
        DockService.update(requireContext());
    }

    @Override public void onDisplayAdded(int id) { refreshDisplay(); }
    @Override public void onDisplayChanged(int id) { refreshDisplay(); }
    @Override public void onDisplayRemoved(int id) {
        if (id == mPreviewDisplay) revertPreview();
        refreshDisplay();
    }

    private void setupLauncher() {
        ListPreference launcher = findPreference(DockService.PREF_HDMI_LAUNCHER);
        PackageManager pm = requireContext().getPackageManager();
        List<String> labels = new ArrayList<>();
        List<String> packages = new ArrayList<>();
        labels.add(getString(R.string.hdmi_launcher_none));
        packages.add("");
        for (ResolveInfo info : pm.queryIntentActivities(new Intent(Intent.ACTION_MAIN)
                .addCategory(Intent.CATEGORY_HOME), PackageManager.MATCH_ALL)) {
            String pkg = info.activityInfo.packageName;
            if (pkg.equals("com.android.settings") || pkg.equals(requireContext().getPackageName())
                    || packages.contains(pkg)) continue;
            labels.add(info.loadLabel(pm).toString());
            packages.add(pkg);
        }
        launcher.setEntries(labels.toArray(new String[0]));
        launcher.setEntryValues(packages.toArray(new String[0]));
        if (launcher.findIndexOfValue(launcher.getValue()) < 0) launcher.setValue("");
    }

    private String modeLabel(Display.Mode mode) {
        return String.format(Locale.getDefault(), "%d × %d · %.2f Hz",
                mode.getPhysicalWidth(), mode.getPhysicalHeight(), mode.getRefreshRate());
    }

    private void refreshDisplay() {
        Display display = HdmiDisplayController.externalDisplay(requireContext());
        Preference status = findPreference("hdmi_status");
        ListPreference modes = findPreference("hdmi_mode");
        modes.setEnabled(display != null && mConfirm == null);
        refreshColorFormat();
        if (display == null) {
            status.setSummary(R.string.hdmi_disconnected);
            modes.setSummary(R.string.hdmi_connect_for_modes);
            return;
        }
        status.setSummary(getString(R.string.hdmi_connected, display.getName(),
                modeLabel(display.getMode())));
        List<String> labels = new ArrayList<>();
        List<String> ids = new ArrayList<>();
        labels.add(getString(R.string.hdmi_mode_auto));
        ids.add("auto");
        Display.Mode preferred = DisplayManagerGlobal.getInstance()
                .getUserPreferredDisplayMode(display.getDisplayId());
        String selected = "auto";
        for (Display.Mode mode : display.getSupportedModes()) {
            labels.add(modeLabel(mode));
            ids.add(Integer.toString(mode.getModeId()));
            if (preferred != null && sameMode(mode, preferred)) selected = ids.get(ids.size() - 1);
        }
        modes.setEntries(labels.toArray(new String[0]));
        modes.setEntryValues(ids.toArray(new String[0]));
        modes.setValue(selected);
        modes.setSummary(modeLabel(display.getMode()));
    }

    private static boolean sameMode(Display.Mode a, Display.Mode b) {
        return a.getPhysicalWidth() == b.getPhysicalWidth()
                && a.getPhysicalHeight() == b.getPhysicalHeight()
                && Math.abs(a.getRefreshRate() - b.getRefreshRate()) < 0.01f;
    }

    private void previewMode(String value) {
        Display display = HdmiDisplayController.externalDisplay(requireContext());
        if (display == null) return;
        Display.Mode target = null;
        if (!value.equals("auto")) {
            for (Display.Mode mode : display.getSupportedModes()) {
                if (value.equals(Integer.toString(mode.getModeId()))) target = mode;
            }
            if (target == null) return;
        }
        revertPreview();
        mPreviousMode = DisplayManagerGlobal.getInstance()
                .getUserPreferredDisplayMode(display.getDisplayId());
        mPreviewMode = target;
        mPreviewDisplay = display.getDisplayId();
        try {
            DisplayManagerGlobal.getInstance().setUserPreferredDisplayMode(
                    mPreviewDisplay, target, false);
            mConfirm = new AlertDialog.Builder(requireContext())
                    .setTitle(R.string.hdmi_mode_confirm_title)
                    .setPositiveButton(R.string.hdmi_mode_keep, (dialog, which) -> keepPreview())
                    .setNegativeButton(R.string.hdmi_mode_revert, (dialog, which) -> revertPreview())
                    .setOnCancelListener(dialog -> revertPreview()).create();
            mSeconds = 15;
            mConfirm.show();
            mCountdown.run();
            refreshDisplay();
        } catch (RuntimeException e) {
            revertPreview();
            Toast.makeText(requireContext(), R.string.hdmi_setting_failed, Toast.LENGTH_LONG).show();
        }
    }

    /**
     * The colour encoding is a kernel setting, meson_drm.hdmi_color_format:
     * init.g12b.handheld.rc writes the property to it and the kernel sets
     * the running output up again. It is only a preference; the kernel keeps
     * its own choice when the display or the mode cannot do the encoding.
     */
    private void refreshColorFormat() {
        ListPreference format = findPreference("hdmi_color_format");
        if (!Utils.fileExists(HdmiDisplayController.COLOR_FORMAT_NODE)) {
            format.setEnabled(false);
            format.setSummary(R.string.hdmi_color_format_unsupported);
            return;
        }
        format.setEnabled(mConfirm == null);
        String value = SystemProperties.get(HdmiDisplayController.COLOR_FORMAT_PROPERTY, "auto");
        if (format.findIndexOfValue(value) < 0) value = "auto";
        format.setValue(value);
        String active = activeColorFormat();
        format.setSummary(active == null
                ? getString(R.string.hdmi_color_format_summary, format.getEntry())
                : getString(R.string.hdmi_color_format_summary_active, format.getEntry(), active));
    }

    /** "YCbCr 4:2:2, 10-bit" from the kernel's "yuv422-10"; null when off or unreadable. */
    private String activeColorFormat() {
        String raw = Utils.readLine(HdmiDisplayController.OUTPUT_FORMAT_NODE);
        if (raw == null) return null;
        String[] parts = raw.trim().split("-");
        if (parts.length != 2) return null;
        int name;
        switch (parts[0]) {
            case "yuv444": name = R.string.hdmi_color_format_444; break;
            case "yuv422": name = R.string.hdmi_color_format_422; break;
            case "yuv420": name = R.string.hdmi_color_format_420; break;
            default: return null;
        }
        // The entry labels carry a hint in brackets; the status line does not.
        String label = getString(name);
        int hint = label.indexOf(" (");
        if (hint > 0) label = label.substring(0, hint);
        return getString(R.string.hdmi_color_format_active, label, parts[1]);
    }

    private void previewColorFormat(String value) {
        String current = SystemProperties.get(HdmiDisplayController.COLOR_FORMAT_PROPERTY, "auto");
        if (value.equals(current)) return;
        revertPreview();
        try {
            SystemProperties.set(HdmiDisplayController.COLOR_FORMAT_PROPERTY, value);
        } catch (RuntimeException e) {
            Toast.makeText(requireContext(), R.string.hdmi_setting_failed, Toast.LENGTH_LONG).show();
            return;
        }
        if (HdmiDisplayController.externalDisplay(requireContext()) == null) {
            // Nothing on screen can break: keep it for the next connection.
            refreshColorFormat();
            return;
        }
        mPreviousFormat = current;
        mConfirm = new AlertDialog.Builder(requireContext())
                .setTitle(R.string.hdmi_color_format_confirm_title)
                .setPositiveButton(R.string.hdmi_mode_keep, (dialog, which) -> keepPreview())
                .setNegativeButton(R.string.hdmi_mode_revert, (dialog, which) -> revertPreview())
                .setOnCancelListener(dialog -> revertPreview()).create();
        mSeconds = 15;
        mConfirm.show();
        mCountdown.run();
        refreshDisplay();
    }

    private void keepPreview() {
        if (mPreviousFormat != null) {
            // The property already holds the new format.
            clearPreview();
            refreshDisplay();
            return;
        }
        try {
            DisplayManagerGlobal.getInstance().setUserPreferredDisplayMode(
                    mPreviewDisplay, mPreviewMode, true);
            clearPreview();
        } catch (RuntimeException e) {
            revertPreview();
            Toast.makeText(requireContext(), R.string.hdmi_setting_failed, Toast.LENGTH_LONG).show();
        }
        refreshDisplay();
    }

    private void clearPreview() {
        mHandler.removeCallbacks(mCountdown);
        mPreviewDisplay = Display.INVALID_DISPLAY;
        mPreviousFormat = null;
        if (mConfirm != null) mConfirm.dismiss();
        mConfirm = null;
    }

    private void revertPreview() {
        if (mPreviewDisplay != Display.INVALID_DISPLAY) {
            try {
                DisplayManagerGlobal.getInstance().setUserPreferredDisplayMode(
                        mPreviewDisplay, mPreviousMode, false);
            } catch (RuntimeException ignored) { /* Display may have disconnected. */ }
        }
        if (mPreviousFormat != null) {
            try {
                SystemProperties.set(HdmiDisplayController.COLOR_FORMAT_PROPERTY, mPreviousFormat);
            } catch (RuntimeException ignored) { /* Nothing else to fall back to. */ }
        }
        clearPreview();
        if (isAdded()) refreshDisplay();
    }

    private void setupAudioFormats() {
        ListPreference mode = findPreference("hdmi_audio_mode");
        MultiSelectListPreference formats = findPreference("hdmi_audio_formats");
        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(requireContext());
        String value = SystemProperties.get(AUDIO_FORMATS_PROPERTY, "auto");
        Set<String> manual = new HashSet<>(prefs.getStringSet(PREF_MANUAL_FORMATS, new HashSet<>()));
        String current = "auto";
        if (value.equals("stereo")) {
            current = "stereo";
        } else if (value.startsWith(MANUAL_PREFIX)) {
            current = "manual";
            manual.clear();
            for (String item : value.substring(MANUAL_PREFIX.length()).split(",")) {
                if (formats.findIndexOfValue(item) >= 0) manual.add(item);
            }
        }
        mode.setValue(current);
        formats.setValues(manual);
        refreshAudioFormats();
        mode.setOnPreferenceChangeListener((pref, newValue) -> {
            if (!applyAudioFormats(newValue.toString(), formats.getValues())) return false;
            mode.setValue(newValue.toString());
            refreshAudioFormats();
            return false; // Set above, before the summaries are refreshed.
        });
        formats.setOnPreferenceChangeListener((pref, newValue) -> {
            @SuppressWarnings("unchecked")
            Set<String> picked = (Set<String>) newValue;
            if (!applyAudioFormats("manual", picked)) return false;
            formats.setValues(picked);
            refreshAudioFormats();
            return false;
        });
    }

    private void refreshAudioFormats() {
        ListPreference mode = findPreference("hdmi_audio_mode");
        MultiSelectListPreference formats = findPreference("hdmi_audio_formats");
        String note = getString(R.string.hdmi_audio_apply_note);
        switch (mode.getValue()) {
            case "stereo":
                mode.setSummary(getString(R.string.hdmi_audio_mode_stereo_summary) + " " + note);
                break;
            case "manual":
                mode.setSummary(getString(R.string.hdmi_audio_mode_manual_summary) + ". " + note);
                break;
            default:
                mode.setSummary(getString(R.string.hdmi_audio_mode_auto_summary) + ". " + note);
                break;
        }
        boolean manual = "manual".equals(mode.getValue());
        formats.setEnabled(manual);
        if (!manual) {
            formats.setSummary(R.string.hdmi_audio_formats_disabled);
            return;
        }
        // Stereo PCM is always on; list the rest in the dialog's order.
        List<String> labels = new ArrayList<>();
        labels.add(getString(R.string.hdmi_audio_formats_none));
        CharSequence[] values = formats.getEntryValues();
        for (int i = 0; i < values.length; i++) {
            if (formats.getValues().contains(values[i].toString())) {
                labels.add(formats.getEntries()[i].toString());
            }
        }
        formats.setSummary(labels.size() == 1 ? labels.get(0)
                : String.join(", ", labels.subList(1, labels.size())));
    }

    /** Writes the property in the order of the format list and restarts the audio HAL. */
    private boolean applyAudioFormats(String mode, Set<String> picked) {
        MultiSelectListPreference formats = findPreference("hdmi_audio_formats");
        String value = mode;
        if (mode.equals("manual")) {
            List<String> ordered = new ArrayList<>();
            for (CharSequence item : formats.getEntryValues()) {
                if (picked.contains(item.toString())) ordered.add(item.toString());
            }
            value = MANUAL_PREFIX + String.join(",", ordered);
            PreferenceManager.getDefaultSharedPreferences(requireContext()).edit()
                    .putStringSet(PREF_MANUAL_FORMATS, new HashSet<>(picked)).apply();
        }
        if (value.equals(SystemProperties.get(AUDIO_FORMATS_PROPERTY, "auto"))) return true;
        try {
            SystemProperties.set(AUDIO_FORMATS_PROPERTY, value);
            // A new value each time, so the init trigger always fires.
            SystemProperties.set(AUDIO_APPLY_PROPERTY,
                    String.valueOf(android.os.SystemClock.elapsedRealtime()));
            return true;
        } catch (RuntimeException e) {
            Toast.makeText(requireContext(), R.string.hdmi_setting_failed, Toast.LENGTH_LONG).show();
            return false;
        }
    }

    private void setupCec() {
        try {
            boolean supported = mCec != null && mCec.getPlaybackClient() != null;
            SwitchPreferenceCompat enabled = findPreference("hdmi_cec");
            SwitchPreferenceCompat volume = findPreference("hdmi_cec_volume");
            ListPreference power = findPreference("hdmi_cec_power");
            SwitchPreferenceCompat inputSleep = findPreference("hdmi_cec_input_sleep");
            enabled.setEnabled(supported);
            enabled.setSummary(supported ? R.string.hdmi_cec_summary : R.string.hdmi_cec_unavailable);
            volume.setEnabled(supported);
            power.setEnabled(supported);
            inputSleep.setEnabled(supported);
            if (!supported) return;
            enabled.setChecked(mCec.getHdmiCecEnabled() == HdmiControlManager.HDMI_CEC_CONTROL_ENABLED);
            volume.setChecked(mCec.getHdmiCecVolumeControlEnabled()
                    == HdmiControlManager.VOLUME_CONTROL_ENABLED);
            power.setValue(mCec.getPowerControlMode());
            inputSleep.setChecked(HdmiControlManager.POWER_STATE_CHANGE_ON_ACTIVE_SOURCE_LOST_STANDBY_NOW
                    .equals(mCec.getPowerStateChangeOnActiveSourceLost()));
            enabled.setOnPreferenceChangeListener((pref, value) ->
                    applyCec(() -> mCec.setHdmiCecEnabled((Boolean) value ? 1 : 0)));
            volume.setOnPreferenceChangeListener((pref, value) ->
                    applyCec(() -> mCec.setHdmiCecVolumeControlEnabled((Boolean) value ? 1 : 0)));
            power.setOnPreferenceChangeListener((pref, value) ->
                    applyCec(() -> mCec.setPowerControlMode(value.toString())));
            inputSleep.setOnPreferenceChangeListener((pref, value) -> applyCec(() ->
                    mCec.setPowerStateChangeOnActiveSourceLost((Boolean) value
                            ? HdmiControlManager.POWER_STATE_CHANGE_ON_ACTIVE_SOURCE_LOST_STANDBY_NOW
                            : HdmiControlManager.POWER_STATE_CHANGE_ON_ACTIVE_SOURCE_LOST_NONE)));
        } catch (RuntimeException e) {
            findPreference("hdmi_cec").setEnabled(false);
            findPreference("hdmi_cec").setSummary(R.string.hdmi_cec_unavailable);
            findPreference("hdmi_cec_volume").setEnabled(false);
            findPreference("hdmi_cec_power").setEnabled(false);
            findPreference("hdmi_cec_input_sleep").setEnabled(false);
        }
    }

    private boolean applyCec(Runnable operation) {
        try {
            operation.run();
            return true;
        } catch (RuntimeException e) {
            Toast.makeText(requireContext(), R.string.hdmi_setting_failed, Toast.LENGTH_LONG).show();
            return false;
        }
    }
}
