package org.stormengine.port;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.UriPermission;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.SystemClock;
import android.provider.OpenableColumns;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.channels.FileChannel;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

/**
 * Game import: one application-owned worker, kept alive by {@link ImportService} while it runs; screens subscribe
 * while visible and read {@link #snapshot()} on each change. Call everything on the main thread.
 */
final class ImportCoordinator {
    interface Listener {
        void changed();
    }

    /** Immutable view of the import for rendering. */
    static final class Snapshot {
        final boolean busy, recovering, canCancel, cancelling;
        final ResourceImporter.Stage stage;
        final int files;
        final long bytes, totalBytes;
        final List<ArchiveInstaller.GameRoot> choices;
        final String passwordFor;
        final boolean passwordRetry;
        final String resultKey;
        final Object[] resultArgs;

        /** The launcher screen's rows; null until the storage was read once. */
        final JSONArray games;

        /** The storage with the games is away: nothing of it can be changed. */
        final boolean away;

        /** `games` is what the storage has, the list on disk is not: it could not be written. */
        final boolean unsaved;

        Snapshot(ImportCoordinator c) {
            busy = c.busy;
            recovering = c.recovering;
            canCancel = c.canCancel();
            cancelling = c.busy && c.cancelled;
            stage = c.stage;
            files = c.files;
            bytes = c.bytes;
            totalBytes = c.totalBytes;
            choices = c.choices;
            passwordFor = c.passwordFor;
            passwordRetry = c.passwordRetry;
            resultKey = c.resultKey;
            resultArgs = c.resultArgs.clone();
            games = c.games;
            away = c.away;
            unsaved = c.unsaved;
        }
    }

    private static ImportCoordinator instance;
    private final Context context;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Set<Listener> listeners = new HashSet<>();
    private Listener service;
    private final LinkedBlockingQueue<Object[]> answers = new LinkedBlockingQueue<>();
    private boolean busy = true, recovering = true;
    private volatile boolean cancelled, committing;
    private String resultKey = "";
    private Object[] resultArgs = {};
    private List<Uri> pendingUris;
    private boolean pendingTree;
    private File pendingDirectory;

    /** What a finished import from `pendingDirectory` / the running one used up (the download set), removed after success. */
    private Runnable pendingConsumed, consumed;

    private ResourceImporter.Stage stage;
    private int files;
    private long bytes, totalBytes;
    private List<ArchiveInstaller.GameRoot> choices = Collections.emptyList();
    private String passwordFor;
    private boolean passwordRetry;

    private JSONArray games;
    private boolean away, unsaved;

    /** By game and build: whether the script fixes know it (null: that was not read). */
    private final Map<String, ArchiveInstaller.Identification> identified = new HashMap<>();

    /** Reads and changes the list of games in turn; an import and a removal do so on their own threads, busy. */
    private final ExecutorService reader =
            Executors.newSingleThreadExecutor(work -> new Thread(work, "storm-games"));

    private final ExecutorService counter =
            Executors.newSingleThreadExecutor(work -> new Thread(work, "storm-game-bytes"));
    private final Set<String> counted = new HashSet<>();

    static synchronized ImportCoordinator get(Context context) {
        if (instance == null) instance = new ImportCoordinator(context.getApplicationContext());
        return instance;
    }

    private ImportCoordinator(Context context) {
        this.context = context;
        // What an import that ended with its process kept.
        releaseAccess();
        new Thread(
                        () -> {
                            String result = "";
                            try {
                                GameLibrary library = GameStorage.library(context);
                                if (library.slot == null)
                                    Log.e(
                                            "StormImport",
                                            "The storage with the games is away; nothing is changed");
                                switch (library.slot == null
                                        ? ResourceImporter.Recovery.NONE
                                        : library.recover()) {
                                    case FINISHED:
                                        result = finishedKey(library);
                                        break;
                                    case CLEANED:
                                        Log.w(
                                                "StormImport",
                                                "An interrupted import was found and cleaned up");
                                        result = "import_interrupted";
                                        break;
                                    case QUARANTINED:
                                        Log.e(
                                                "StormImport",
                                                "An interrupted import left files that could not be removed; set aside");
                                        result = "import_recovery_failed";
                                        break;
                                    case NONE:
                                        break;
                                }
                            } catch (Exception e) {
                                Log.e("StormImport", "Interrupted import recovery failed", e);
                                result = "import_recovery_failed";
                            }
                            finish(result, new Object[0]);
                        },
                        "storm-import-recovery")
                .start();
    }

