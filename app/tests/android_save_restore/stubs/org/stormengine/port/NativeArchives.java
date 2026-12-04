package org.stormengine.port;

import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/** The engine's save check as SaveArchive calls it: a file the check writes starting with "bad:" is refused. The
 *  engine's reader itself is checked by the engine's save_check. */
final class NativeArchives {
    static final String REFUSED = "bad:";

    private NativeArchives() {}

    // A stand-in for the engine's name rules (its own are checked by save_trash and the archive's
    // JNI test).
    static boolean reservedSaveName(String name) {
        for (String suffix : new String[] {".storm-tmp", ".storm-bak", ".storm-deleted"})
            if (name.length() > suffix.length() && name.endsWith(suffix)) return true;
        return false;
    }

    static boolean carriedSaveName(String name) {
        return name != null
                && !name.isEmpty()
                && name.indexOf('/') < 0
                && name.indexOf('\\') < 0
                && name.indexOf('\0') < 0
                && !name.startsWith(".")
                && !reservedSaveName(name)
                && name.getBytes(StandardCharsets.UTF_8).length <= 255;
    }

    static String foldedSaveName(String name) {
        StringBuilder out = new StringBuilder(name.length());
        for (int i = 0; i < name.length(); ++i) {
            char c = name.charAt(i);
            out.append(c >= 'A' && c <= 'Z' ? (char) (c + ('a' - 'A')) : c);
        }
        return out.toString();
    }

    static String checkSave(String path) {
        byte[] head = new byte[REFUSED.length()];
        try (InputStream in = new FileInputStream(path)) {
            int read = in.read(head);
            return read == head.length
                            && new String(head, StandardCharsets.US_ASCII).equals(REFUSED)
                    ? "rawSize 0 is out of range"
                    : null;
        } catch (IOException missing) {
            return "cannot open file";
        }
    }
}
