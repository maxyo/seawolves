package org.stormengine.port;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The text of the diagnostics file «Поделиться отчётом» shares, from inputs {@link DiagnosticsExport} collects on the
 * device; its sections: android/game/README.md.
 */
final class DiagnosticsReport {
    /** Newest log lines kept (logcat holds a few MiB at most; a share target takes a few hundred KiB). */
    static final int MAX_LOG_LINES = 20000;

    /** Newest bytes of each engine log file. */
    static final int MAX_FILE_BYTES = 256 * 1024;

    /**
     * Bytes of a session's facts in the report: over it the periodic summaries are thinned evenly per kind and the
     * events keep their first and last halves (a hang at the end of a long session otherwise leaves only its last
     * minutes).
     */
    static final int MAX_DIGEST_BYTES = 192 * 1024;

    /** The engine keeps the logs of the last game processes as <name>.prev<k>.log, k sessions back (engine log_rotation.hpp). */
    private static final Pattern GENERATION = Pattern.compile("^(.+)\\.prev([1-9][0-9]{0,2})$");

    /** The engine's facts of a session, one JSON object a line (engine diagnostic_facts.hpp kFileBase). */
    static final String FACTS = "facts";

    /** Left by the engine while a session runs in the foreground. */
    static final String RUNNING_MARKER = "session-running.txt";

    /** The facts' loggers the report reads by name (engine diagnostic_facts.hpp). */
    private static final String SESSION = "fact.session", UNCLEAN_END = "fact.unclean_end";

    /** The engine ended its process because the graphics driver had no memory left (engine diagnostic_facts.hpp). */
    static final String GPU_OUT_OF_MEMORY = "fact.gpu_out_of_memory";

    private static final Set<String> KEPT_TAGS =
            new HashSet<>(Arrays.asList("AndroidRuntime", "libc", "DEBUG"));

    private final StringBuilder text = new StringBuilder();
    private final ArrayDeque<String> log = new ArrayDeque<>();
    private int logDropped;
    private final List<String> logProblems = new ArrayList<>();

    DiagnosticsReport(String title) {
        text.append(title).append('\n');
    }

    DiagnosticsReport section(String title) {
        text.append("\n== ").append(title).append(" ==\n");
        return this;
    }

    DiagnosticsReport fact(String key, Object value) {
        text.append(key).append(": ").append(value).append('\n');
        return this;
    }

    /**
     * The Game section's "script patch set" fact: the set that identifies the installed game (engine script_patches::identify,
     * run by the archive reader as for the launcher), or that none does and the game runs its scripts unpatched.
     */
    static String patchSet(
            boolean identified, String setId, String setVersion, List<String> testedVersions) {
        if (!setId.isEmpty()) return setId + " (" + setVersion + ")";
        if (!identified) return "not identified (its identify files were not read)";
        return "no set matched: scripts run unpatched; "
                + (testedVersions.isEmpty()
                        ? "there are no sets for this game"
                        : "the sets are for " + String.join(", ", testedVersions));
    }

    /** A "logcat -d -v threadtime" line: "MM-DD HH:MM:SS.mmm  PID  TID L TAG: message" → {level, tag, message}, or null. */
    static String[] parse(String line) {
        String[] head = line.trim().split("\\s+", 6);
        if (head.length < 6 || head[4].length() != 1) return null;
        int colon = head[5].indexOf(':');
        if (colon < 0) return null;
        String message = head[5].substring(colon + 1);
        return new String[] {
            head[4],
            head[5].substring(0, colon).trim(),
            message.startsWith(" ") ? message.substring(1) : message
        };
    }

    /**
     * Our tags (Java "Storm*", native "storm-*"/"Storm*", SDL), Java and native crashes, and every
     * fatal or error line. logd hands an app only its own uid's lines, so all of them come from
     * our processes (launcher, :game, :downloads).
     */
    static boolean keep(String line) {
        String[] entry = parse(line);
        if (entry == null) return false;
        String level = entry[0], tag = entry[1];
        return level.equals("F")
                || level.equals("E")
                || tag.startsWith("Storm")
                || tag.startsWith("storm")
                || tag.startsWith("SDL")
                || KEPT_TAGS.contains(tag);
    }

