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

TEST_CASE("a load's largest memory: the process's and the GPU's together, said while it runs and half a minute after")
{
    pm::LoadMemory load;
    pm::GpuMemory gpu;
    const auto at = [&](double anon, double textures, double available, bool loading, double now) {
        pm::Memory memory = resident(anon, 5000.0); // file pages do not count
        memory.swap = 10.0;
        memory.available = available;
        gpu.textures = textures;
        return load.Note(memory, gpu, loading, now);
    };
    CHECK(!at(9000, 9000, 1, false, 100)); // before any load
    CHECK(!at(100, 200, 3000, true, 101));
    CHECK(!at(900, 100, 2000, true, 102)); // the peak
    CHECK(!at(100, 800, 2500, true, 103));
    const auto running = at(100, 200, 2500, true, 106);
    REQUIRE(running);
    CHECK_FALSE(running->last);
    CHECK(running->peak.total() == Approx(1010));
    CHECK(running->peak.seconds == Approx(1));
    CHECK(running->least_available == Approx(2000));
    CHECK(at(100, 200, 2500, false, 112)); // every five seconds
    const auto shown = at(100, 1500, 2500, false, 135);
    REQUIRE(shown);
    CHECK_FALSE(shown->last);
    const auto last = at(100, 100, 2500, false, 137);
    REQUIRE(last);
    CHECK(last->last);
    CHECK(last->peak.total() == Approx(1610)); // it grew after the place was shown
    CHECK(!at(9000, 9000, 1, false, 200));

    CHECK(!at(100, 100, 2500, true, 300));
    CHECK(!at(100, 100, 2500, false, 302));
    const auto next = at(50, 50, 2500, true, 303); // another load before the half minute is over
    REQUIRE(next);
    CHECK(next->last);
    CHECK(next->peak.total() == Approx(210));

    gpu.in_process = true; // a driver on the CPU: its textures are among the process's pages
    const auto software = at(500, 400, 2500, true, 309);
    REQUIRE(software);
    CHECK(software->peak.total() == Approx(510));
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
