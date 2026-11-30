// platform/process_memory.hpp: the /proc fields in MB and the resident peaks by kind with their times.
#include "platform/process_memory.hpp"

#include <catch2/catch.hpp>

namespace pm = storm::platform::process_memory;

namespace
{
// /proc/self/status as the kernel writes it (the fields around the ones read, tabs and spaces as there).
constexpr const char *kStatus = "Name:\tengine\n"
                                "VmPeak:\t 9000000 kB\n"
                                "VmHWM:\t 1740800 kB\n"
                                "VmRSS:\t  512000 kB\n"
                                "RssAnon:\t  307200 kB\n"
                                "RssFile:\t  204800 kB\n"
                                "RssShmem:\t    1024 kB\n"
                                "VmSwap:\t       0 kB\n";

pm::Memory resident(double anon_mb, double file_mb)
{
    pm::Memory memory;
    memory.anon = anon_mb;
    memory.file = file_mb;
    return memory;
}
} // namespace

TEST_CASE("fields of a /proc text in MB; a missing one is -1")
{
    double rss = 0, anon = 0, file = 0, swap = 0, peak = 0, missing = 0;
    pm::FieldsMb(kStatus, {{"VmRSS", &rss},
                           {"RssAnon", &anon},
                           {"RssFile", &file},
                           {"VmSwap", &swap},
                           {"VmHWM", &peak},
                           {"MemAvailable", &missing}});
    CHECK(rss == Approx(500.0));
    CHECK(anon == Approx(300.0));
    CHECK(file == Approx(200.0));
    CHECK(swap == 0.0);
    CHECK(peak == Approx(1700.0));
    CHECK(missing == -1.0);
    // "Rss" is not "RssAnon": a key matches the whole field name only.
    double rss_prefix = 0;
    pm::FieldsMb(kStatus, {{"Rss", &rss_prefix}});
    CHECK(rss_prefix == -1.0);
}

TEST_CASE("the peaks of each kind keep their maximum and its time")
{
    const pm::RssPeaks &peaks = pm::Peaks();
    CHECK(peaks.anon_mb == -1.0); // nothing noted yet
    pm::NoteRssPeaks(resident(100, 900), 1.0);
    pm::NoteRssPeaks(resident(1500, 300), 4.5); // the anonymous peak, file pages lower
    pm::NoteRssPeaks(resident(600, 950), 9.0);  // the file peak, later
    pm::NoteRssPeaks(resident(700, 100), 12.0);
    CHECK(peaks.anon_mb == Approx(1500.0));
    CHECK(peaks.anon_at_s == Approx(4.5));
    CHECK(peaks.file_mb == Approx(950.0));
    CHECK(peaks.file_at_s == Approx(9.0));
    // Memory the platform does not give (-1) changes nothing.
    pm::NoteRssPeaks(pm::Memory{}, 20.0);
    CHECK(peaks.anon_mb == Approx(1500.0));
    CHECK(peaks.file_at_s == Approx(9.0));
}

TEST_CASE("this process's memory and the system's")
{
    const pm::Memory memory = pm::ReadMemory();
    CHECK(memory.rss > 0.0);
    CHECK(memory.peak >= memory.rss);
    CHECK(memory.total > memory.rss);
    CHECK(memory.available > 0.0);
}

TEST_CASE("this process's age")
{
    const double seconds = pm::ProcessSeconds();
    CHECK(seconds >= 0.0);
    CHECK(seconds < 600.0); // a check runs for seconds
}

TEST_CASE("a start phase keeps its first mark: memory now and the largest noted up to it")
{
    pm::RssPeaks peaks;
    peaks.anon_mb = 1600.0; // sampled between two phases, gone again at the next
    peaks.file_mb = 100.0;
    pm::StartMemory start;
    start.Mark(pm::StartPhase::TitleBegins, resident(400, 300), 4.0, peaks);
    start.Mark(pm::StartPhase::TitleBegins, resident(900, 900), 6.0, peaks); // a later scene's begin
    const pm::StartMark &mark = start.Marks()[static_cast<size_t>(pm::StartPhase::TitleBegins)];
    CHECK(mark.seconds == Approx(4.0));
    CHECK(mark.anon == Approx(400.0));
    CHECK(mark.file == Approx(300.0));
    CHECK(mark.anon_peak == Approx(1600.0)); // the sampled peak
    CHECK(mark.file_peak == Approx(300.0));  // the mark itself is above what was sampled
    CHECK(start.Marks()[static_cast<size_t>(pm::StartPhase::TitleShown)].seconds < 0.0); // not reached
}