    void add(Listener listener) {
        listeners.add(listener);
        listener.changed();
    }

    void remove(Listener listener) {
        listeners.remove(listener);
    }

    /** ImportService's notice (null: none); not a screen, so {@link #watched} leaves it out. */
    void serve(Listener notice) {
        service = notice;
        if (notice != null) notice.changed();
    }

    /** Whether a screen shows the import (and so its result). */
    boolean watched() {
        return !listeners.isEmpty();
    }

    Snapshot snapshot() {
        return new Snapshot(this);
    }

    boolean busy() {
        return busy;
    }

    /** Whether an import can be started now, or after the recovery. */
    boolean accepts() {
        return !busy || recovering && pendingUris == null && pendingDirectory == null;
    }

    boolean canCancel() {
        return busy && !recovering && !cancelled && !committing;
    }

    void clearResult() {
        if (!busy) {
            resultKey = "";
            resultArgs = new Object[0];
            notifyListeners();
        }
    }

    void cancel() {
        if (canCancel()) {
            cancelled = true;
            notifyListeners();
        }
    }

    void choose(ArchiveInstaller.GameRoot root) {
        if (!choices.isEmpty() && root != null && root.ready()) answers.offer(new Object[] {root});
    }

    void answerPassword(String password) {
        if (passwordFor != null) answers.offer(new Object[] {password});
    }

    /** Documents from ACTION_OPEN_DOCUMENT with multiple selection. */
    boolean startDocuments(List<Uri> uris) {
        return start(uris, false, null, null);
    }

    /** Game folder from ACTION_OPEN_DOCUMENT_TREE; copied, never used in place. */
    boolean startTree(Uri tree) {
        List<Uri> uris = new ArrayList<>();
        uris.add(tree);
        return start(uris, true, null, null);
    }

    /**
     * A private directory of this app (a finished download set): a loose game in it moves into place, archives in it
     * are extracted (ArchiveInstaller.installDirectory); `consumed` runs after a successful install (removes the set).
     */
    boolean startTree(File directory, Runnable consumed) {
        return start(Collections.<Uri>emptyList(), true, directory, consumed);
    }

    private boolean start(List<Uri> uris, boolean tree, File directory, Runnable used) {
        if (!accepts()) return false;
        keepAccess(uris);
        if (busy) {
            pendingUris = uris;
            pendingTree = tree;
            pendingDirectory = directory;
            pendingConsumed = used;
            return true;
        }
        consumed = used;
        busy = true;
        recovering = false;
        cancelled = false;
        committing = false;
        stage = null;
        files = 0;
        bytes = 0;
        totalBytes = 0;
        choices = Collections.emptyList();
        passwordFor = null;
        answers.clear();
        if (!holdImport()) return true;
        notifyListeners();
        ImportService.start(context);
        new Thread(() -> run(uris, tree, directory), "storm-resource-import").start();
        return true;
    }

    private final ArchiveInstaller.Choices bridge =
            new ArchiveInstaller.Choices() {
                @Override
                public ArchiveInstaller.GameRoot choose(List<ArchiveInstaller.GameRoot> roots)
                        throws IOException {
                    List<ArchiveInstaller.GameRoot> offered =
                            Collections.unmodifiableList(new ArrayList<>(roots));
                    Log.i("StormImport", "Several games found: " + roots.size());
                    main.post(
                            () -> {
                                choices = offered;
                                notifyListeners();
                            });
                    try {
                        return (ArchiveInstaller.GameRoot) await()[0];
                    } finally {
                        main.post(
                                () -> {
                                    choices = Collections.emptyList();
                                    notifyListeners();
                                });
                    }
                }

                @Override
                public String password(String container, boolean retry) throws IOException {
                    Log.i(
                            "StormImport",
                            (retry ? "Wrong password, asking again for " : "Password needed for ")
                                    + container);
                    main.post(
                            () -> {
                                passwordFor = container;
                                passwordRetry = retry;
                                notifyListeners();
                            });
                    try {
                        return (String) await()[0];
                    } finally {
                        main.post(
                                () -> {
                                    passwordFor = null;
                                    notifyListeners();
                                });
                    }
                }

                private Object[] await() throws IOException {
                    try {
                        while (true) {
                            if (cancelled) throw new ResourceImporter.CancelledException();
                            Object[] answer = answers.poll(200, TimeUnit.MILLISECONDS);
                            if (answer != null) return answer;
                        }
                    } catch (InterruptedException interrupted) {
                        Thread.currentThread().interrupt();
                        throw new ResourceImporter.CancelledException();
                    }
                }
            };

