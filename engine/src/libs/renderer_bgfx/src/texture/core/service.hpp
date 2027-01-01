// Background transcode service for DXT textures (their mip chains rebuilt, mips.hpp; encoded as ETC2 or BC,
// cache.hpp): cache lookups (main thread, or ahead of it on the cache's), a small
// low-priority worker pool, cache writes/eviction and the summary log line.
// No bgfx calls happen here; the shim swaps textures on its own thread.
#pragma once

#include "cache.hpp"
#include "texture_file.hpp"

#include <atomic>
#include <condition_variable>
#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace storm::texture
{

enum class Mode : uint8_t
{
    Auto, // BC if the GPU has it, else ETC2 if available, else let bgfx decode
    Bc,   // always upload DXT as is
    Etc2, // transcode whenever the GPU supports ETC2
    Rgba, // decode DXT to RGBA8 in the shim
};

struct Config
{
    Mode mode = Mode::Auto;
    std::filesystem::path directory; // empty: no disk cache (transcode only)
    uint64_t max_bytes = 0;          // LRU eviction above this total; 0: automatic_limit() of the cache's disk
    // How many pieces of work may run at once now, asked again before each (a loading picture allows more than the
    // played game), and the most it ever answers. Unset: worker_count().
    std::function<unsigned()> share;
    unsigned max_workers = 0;
};

struct Job
{
    enum State : int
    {
        Queued,
        Running,
        Done,
        Failed,
    };
    Layout layout;
    uint64_t key = 0;
    bool bc = false;                        // the BC tier (else ETC2)
    GpuFormat format = GpuFormat::Etc2Rgb8; // of the result, chosen from the payload; set before state becomes Done
    std::vector<uint8_t> input;             // D3D payload, released once encoded
    std::shared_ptr<const FileSource> file; // instead of `input`: read by the worker that transcodes it
    bool lost = false;                      // Failed: `file` cannot be read, or holds other texels than it did
    // Set before state becomes Done; null: the cache file has it (Service::result).
    std::shared_ptr<const Blob> result;
    std::atomic<int> state{Queued};
    // Set by the service only, when the last holder releases the job (see Service::release); a
    // deduplicated job is shared by every texture with the same contents.
    std::atomic<bool> cancelled{false};
    std::atomic<int> holders{0};
};

// A queued cache operation can be claimed by the current location after it was posted.
// Workers order the tasks by this generation alone; they read nothing else of the renderer.
struct CacheTask
{
    std::atomic<uint64_t> generation{0};
    std::atomic<bool> cancelled{false};
    std::shared_ptr<void> bytes; // read/ready payload reservation; released after consumer upload/discard
};

// The cache file of a texture that will be drawn soon, looked for by a worker (Service::look_ahead).
struct Lookahead
{
    enum State : int
    {
        Queued,
        Running,
        Done,
        Dropped,
    };
    Layout layout;
    bool bc = false;
    std::vector<std::span<const uint8_t>> levels; // the texture's own memory: unchanged until settled()
    bool key_only = false;                        // `blob` stays empty: the texture reads the file when it is drawn
    std::function<void()> work;                   // sets the results below
    std::atomic<int> state{Queued};
    // Once Done:
    uint64_t key = 0;
    std::optional<Blob> blob;

    // Main thread. No thread reads the texture's memory any more: a lookup not begun yet is dropped, one under way
    // is waited for.
    void settle();
    // Makes it Done now: one not begun yet is looked up on the calling thread.
    void finish();
    // Runs `work` unless another thread has begun it or it was dropped.
    void run();
};

class Service
{
  public:
    static Service &instance();
    ~Service();

    void configure(const Config &config);
    Mode mode() const
    {
        return config_.mode;
    }
    // Joins the workers and logs the final summary. Safe to call repeatedly.
    void shutdown();

    // Main thread. Counts a hit or a miss.
    std::optional<Blob> lookup(uint64_t key, const Layout &layout);
    // Main thread. The same for a texture's levels: its key and its cache file, which `ahead` (may be null, is reset)
    // found if it looked for the same thing and is done; counts a hit or a miss.
    std::optional<Blob> lookup(const Layout &layout, bool bc, std::span<const std::span<const uint8_t>> levels,
                               std::shared_ptr<Lookahead> &ahead, uint64_t &key);
    // Main thread. Begins that lookup on the workers, before their transcodes: a loading place asks for hundreds at
    // once. Null where there is no cache.
    std::shared_ptr<Lookahead> look_ahead(const Layout &layout, bool bc, std::vector<std::span<const uint8_t>> levels,
                                          bool key_only = false);
    // Main thread. Returns nullptr when the queue is full (try again later), unless `now`: the caller completes the
    // job at once (complete_now), so it is not held back by the queue's bounds.
    // Returns a job the caller holds until it calls release(); identical contents share one job.
    std::shared_ptr<Job> submit(const Layout &layout, uint64_t key, bool bc, std::vector<uint8_t> input,
                                bool now = false);
    // Main thread. The same for a texture whose payload its file still holds: the job holds no texels while it waits,
    // so the queue takes it whatever its length.
    std::shared_ptr<Job> submit(const Layout &layout, uint64_t key, bool bc, std::shared_ptr<const FileSource> file);
    // Main thread. A queued job goes before the others: its texture is on screen.
    void promote(const std::shared_ptr<Job> &job);
    // Main thread. The result of a Done job; null when the cache file it was left in is gone.
    std::shared_ptr<const Blob> result(const Job &job) const;
    // A holder that needs the result now: returns once `job` is Done or Failed. A job still queued is taken out of
    // the queue and transcoded on the calling thread instead of waiting behind a scene's queue; one a worker runs
    // already is waited for.
    void complete_now(const std::shared_ptr<Job> &job);
    // Drops the caller's hold and resets `job`; the job is cancelled when no holder is left.
    void release(std::shared_ptr<Job> &job);
    bool has_room() const;
    enum class Order
    {
        BeforeTranscodes, // a place is not shown without it (layer_arrays.cpp)
        AfterTranscodes
    };
    // Main thread. Other CPU work for the workers. Dropped unrun when the service stops or is
    // configured again; `dropped` then runs instead, on the thread that drops it, so that a caller waiting for the
    // task learns it will not come. (The ray bakes have a thread of their own: fx::PostBake.)
    void post(std::function<void()> task, std::function<void()> dropped = {}, Order order = Order::AfterTranscodes);
    // One bounded IO lane, independent of CPU transcodes. False: caller must retry.
    bool post_cache(std::shared_ptr<CacheTask> ticket, std::function<void()> task);
    enum class CacheBytes
    {
        Reserved,
        Busy,
        TooLarge
    };
    // `bytes`: the file's checked size.
    CacheBytes reserve_cache_bytes(const std::shared_ptr<CacheTask> &ticket, uint64_t bytes);
    void promote_cache(const std::shared_ptr<CacheTask> &ticket);
    // Game thread lifecycle: beginning/replacing/cancelling/revealing a scene revokes old priority.
    void begin_loading_cache_scope();
    void end_loading_cache_scope();
    // The on-disk cache directory (empty: no disk cache). Fixed between configure() calls.
    const std::filesystem::path &cache_directory() const
    {
        return config_.directory;
    }
    // The disk cache's size when the configuration names none: a tenth of what the disk could give it (`available`
    // plus the cache's own `used`), from 3 to 16 GiB. Caribbean Legend has 31 GiB of textures and a town takes over
    // 1 GiB of the cache: 3 GiB keep two or three towns, and every further one was made again on each visit.
    static uint64_t automatic_limit(uint64_t available, uint64_t used);
    // Bytes of temporary (pre-ETC2) textures alive on the GPU.
    void add_fallback_bytes(int64_t delta)
    {
        fallback_bytes_ += delta;
    }
    int64_t fallback_bytes() const
    {
        return fallback_bytes_;
    }
    // Pieces of work at once when the configuration has no share of its own (a quarter of the cores, one or two).
    static unsigned worker_count();

  private:
    std::shared_ptr<Job> enqueue(std::unique_lock<std::mutex> &lock, std::shared_ptr<Job> job);
    std::shared_ptr<Job> in_flight(uint64_t key); // under mutex_; held for the caller
    void start_workers();
    void worker(unsigned index);
    // Under mutex_: whether the queue's first transcode may start beside the running ones (kMaxRunningBytes).
    bool transcode_fits() const;
    // Transcodes a job taken out of the queue (running_ counted by the caller); under no lock.
    void run(Job &job);
    // Under mutex_: a job run by run() leaves the in-flight table and its waiters are woken.
    void finished(const std::shared_ptr<Job> &job);
    void cache_worker();
    void report(const char *when);

    Config config_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable done_; // a job became Done or Failed (complete_now)
    std::deque<std::shared_ptr<Job>> queue_;
    struct Task
    {
        std::function<void()> work;
        std::shared_ptr<CacheTask> cache;
        std::function<void()> dropped; // post(): run instead of `work` when the task is dropped
    };
    std::deque<Task> urgent_tasks_; // Order::BeforeTranscodes
    std::deque<Task> tasks_;
    std::deque<Task> cache_tasks_;
    std::thread cache_worker_;
    size_t cache_running_ = 0;
    std::shared_ptr<std::atomic<uint64_t>> cache_ready_bytes_ = std::make_shared<std::atomic<uint64_t>>(0);
    std::atomic<uint64_t> loading_generation_{0};
    uint64_t next_loading_generation_ = 0; // game thread only
    unsigned foreground_streak_ = 0;       // under mutex_; fairness across all workers
    std::unordered_map<uint64_t, std::weak_ptr<Job>> in_flight_;
    size_t queued_bytes_ = 0;
    unsigned busy_workers_ = 0;       // workers at a piece of work now
    unsigned running_transcodes_ = 0; // of them, those at a transcode
    uint64_t running_bytes_ = 0;      // the texels those hold decoded
    std::vector<std::thread> workers_;
    bool stopping_ = false;
    std::atomic<bool> evict_requested_{true}; // set by transcodes outside mutex_
    bool empty_logged_ = false;               // the cache directory was found empty or gone (worker 0 only)

    std::atomic<uint64_t> hits_{0}, misses_{0}, transcoded_{0};
    std::atomic<uint64_t> encoded_pixels_{0}, encode_nanoseconds_{0};
    std::atomic<uint64_t> cache_bytes_{0};
    std::atomic<uint64_t> cache_limit_{UINT64_MAX}; // known after the first scan, which configure() asks for
    std::atomic<uint32_t> writes_{0};
    std::atomic<int64_t> fallback_bytes_{0};
    // Results made and not taken yet (Job::result).
    std::shared_ptr<std::atomic<uint64_t>> result_bytes_ = std::make_shared<std::atomic<uint64_t>>(0);
    std::atomic<int> running_{0};
    uint64_t reported_transcoded_ = UINT64_MAX;
};

} // namespace storm::texture
