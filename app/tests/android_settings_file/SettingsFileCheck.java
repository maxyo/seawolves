package org.stormengine.port;

import org.json.JSONObject;

import java.io.File;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;

/**
 * Processes changing different keys of the settings file at once (the launcher, :game, :downloads) each keep every
 * change, and a value one process stored is what another reads next.
 */
public final class SettingsFileCheck {
    private static final int PROCESSES = 3, UPDATES = 150;

    public static void main(String[] args) throws Exception {
        if (args.length == 2) {
            File dir = new File(args[0]);
            String key = args[1];
            for (int i = 0; i < UPDATES; ++i)
                if (!new SettingsFile(dir).update(v -> v.put(key, v.optInt(key, 0) + 1)))
                    throw new AssertionError("update failed");
            return;
        }
        File dir = Files.createTempDirectory("settings").toFile();
        SettingsFile reader = new SettingsFile(dir);
        if (reader.read().length() != 0) throw new AssertionError("a new file holds values");

        List<Process> writers = new ArrayList<>();
        for (int p = 0; p < PROCESSES; ++p)
            writers.add(
                    new ProcessBuilder(
                                    new File(System.getProperty("java.home"), "bin/java").getPath(),
                                    "-cp",
                                    System.getProperty("java.class.path"),
                                    SettingsFileCheck.class.getName(),
                                    dir.getPath(),
                                    "counter" + p)
                            .inheritIO()
                            .start());
        for (Process writer : writers)
            if (writer.waitFor() != 0) throw new AssertionError("a writer process failed");

        JSONObject values = reader.read();
        for (int p = 0; p < PROCESSES; ++p)
            if (values.optInt("counter" + p) != UPDATES)
                throw new AssertionError(
                        "counter"
                                + p
                                + " is "
                                + values.optInt("counter" + p)
                                + ", not "
                                + UPDATES
                                + ": a concurrent change was lost");
        System.out.println(
                "PASS: " + PROCESSES + " processes x " + UPDATES + " updates, none lost");
    }
}
