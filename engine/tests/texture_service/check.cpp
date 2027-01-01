// The production texture Service scheduler (texture/core/service.cpp) under ASan/UBSan with its real worker count and
// queues; only the external codec/cache boundary is replaced by gated work. Every wait is on progress, never on a
// clock: a step that cannot finish (a scheduler deadlock) hangs here and run.py's deadlock guard reports the last
// step printed. The checks therefore pass or fail the same way on an idle machine and on a loaded machine.
#include "texture/core/service.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch.hpp>

using namespace storm::texture;

namespace
{
std::mutex mutex;
std::condition_variable changed;
unsigned gated = 0, permits = 0;
int allowed = -1; // a held job let through by its id
bool release_all = false;
std::vector<int> events;
std::set<uint64_t> stored; // the fake cache's files
size_t result_size = 0;    // what a transcode claims to have made

// What the fixture waits for next: the last line printed names the step when the deadlock guard fires.
void step(const char *what)
{
    std::printf("step: %s\n", what);
    std::fflush(stdout);
}

template <class Predicate> void wait(Predicate predicate)
{
    std::unique_lock lock(mutex);
    changed.wait(lock, predicate);
}

void event(int value)
{
    {
        std::lock_guard lock(mutex);
        events.push_back(value);
    }
    changed.notify_all();
}

void reset()
{
    std::lock_guard lock(mutex);
    gated = permits = 0;
    allowed = -1;
    release_all = false;
    events.clear();
}

std::shared_ptr<Job> transcode(Service &service, int id)
{
    return service.submit({DxtFormat::Bc1, 1, 1, 1, 1}, static_cast<uint64_t>(id), true,
                          std::vector<uint8_t>{static_cast<uint8_t>(id)});
}

void occupy(Service &service)
{
    for (unsigned i = 0; i < Service::worker_count(); ++i)
        CHECK(bool(transcode(service, static_cast<int>(i)))); // initial jobs admitted
    step("all real Service workers occupied");
    wait([] { return gated == Service::worker_count(); });
}

void finish(Service &service)
{
    {
        std::lock_guard lock(mutex);
        release_all = true;
    }
    changed.notify_all();
    service.shutdown();
}

// A cache task that holds the IO worker until released.
struct Blocker
{
    std::mutex mutex;
    std::condition_variable changed;
    bool started = false, leave = false;
    void hold()
    {
        std::unique_lock lock(mutex);
        started = true;
        changed.notify_all();
        changed.wait(lock, [&] { return leave; });
    }
    void await_start()
    {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return started; });
    }
    void release()
    {
        {
            std::lock_guard lock(mutex);
            leave = true;
        }
        changed.notify_all();
    }
};
} // namespace

// Only external work is replaced: the production Service queue, worker count, fairness, generation promotion,
// deduplication, publication and shutdown all execute unchanged.
namespace storm::texture
{
Layout output_layout(const Layout &layout)
{
    return layout;
}
GpuFormat choose_gpu_format(DxtFormat, const uint8_t *, size_t, bool)
{
    return GpuFormat::Bc1;
}
// The key of a payload is its first byte.
KeyBuilder::KeyBuilder(const Layout &, bool) : state_(0)
{
}
void KeyBuilder::add(const uint8_t *data, size_t)
{
    state_ = *data;
}
// A fake cache file holds its key.
std::optional<Blob> read_cache_file(const std::filesystem::path &, uint64_t key, const Layout &)
{
    if (!stored.contains(key))
        return {};
    Blob blob{std::make_unique<uint8_t[]>(1), 1};
    blob.data[0] = static_cast<uint8_t>(key);
    return blob;
}
uint64_t FileSource::bytes() const
{
    return 1;
}
// A fake file is named by the byte it holds; one without a name is gone.
std::vector<uint8_t> FileSource::read() const
{
    if (path.empty())
        return {};
    return {static_cast<uint8_t>(std::stoi(path.string()))};
}
uint64_t scan_cache(const std::filesystem::path &)
{
    return 0;
}
uint64_t evict_cache(const std::filesystem::path &, uint64_t, std::string_view)
{
    return 0;
}
uint64_t write_cache_file(const std::filesystem::path &, uint64_t key, const Layout &, GpuFormat, const Blob &)
{
    std::lock_guard lock(mutex);
    stored.insert(key);
    return 1;
}
Blob transcode_to_ktx(const Layout &, const uint8_t *input, GpuFormat)
{
    if (*input < Service::worker_count())
    {
        std::unique_lock lock(mutex);
        ++gated;
        changed.notify_all();
        const int id = *input;
        changed.wait(lock, [id] { return permits || release_all || allowed == id; });
        if (!release_all && allowed != id)
            --permits;
    }
    else
        event(*input);
    return {nullptr, result_size};
}
} // namespace storm::texture