    private void run(List<Uri> uris, boolean tree, File directory) {
        ResourceImporter.Monitor monitor =
                new ResourceImporter.Monitor() {
                    private long lastUpdate;

                    @Override
                    public boolean cancelled() {
                        return cancelled;
                    }

                    @Override
                    public void committing() {
                        committing = true;
                        main.post(() -> notifyListeners());
                    }

                    @Override
                    public void stage(ResourceImporter.Stage next, long total) {
                        Log.i(
                                "StormImport",
                                "Import stage "
                                        + next
                                        + (total > 0 ? " (" + total + " bytes)" : ""));
                        main.post(
                                () -> {
                                    stage = next;
                                    totalBytes = total;
                                    files = 0;
                                    bytes = 0;
                                    notifyListeners();
                                });
                    }

                    @Override
                    public void progress(int count, long processed) {
                        if (throttled()) return;
                        main.post(
                                () -> {
                                    files = count;
                                    bytes = processed;
                                    notifyListeners();
                                });
                    }

                    private boolean throttled() {
                        long now = SystemClock.elapsedRealtime();
                        if (now - lastUpdate < 250) return true;
                        lastUpdate = now;
                        return false;
                    }
                };
        String key;
        Object[] args = new Object[0];
        ContentResolver resolver = context.getContentResolver();
        try {
            GameLibrary library = GameStorage.library(context);
            if (library.slot == null) throw new GameStorage.AwayException();
            // The found copies are identified against the script patch layer the engine will apply
            // (the choice marks a copy that is not the tested version), the APK's.
            AssetManager assets = context.getAssets();
            long memory = ArchiveMemory.bytes(context);
            if (directory != null) {
                Log.i("StormImport", "Importing the finished download " + directory);
                ArchiveInstaller.installDirectory(
                        directory,
                        library.slot,
                        library.publication(),
                        assets,
                        memory,
                        monitor,
                        bridge);
            } else if (tree)
                importTree(
                        new TreeImporter(resolver, uris.get(0), assets, memory),
                        library,
                        assets,
                        memory,
                        monitor);
            else {
                List<PickedDocument> documents = new ArrayList<>();
                for (Uri uri : uris) documents.add(PickedDocument.query(resolver, uri));
                ArchiveInstaller.installDocuments(
                        documents,
                        library.slot,
                        library.publication(),
                        assets,
                        memory,
                        monitor,
                        bridge);
            }
            key = finishedKey(library);
        } catch (ResourceImporter.CancelledException e) {
            Log.i("StormImport", "Import cancelled");
            key = "import_cancelled";
        } catch (GameLibrary.AlreadyThereException e) {
            Log.i("StormImport", e.getMessage());
            key = "import_already_there";
        } catch (GameStorage.AwayException e) {
            Log.e("StormImport", "Cannot import", e);
            key = "storage_away";
        } catch (ResourceImporter.StorageException e) {
            Log.e(
                    "StormImport",
                    "Not enough storage for import: need "
                            + e.neededBytes
                            + ", free "
                            + e.availableBytes,
                    e);
            if (e.neededBytes > 0) {
                key = "import_no_space_need";
                double gib = 1073741824.0;
                args =
                        new Object[] {
                            e.neededBytes / gib,
                            e.availableBytes / gib,
                            Math.max(0, e.neededBytes - e.availableBytes) / gib
                        };
            } else key = "import_no_space";
        } catch (ResourceImporter.MissingGameRootException e) {
            Log.e("StormImport", "No game root in the selection", e);
            key = "import_invalid_game";
        } catch (ArchiveInstaller.Failure e) {
            Log.e("StormImport", "Archive import failed: " + e.reason + " " + e.detail, e);
            key = "import_archive_" + e.reason;
            args = new Object[] {e.detail};
        } catch (SecurityException e) {
            Log.e("StormImport", "Selected document is no longer accessible", e);
            key = "import_failed";
        } catch (Exception e) {
            Log.e("StormImport", "Game import failed", e);
            key = "import_failed";
        }
        finish(key, args);
    }

    private static final String FINISHED = "import_finished",
            FINISHED_FORMER = "import_finished_former";

