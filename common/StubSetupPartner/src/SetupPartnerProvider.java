/*
 * Stub for the com.google.android.setupwizard.partner content provider.
 *
 * Without this provider, setupcompat's lookups fail and are repeated thousands of times.
 * It returns setupcompat's built-in defaults, so the setup screens look the same.
 */
package org.lineageos.stubsetuppartner;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;

public class SetupPartnerProvider extends ContentProvider {

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Bundle call(String method, String arg, Bundle extras) {
        Bundle result = new Bundle();
        switch (method) {
            // Helper default when the provider is missing: true
            case "isSuwDayNightEnabled":
            case "isExtendedPartnerConfigEnabled":
            case "IsMaterialYouStyleEnabled":
            case "isDynamicColorEnabled":
            case "isFullDynamicColorEnabled":
            case "isEmbeddedActivityOnePaneEnabled":
            case "isNeutralButtonStyleEnabled":
            case "isFontWeightEnabled":
            case "applyGlifThemeControlledTransition":
                result.putBoolean(method, true);
                return result;

            // Helper default when the provider is missing: false
            case "isForceTwoPaneEnabled":
            case "isKeyboardFocusEnhancementEnabled":
            case "isGlifExpressiveEnabled":
            case "isEnhancedSetupDesignMetricsEnabled":
            case "isSuwUseModalDialogEnabled":
                result.putBoolean(method, false);
                return result;

            case "suwDefaultThemeString":
                result.putString(method, "glif_v4");
                return result;

            case "getSuwSessionId":
                result.putLong("suwSessionIdInt64", 0L);
                return result;

            default:
                // Includes getOverlayConfig. Returning null keeps Lineage's
                // fallback to the app's own (overlaid) resources.
                return null;
        }
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs,
            String sortOrder) {
        return null;
    }

    @Override
    public String getType(Uri uri) {
        return null;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
