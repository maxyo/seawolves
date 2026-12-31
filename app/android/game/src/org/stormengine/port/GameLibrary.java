package org.stormengine.port;

import java.io.File;
import java.io.IOException;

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

        /** The saves of the versions with a single game while they may be of this one too, else null. */
        final File formerSaves;

        /** formerSaves: only those changed up to this time, milliseconds. */
        final long formerUntil;

        private Selected(String[] parts) {
            game = new File(parts[0]);
            player = new File(parts[1]);
            build = parts[2];
            title = parts[3];
            formerSaves = parts[4] == null ? null : new File(parts[4]);
            formerUntil = parts[5] == null ? 0 : (Long.parseLong(parts[5]) + 1) * 1000 - 1;
        }
    }

    /** null: there is no game. */
    Selected selected() throws IOException {
        String[] parts = selected(user, root);
        return parts == null ? null : new Selected(parts);
    }

    /**
     * Brings the list in step with the storage and returns it as the launcher screen's `games` (JSON). {@code added}
     * (null: none): the game becomes the one played.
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
    static native boolean titleHeader(String name);

    private static native String refresh(String user, String root, String added) throws IOException;

    private static native String select(String user, String root, String game) throws IOException;

    private static native String prepare(String user, String root, String game) throws IOException;

    private static native String measure(String user, String root, String game) throws IOException;

    private static native String forget(String user, String root, String game) throws IOException;

    private static native String[] admission(String user, String root, String copy)
            throws IOException;

    private static native String[] selected(String user, String root) throws IOException;
}
