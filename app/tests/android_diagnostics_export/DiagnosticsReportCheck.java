package org.stormengine.port;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.StringReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public final class DiagnosticsReportCheck {
    private static void check(boolean ok, String what) {
        if (!ok) throw new AssertionError(what);
    }

    /** One record of an engine facts file, as the engine's facts sink writes it. */
    private static String fact(
            String time, long pid, String logger, String group, String level, String text) {
        try {
            return new org.json.JSONObject()
                            .put("time", time)
                            .put("pid", pid)
                            .put("logger", logger)
                            .put("group", group)
                            .put("level", level)
                            .put("text", text)
                            .toString()
                    + "\n";
        } catch (org.json.JSONException impossible) {
            throw new IllegalStateException(impossible);
        }
    }

    private static String start(String time, long pid) {
        return fact(
                time,
                pid,
                "fact.session",
                "event",
                "info",
                "Logging system initialized. Running on X, pid " + pid);
    }

    private static String line(String level, String tag, String message) {
        return "11-11 07:20:13.308  4242  4250 " + level + " " + tag + ": " + message;
    }

    public static void main(String[] args) throws IOException {
        filterChecks();
        patchSetChecks();
        logChecks();
        System.out.println(
                "PASS: diagnostics report filter, facts, log tails, whole-session digests and sections");
    }

    private static void filterChecks() throws IOException {
        // Filter: our tags at any level, every F/E line, crashes; nothing else.
        check(
                DiagnosticsReport.keep(line("I", "storm-bgfx", "bgfx renderer=OpenGLES")),
                "native renderer tag");
        check(DiagnosticsReport.keep(line("D", "StormUiState", "x")), "StormUi* tag");
        check(DiagnosticsReport.keep(line("I", "StormGame   ", "padded tag")), "padded tag");
        check(
                DiagnosticsReport.keep(line("I", "StormEngine", "[system] spdlog")),
                "engine spdlog sink");
        check(DiagnosticsReport.keep(line("I", "SDL", "SDL_main")), "SDL");
        check(
                DiagnosticsReport.keep(line("E", "AndroidRuntime", "FATAL EXCEPTION: main")),
                "Java crash");
        check(
                DiagnosticsReport.keep(line("F", "libc", "Fatal signal 11 (SIGSEGV)")),
                "native crash");
        check(
                DiagnosticsReport.keep(line("E", "OpenGLRenderer", "foreign error")),
                "error of another tag");
        check(
                !DiagnosticsReport.keep(line("I", "OpenGLRenderer", "chatty")),
                "foreign info dropped");
        check(
                !DiagnosticsReport.keep(line("W", "ActivityThread", "x: y")),
                "foreign warning dropped");
        check(!DiagnosticsReport.keep("--------- beginning of main"), "buffer marker dropped");
        check(!DiagnosticsReport.keep(""), "empty line dropped");
        String[] parsed =
                DiagnosticsReport.parse(
                        line("I", "storm-bgfx", "fx: OpenGLES: 3D colour table: yes"));
        check(
                parsed[0].equals("I")
                        && parsed[1].equals("storm-bgfx")
                        && parsed[2].equals("fx: OpenGLES: 3D colour table: yes"),
                "message keeps its own colons");
    }

    private static void patchSetChecks() throws IOException {
        // The Game section names the script patch set the engine applies to the installed game, or
        // that none does.
        check(
                DiagnosticsReport.patchSet(
                                true,
                                "teho-1.7.3-x64",
                                "ver. 1.7.3 (26.11.21) x64",
                                java.util.Arrays.asList("ver. 1.7.3 (26.11.21) x64"))
                        .equals("teho-1.7.3-x64 (ver. 1.7.3 (26.11.21) x64)"),
                "the identified set");
        check(
                DiagnosticsReport.patchSet(
                                true, "", "", java.util.Arrays.asList("ver. 1.7.3 (26.11.21) x64"))
                        .equals(
                                "no set matched: scripts run unpatched; the sets are for ver. 1.7.3 (26.11.21) x64"),
                "no set matched");
        check(
                DiagnosticsReport.patchSet(true, "", "", java.util.Collections.<String>emptyList())
                        .equals(
                                "no set matched: scripts run unpatched; there are no sets for this game"),
                "a game without sets");
        check(
                DiagnosticsReport.patchSet(false, "", "", java.util.Collections.<String>emptyList())
                        .startsWith("not identified"),
                "not read");
    }

    private static void logChecks() throws IOException {
        File logs = Files.createTempDirectory("storm-logs").toFile();
        try {
            write(
                    new File(logs, "system.log"),
                    "[2026-11-13 18:49:54.185] [system] [info] text line\n");
            write(
                    new File(logs, "facts.log"),
                    start("2026-11-13 18:49:54.185", 19252)
                            + fact(
                                    "2026-11-13 18:49:55.000",
                                    19252,
                                    "fact.renderer",
                                    "renderer",
                                    "info",
                                    "[storm-bgfx] bgfx renderer=Vulkan 1280x720")
                            + fact(
                                    "2026-11-13 18:49:56.000",
                                    19252,
                                    "fact.frame_work",
                                    "periodic",
                                    "info",
                                    "frame work: 30.0 s"));
            write(new File(logs, "ff_keys.json"), "{}");
            StringBuilder big = new StringBuilder();
            for (int i = 0; big.length() <= DiagnosticsReport.MAX_FILE_BYTES + 1000; ++i)
                big.append("line ").append(i).append('\n');
            big.append("NEWEST");
            write(new File(logs, "compile.log"), big.toString());

            StringBuilder input = new StringBuilder("--------- beginning of main\n");
            input.append(line("I", "ActivityThread", "dropped")).append('\n');
            for (int i = 0; i < DiagnosticsReport.MAX_LOG_LINES + 5; ++i)
                input.append(line("I", "StormGame", "tick " + i)).append('\n');
            DiagnosticsReport report =
                    new DiagnosticsReport("Title").section("Device").fact("model", "Pixel");
            report.readLog(new BufferedReader(new StringReader(input.toString())));
            String text = report.finish(logs);
            check(
                    text.startsWith("Title\n\n== Device ==\nmodel: Pixel\n"),
                    "title and facts first");
            int renderer = text.indexOf("== Renderer"),
                    facts = text.indexOf("== Engine facts facts.log (latest session)"),
                    compile = text.indexOf("== Engine log compile.log (latest session) =="),
                    system = text.indexOf("== Engine log system.log (latest session) =="),
                    log = text.indexOf("== Log (logcat");
            check(
                    renderer > 0
                            && renderer < facts
                            && facts < compile
                            && compile < system
                            && system < log,
                    "section order");
            check(
                    text.contains(
                            "== Renderer (recorded by the engine, latest session) ==\n2026-11-13 18:49:55.000 [info] fact.renderer: [storm-bgfx] bgfx renderer=Vulkan 1280x720\n\n=="),
                    "the renderer's facts, and only they, in the renderer section");
            check(!text.contains("== Engine log facts.log"), "the facts are not tailed as a log");
            check(!text.contains("ff_keys.json"), "only .log files");
            check(text.contains("(last 256 KiB of "), "a long file says it is cut");
            check(
                    text.contains("NEWEST\n\n== Engine log system.log (latest session)"),
                    "the newest bytes of a long file are kept");
            check(!text.contains("\nline 0\n"), "the oldest bytes are cut");
            check(text.contains("(oldest 5 lines dropped)"), "the log keeps the newest lines");
            check(
                    text.contains("tick " + (DiagnosticsReport.MAX_LOG_LINES + 4))
                            && !text.contains("tick 4\n"),
                    "newest log lines");
            check(!text.contains("ActivityThread"), "foreign lines filtered");
            check(
                    text.contains("== Engine logs, earlier sessions ==\nNONE: "),
                    "no earlier session is said");
            check(
                    text.contains(
                            "== Engine logs, latest session ==\nstarted: 2026-11-13 18:49:54.185\npid: 19252\nlast written: "),
                    "the latest session is labelled with its start fact");
            check(
                    text.contains(
                            "== Exit history (system, our processes, newest first) ==\nNONE: "),
                    "an empty exit history is said");

            // A hang the player swiped away, then a crash, then the latest start: three sessions
            // kept (engine log_rotation.hpp: <name>.prev<k>.log is k sessions back), each tail cut
            // on its own.
            check(
                    DiagnosticsReport.generation("system.log") == 0
                            && DiagnosticsReport.generation("system.prev1.log") == 1
                            && DiagnosticsReport.generation("compile.prev3.log") == 3
                            && DiagnosticsReport.generation("odd.prev0.log") == 0
                            && DiagnosticsReport.generation("ff_keys.json") == -1,
                    "generations");
            write(new File(logs, "system.prev2.log"), "HUNG HERE\n");
            write(new File(logs, "facts.prev2.log"), start("2026-11-13 18:30:01.002", 4242));
            StringBuilder bigPrevious = new StringBuilder();
            for (int i = 0; bigPrevious.length() <= 3 * DiagnosticsReport.MAX_FILE_BYTES; ++i)
                bigPrevious.append("old ").append(i).append('\n');
            bigPrevious.append("PREVIOUS NEWEST");
            write(new File(logs, "compile.prev2.log"), bigPrevious.toString());
            write(new File(logs, "system.prev1.log"), "CRASHED HERE\n");
            write(
                    new File(logs, "facts.prev1.log"),
                    start("2026-11-13 18:45:00.000", 5151)
                            + fact(
                                    "2026-11-13 18:45:00.001",
                                    5151,
                                    "fact.unclean_end",
                                    "event",
                                    "error",
                                    "Previous session ended without a clean exit: started 2026-11-13 18:30:01, pid 4242; its last log line: HUNG HERE"));
            write(new File(logs, "error.prev3.log"), "oldest error\n");
            // The session that ran out of GPU memory, by its process: not another one's crash.
            write(
                    new File(logs, "facts.prev3.log"),
                    start("2026-11-13 18:20:00.000", 3131)
                            + fact(
                                    "2026-11-13 18:21:00.000",
                                    3131,
                                    DiagnosticsReport.GPU_OUT_OF_MEMORY,
                                    "event",
                                    "error",
                                    "out of GPU memory"));
            check(
                    DiagnosticsReport.recorded(logs, 3131, DiagnosticsReport.GPU_OUT_OF_MEMORY),
                    "the process that ran out of GPU memory");
            check(
                    !DiagnosticsReport.recorded(logs, 5151, DiagnosticsReport.GPU_OUT_OF_MEMORY)
                            && !DiagnosticsReport.recorded(
                                    logs, 19252, DiagnosticsReport.GPU_OUT_OF_MEMORY),
                    "the crash of another process");
            new File(logs, "facts.prev3.log").delete();
            write(
                    new File(logs, DiagnosticsReport.RUNNING_MARKER),
                    "started 2026-11-13 18:49:54, pid 19252\nheartbeat 1763041794\n");
            DiagnosticsReport withExits = new DiagnosticsReport("T");
            withExits.exit(
                    new DiagnosticsReport.Exit(
                            1763042700000L,
                            "org.game:game",
                            5151,
                            5,
                            11,
                            100,
                            900000,
                            1000000,
                            "crash",
                            null));
            withExits.exit(
                    new DiagnosticsReport.Exit(
                            1763041800000L,
                            "org.game:game",
                            4242,
                            6,
                            0,
                            100,
                            800000,
                            900000,
                            "Input dispatching timed out",
                            "----- pid 4242 -----\n\"main\" waiting\n"));
            withExits.exit(
                    new DiagnosticsReport.Exit(
                            1763041000000L, "org.game", 1000, 10, 0, 400, 1, 2, null, null));
            String all = withExits.finish(logs);
            int history = all.indexOf("== Exit history"),
                    oldest =
                            all.indexOf(
                                    "== Engine logs, 3 sessions before the latest ==\nstarted: NOT RECORDED"),
                    hung =
                            all.indexOf(
                                    "== Engine logs, 2 sessions before the latest ==\nstarted: 2026-11-13 18:30:01.002\npid: 4242\nlast written: "),
                    hungCompile =
                            all.indexOf(
                                    "== Engine log compile.prev2.log (2 sessions before the latest) =="),
                    hungSystem =
                            all.indexOf(
                                    "== Engine log system.prev2.log (2 sessions before the latest) =="),
                    crashed =
                            all.indexOf(
                                    "== Engine logs, 1 session before the latest ==\nstarted: 2026-11-13 18:45:00.000\npid: 5151"),
                    latestSession =
                            all.indexOf(
                                    "== Engine logs, latest session ==\nstarted: 2026-11-13 18:49:54.185\npid: 19252"),
                    latestCompile = all.indexOf("== Engine log compile.log (latest session) =="),
                    latestSystem = all.indexOf("== Engine log system.log (latest session) ==");
            check(
                    history > 0
                            && history < oldest
                            && oldest < hung
                            && hung < hungCompile
                            && hungCompile < hungSystem
                            && hungSystem < crashed
                            && crashed < latestSession
                            && latestSession < latestCompile
                            && latestCompile < latestSystem,
                    "every session, labelled, oldest first, after the exit history");
            check(
                    all.substring(hung, hungCompile).contains("exit: anr at ")
                            && all.substring(hung, hungCompile)
                                    .contains(": Input dispatching timed out\n"),
                    "a session's exit from the history, by pid");
            check(
                    all.substring(hung, hungCompile)
                            .contains(
                                    "ENDED WITHOUT A CLEAN EXIT: Previous session ended without a clean exit: started 2026-11-13 18:30:01, pid 4242; its last log line: HUNG HERE\n"),
                    "the next start's record of an unclean end, at the session it is about");
            check(
                    all.substring(crashed, latestSession).contains("exit: crash_native at "),
                    "the crash's exit");
            check(
                    all.substring(latestSession, latestCompile)
                            .contains(
                                    "RUNNING MARKER: started 2026-11-13 18:49:54, pid 19252;heartbeat 1763041794 (the game is running"),
                    "the latest session's running marker");
            check(
                    all.contains(
                            "org.game:game pid 4242: anr (ABNORMAL), status 0, importance 100, pss 800000 kB, rss 900000 kB: Input dispatching timed out\nANR trace head:\n----- pid 4242 -----\n\"main\" waiting\n"),
                    "an ANR in the history, with its trace head");
            check(
                    all.contains(
                            "org.game:game pid 5151: crash_native (ABNORMAL), status 11, importance 100, pss 900000 kB, rss 1000000 kB: crash\n"
                                    + DiagnosticsReport.NATIVE_TRACE
                                    + "\n"),
                    "a native crash in the history says its system trace is not included");
            check(
                    all.contains("org.game pid 1000: user_requested, status 0")
                            && !all.contains("user_requested (ABNORMAL)"),
                    "a swipe is in the history, not abnormal");
            check(
                    all.contains("HUNG HERE\n")
                            && all.contains("PREVIOUS NEWEST\n")
                            && all.contains("CRASHED HERE\n")
                            && all.contains("NEWEST\n\n== Engine log system.log"),
                    "each session's newest lines are kept");
            check(
                    all.split("\\(last 256 KiB of ", -1).length == 3,
                    "the size limit applies to each file");
            check(
                    all.length() < 3 * DiagnosticsReport.MAX_FILE_BYTES,
                    "a big older log does not crowd out the latest one");
            for (String name :
                    new String[] {
                        DiagnosticsReport.RUNNING_MARKER,
                        "error.prev3.log",
                        "system.prev1.log",
                        "facts.prev1.log",
                        "facts.prev2.log",
                        "compile.prev2.log"
                    }) new File(logs, name).delete();

            // A session without facts (an engine that never got as far), and no exit history.
            write(new File(logs, "facts.log"), "not a record\n");
            DiagnosticsReport unavailable = new DiagnosticsReport("T");
            unavailable.exitProblem("Android 10 keeps no exit history (API 30+)");
            String old = unavailable.finish(logs);
            check(
                    old.contains("2 sessions before the latest ==\nstarted: NOT RECORDED"),
                    "a session without facts says so");
            check(
                    old.contains("[error] report: UNREADABLE RECORD: not a record"),
                    "a damaged record is said, not dropped");
            check(
                    old.contains(
                            "NOT RECORDED: no game session in the kept logs reached the renderer"),
                    "no renderer facts is said");
            check(!old.contains("RUNNING MARKER"), "no marker, no marker line");
            check(
                    old.contains(
                            "== Exit history (system, our processes, newest first) ==\nUNAVAILABLE: Android 10"),
                    "no history is said");

            // A long session: the facts keep the whole session's summaries, stall reports and
            // errors; a repeated error is folded; over the budget each kind of summary is thinned.
            File session = Files.createTempDirectory("storm-session").toFile();
            try {
                StringBuilder records = new StringBuilder(start("2026-11-18 14:00:00.000", 28662));
                records.append(
                        fact(
                                "2026-11-18 14:00:01.000",
                                28662,
                                "fact.memory",
                                "periodic",
                                "info",
                                "FIRST MEMORY"));
                records.append(
                        fact(
                                "2026-11-18 14:00:02.000",
                                28662,
                                "fact.stall_watchdog",
                                "event",
                                "error",
                                "EARLY STALL"));
                for (int i = 0; i < 1000; ++i)
                    records.append(
                            fact(
                                    "2026-11-18 14:01:" + String.format("%02d", i % 60) + ".000",
                                    28662,
                                    "system",
                                    "event",
                                    "error",
                                    "the same error"));
                int summaries = 0;
                for (; records.length() < 3 * DiagnosticsReport.MAX_DIGEST_BYTES; ++summaries)
                    records.append(
                            fact(
                                    "2026-11-18 14:02:00.000",
                                    28662,
                                    "fact.upscale",
                                    "periodic",
                                    "info",
                                    "summary " + summaries + " of a long session"));
                records.append(
                        fact(
                                "2026-11-18 14:59:00.000",
                                28662,
                                "fact.upscale",
                                "periodic",
                                "info",
                                "summary LAST"));
                records.append(
                        fact(
                                "2026-11-18 14:59:30.000",
                                28662,
                                "fact.upscale",
                                "periodic",
                                "warning",
                                "A SUMMARY'S WARNING"));
                write(new File(session, "facts.log"), records.toString());
                write(new File(session, "system.log"), "TAIL NEWEST\n");
                String digested = new DiagnosticsReport("T").finish(session);
                int factsAt = digested.indexOf("== Engine facts facts.log (latest session)"),
                        tailAt = digested.indexOf("== Engine log system.log (latest session) ==");
                check(factsAt > 0 && factsAt < tailAt, "the facts come before the tail");
                String part = digested.substring(factsAt, tailAt);
                check(part.contains("FIRST MEMORY\n"), "a single summary of its kind is kept");
                check(part.contains("EARLY STALL\n"), "the stall report");
                check(part.contains("A SUMMARY'S WARNING\n"), "a summary's warning is an event");
                check(
                        part.contains(
                                        "the same error  [repeated 999 more times, the last at 2026-11-18 14:01:39.000]")
                                && part.split("the same error", -1).length == 2,
                        "a repeated error folded into its first line");
                check(
                        part.contains("th record of each kind of summary kept")
                                && part.contains("summary 0 of")
                                && part.contains("summary LAST\n")
                                && !part.contains("summary 1 of"),
                        "summaries thinned evenly, first and last kept");
                check(
                        part.length() <= DiagnosticsReport.MAX_DIGEST_BYTES + 1024,
                        "the facts stay within their budget");
                check(digested.contains("TAIL NEWEST\n"), "the tail follows");
            } finally {
                for (File file : session.listFiles()) file.delete();
                session.delete();
            }

            DiagnosticsReport fresh = new DiagnosticsReport("T");
            fresh.logProblem("logcat exited with 1");
            String small = fresh.finish(new File(logs, "absent"));
            check(small.contains("MISSING: "), "a missing log directory is reported");
            check(
                    small.contains("LOGCAT FAILED: logcat exited with 1"),
                    "a logcat failure is reported");
        } finally {
            for (File file : logs.listFiles()) file.delete();
            logs.delete();
        }
    }

    private static void write(File file, String text) throws IOException {
        try (FileOutputStream out = new FileOutputStream(file)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        }
    }
}