    /** Tells of the saves from before there could be several games, when the added one has none of its own. */
    private static String finishedKey(GameLibrary library) {
        try {
            GameLibrary.Selected added = library.selected();
            if (SaveExport.list(SaveArchive.root(added.player)).isEmpty())
                for (GameLibrary.OtherSaves others : added.others)
                    if (others.former && !SaveExport.list(others.root, others.until).isEmpty())
                        return FINISHED_FORMER;
        } catch (IOException error) {
            Log.e("StormImport", "Cannot look for the saves from before the update", error);
        }
        return FINISHED;
    }

    /** Unpacked roots in the folder are offered; a folder without one is read for archives and installers. */
    private void importTree(
            TreeImporter folder,
            GameLibrary library,
            AssetManager assets,
            long memory,
            ResourceImporter.Monitor monitor)
            throws IOException {
        monitor.stage(ResourceImporter.Stage.READING, 0);
        TreeImporter.Scan scan = folder.scan(monitor);
        if (scan.roots.isEmpty()) {
            if (scan.containers.isEmpty())
                throw new ArchiveInstaller.Failure(
                        ArchiveInstaller.Failure.NO_GAME,
                        "No game folder, archive or installer in the folder");
            Log.i(
                    "StormImport",
                    "No unpacked game in the folder; reading "
                            + scan.containers.size()
                            + " archive/installer files");
            ArchiveInstaller.installDocuments(
                    scan.containers,
                    library.slot,
                    library.publication(),
                    assets,
                    memory,
                    monitor,
                    bridge);
            return;
        }
        if (!scan.containers.isEmpty())
            Log.i(
                    "StormImport",
                    "Folder has unpacked games; its "
                            + scan.containers.size()
                            + " archive/installer files are not read");
        List<ArchiveInstaller.GameRoot> roots =
                folder.describe(
                        scan.roots, new File(context.getCacheDir(), "import-metadata"), monitor);
        ArchiveInstaller.GameRoot chosen = roots.get(0);
        if (roots.size() > 1) {
            monitor.stage(ResourceImporter.Stage.CHOOSING, 0);
            chosen = bridge.choose(roots);
        }
        String id = chosen.id;
        ResourceImporter.importExtracted(
                (stage, progress) -> folder.copyRoot(id, stage, progress),
                library.slot,
                library.publication(),
                monitor);
    }

    /** Deletes the game (and what the engine derived from it) as an operation of its own, shown like an import. */
    boolean deleteGame(String game) {
        if (busy) return false;
        counted.remove(game);
        busy = true;
        recovering = false;
        cancelled = false;
        committing = true;
        stage = ResourceImporter.Stage.DELETING;
        files = 0;
        bytes = 0;
        totalBytes = 0;
        choices = Collections.emptyList();
        passwordFor = null;
        if (!holdImport()) return true;
        notifyListeners();
        ImportService.start(context);
        new Thread(
                        () -> {
                            String key = "game_deleted";
                            try {
                                String build = GameStorage.library(context).remove(game);
                                Log.i("StormImport", "The player deleted the game " + game);
                                File caches =
                                        GameCache.root(
                                                context.getExternalCacheDir(),
                                                context.getCacheDir());
                                if (!build.isEmpty())
                                    for (GameCache.Removed removed :
                                            GameCache.remove(
                                                    Collections.singletonList(
                                                            new File(caches, build))))
                                        Log.i("StormImport", "Removed with the game: " + removed);
                            } catch (Exception e) {
                                Log.e("StormImport", "Cannot delete the game " + game, e);
                                key = "delete_failed";
                            }
                            finish(key, new Object[0]);
                        },
                        "storm-game-delete")
                .start();
        return true;
    }

    /** Held from an import's start to its result (ResourceImporter.holdImport). */
    private FileChannel importHold;

    /** Other processes (the game, the download library) see that the games are changing. False: their storage is away,
     *  which is the operation's result. */
    private boolean holdImport() {
        File slot = GameStorage.library(context).slot;
        if (slot == null) {
            finish("storage_away", new Object[0]);
            return false;
        }
        try {
            importHold = ResourceImporter.holdImport(slot);
        } catch (IOException error) {
            Log.e(
                    "StormImport",
                    "Cannot take the import lock: the game and the download library do not see this import",
                    error);
        }
        return true;
    }

    private interface Reading {
        /** The list as it is now, as GameLibrary returns it. */
        String games(GameLibrary library) throws IOException;
    }

