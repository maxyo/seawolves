package org.stormengine.port;

import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/**
 * The games in the application's storage: their list, which one is played, and each one's folder of saves and settings.
 * The rules are the engine's own (platform/app_games.hpp), called here; every method reads files, keep them off the main
 * thread where noted. {@code root} is null while the storage of the games is away ({@link GameStorage#root}).
 */
final class GameLibrary {
    static {
        System.loadLibrary("storm_archive");
    }

    private final String user, root;

    /** The import's working files are its siblings (ResourceImporter); null while the storage is away. */
    final File slot;

    GameLibrary(File user, File root) {
        this.user = user.getAbsolutePath();
        this.root = root == null ? null : root.getAbsolutePath();
        slot = root == null ? null : new File(root, SLOT);
    }

    /** The game of the versions with a single one. */
    static final String SLOT = "game";

    /** What the game started last needs. */
    static final class Selected {
        final File game;

        /** Holds its SaveData and options. */
        final File player;

        /** The caches of this exact build are in the folder of this name. */
        final String build;

        final String title;

        /** Saves that are not this game's by the list, to copy from. */
        final List<OtherSaves> others = new ArrayList<>();

        private Selected(String[] parts) {
            game = new File(parts[0]);
            player = new File(parts[1]);
            build = parts[2];
            title = parts[3];
            for (int i = 4; i < parts.length; i += 3)
                others.add(new OtherSaves(parts[i], parts[i + 1], parts[i + 2]));
        }
    }

    /** The saves of the versions with a single game, or of a game that is not on the list (app_games.hpp OtherSaves). */
    static final class OtherSaves {
        final File root;

        /** Those of the versions with a single game while one on the list has them: only what is this old. */
        final boolean former;

        /** Only those changed up to this time, milliseconds. */
        final long until;

        /** "": it is not known. */
        final String title;

        private OtherSaves(String root, String until, String title) {
            this.root = new File(root);
            former = until != null;
            this.until = former ? (Long.parseLong(until) + 1) * 1000 - 1 : Long.MAX_VALUE;
            this.title = title;
        }
    }

    /** null: there is no game. */
    Selected selected() throws IOException {
        String[] parts = selected(user, root);
        return parts == null ? null : new Selected(parts);
    }

    /**
     * Brings the list in step with the storage and returns it, as the other methods do: {games: the launcher screen's
     * rows, saved: false when it could not be written (a full disk) and only this answer has it}. {@code added} (null:
     * none): the game becomes the one played; a list that cannot be written is then an error.
     */
    String refresh(String added) throws IOException {
        return refresh(user, root, added);
    }

    String select(String game) throws IOException {
        return select(user, root, game);
    }

    /** Before each start of {@code game}: its files may have changed. Reads all its scripts. */
    String prepare(String game) throws IOException {
        return prepare(user, root, game);
    }

    /** Counts the game's bytes: walks all its files. */
    String measure(String game) throws IOException {
        return measure(user, root, game);
    }

    /** After every start of the application: first what an interrupted import or removal left, then the list. */
    ResourceImporter.Recovery recover() throws IOException {
        ResourceImporter.Recovery recovery = ResourceImporter.recover(slot, publication());
        refresh(null);
        return recovery;
    }

    /** How an import adds its game: into a free folder, listed as the one played. */
    ResourceImporter.Publication publication() {
        return new ResourceImporter.Publication() {
            @Override
            public File place(File copy) throws IOException {
                String[] found = admission(user, root, copy.getAbsolutePath());
                if (found[0] == null) throw new AlreadyThereException(found[1]);
                return new File(root, found[0]);
            }

            @Override
            public void published(File place) throws IOException {
                refresh(place.getName());
            }
        };
    }

    /**
     * Removes the game, not its saves. Off the list first: a removal cut short before the folder is gone brings it back
     * at the next start, never half of it. Returns the build whose caches nothing needs now, "" when another game does.
     */
    String remove(String game) throws IOException {
        String build = forget(user, root, game);
        ResourceImporter.discard(slot, new File(root, game));
        return build;
    }

    /** The storage has this exact build of the game. */
    static final class AlreadyThereException extends IOException {
        AlreadyThereException(String game) {
            super("The same build is there already: " + game);
        }
    }

    /** Whether the game's title and version are read from the file of this lower-case name in its PROGRAM. */
    static boolean titleHeader(String name) {
        try {
            return isTitleHeader(name);
        } catch (IOException noText) { // the name a document provider gives may be any chars
            Log.w("StormLibrary", "Not a title header: " + noText.getMessage());
            return false;
        }
    }

    private static native boolean isTitleHeader(String name) throws IOException;

    /** Whether a folder of this name in the storage is a game's. */
    static native boolean isGame(String name) throws IOException;

    private static native String refresh(String user, String root, String added) throws IOException;

    private static native String select(String user, String root, String game) throws IOException;

    private static native String prepare(String user, String root, String game) throws IOException;

    private static native String measure(String user, String root, String game) throws IOException;

    private static native String forget(String user, String root, String game) throws IOException;

    private static native String[] admission(String user, String root, String copy)
            throws IOException;

    private static native String[] selected(String user, String root) throws IOException;
}
