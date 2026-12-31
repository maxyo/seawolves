package org.stormengine.port;

import android.content.Context;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Base64;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * The games in the application's storage, with the engine's own list (GameLibrary over its JNI library): the first
 * start after a version with a single game, an import, an import that moves a download, a removal. Each runs in a JVM
 * of its own that is killed before every change it makes to the files in turn, then with each of those changes failing
 * as on a full disk. Afterwards the other games and all saves are what they were byte for byte, and a start puts the
 * rest in order.
 *
 * <p>Arguments: the working folder, the folder of the native libraries (engine/android/archive/tests/library).
 */
public final class GameLibraryCheck {
    private static final int KILLED = 17, FAILED = 3;

    private static File natives;

    /** The fault is a failing change, not a killed process. */
    private static boolean failing;

    /** The application's folders in one state. */
    private static final class State {
        final File folder, external, files, storm;

        State(File folder) {
            this.folder = folder;
            external = new File(folder, "external");
            files = new File(folder, "files");
            storm = new File(files, "storm");
        }

        Context context() {
            return new Context(external, files);
        }

        GameLibrary library() {
            return GameStorage.library(context());
        }

        File working(String part) {
            return new File(external, ".game-import-" + part);
        }

        State copy(String name) throws IOException {
            File to = new File(folder.getParentFile(), name);
            ResourceImporter.deleteTree(to);
            for (Path path : walk(folder)) {
                Path target = to.toPath().resolve(folder.toPath().relativize(path));
                if (Files.isDirectory(path)) Files.createDirectories(target);
                else Files.copy(path, target, StandardCopyOption.COPY_ATTRIBUTES);
            }
            return new State(to);
        }
    }

    private static List<Path> walk(File root) throws IOException {
        List<Path> paths = new ArrayList<>();
        if (root.exists())
            try (java.util.stream.Stream<Path> all = Files.walk(root.toPath())) {
                all.sorted().forEach(paths::add);
            }
        return paths;
    }

    /** Every file and folder below, with the files' bytes. */
    private static Map<String, String> bytes(File... roots) throws IOException {
        Map<String, String> found = new TreeMap<>();
        for (File root : roots)
            for (Path path : walk(root))
                found.put(
                        root.getName() + "/" + root.toPath().relativize(path),
                        Files.isDirectory(path)
                                ? "folder"
                                : Base64.getEncoder().encodeToString(Files.readAllBytes(path)));
        return found;
    }

    private static void write(File file, String text) throws IOException {
        Files.createDirectories(file.getParentFile().toPath());
        Files.write(file.toPath(), text.getBytes(StandardCharsets.UTF_8));
    }

    private static void game(File root, String title) throws IOException {
        write(new File(root, "engine.ini"), "ini of " + title);
        write(
                new File(root, "PROGRAM/_lsc_on_off.h"),
                "#define VERSION_NUMBER1 \"" + title + "\"\n#define VERSION_NUMBER2 \"ver. 1\"\n");
        write(new File(root, "PROGRAM/main.c"), "void Main() { /* " + title + " */ }");
        write(new File(root, "RESOURCE/data.bin"), "data of " + title);
    }

    private static void require(boolean holds, String what) {
        if (!holds) throw new AssertionError(what);
    }

    private static void same(Object expected, Object found, String what) {
        require(expected.equals(found), what + ":\n" + expected + "\n" + found);
    }

    private static void refused(Action action, String what) throws Exception {
        try {
            action.run();
        } catch (IOException expected) {
            return;
        }
        throw new AssertionError("Not refused: " + what);
    }

    private interface Action {
        void run() throws Exception;
    }

    private static List<String> games(State state) throws Exception {
        return names(new org.json.JSONObject(state.library().refresh(null)));
    }

    private static List<String> names(org.json.JSONObject list) throws Exception {
        List<String> names = new ArrayList<>();
        org.json.JSONArray rows = list.getJSONArray("games");
        for (int i = 0; i < rows.length(); ++i) names.add(rows.getJSONObject(i).getString("id"));
        return names;
    }

    private static int install(State state, String title) throws IOException {
        GameLibrary library = state.library();
        return ResourceImporter.importExtracted(
                (stage, monitor) -> {
                    game(stage, title);
                    return 4;
                },
                library.slot,
                library.publication(),
                null);
    }

    private static final String SECOND = "Second", MOVED = "Moved";

    private static File download(State state) {
        return new File(state.external, "game-downloads/set/Game");
    }