    /** The games, read again: the screen comes to the front, or the storage may have changed. */
    void reread() {
        if (busy) return;
        // A storage that was away at the start may hold an interrupted import.
        boolean returned = away;
        change(
                library -> {
                    if (returned && library.slot != null) library.recover();
                    return library.refresh(null);
                });
    }

    void select(String game) {
        if (!busy) change(library -> library.select(game));
    }

    private void change(Reading reading) {
        reader.execute(() -> read(reading));
    }

    /** On the reader's thread. */
    private void read(Reading reading) {
        GameLibrary library = GameStorage.library(context);
        JSONObject read = null;
        try {
            read = new JSONObject(reading.games(library));
        } catch (IOException | JSONException error) {
            Log.e("StormImport", "Cannot read or change the list of games", error);
        }
        JSONObject now = read;
        main.post(
                () -> {
                    away = library.slot == null;
                    unsaved = now == null || !now.optBoolean("saved");
                    if (now != null) games = now.optJSONArray("games");
                    else if (games == null) games = new JSONArray();
                    if (!away && !unsaved) countBytes();
                    if (!away) identify();
                    notifyListeners();
                });
    }

    /** Counts the games whose size the list does not have, each once: that walks all files of a game. */
    private void countBytes() {
        for (int i = 0; i < games.length(); ++i) {
            JSONObject row = games.optJSONObject(i);
            String game = row.optString("id");
            if (row.has("bytes") || !row.optString("problem").isEmpty() || !counted.add(game))
                continue;
            counter.execute(
                    () -> {
                        try {
                            GameStorage.library(context).measure(game);
                            // An import or a removal reads the list itself when it ends.
                            main.post(
                                    () -> {
                                        if (!busy) change(library -> library.refresh(null));
                                    });
                        } catch (IOException error) {
                            Log.w("StormImport", "Cannot count the size of " + game, error);
                        }
                    });
        }
    }

    /** Whether the script fixes know the game's build ({@link #identified}): read once for each. */
    private void identify() {
        for (int i = 0; i < games.length(); ++i) {
            JSONObject row = games.optJSONObject(i);
            String game = row.optString("id"), build = game + "/" + row.optString("build");
            if (!row.optString("problem").isEmpty()) continue;
            if (identified.containsKey(build)) {
                GameLauncherActivity.putIdentification(row, identified.get(build));
                continue;
            }
            identified.put(build, null);
            counter.execute(
                    () -> {
                        try {
                            ArchiveInstaller.Identification found =
                                    ArchiveInstaller.describeInstalled(
                                                    new File(GameStorage.root(context), game),
                                                    new File(context.getCacheDir(), "game-scan"),
                                                    context.getAssets(),
                                                    ArchiveMemory.bytes(context))
                                            .identification;
                            main.post(
                                    () -> {
                                        identified.put(build, found);
                                        identify();
                                        notifyListeners();
                                    });
                        } catch (IOException error) {
                            Log.w("StormImport", "Cannot tell the build of " + game, error);
                        }
                    });
        }
    }

    private void releaseImport() {
        if (importHold == null) return;
        try {
            importHold.close();
        } catch (IOException error) {
            Log.e("StormImport", "Cannot release the import lock", error);
        }
        importHold = null;
    }

    private void finish(String result, Object[] args) {
        // Read where the operation ended, before it stops being busy: the screen never shows the
        // list of before.
        reader.execute(
                () -> {
                    read(library -> library.refresh(null));
                    main.post(() -> finished(result, args));
                });
    }

    private void finished(String result, Object[] args) {
        boolean recovered = recovering;
        busy = false;
        recovering = false;
        stage = null;
        choices = Collections.emptyList();
        passwordFor = null;
        resultKey = result;
        resultArgs = args;
        releaseImport();
        List<Uri> queued = pendingUris;
        File queuedDirectory = pendingDirectory;
        Runnable queuedConsumed = pendingConsumed;
        pendingUris = null;
        pendingDirectory = null;
        pendingConsumed = null;
        Runnable used = consumed;
        consumed = null;
        if (used != null && (result.equals(FINISHED) || result.equals(FINISHED_FORMER))) used.run();
        // A start queued behind the recovery runs after a clean one, also after cleaning up an
        // interrupted import.
        if ((queued != null || queuedDirectory != null)
                && recovered
                && !result.equals("import_recovery_failed"))
            start(queued, pendingTree, queuedDirectory, queuedConsumed);
        else {
            releaseAccess();
            notifyListeners();
        }
    }

