package org.stormengine.port;

import android.app.Activity;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;

/** Android 13+ asks once whether the app may show notices (downloads, game import); a refusal is not asked again. */
final class NotificationPermission {
    static void askOnce(Activity activity) {
        if (Build.VERSION.SDK_INT < 33
                || activity.checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS)
                        == PackageManager.PERMISSION_GRANTED) return;
        SharedPreferences asked =
                activity.getSharedPreferences("download-errors", Activity.MODE_PRIVATE);
        if (asked.getBoolean("notificationAsked", false)) return;
        asked.edit().putBoolean("notificationAsked", true).apply();
        activity.requestPermissions(
                new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, 74);
    }
}
