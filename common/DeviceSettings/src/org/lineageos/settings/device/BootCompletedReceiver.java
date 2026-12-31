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

import android.app.NotificationManager;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.SystemProperties;
import androidx.preference.PreferenceManager;
import android.provider.Settings;
import android.text.TextUtils;
import android.widget.Toast;

public class BootCompletedReceiver extends BroadcastReceiver {

    @Override
    public void onReceive(final Context context, Intent intent) {
        // Live status line, if it was left on
        StatusOverlayService.update(context);
        // Docked launcher/display preferences and any pending panel/home restoration
        if (Utils.hasHdmi(context)) {
            DockService.update(context);
        }
        showJoyMouseNoticeOnce(context);
    }

    private static final String PREF_JOYMOUSE_NOTICE_SHOWN = "joymouse_notice_shown";
    private static final String JOYMOUSE_CHANNEL = "joymouse";

    /**
     * One-time hint about the right-stick mouse toggle. A toast rather than a
     * notification: it goes away on its own, and the Flip has no touchscreen
     * to tap or swipe a notification away.
     */
    private static void showJoyMouseNoticeOnce(Context context) {
        // Clear the notification older builds posted, and its channel.
        NotificationManager nm = context.getSystemService(NotificationManager.class);
        nm.cancel(JOYMOUSE_CHANNEL, 0);
        nm.deleteNotificationChannel(JOYMOUSE_CHANNEL);

        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(context);
        // Only on devices that ship the joyMouse daemon.
        if (!new java.io.File("/vendor/bin/joyMouse").exists()
                || prefs.getBoolean(PREF_JOYMOUSE_NOTICE_SHOWN, false)
                || !SystemProperties.getBoolean(DeviceSettings.JOYMOUSE_ENABLED_PROPERTY, true)) {
            return;
        }
        Toast.makeText(context, R.string.joymouse_notif_text, Toast.LENGTH_LONG).show();
        prefs.edit().putBoolean(PREF_JOYMOUSE_NOTICE_SHOWN, true).apply();
    }
}