    void readLog(BufferedReader reader) throws IOException {
        for (String line; (line = reader.readLine()) != null; ) {
            if (!keep(line)) continue;
            log.addLast(line);
            if (log.size() > MAX_LOG_LINES) {
                log.removeFirst();
                ++logDropped;
            }
        }
    }

    void logProblem(String problem) {
        logProblems.add(problem);
    }

    /**
     * Said under every native crash: the app does not decode the system's tombstone. The crash dump's frames reach
     * the log section only while logcat's crash buffer still holds them; the NDK's ndk-stack resolves them.
     */
    static final String NATIVE_TRACE =
            "system crash trace: NOT INCLUDED (the tombstone is not decoded by the app; debuggerd's \"DEBUG\" lines are in the log below while logcat still holds them, else adb bugreport)";

    /** One entry of the system's exit history of our processes (ActivityManager.getHistoricalProcessExitReasons). */
    static final class Exit {
        final long time;
        final String process;
        final int pid, reason, status, importance;
        final long pssKb, rssKb;
        final String description, trace;

        /** `trace`: the head of an ANR's trace, or null. */
        Exit(
                long time,
                String process,
                int pid,
                int reason,
                int status,
                int importance,
                long pssKb,
                long rssKb,
                String description,
                String trace) {
            this.time = time;
            this.process = process;
            this.pid = pid;
            this.reason = reason;
            this.status = status;
            this.importance = importance;
            this.pssKb = pssKb;
            this.rssKb = rssKb;
            this.description = description;
            this.trace = trace;
        }
    }

    /** ApplicationExitInfo.REASON_* by value (API 30..35). */
    private static final String[] REASONS = {
        "unknown",
        "exit_self",
        "signaled",
        "low_memory",
        "crash",
        "crash_native",
        "anr",
        "initialization_failure",
        "permission_change",
        "excessive_resource_usage",
        "user_requested",
        "user_stopped",
        "dependency_died",
        "other",
        "freezer",
        "package_state_change",
        "package_updated"
    };

    /** The reasons that end a session abnormally (crash, ANR, a kill for memory or resources). */
    private static final Set<String> ABNORMAL =
            new HashSet<>(
                    Arrays.asList(
                            "crash",
                            "crash_native",
                            "anr",
                            "low_memory",
                            "excessive_resource_usage",
                            "initialization_failure"));

    static String reasonName(int reason) {
        return reason >= 0 && reason < REASONS.length ? REASONS[reason] : "reason " + reason;
    }

    private final List<Exit> exits = new ArrayList<>();
    private String exitProblem;

    void exit(Exit exit) {
        exits.add(exit);
    }

    /** The exit history could not be read (or this Android has none): said in its section. */
    void exitProblem(String problem) {
        exitProblem = problem;
    }

    /** Appends the renderer facts, the exit history, the engine's logs and facts and the log lines; returns the whole text. */
    String finish(File engineLogs) {
        File[] files = engineLogs.listFiles((dir, name) -> generation(name) >= 0);
        TreeMap<Integer, List<File>> sessions = new TreeMap<>();
        if (files != null) {
            Arrays.sort(files);
            for (File file : files) {
                List<File> session = sessions.get(generation(file.getName()));
                if (session == null)
                    sessions.put(generation(file.getName()), session = new ArrayList<>());
                session.add(file);
            }
        }
        if (!sessions.containsKey(0)) sessions.put(0, new ArrayList<File>());
        Map<Integer, List<Fact>> facts = new HashMap<>();
        for (Map.Entry<Integer, List<File>> session : sessions.entrySet())
            facts.put(session.getKey(), facts(factsFile(session.getValue())));

        section("Renderer (recorded by the engine, latest session)");
        int shown = 0;
        for (Fact fact : facts.get(0))
            if (fact.group.equals("renderer")) {
                text.append(fact).append('\n');
                ++shown;
            }
        if (shown == 0)
            text.append("NOT RECORDED: no game session in the kept logs reached the renderer\n");
        exitHistory();
        if (files == null) section("Engine logs").fact("MISSING", engineLogs.getPath());
        else {
            if (sessions.size() == 1)
                section("Engine logs, earlier sessions")
                        .text
                        .append("NONE: no engine logs of earlier sessions\n");
            // Oldest first: the session a hang or crash ended, then the starts after it. The engine
            // records a session's unclean end among the next session's facts.
            for (int generation : sessions.descendingKeySet())
                session(
                        generation,
                        sessions.get(generation),
                        facts.get(generation),
                        facts.containsKey(generation - 1) ? facts.get(generation - 1) : null,
                        new File(engineLogs, RUNNING_MARKER));
        }
        section("Log (logcat, our processes)");
        for (String problem : logProblems)
            text.append("LOGCAT FAILED: ").append(problem).append('\n');
        if (logDropped > 0) text.append("(oldest ").append(logDropped).append(" lines dropped)\n");
        for (String line : log) text.append(line).append('\n');
        return text.toString();
    }