    // The operations under fault, by name: what the child JVM runs.
    private static void operation(String name, State state) throws Exception {
        GameLibrary library = state.library();
        switch (name) {
            case "start":
                library.recover();
                break;
            case "look":
                // As the launcher does at its start (ImportCoordinator).
                try {
                    library.recover();
                } catch (IOException full) {
                    full.printStackTrace();
                }
                for (int time = 0; time < 2; ++time) {
                    org.json.JSONObject list;
                    try {
                        list = new org.json.JSONObject(library.refresh(null));
                    } catch (IOException failure) {
                        throw new AssertionError("No list on a full disk", failure);
                    }
                    same(Arrays.asList("game"), names(list), "the game is shown");
                    String title = list.getJSONArray("games").getJSONObject(0).getString("name");
                    same("First", title, "by its name");
                    if (list.getBoolean("saved")) return;
                }
                throw new IOException("The list is not saved");
            case "import":
                install(state, SECOND);
                break;
            case "move":
                ResourceImporter.importExtracted(
                        (stage, monitor) ->
                                ResourceImporter.moveInto(
                                        download(state), library.slot, stage, monitor),
                        library.slot,
                        library.publication(),
                        null);
                break;
            case "remove-first":
                library.remove(GameLibrary.SLOT);
                break;
            case "remove-second":
                library.remove(library.selected().game.getName());
                break;
            default:
                throw new AssertionError(name);
        }
    }

    private static int run(String operation, State state, String fault, int at) throws Exception {
        ProcessBuilder child =
                new ProcessBuilder(
                        System.getProperty("java.home") + "/bin/java",
                        "-Xshare:auto",
                        "-XX:TieredStopAtLevel=1",
                        "-XX:-UsePerfData",
                        "-Djava.library.path=" + natives,
                        "-cp",
                        System.getProperty("java.class.path"),
                        GameLibraryCheck.class.getName(),
                        "child",
                        operation,
                        state.folder.getPath());
        child.environment().put("LD_PRELOAD", new File(natives, "libfile_faults.so").getPath());
        child.environment().put(fault, String.valueOf(at));
        File log = new File(state.folder.getParentFile(), "child.log");
        int code = child.redirectErrorStream(true).redirectOutput(log).start().waitFor();
        require(
                code == 0 || code == KILLED || code == FAILED,
                operation
                        + " "
                        + fault
                        + " "
                        + at
                        + " ended with "
                        + code
                        + ": "
                        + new String(Files.readAllBytes(log.toPath()), StandardCharsets.UTF_8));
        return code;
    }

    /** What must hold after a fault, before and after the next start. */
    private interface Expect {
        void check(State state, boolean started) throws Exception;
    }

    /** Runs the operation with a fault at each of its changes in turn; returns how many there are. */
    private static int faults(String operation, State from, Expect expect) throws Exception {
        int changes = 0;
        failing = false;
        for (int at = 1; ; ++at) {
            State state = from.copy("state");
            int code = run(operation, state, "CRASH_AT", at);
            if (code == 0) break;
            changes = at;
            require(code == KILLED, operation + " failed by itself before change " + at);
            check(expect, state, operation + " killed before change " + at, at);
        }
        failing = true;
        for (int at = 1; at <= changes; ++at) {
            State state = from.copy("state");
            run(operation, state, "FAIL_AT", at);
            check(expect, state, operation + " with change " + at + " failing", at);
        }
        require(changes > 0, operation + " changed nothing");
        return changes;
    }

    private static void check(Expect expect, State state, String when, int at) throws Exception {
        try {
            expect.check(state, false);
            // The start that repairs may be cut short as well.
            run("start", state, "CRASH_AT", 1 + at % 9);
            expect.check(state, false);
            state.library().recover();
            for (String part :
                    new String[] {"stage", "pending", "journal-temp", "moved", "trash", "backup"})
                require(!state.working(part).exists(), "The start left " + part);
            expect.check(state, true);
        } catch (Exception | AssertionError failure) {
            throw new AssertionError("After " + when, failure);
        }
    }

    private static Map<String, String> saves(State state) throws IOException {
        return bytes(new File(state.storm, "SaveData"), new File(state.storm, "options"));
    }

