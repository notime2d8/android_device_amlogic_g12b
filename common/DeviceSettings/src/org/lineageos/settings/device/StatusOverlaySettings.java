/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */
package org.lineageos.settings.device;

import android.os.Bundle;

import androidx.preference.PreferenceFragmentCompat;

/**
 * Sub-page of Handheld Settings choosing what the live status line shows. The
 * overlay re-reads these preferences on every update, so changes apply within
 * a second without restarting it.
 */
public class StatusOverlaySettings extends PreferenceFragmentCompat {
    @Override
    public void onCreatePreferences(Bundle savedInstanceState, String rootKey) {
        setPreferencesFromResource(R.xml.status_overlay, rootKey);
    }

    @Override
    public void onResume() {
        super.onResume();
        requireActivity().setTitle(R.string.status_overlay_items_title);
    }
}
