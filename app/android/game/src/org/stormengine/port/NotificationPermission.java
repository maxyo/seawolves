package org.stormengine.port;

import android.app.Activity;
import android.content.pm.PackageManager;
import android.os.Build;

/** Android 13+ asks once whether the app may show notices (downloads, game import); a refusal is not asked again. */
final class NotificationPermission {
    private static final String ASKED = "notification_asked";

    static void askOnce(Activity activity) {
        if (Build.VERSION.SDK_INT < 33
                || activity.checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS)
                        == PackageManager.PERMISSION_GRANTED) return;
        SettingsFile settings = AppSettings.open(activity);
        if (settings.read().optBoolean(ASKED, false)) return;
        settings.update(v -> v.put(ASKED, true));
        activity.requestPermissions(
                new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, 74);
    }
}