    private static String time(long millis) {
        return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT).format(new Date(millis));
    }

    private void exitHistory() {
        section("Exit history (system, our processes, newest first)");
        if (exitProblem != null) {
            fact("UNAVAILABLE", exitProblem);
            return;
        }
        if (exits.isEmpty()) {
            text.append("NONE: no exits recorded\n");
            return;
        }
        for (Exit exit : exits) {
            String reason = reasonName(exit.reason);
            text.append(time(exit.time))
                    .append(' ')
                    .append(exit.process)
                    .append(" pid ")
                    .append(exit.pid)
                    .append(": ")
                    .append(reason)
                    .append(ABNORMAL.contains(reason) ? " (ABNORMAL)" : "")
                    .append(", status ")
                    .append(exit.status)
                    .append(", importance ")
                    .append(exit.importance)
                    .append(", pss ")
                    .append(exit.pssKb)
                    .append(" kB, rss ")
                    .append(exit.rssKb)
                    .append(" kB")
                    .append(exit.description != null ? ": " + exit.description : "")
                    .append('\n');
            if (exit.trace != null)
                text.append("ANR trace head:\n")
                        .append(exit.trace)
                        .append(exit.trace.endsWith("\n") ? "" : "\n");
            if (reason.equals("crash_native")) text.append(NATIVE_TRACE).append('\n');
        }
    }

    /** One game process's facts and engine logs, labelled with its start (time, pid), how it ended and when they were last written. */
    private void session(
            int generation, List<File> files, List<Fact> facts, List<Fact> newer, File marker) {
        String name =
                generation == 0
                        ? "latest session"
                        : generation == 1
                                ? "1 session before the latest"
                                : generation + " sessions before the latest";
        section("Engine logs, " + name);
        if (files.isEmpty()) {
            text.append("NONE: no engine logs of the ").append(name).append('\n');
            return;
        }
        Fact start = first(facts, SESSION);
        String pid = start == null ? null : String.valueOf(start.pid);
        if (start == null)
            fact("started", "NOT RECORDED: the session's facts have no start (" + SESSION + ")");
        else fact("started", start.time).fact("pid", pid);
        long written = 0;
        for (File file : files) written = Math.max(written, file.lastModified());
        fact("last written", time(written));
        if (pid != null)
            for (Exit exit : exits)
                if (String.valueOf(exit.pid).equals(pid))
                    fact(
                            "exit",
                            reasonName(exit.reason)
                                    + " at "
                                    + time(exit.time)
                                    + (exit.description != null ? ": " + exit.description : ""));
        Fact unclean = newer == null ? null : first(newer, UNCLEAN_END);
        if (unclean != null) fact("ENDED WITHOUT A CLEAN EXIT", unclean.text);
        if (generation == 0 && marker.isFile())
            fact(
                    "RUNNING MARKER",
                    read(marker).trim().replace('\n', ';')
                            + " (the game is running, or it ended and has not started since: without \"background\" it ended in the foreground or hangs; heartbeat/background are Unix seconds)");
        File factsFile = factsFile(files);
        if (factsFile != null) {
            section(
                    "Engine facts "
                            + factsFile.getName()
                            + " ("
                            + name
                            + "): the start, summaries, stall reports, warnings and errors");
            digest(facts, text);
        }
        for (File file : files) {
            if (file.equals(factsFile)) continue;
            section("Engine log " + file.getName() + " (" + name + ")");
            try {
                tail(file, text);
            } catch (IOException error) {
                text.append("UNREADABLE: ").append(error).append('\n');
            }
        }
    }

    /** Sessions back of an engine log file name (engine log_rotation.hpp): 0 for <base>.log, k for <base>.prev<k>.log; -1 for other files. */
    static int generation(String name) {
        if (!name.endsWith(".log") || name.length() <= 4) return -1;
        Matcher match = GENERATION.matcher(name.substring(0, name.length() - 4));
        if (!match.matches()) return 0;
        return Integer.parseInt(match.group(2));
    }

    private static String read(File file) {
        try {
            return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
        } catch (IOException error) {
            return "UNREADABLE: " + error;
        }
    }

    /** One record of a session's facts file (engine diagnostic_facts.hpp). */
    static final class Fact {
        final String time, logger, group, level, text;
        final long pid;

        Fact(String time, long pid, String logger, String group, String level, String text) {
            this.time = time;
            this.pid = pid;
            this.logger = logger;
            this.group = group;
            this.level = level;
            this.text = text;
        }

        @Override
        public String toString() {
            return time + " [" + level + "] " + logger + ": " + text;
        }
    }

    private static File factsFile(List<File> session) {
        for (File file : session) {
            String name = file.getName();
            if (name.substring(0, name.indexOf('.')).equals(FACTS)) return file;
        }
        return null;
    }

    /** The records of a facts file (none for null); a line that is not one is kept as an error saying so. */
    static List<Fact> facts(File file) {
        List<Fact> facts = new ArrayList<>();
        if (file == null) return facts;
        try (BufferedReader in =
                new BufferedReader(
                        new InputStreamReader(new FileInputStream(file), StandardCharsets.UTF_8))) {
            for (String line; (line = in.readLine()) != null; ) {
                try {
                    JSONObject record = new JSONObject(line);
                    facts.add(
                            new Fact(
                                    record.getString("time"),
                                    record.getLong("pid"),
                                    record.getString("logger"),
                                    record.getString("group"),
                                    record.getString("level"),
                                    record.getString("text")));
                } catch (JSONException malformed) {
                    facts.add(
                            new Fact(
                                    "?",
                                    0,
                                    "report",
                                    "event",
                                    "error",
                                    "UNREADABLE RECORD: " + line));
                }
            }
        } catch (IOException error) {
            facts.add(new Fact("?", 0, "report", "event", "error", "UNREADABLE: " + error));
        }
        return facts;
    }

    /** Whether the game process `pid`, one of the sessions whose logs `engineLogs` keeps, recorded a fact of `logger`. */
    static boolean recorded(File engineLogs, long pid, String logger) {
        File[] files =
                engineLogs.listFiles(
                        (dir, name) ->
                                generation(name) >= 0
                                        && name.substring(0, name.indexOf('.')).equals(FACTS));
        if (files == null) return false; // no game session yet
        for (File file : files)
            for (Fact fact : facts(file))
                if (fact.pid == pid && fact.logger.equals(logger)) return true;
        return false;
    }

    private static Fact first(List<Fact> facts, String logger) {
        for (Fact fact : facts) if (fact.logger.equals(logger)) return fact;
        return null;
    }

    /**
     * A session's facts within {@link #MAX_DIGEST_BYTES}, in their order: an event repeated word for word is kept
     * once with its count; over the budget the events (every record but the periodic summaries) keep their first
     * and last halves and each kind of summary is thinned to every n-th record (its last one always kept), and the
     * header says so.
     */
    static void digest(List<Fact> facts, StringBuilder out) {
        List<String> lines = new ArrayList<>();
        List<String> kinds = new ArrayList<>(); // "" for an event, the logger of a periodic summary
        Map<String, Integer> firstEvent =
                new HashMap<>(); // logger, level and text -> index in lines
        Map<Integer, int[]> repeats = new LinkedHashMap<>(); // index -> {count}
        Map<Integer, String> lastRepeat = new HashMap<>();
        for (Fact fact : facts) {
            boolean periodic = fact.group.equals("periodic") && fact.level.equals("info");
            if (!periodic) {
                String key = fact.logger + '\n' + fact.level + '\n' + fact.text;
                Integer first = firstEvent.get(key);
                if (first != null) {
                    int[] count = repeats.get(first);
                    if (count == null) repeats.put(first, count = new int[1]);
                    ++count[0];
                    lastRepeat.put(first, fact.time);
                    continue;
                }
                firstEvent.put(key, lines.size());
            }
            lines.add(fact.toString());
            kinds.add(periodic ? fact.logger : "");
        }
        for (Map.Entry<Integer, int[]> entry : repeats.entrySet())
            lines.set(
                    entry.getKey(),
                    lines.get(entry.getKey())
                            + "  [repeated "
                            + entry.getValue()[0]
                            + " more times, the last at "
                            + lastRepeat.get(entry.getKey())
                            + "]");
        long events = 0, periodic = 0;
        for (int i = 0; i < lines.size(); ++i) {
            long size = lines.get(i).length() + 1;
            if (kinds.get(i).isEmpty()) events += size;
            else periodic += size;
        }
        boolean[] keep = new boolean[lines.size()];
        long eventsKept = 0;
        int eventsDropped = 0;
        if (events <= MAX_DIGEST_BYTES / 2) {
            for (int i = 0; i < lines.size(); ++i) if (kinds.get(i).isEmpty()) keep[i] = true;
            eventsKept = events;
        } else {
            long head = 0, tail = 0;
            for (int i = 0; i < lines.size(); ++i)
                if (kinds.get(i).isEmpty()
                        && head + lines.get(i).length() + 1 <= MAX_DIGEST_BYTES / 4) {
                    keep[i] = true;
                    head += lines.get(i).length() + 1;
                }
            for (int i = lines.size() - 1; i >= 0; --i)
                if (kinds.get(i).isEmpty()
                        && !keep[i]
                        && tail + lines.get(i).length() + 1 <= MAX_DIGEST_BYTES / 4) {
                    keep[i] = true;
                    tail += lines.get(i).length() + 1;
                } else if (kinds.get(i).isEmpty() && !keep[i]) break;
            for (int i = 0; i < lines.size(); ++i)
                if (kinds.get(i).isEmpty() && !keep[i]) ++eventsDropped;
            eventsKept = head + tail;
        }
        long room = MAX_DIGEST_BYTES - eventsKept;
        int stride = periodic <= room ? 1 : (int) ((periodic + room - 1) / Math.max(room, 1));
        Map<String, Integer> seen = new HashMap<>(), last = new HashMap<>();
        for (int i = 0; i < lines.size(); ++i)
            if (!kinds.get(i).isEmpty()) last.put(kinds.get(i), i);
        for (int i = 0; i < lines.size(); ++i) {
            String kind = kinds.get(i);
            if (kind.isEmpty()) continue;
            int n = seen.containsKey(kind) ? seen.get(kind) : 0;
            seen.put(kind, n + 1);
            if (n % stride == 0 || i == last.get(kind)) keep[i] = true;
        }
        int kept = 0;
        for (boolean k : keep) if (k) ++kept;
        out.append('(').append(facts.size()).append(" records");
        if (!repeats.isEmpty())
            out.append(", events repeated word for word folded into their first line");
        if (eventsDropped > 0)
            out.append(", ").append(eventsDropped).append(" events in the middle left out");
        if (stride > 1)
            out.append(", every ").append(stride).append("th record of each kind of summary kept");
        out.append("; ").append(kept).append(" shown)\n");
        boolean gap = false;
        for (int i = 0; i < lines.size(); ++i) {
            if (keep[i]) {
                out.append(lines.get(i)).append('\n');
                gap = false;
            } else if (kinds.get(i).isEmpty() && !gap) {
                out.append("(... events left out ...)\n");
                gap = true;
            }
        }
    }

    /** The newest {@link #MAX_FILE_BYTES} of a file, from its first whole line. */
    static void tail(File file, StringBuilder out) throws IOException {
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            long size = in.length();
            int count = (int) Math.min(size, MAX_FILE_BYTES);
            byte[] data = new byte[count];
            in.seek(size - count);
            in.readFully(data);
            int start = 0;
            if (count < size) {
                out.append("(last ")
                        .append(count / 1024)
                        .append(" KiB of ")
                        .append(size / 1024)
                        .append(")\n");
                while (start < count && data[start++] != '\n') {}
            }
            out.append(new String(data, start, count - start, StandardCharsets.UTF_8));
            if (count > start && data[count - 1] != '\n') out.append('\n');
        }
    }
}