    public static void main(String[] args) throws Exception {
        if (args[0].equals("child")) {
            State state = new State(new File(args[2]));
            state.library(); // loaded before the faults
            new File(state.folder, "faults-from-here").mkdir();
            try {
                operation(args[1], state);
            } catch (IOException failure) {
                failure.printStackTrace();
                Runtime.getRuntime().halt(FAILED);
            }
            Runtime.getRuntime().halt(0);
        }
        natives = new File(args[1]);
        File work = new File(args[0], "library");

        // What a version with a single game leaves.
        State former = new State(new File(work, "former"));
        game(new File(former.external, "game"), "First");
        write(new File(former.storm, "SaveData/Player/One"), "save one");
        write(new File(former.storm, "SaveData/Player/Two"), "save two");
        write(new File(former.storm, "options"), "options of the first");
        write(new File(former.external, "game-downloads/catalog.json"), "{}");
        File firstFolder = new File(former.external, "game");
        Map<String, String> first = bytes(firstFolder), saves = saves(former);

        int start =
                faults(
                        "start",
                        former,
                        (state, started) -> {
                            same(first, bytes(new File(state.external, "game")), "the game");
                            same(saves, saves(state), "the saves");
                            if (!started) return;
                            same(Arrays.asList("game"), games(state), "the list");
                            GameLibrary.Selected selected = state.library().selected();
                            same(state.storm, selected.player, "the game keeps its saves");
                            require(selected.others.isEmpty(), "they are its own, not former");
                        });
        // A disk that is full from some change on and stays so: the game is shown all the same.
        write(former.working("lock"), "");
        for (int from = 1; ; ++from) {
            State state = former.copy("state");
            int code = run("look", state, "FAIL_FROM", from);
            same(first, bytes(new File(state.external, "game")), "the game on a full disk");
            same(saves, saves(state), "the saves on a full disk");
            if (code == 0) {
                require(from > 1, "the full disk was not full");
                break;
            }
            same(Arrays.asList("game"), games(state), "the list, with room again");
            same(state.storm, state.library().selected().player, "and the saves are the game's");
        }
        // The same over what an interrupted import of such a version left.
        State journal = former.copy("journal");
        require(
                new File(journal.external, "game").renameTo(journal.working("backup")),
                "cannot set the game aside");
        game(new File(journal.external, "game"), "Half");
        write(journal.working("pending"), "1");
        faults(
                "start",
                journal,
                (state, started) -> {
                    File backup = state.working("backup");
                    same(
                            new ArrayList<>(first.values()),
                            new ArrayList<>(
                                    bytes(
                                                    backup.exists()
                                                            ? backup
                                                            : new File(state.external, "game"))
                                            .values()),
                            "the game or its backup");
                    same(saves, saves(state), "the saves");
                    if (started) same(Arrays.asList("game"), games(state), "the list");
                });

        State one = former.copy("one");
        require(
                one.library().recover() == ResourceImporter.Recovery.NONE,
                "nothing was interrupted");
        game(new File(work, "second"), SECOND);
        Map<String, String> second = bytes(new File(work, "second"));
        int imported =
                faults(
                        "import",
                        one,
                        (state, started) -> {
                            same(first, bytes(new File(state.external, "game")), "the first game");
                            same(saves, saves(state), "its saves");
                            if (!started) return;
                            List<String> games = games(state);
                            if (games.size() == 1) {
                                install(state, SECOND);
                                games = games(state);
                            } else refused(() -> install(state, SECOND), "the same build again");
                            require(games.size() == 2, "both games: " + games);
                            // Without room for the list the game is only found again, not chosen.
                            if (failing) state.library().select(games.get(1));
                            GameLibrary.Selected added = state.library().selected();
                            same(games.get(1), added.game.getName(), "the added game is chosen");
                            same(
                                    new ArrayList<>(second.values()),
                                    new ArrayList<>(bytes(added.game).values()),
                                    "the added game");
                            same(
                                    new File(state.storm, "games"),
                                    added.player.getParentFile(),
                                    "a folder of its own");
                            same(
                                    new File(state.storm, "SaveData"),
                                    added.others.get(0).root,
                                    "the former saves are told of");
                            same(saves, saves(state), "the first game's saves");
                        });

        State loaded = one.copy("loaded");
        game(download(loaded), MOVED);
        Map<String, String> parts = bytes(download(loaded));
        int moved =
                faults(
                        "move",
                        loaded,
                        (state, started) -> {
                            same(first, bytes(new File(state.external, "game")), "the first game");
                            same(saves, saves(state), "its saves");
                            if (!started) return;
                            List<String> games = games(state);
                            if (games.size() == 1)
                                same(
                                        parts,
                                        bytes(download(state)),
                                        "the download has its parts back");
                            else
                                same(
                                        new ArrayList<>(parts.values()),
                                        new ArrayList<>(
                                                bytes(new File(state.external, games.get(1)))
                                                        .values()),
                                        "the moved game");
                        });

        State two = one.copy("two");
        install(two, SECOND);
        GameLibrary.Selected added = two.library().selected();
        String name = added.game.getName();
        write(new File(added.player, "SaveData/Player/Its"), "a save of the second");
        write(new File(added.player, "options"), "options of the second");
        Map<String, String> secondSaves = bytes(added.player);
        int removed = 0;
        for (String which : new String[] {"first", "second"}) {
            boolean firstGoes = which.equals("first");
            String goes = firstGoes ? "game" : name, stays = firstGoes ? name : "game";
            Map<String, String> gone = bytes(new File(two.external, goes)),
                    kept = bytes(new File(two.external, stays));
            removed +=
                    faults(
                            "remove-" + which,
                            two,
                            (state, started) -> {
                                same(
                                        kept,
                                        bytes(new File(state.external, stays)),
                                        "the other game");
                                same(saves, saves(state), "the first game's saves");
                                File player =
                                        new File(state.storm, "games/" + added.player.getName());
                                same(secondSaves, bytes(player), "the second game's saves");
                                File folder = new File(state.external, goes);
                                if (folder.exists()) same(gone, bytes(folder), "the game, whole");
                                if (!started) return;
                                List<String> games = games(state);
                                same(
                                        folder.exists(),
                                        games.contains(goes),
                                        "listed when it is there");
                                if (folder.exists()) state.library().remove(goes);
                                same(Arrays.asList(stays), games(state), "the other one is left");
                                // Added again, it finds its saves.
                                install(state, firstGoes ? "First" : SECOND);
                                same(
                                        firstGoes ? state.storm : player,
                                        state.library().selected().player,
                                        "the same saves again");
                            });
        }

        // A document provider may give a name that is no text.
        require(GameLibrary.titleHeader("_lsc_on_off.h"), "a title header");
        for (String odd : new String[] {"\ud800.h", "_lsc_on_off.h\0", "\udc00\ud800", ""})
            require(!GameLibrary.titleHeader(odd), "an odd name is no title header");

        refusals(two.copy("state"), name);
        storageAway(two.copy("state"));
        System.out.println(
                "PASS: killed before and failing at each change of the first start ("
                        + start
                        + "), an import ("
                        + imported
                        + "), a moved download ("
                        + moved
                        + ") and two removals ("
                        + removed
                        + "): other games and all saves byte for byte; taken names, foreign folders, storage away");
    }