    /** The picked URIs whose lasting read access the import holds (string set), until it ends. */
    private static final String ACCESS = "access";

    private SharedPreferences heldAccess() {
        return context.getSharedPreferences("import", Context.MODE_PRIVATE);
    }

    /**
     * The picker's grant lives as long as the screen that asked: the import goes on without it, and opens each file of
     * a folder anew. What is held already (the download library's own) stays its holder's.
     */
    private void keepAccess(List<Uri> uris) {
        ContentResolver resolver = context.getContentResolver();
        Set<String> held = new HashSet<>(heldAccess().getStringSet(ACCESS, Collections.emptySet()));
        Set<Uri> lasting = new HashSet<>();
        for (UriPermission permission : resolver.getPersistedUriPermissions())
            if (permission.isReadPermission()) lasting.add(permission.getUri());
        for (Uri uri : uris) {
            if (lasting.contains(uri)) continue;
            try {
                resolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                held.add(uri.toString());
            } catch (SecurityException unavailable) {
                Log.w(
                        "StormImport",
                        "No lasting read access to "
                                + uri
                                + ": the import fails if its screen is closed",
                        unavailable);
            }
        }
        heldAccess().edit().putStringSet(ACCESS, held).apply();
    }

    private void releaseAccess() {
        Set<String> held = heldAccess().getStringSet(ACCESS, Collections.emptySet());
        if (held.isEmpty()) return;
        for (String uri : held)
            try {
                context.getContentResolver()
                        .releasePersistableUriPermission(
                                Uri.parse(uri), Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (SecurityException gone) {
                Log.w("StormImport", "The read access to " + uri + " is gone already", gone);
            }
        heldAccess().edit().remove(ACCESS).apply();
    }

    private void notifyListeners() {
        for (Listener listener : new ArrayList<>(listeners)) listener.changed();
        if (service != null) service.changed();
    }

    /** A document granted through the system picker, read only through its content URI. */
    private static final class PickedDocument implements ArchiveInstaller.Document {
        private final ContentResolver resolver;
        private final Uri uri;
        private final String name;
        private final long size;

        private PickedDocument(ContentResolver resolver, Uri uri, String name, long size) {
            this.resolver = resolver;
            this.uri = uri;
            this.name = name;
            this.size = size;
        }

        static PickedDocument query(ContentResolver resolver, Uri uri) throws IOException {
            if (!ContentResolver.SCHEME_CONTENT.equals(uri.getScheme()))
                throw new IOException("Select documents through Android's file picker");
            String name = null;
            long size = -1;
            try (Cursor cursor =
                    resolver.query(
                            uri,
                            new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE},
                            null,
                            null,
                            null)) {
                if (cursor != null && cursor.moveToFirst()) {
                    name = cursor.getString(0);
                    if (!cursor.isNull(1)) size = cursor.getLong(1);
                }
            }
            if (name == null || name.isEmpty())
                throw new IOException("The selected document has no file name");
            return new PickedDocument(resolver, uri, name, size);
        }

        @Override
        public String name() {
            return name;
        }

        @Override
        public long size() {
            return size;
        }

        @Override
        public InputStream open() throws IOException {
            InputStream input = resolver.openInputStream(uri);
            if (input == null) throw new IOException("Cannot open selected document " + name);
            return input;
        }

        /** A ZIP's unpacked size from its central directory, through a seekable descriptor of the provider. */
        @Override
        public long unpackedBytes() throws IOException {
            if (!name.toLowerCase(Locale.ROOT).endsWith(".zip")) return -1;
            try (ParcelFileDescriptor descriptor = resolver.openFileDescriptor(uri, "r")) {
                if (descriptor == null) throw new IOException("no seekable descriptor");
                long bytes;
                try (FileInputStream input = new FileInputStream(descriptor.getFileDescriptor())) {
                    bytes = ArchiveInstaller.zipUnpackedBytes(input.getChannel());
                }
                Log.i(
                        "StormImport",
                        name
                                + (bytes < 0
                                        ? ": no single-volume ZIP directory; its size is checked after copying"
                                        : " unpacks to " + bytes + " bytes"));
                return bytes;
            } catch (IOException | IllegalArgumentException unreadable) {
                // A provider that only streams (no seekable descriptor): the size is checked after
                // copying.
                Log.w(
                        "StormImport",
                        name + ": its unpacked size cannot be read before copying: " + unreadable);
                return -1;
            }
        }
    }
}
