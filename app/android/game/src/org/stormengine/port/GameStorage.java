package org.stormengine.port;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.IOException;

/**
 * Where the games are: only in app-specific storage, imported through the Storage Access Framework. Saves and logs
 * always remain in internal storage.
 */
final class GameStorage {
    /** The download library's folder in it. */
    static final String DOWNLOADS = "game-downloads";

    /** The storage with the games is not there now (a card taken out, a volume not mounted). */
    static final class AwayException extends IOException {
        AwayException() {
            super("The storage with the games is not available");
        }
    }

    static final class NoGameException extends IOException {
        NoGameException() {
            super("There is no game");
        }
    }

    /** The folder of the games; null while its storage is away. */
    static File root(Context context) {
        return root(context.getExternalFilesDir(null), context.getFilesDir());
    }

    /**
     * External storage; the internal one only for a game an earlier version put there while the external one was away,
     * unless something of the player's is outside too.
     */
    static File root(File external, File internal) {
        boolean usable = external != null && external.isDirectory() && external.canRead();
        if (new File(internal, GameLibrary.SLOT).isDirectory() && !(usable && used(external)))
            return internal;
        return usable ? external : null;
    }

    /** A game, one an interrupted import set aside, or a download is there. */
    private static boolean used(File root) {
        if (ResourceImporter.sibling(new File(root, GameLibrary.SLOT), "backup").exists())
            return true;
        File[] files = root.listFiles();
        if (files != null)
            for (File file : files)
                try {
                    String name = file.getName();
                    if (GameLibrary.isGame(name)) return true;
                    if (name.equals(DOWNLOADS)) {
                        File[] sets = file.listFiles(File::isDirectory);
                        if (sets != null && sets.length > 0) return true;
                    }
                } catch (IOException foreign) {
                    Log.w("StormStorage", "Not a game: " + foreign.getMessage());
                }
        return false;
    }

    static GameLibrary library(Context context) {
        return new GameLibrary(new File(context.getFilesDir(), "storm"), root(context));
    }

    /** The game started last, ready to be played. */
    static GameLibrary.Selected ready(Context context) throws IOException {
        GameLibrary library = library(context);
        if (library.slot == null) throw new AwayException();
        ResourceImporter.requirePublished(library.slot);
        GameLibrary.Selected selected = library.selected();
        if (selected == null) throw new NoGameException();
        ResourceImporter.validate(selected.game);
        return selected;
    }

    /** Whether an import or a removal runs, in any process. */
    static boolean changing(Context context) {
        File slot = library(context).slot;
        return slot != null && ResourceImporter.importing(slot);
    }
}
