/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */
package org.lineageos.settings.device;

import static android.provider.SearchIndexablesContract.COLUMN_INDEX_XML_RES_CLASS_NAME;
import static android.provider.SearchIndexablesContract.COLUMN_INDEX_XML_RES_ICON_RESID;
import static android.provider.SearchIndexablesContract.COLUMN_INDEX_XML_RES_INTENT_ACTION;
import static android.provider.SearchIndexablesContract.COLUMN_INDEX_XML_RES_INTENT_TARGET_CLASS;
import static android.provider.SearchIndexablesContract.COLUMN_INDEX_XML_RES_INTENT_TARGET_PACKAGE;
import static android.provider.SearchIndexablesContract.COLUMN_INDEX_XML_RES_RANK;
import static android.provider.SearchIndexablesContract.COLUMN_INDEX_XML_RES_RESID;
import static android.provider.SearchIndexablesContract.INDEXABLES_RAW_COLUMNS;
import static android.provider.SearchIndexablesContract.INDEXABLES_XML_RES_COLUMNS;
import static android.provider.SearchIndexablesContract.NON_INDEXABLES_KEYS_COLUMNS;

import android.database.Cursor;
import android.database.MatrixCursor;
import android.provider.SearchIndexablesProvider;

/**
 * Lets Settings search find the Handheld Settings pages (e.g. "governor",
 * "charge limit", "status line"). Results open DeviceSettingsActivity.
 */
public class DeviceSettingsSearchIndexablesProvider extends SearchIndexablesProvider {
    // Must be in DeviceSettingsActivity's intent filter: Settings targets a recent
    // SDK, so explicit intents to other apps' components must match a filter.
    private static final String INTENT_ACTION = "com.android.settings.action.IA_SETTINGS";

    private static final int[] XML_RESOURCES = { R.xml.main, R.xml.status_overlay };
    private static final int[] XML_RESOURCES_HDMI = { R.xml.hdmi };

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor queryXmlResources(String[] projection) {
        MatrixCursor cursor = new MatrixCursor(INDEXABLES_XML_RES_COLUMNS);
        java.util.ArrayList<Integer> resources = new java.util.ArrayList<>();
        for (int xml : XML_RESOURCES) resources.add(xml);
        if (Utils.hasHdmi(getContext())) {
            for (int xml : XML_RESOURCES_HDMI) resources.add(xml);
        }
        for (int xml : resources) {
            Object[] ref = new Object[INDEXABLES_XML_RES_COLUMNS.length];
            ref[COLUMN_INDEX_XML_RES_RANK] = 0;
            ref[COLUMN_INDEX_XML_RES_RESID] = xml;
            ref[COLUMN_INDEX_XML_RES_CLASS_NAME] = null;
            ref[COLUMN_INDEX_XML_RES_ICON_RESID] = R.drawable.ic_handheld_settings;
            ref[COLUMN_INDEX_XML_RES_INTENT_ACTION] = INTENT_ACTION;
            ref[COLUMN_INDEX_XML_RES_INTENT_TARGET_PACKAGE] = getContext().getPackageName();
            ref[COLUMN_INDEX_XML_RES_INTENT_TARGET_CLASS] = DeviceSettingsActivity.class.getName();
            cursor.addRow(ref);
        }
        return cursor;
    }

    @Override
    public Cursor queryRawData(String[] projection) {
        return new MatrixCursor(INDEXABLES_RAW_COLUMNS);
    }

    @Override
    public Cursor queryNonIndexableKeys(String[] projection) {
        return new MatrixCursor(NON_INDEXABLES_KEYS_COLUMNS);
    }
}