    private static void refusals(State state, String second) throws Exception {
        GameLibrary library = state.library();
        Map<String, String> before = bytes(state.external, state.storm);
        for (String name :
                new String[] {
                    "..",
                    ".",
                    "",
                    "game-downloads",
                    "a/b",
                    "../files",
                    ".game-import-lock",
                    "game-0"
                }) refused(() -> library.remove(name), "removal of " + name);
        refused(() -> ResourceImporter.discard(library.slot, state.storm), "a folder elsewhere");
        Map<String, String> after = bytes(state.external, state.storm);
        after.keySet().removeIf(file -> file.contains(".game-import-lock"));
        before.keySet().removeIf(file -> file.contains(".game-import-lock"));
        same(before, after, "a refused removal changes nothing");

        // The name of a removed game may be taken by something that is not a game.
        library.remove(second);
        write(new File(state.external, second + "/kept.txt"), "not ours");
        install(state, SECOND);
        same(second + "-2", state.library().selected().game.getName(), "the next free name");
        require(
                new File(state.external, second + "/kept.txt").isFile(),
                "a foreign folder is left");

        // A journal whose game is not there: nothing is finished, nothing is lost.
        write(state.working("pending"), "Ngame-0123456789abcdef");
        require(
                state.library().recover() == ResourceImporter.Recovery.CLEANED,
                "a journal without its game");
        same(Arrays.asList("game", second + "-2"), games(state), "the games stay");
    }

    private static void storageAway(State state) throws Exception {
        Map<String, String> before = bytes(state.external);
        List<String> games = games(state);
        GameLibrary.Selected selected = state.library().selected();
        File hidden = new File(state.folder, "hidden");
        require(state.external.renameTo(hidden), "cannot hide the storage");
        require(state.library().slot == null, "the storage is away");
        same(games, games(state), "the list stays");
        same(selected.player, state.library().selected().player, "and the saves are known");
        try {
            GameStorage.ready(state.context());
            throw new AssertionError("a game started without its storage");
        } catch (GameStorage.AwayException expected) {
        }
        require(hidden.renameTo(state.external), "cannot give the storage back");
        same(games, games(state), "the same games again");
        same(selected.game, GameStorage.ready(state.context()).game, "the chosen one starts");
        same(before, bytes(state.external), "untouched");

        // The one an earlier version put into the internal storage.
        File internal = new File(state.files, "game");
        game(internal, "Inside");
        same(state.external, GameStorage.root(state.external, state.files), "games outside win");
        ResourceImporter.deleteTree(state.external);
        same(state.files, GameStorage.root(state.external, state.files), "else the one inside");
        write(new File(state.external, "game-downloads/catalog.json"), "{}");
        write(new File(state.external, ".game-import-lock"), "");
        same(state.files, GameStorage.root(state.external, state.files), "no download is there");
        write(new File(state.external, "game-downloads/set/part"), "part");
        same(state.external, GameStorage.root(state.external, state.files), "downloads count");
    }
}
