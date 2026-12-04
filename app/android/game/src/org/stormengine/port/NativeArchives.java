package org.stormengine.port;

import android.content.res.AssetManager;

/**
 * The engine's archive reader (libstorm_archive). Reads inert data only; nothing
 * found in a source is run. Publication into a game is a separate transaction.
 * Contract: engine android/archive/README.md.
 */
final class NativeArchives {
    /** Stages: 1 reading, 2 nested containers, 3 installing. Return true to cancel. */
    interface Progress {
        boolean onProgress(int stage, String path, long bytes, long totalBytes, long files);
    }

    /** A call's outcome: its status (one of {@link ArchiveStatus}), the reader's message and its JSON document. */
    static final class Result {
        final int status;
        final String error;

        /** The result document or a failure's description (encrypted, no_space, missing_volumes); null: none. */
        final String document;

        private Result(int status, String error, String document) {
            this.status = status;
            this.error = error;
            this.document = document;
        }

        /** Made by the reader's JNI bridge (engine app_contract.json jni.upcalls). */
        static Result of(int status, String error, String document) {
            return new Result(status, error, document);
        }
    }

    // Every APK packages the reader (build_apk.py, write_manifest.py): a failed load is an error.
    static {
        System.loadLibrary("storm_archive");
    }

    /**
     * Every game root in a private source directory, each identified with the engine's own
     * rule against the script patch layer the APK carries, read through `assets` (null: not identified).
     */
    static native Result discover(
            String sourceDir,
            String emptyScratchDir,
            String password,
            AssetManager assets,
            long[] limits,
            Progress progress);

    /** The sets of the APK's script patch layer and the game files they identify a copy by. */
    static native Result patchLayer(AssetManager assets);

    /** Removes a file or tree by the bytes of its names, never following a link. */
    static native Result removeTree(String absolutePath);

    /** null when `relativePath` ('/' between its names) is safe by the reader's one rule for untrusted names, else
     *  why not. */
    static native String unsafePath(String relativePath);

    /** null when `name` is one safe name by the same rule, else why not. */
    static native String unsafeName(String name);

    /** Whether the save export and restore carry a profile or save of this name (the engine's rule). */
    static native boolean carriedSaveName(String name);

    /** Whether the name is one of the engine's own working files beside the saves. */
    static native boolean reservedSaveName(String name);

    /** The name as the engine compares save path components. */
    static native String foldedSaveName(String name);

    /** null when the engine would load the save at `path`, else the reason, naming the field at fault. Reads only. */
    static native String checkSave(String path);

    /** One discovered root into an empty staging directory. */
    static native Result extractRoot(
            String sourceDir,
            String scratchDir,
            String password,
            String rootId,
            String emptyStaging,
            long[] limits,
            Progress progress);
}
