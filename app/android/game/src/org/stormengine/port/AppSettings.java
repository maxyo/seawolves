package org.stormengine.port;

import android.content.Context;
import android.content.SharedPreferences;

import org.json.JSONObject;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Map;

/** The app's {@link SettingsFile}; its first open takes over what 1.0.0-alpha.2 kept in preferences and files. */
final class AppSettings {
    static SettingsFile open(Context context) {
        File dir = context.getFilesDir();
        SettingsFile settings = new SettingsFile(dir);
        if (!new File(dir, "settings.json").exists()
                && settings.update(values -> takeOver(context, values))) {
            for (String name : new String[] {"graphics", "launcher"})
                context.deleteSharedPreferences(name);
            for (String name : new String[] {"ui-scale.txt", "diagnostics-detailed.txt"})
                new File(dir, name).delete();
        }
        return settings;
    }

    /** Another process may have taken them over first: then `values` is not empty and is kept. */
    private static void takeOver(Context context, JSONObject values) throws org.json.JSONException {
        if (values.length() != 0) return;
        for (Map.Entry<String, ?> entry :
                context.getSharedPreferences("graphics", Context.MODE_PRIVATE).getAll().entrySet())
            values.put(entry.getKey(), entry.getValue());
        SharedPreferences launcher = context.getSharedPreferences("launcher", Context.MODE_PRIVATE);
        if (launcher.getBoolean("below_minimum_closed", false))
            values.put("below_minimum_closed", true);
        if (context.getSharedPreferences("download-errors", Context.MODE_PRIVATE)
                .getBoolean("notificationAsked", false)) values.put("notification_asked", true);
        String[][] files = {
            {"ui-scale.txt", AppNames.SETTING_UI_SCALE},
            {"diagnostics-detailed.txt", AppNames.SETTING_DIAGNOSTICS_DETAILED}
        };
        for (String[] file : files) {
            File old = new File(context.getFilesDir(), file[0]);
            try {
                if (old.isFile())
                    values.put(
                            file[1],
                            Integer.parseInt(
                                    new String(
                                                    Files.readAllBytes(old.toPath()),
                                                    StandardCharsets.UTF_8)
                                            .trim()));
            } catch (java.io.IOException | NumberFormatException unreadable) {
                android.util.Log.e(
                        "StormSettings", "cannot take over " + old + ": its default", unreadable);
            }
        }
    }

    private AppSettings() {}
}