// The current location's claim on a ticket, read from the service's private state (-fno-access-control).
static bool scope_current(const Service &service, const std::shared_ptr<CacheTask> &ticket)
{
    const uint64_t generation = service.loading_generation_;
    return generation != 0 && ticket && ticket->generation.load() == generation;
}

TEST_CASE("texture_service")
{
    auto &service = Service::instance();

    // Cache IO runs on its own worker: it completes while every CPU worker is held (they are released only by
    // finish()); an IO lane that depended on them would never complete.
    reset();
    service.configure({});
    occupy(service);
    auto io = std::make_shared<CacheTask>();
    service.begin_loading_cache_scope();
    service.promote_cache(io);
    service.post_cache(io, [] { event(100); });
    step("cache IO finishes while every transcode worker is held");
    wait([] { return events.size() == 1; });
    finish(service);

    // What a place is not shown without goes before the queued transcodes, other work after them.
    reset();
    service.configure({});
    occupy(service);
    service.post([] { event(300); });
    CHECK(bool(transcode(service, 200)));
    service.post([] { event(100); }, {}, Service::Order::BeforeTranscodes);
    {
        std::lock_guard lock(mutex);
        permits = 1; // one worker goes on, the order of the three is its own
    }
    changed.notify_all();
    step("one worker takes the urgent task, the transcode and the ordinary task");
    wait([] { return events.size() == 3; });
    CHECK(events == std::vector<int>{100, 200, 300});
    finish(service);

    // The share is asked again before each piece of work: a loading place runs as many as it allows, the played game
    // fewer, and a raised share needs no new workers.
    reset();
    {
        std::atomic<unsigned> share{1}, running{0};
        std::atomic<bool> leave{false};
        Config config;
        config.share = [&] { return share.load(); };
        config.max_workers = 6;
        service.configure(config);
        for (int i = 0; i < 6; ++i)
            service.post([&] {
                ++running;
                changed.notify_all();
                while (!leave)
                    std::this_thread::yield();
            });
        step("a share of one runs one task");
        while (running != 1)
            std::this_thread::yield();
        CHECK(service.workers_.size() == 6);
        {
            std::lock_guard lock(service.mutex_);
            CHECK(service.busy_workers_ == 1);
        }
        share = 6;
        step("a raised share runs them all");
        while (running != 6)
            std::this_thread::yield();
        leave = true;
        service.shutdown();
    }

    // Large textures are decoded a few at a time, whatever the share.
    reset();
    {
        Config config;
        config.share = [] { return 8u; };
        config.max_workers = 8;
        service.configure(config);
        std::lock_guard lock(service.mutex_);
        auto large = std::make_shared<Job>();
        large->layout = {DxtFormat::Bc1, 4096, 4096, 1, 1};
        service.queue_.push_back(large);
        CHECK(service.transcode_fits());
        service.running_transcodes_ = 2;
        service.running_bytes_ = 2 * (64ull << 20);
        CHECK_FALSE(service.transcode_fits());
        large->layout = {DxtFormat::Bc1, 1024, 1024, 1, 1};
        service.running_bytes_ = 64ull << 20;
        CHECK(service.transcode_fits());
        service.queue_.clear();
        service.running_transcodes_ = 0;
        service.running_bytes_ = 0;
    }
    service.shutdown();

    // The disk cache's own size: a tenth of the disk's room, within its bounds, and it does not shrink as it fills.
    CHECK(Service::automatic_limit(0, 0) == 3ull << 30);
    CHECK(Service::automatic_limit(100ull << 30, 0) == 10ull << 30);
    CHECK(Service::automatic_limit(90ull << 30, 10ull << 30) == 10ull << 30);
    CHECK(Service::automatic_limit(4000ull << 30, 0) == 16ull << 30);

    // A texture needed now (TexStore::settle) completes while every worker is held by the scene's transcodes: a
    // queued job runs on the caller, one a worker runs is waited for until that worker finishes it.
    reset();
    service.configure({});
    {
        std::vector<std::shared_ptr<Job>> held;
        for (unsigned i = 0; i < Service::worker_count(); ++i)
            held.push_back(transcode(service, static_cast<int>(i)));
        step("all real Service workers occupied by the scene");
        wait([] { return gated == Service::worker_count(); });
        const int needed = static_cast<int>(Service::worker_count());
        auto job = transcode(service, needed);
        step("a needed job completes on the caller while every worker is held");
        service.complete_now(job);
        CHECK(job->state == Job::Done);
        {
            std::lock_guard lock(mutex);
            CHECK(events == std::vector<int>{needed});
        }
        service.release(job);
        std::atomic<bool> waiting{false};
        int seen = Job::Queued;
        std::thread waiter([&] {
            waiting = true;
            service.complete_now(held[0]);
            seen = held[0]->state.load();
        });
        while (!waiting)
            std::this_thread::yield();
        {
            std::lock_guard lock(mutex);
            allowed = 0;
        }
        changed.notify_all();
        step("a needed job a worker runs is waited for");
        waiter.join();
        CHECK(seen == Job::Done);
        for (auto &h : held)
            service.release(h);
    }
    finish(service);

    // A place's transcodes read their textures from the game's files when their turn comes: all of them are taken at
    // once, holding no texels, and what they made beyond the bound stays in the cache files until it is asked for.
    reset();
    {
        Config config;
        config.directory = "cache";
        service.configure(config);
        occupy(service);
        result_size = 40u << 20;
        const Layout layout{DxtFormat::Bc1, 1, 1, 1, 1};
        const auto file = [](const std::string &name) {
            return std::make_shared<const FileSource>(FileSource{name, {{0, 1}}});
        };
        std::vector<std::shared_ptr<Job>> jobs;
        for (int id = 100; id < 200; ++id)
        {
            jobs.push_back(service.submit(layout, static_cast<uint64_t>(id), true, file(std::to_string(id))));
            REQUIRE(jobs.back());
            CHECK(jobs.back()->input.empty());
        }
        CHECK(service.has_room() == false); // of jobs that hold their texels no more are taken
        service.promote(jobs.back());
        auto gone = service.submit(layout, 201, true, file(""));
        auto changed_file = service.submit(layout, 202, true, file("203"));
        {
            std::lock_guard lock(mutex);
            release_all = true;
        }
        changed.notify_all();
        step("every job of the place is transcoded from its file");
        for (const auto &job : jobs) // by the worker alone: its order is what is checked
            while (job->state != Job::Done)
                std::this_thread::yield();
        service.complete_now(gone);
        service.complete_now(changed_file);
        CHECK(events.front() == 199); // on screen: before the others
        size_t kept = 0;
        for (const auto &job : jobs)
        {
            CHECK(job->state == Job::Done);
            CHECK(job->input.empty());
            kept += job->result != nullptr;
        }
        CHECK(kept == 1); // 40 MB of at most 64
        CHECK(service.result(*jobs[50])->size == (jobs[50]->result ? result_size : 1));
        const auto left = std::ranges::find_if(jobs, [](const auto &job) { return !job->result; });
        CHECK(service.result(**left)->data[0] == (*left)->key);
        stored.erase((*left)->key);
        CHECK(service.result(**left) == nullptr); // its cache file was evicted: the texture asks again
        CHECK((gone->state == Job::Failed && gone->lost));
        CHECK((changed_file->state == Job::Failed && changed_file->lost));
        CHECK(*service.result_bytes_ == 40u << 20);
        for (auto &job : jobs)
            service.release(job);
        CHECK(*service.result_bytes_ == 0);
        result_size = 0;
        service.shutdown();
        stored.clear();
    }

    // IO fairness, capacity and cancellation, independent of occupied CPU transcodes.
    reset();
    service.configure({});
    Blocker blocker;
    CHECK(service.post_cache(std::make_shared<CacheTask>(), [&] { blocker.hold(); })); // IO blocker admitted
    step("IO blocker running");
    blocker.await_start();
    service.begin_loading_cache_scope();
    for (int i = 0; i < 255; ++i)
    {
        auto ticket = std::make_shared<CacheTask>();
        if (i % 3 != 2)
            service.promote_cache(ticket);
        if (i == 3)
        {
            ticket->cancelled = true;
            CHECK(!service.post_cache(ticket, [] { event(999); })); // cancelled ticket rejected
            ticket->cancelled = false;
        }
        CHECK(service.post_cache(ticket, [i] { event(i); })); // capacity admits queued job
        if (i == 3)
            ticket->cancelled = true;
    }
    CHECK(!service.post_cache(std::make_shared<CacheTask>(), [] {})); // queued plus inflight bounded256
    blocker.release();
    step("all IO classes make progress");
    wait([] { return events.size() == 254; });
    {
        std::lock_guard lock(mutex);
        CHECK((events[0] == 0 && events[1] == 1 && events[2] == 2)); // two foreground then ordinary IO fairness
    }
    auto a = std::make_shared<CacheTask>(), b = std::make_shared<CacheTask>();
    CHECK(service.reserve_cache_bytes(a, 256ull << 20) == Service::CacheBytes::Reserved); // exact ready budget reserved
    CHECK(service.reserve_cache_bytes(b, 1) == Service::CacheBytes::Busy); // ready budget provides backpressure
    a->bytes.reset();
    CHECK(service.reserve_cache_bytes(b, 1) == Service::CacheBytes::Reserved); // ready release admits next
    b.reset();
    CHECK(service.reserve_cache_bytes(a, (256ull << 20) + 1) ==
          Service::CacheBytes::TooLarge); // oversized read explicit error
    service.end_loading_cache_scope();
    CHECK(!scope_current(service, io)); // old scene promotion revoked
    service.begin_loading_cache_scope();
    CHECK(!scope_current(service, io)); // replacement cannot revive old ticket
    service.promote_cache(a);
    CHECK(scope_current(service, a)); // new scene claim accepted
    service.shutdown();
    CHECK(!service.post_cache(a, [] {})); // shutdown stops intake

    // Shutdown drops queued jobs and joins one in-flight IO task outside its mutex.
    reset();
    service.configure({});
    Blocker running;
    service.post_cache(std::make_shared<CacheTask>(), [&] {
        running.hold();
        service.post([] { event(998); });
    });
    step("shutdown IO running");
    running.await_start();
    service.post_cache(std::make_shared<CacheTask>(), [] { event(999); });
    std::thread stop([&] { service.shutdown(); });
    step("shutdown begins");
    for (;;)
    {
        {
            std::lock_guard lock(service.mutex_);
            if (service.stopping_)
                break;
        }
        std::this_thread::yield();
    }
    running.release();
    stop.join();
    CHECK(events.empty());           // queued callbacks dropped on shutdown
    CHECK(service.workers_.empty()); // late IO callback must not restart CPU workers during shutdown

    // The game thread promotes a ticket right after posting it (Upscales::prepare_scene) while the IO worker picks its
    // next task: the pick must classify every task exactly once (a selection that scanned twice crashed in
    // cache_worker, about 1 in 4 loads, when a lone task read ordinary to one scan and foreground to the next). Another
    // thread flips the ticket's generation between current and old without pause, so nearly every pick of the lone task
    // races a change: a two-scan selection fails within a few hundred picks, the single pass never.
    reset();
    service.configure({});
    service.begin_loading_cache_scope();
    {
        const uint64_t current = service.loading_generation_.load();
        auto ticket = std::make_shared<CacheTask>();
        std::atomic<bool> flipping{true};
        std::thread flip([&] {
            while (flipping.load(std::memory_order_relaxed))
            {
                ticket->generation.store(current);
                ticket->generation.store(0);
            }
        });
        constexpr long kPicks = 5000;
        std::atomic<long> ran{0};
        step("lone tasks picked while their generation flips");
        for (long i = 0; i < kPicks; ++i)
        {
            while (!service.post_cache(ticket, [&] { ran.fetch_add(1); }))
                std::this_thread::yield();
            while (ran.load() <= i)
                std::this_thread::yield();
        }
        flipping = false;
        flip.join();
    }
    service.shutdown();
    std::puts("PASS actual cache IO isolation, fairness, bounds, generation, promotion race and shutdown");
}
