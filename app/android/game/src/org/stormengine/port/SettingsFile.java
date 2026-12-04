package org.stormengine.port;

import android.util.Log;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * The app's settings and its few remembered answers: one JSON object in files/settings.json. The launcher, :game and
 * :downloads processes all read it fresh on every access (a per-process cache shows another process's change late) and
 * change it under a file lock, so two processes changing different keys at once both keep their change.
 */
final class SettingsFile {
    private static final String TAG = "StormSettings";
    private final File file, lock;

    SettingsFile(File filesDir) {
        file = new File(filesDir, "settings.json");
        lock = new File(filesDir, "settings.lock");
    }

    interface Change {
        void apply(JSONObject values) throws JSONException;
    }

    /** The stored object; empty before anything was stored. A malformed file is logged and read as empty. */
    JSONObject read() {
        if (!file.isFile()) return new JSONObject();
        try {
            return new JSONObject(
                    new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8));
        } catch (IOException | JSONException error) {
            Log.e(TAG, "cannot read " + file + ": every setting has its default", error);
            return new JSONObject();
        }
    }

    /** Applies `change` to the stored object and stores it whole; false (logged) when it could not be stored. */
    boolean update(Change change) {
        // FileChannel locks are per process: threads of one process take turns on the class.
        synchronized (SettingsFile.class) {
            try (RandomAccessFile handle = new RandomAccessFile(lock, "rw");
                    FileChannel channel = handle.getChannel();
                    FileLock held = channel.lock()) {
                JSONObject values = read();
                change.apply(values);
                DurableFile.write(file, values.toString().getBytes(StandardCharsets.UTF_8));
                return true;
            } catch (IOException | JSONException error) {
                Log.e(TAG, "cannot store the settings in " + file, error);
                return false;
            }
        }
    }
}
