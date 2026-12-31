package android.content;

import java.io.File;

/** The two folders GameStorage asks for. */
public class Context {
    private final File external, internal;

    public Context(File external, File internal) {
        this.external = external;
        this.internal = internal;
    }

    public File getExternalFilesDir(String type) {
        return external;
    }

    public File getFilesDir() {
        return internal;
    }
}
