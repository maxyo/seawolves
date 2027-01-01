#include "service.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <chrono>
#include <string_view>
#include <utility>

#include "platform/system.hpp"

namespace storm::texture
{
namespace
{
constexpr size_t kMaxQueuedJobs = 64;
constexpr size_t kMaxCacheTasks = 256;
constexpr uint64_t kCacheReadyBudget = 256ull << 20;
constexpr uint64_t kCacheReadMaximum = kCacheReadyBudget;
constexpr size_t kMaxQueuedBytes = 96u << 20;
// A transcode holds its texture decoded (4 bytes a texel): the workers of a loading place together stay under this,
// six textures of 2048x2048. Two always run, whatever their size, as they do in the played game.
constexpr uint64_t kMaxRunningBytes = 128ull << 20;
constexpr unsigned kAlwaysRunning = 2;
// Finished transcodes kept in memory until their textures take them; past it they are left in the cache files. While a
// place's models load no texture takes any, and one off the screen may not for minutes.
constexpr uint64_t kMaxResultBytes = 64ull << 20;
constexpr auto kReportInterval = std::chrono::seconds(10);
constexpr uint32_t kEvictEveryWrites = 64;

uint64_t decoded_bytes(const Layout &layout)
{
    uint64_t texels = 0;
    for (uint32_t level = 0; level < layout.levels; ++level)
        texels += uint64_t(layout.level_width(level)) * layout.level_height(level);
    return texels * layout.faces * 4;
}

uint64_t texture_key(const Layout &layout, bool bc, std::span<const std::span<const uint8_t>> levels)
{
    KeyBuilder key(layout, bc);
    for (const std::span<const uint8_t> level : levels)
        key.add(level.data(), level.size());
    return key.key();
}

// The same over a whole payload.
uint64_t payload_key(const Layout &layout, bool bc, std::span<const uint8_t> payload)
{
    KeyBuilder key(layout, bc);
    size_t at = 0;
    for (uint32_t face = 0; face < layout.faces; ++face)
        for (uint32_t level = 0; level < layout.levels; ++level)
        {
            const size_t size = dxt_level_size(layout.format, layout.level_width(level), layout.level_height(level));
            key.add(payload.data() + at, size);
            at += size;
        }
    return key.key();
}

} // namespace

Service &Service::instance()
{
    static Service service;
    return service;
}

Service::~Service()
{
    shutdown();
}

void Service::configure(const Config &config)
{
    shutdown();
    std::lock_guard lock(mutex_);
    config_ = config;
    stopping_ = false;
    evict_requested_ = true;
    cache_limit_ = UINT64_MAX;
    empty_logged_ = false;
}

void Service::shutdown()
{
    std::deque<Task> dropped, dropped_urgent;
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        loading_generation_ = 0;
        foreground_streak_ = 0;
        for (auto &job : queue_)
            job->state = Job::Failed;
        queue_.clear();
        dropped.swap(tasks_);
        dropped_urgent.swap(urgent_tasks_);
        for (auto &task : cache_tasks_)
            task.cache->cancelled = true;
        cache_tasks_.clear();
        queued_bytes_ = 0;
    }
    wake_.notify_all();
    for (std::deque<Task> *tasks : {&dropped_urgent, &dropped})
        for (Task &task : *tasks)
            if (task.dropped)
                task.dropped();
    for (std::thread &thread : workers_)
        thread.join();
    workers_.clear();
    if (cache_worker_.joinable())
        cache_worker_.join();
    if (hits_ + misses_ > 0)
        report("shutdown");
    hits_ = misses_ = transcoded_ = 0;
    encoded_pixels_ = encode_nanoseconds_ = 0;
    reported_transcoded_ = UINT64_MAX;
}

std::optional<Blob> Service::lookup(uint64_t key, const Layout &layout)
{
    std::optional<Blob> blob;
    if (!config_.directory.empty())
        blob = read_cache_file(config_.directory, key, output_layout(layout));
    ++(blob ? hits_ : misses_);
    return blob;
}

void Lookahead::settle()
{
    int expected = Queued;
    if (!state.compare_exchange_strong(expected, Dropped) && expected == Running)
        state.wait(Running);
}

void Lookahead::run()
{
    int expected = Queued;
    if (!state.compare_exchange_strong(expected, Running))
        return;
    work();
    state = Done;
    state.notify_all();
}

void Lookahead::finish()
{
    run();
    state.wait(Running);
}

std::optional<Blob> Service::lookup(const Layout &layout, bool bc, std::span<const std::span<const uint8_t>> levels,
                                    std::shared_ptr<Lookahead> &ahead, uint64_t &key)
{
    const std::shared_ptr<Lookahead> found = std::move(ahead);
    if (found)
        found->settle();
    if (found && found->state == Lookahead::Done && found->layout == layout && found->bc == bc)
    {
        key = found->key;
        ++(found->blob ? hits_ : misses_);
        return std::exchange(found->blob, std::nullopt);
    }
    key = texture_key(layout, bc, levels);
    return lookup(key, layout);
}

std::shared_ptr<Lookahead> Service::look_ahead(const Layout &layout, bool bc,
                                               std::vector<std::span<const uint8_t>> levels, bool key_only)
{
    if (config_.directory.empty())
        return nullptr;
    auto ahead = std::make_shared<Lookahead>();
    ahead->layout = layout;
    ahead->bc = bc;
    ahead->levels = std::move(levels);
    ahead->key_only = key_only;
    ahead->work = [found = ahead.get(), directory = config_.directory] {
        found->key = texture_key(found->layout, found->bc, found->levels);
        if (!found->key_only)
            found->blob = read_cache_file(directory, found->key, output_layout(found->layout));
    };
    post([ahead] { ahead->run(); }, [ahead] { ahead->settle(); }, Order::BeforeTranscodes);
    return ahead;
}

bool Service::has_room() const
{
    std::lock_guard lock(mutex_);
    return queue_.size() < kMaxQueuedJobs && queued_bytes_ < kMaxQueuedBytes;
}

std::shared_ptr<Job> Service::in_flight(uint64_t key)
{
    if (auto it = in_flight_.find(key); it != in_flight_.end())
        if (auto job = it->second.lock(); job && !job->cancelled)
        {
            ++job->holders; // the same contents are already being transcoded
            return job;
        }
    return nullptr;
}

std::shared_ptr<Job> Service::submit(const Layout &layout, uint64_t key, bool bc, std::vector<uint8_t> input, bool now)
{
    std::unique_lock lock(mutex_);
    if (stopping_)
        return nullptr;
    if (auto job = in_flight(key))
        return job;
    if (!now && (queue_.size() >= kMaxQueuedJobs || queued_bytes_ >= kMaxQueuedBytes))
        return nullptr;
    auto job = std::make_shared<Job>();
    job->layout = layout;
    job->key = key;
    job->bc = bc;
    job->input = std::move(input);
    return enqueue(lock, std::move(job));
}

std::shared_ptr<Job> Service::submit(const Layout &layout, uint64_t key, bool bc,
                                     std::shared_ptr<const FileSource> file)
{
    std::unique_lock lock(mutex_);
    if (stopping_)
        return nullptr;
    if (auto job = in_flight(key))
        return job;
    auto job = std::make_shared<Job>();
    job->layout = layout;
    job->key = key;
    job->bc = bc;
    job->file = std::move(file);
    return enqueue(lock, std::move(job));
}

std::shared_ptr<Job> Service::enqueue(std::unique_lock<std::mutex> &lock, std::shared_ptr<Job> job)
{
    job->holders = 1;
    queued_bytes_ += job->input.size();
    queue_.push_back(job);
    in_flight_[job->key] = job;
    if (workers_.empty())
        start_workers();
    lock.unlock();
    wake_.notify_all();
    return job;
}

void Service::promote(const std::shared_ptr<Job> &job)
{
    std::lock_guard lock(mutex_);
    if (const auto it = std::find(queue_.begin(), queue_.end(), job); it != queue_.end())
        std::rotate(queue_.begin(), it, it + 1);
}

std::shared_ptr<const Blob> Service::result(const Job &job) const
{
    if (job.result)
        return job.result;
    auto blob = read_cache_file(config_.directory, job.key, output_layout(job.layout));
    return blob ? std::make_shared<const Blob>(std::move(*blob)) : nullptr;
}

void Service::post(std::function<void()> task, std::function<void()> dropped, Order order)
{
    {
        std::unique_lock lock(mutex_);
        if (stopping_)
        {
            lock.unlock();
            if (dropped)
                dropped();
            return;
        }
        (order == Order::BeforeTranscodes ? urgent_tasks_ : tasks_)
            .push_back({std::move(task), {}, std::move(dropped)});
        if (workers_.empty())
            start_workers();
    }
    wake_.notify_all();
}

bool Service::post_cache(std::shared_ptr<CacheTask> ticket, std::function<void()> task)
{
    {
        std::lock_guard lock(mutex_);
        if (stopping_ || !ticket || ticket->cancelled || cache_tasks_.size() + cache_running_ >= kMaxCacheTasks)
            return false;
        cache_tasks_.push_back({std::move(task), std::move(ticket), {}});
        if (!cache_worker_.joinable())
            cache_worker_ = std::thread(&Service::cache_worker, this);
    }
    wake_.notify_all();
    return true;
}

Service::CacheBytes Service::reserve_cache_bytes(const std::shared_ptr<CacheTask> &ticket, uint64_t bytes)
{
    if (bytes > kCacheReadMaximum)
        return CacheBytes::TooLarge;
    if (!ticket || ticket->cancelled)
        return CacheBytes::Busy;
    auto token = std::make_unique<uint64_t>(bytes);
    auto counter = cache_ready_bytes_;
    uint64_t used = counter->load();
    for (;;)
    {
        const uint64_t limit = kCacheReadyBudget;
        if (used > limit - bytes)
            return CacheBytes::Busy;
        if (counter->compare_exchange_weak(used, used + bytes))
            break;
    }
    ticket->bytes = std::shared_ptr<void>(token.release(), [counter](void *p) {
        auto n = static_cast<uint64_t *>(p);
        counter->fetch_sub(*n);
        delete n;
    });
    return CacheBytes::Reserved;
}

void Service::cache_worker()
{
    storm::platform::system::LowerThreadPriority();
    std::unique_lock lock(mutex_);
    while (!stopping_)
    {
        if (cache_tasks_.empty())
        {
            wake_.wait(lock, [&] { return stopping_ || !cache_tasks_.empty(); });
            continue;
        }
        // promote_cache changes a ticket's generation from the game thread without mutex_, so every task is
        // classified exactly once: separate scans could see a task ordinary, then foreground, and pick end().
        const uint64_t generation = loading_generation_;
        const auto end = cache_tasks_.end();
        auto urgent = end, ordinary = end;
        for (auto it = cache_tasks_.begin(); it != end && (urgent == end || ordinary == end); ++it)
        {
            auto &first = generation && it->cache->generation.load() == generation ? urgent : ordinary;
            if (first == end)
                first = it;
        }
        const bool take_urgent = urgent != end && (foreground_streak_ < 2 || ordinary == end);
        const auto chosen = take_urgent ? urgent : ordinary;
        foreground_streak_ = take_urgent ? foreground_streak_ + 1 : 0;
        Task task = std::move(*chosen);
        cache_tasks_.erase(chosen);
        ++cache_running_;
        lock.unlock();
        if (!task.cache->cancelled)
            task.work();
        lock.lock();
        --cache_running_;
    }
}

void Service::promote_cache(const std::shared_ptr<CacheTask> &ticket)
{
    if (ticket)
        ticket->generation = loading_generation_.load();
}

void Service::begin_loading_cache_scope()
{
    loading_generation_ = ++next_loading_generation_;
}

void Service::end_loading_cache_scope()
{
    loading_generation_ = 0;
}

void Service::complete_now(const std::shared_ptr<Job> &job)
{
    std::unique_lock lock(mutex_);
    if (const auto it = std::find(queue_.begin(), queue_.end(), job); it != queue_.end())
    {
        queue_.erase(it);
        queued_bytes_ -= job->input.size();
        ++running_;
        lock.unlock();
        run(*job);
        lock.lock();
        --running_;
        finished(job);
        return;
    }
    done_.wait(lock, [&] {
        const int state = job->state.load();
        return state == Job::Done || state == Job::Failed;
    });
}

void Service::run(Job &job)
{
    if (job.cancelled)
    {
        job.state = Job::Failed;
        return;
    }
    job.state = Job::Running;
    if (job.file)
    {
        job.input = job.file->read();
        job.lost = job.input.empty();
        if (!job.lost && payload_key(job.layout, job.bc, job.input) != job.key)
        {
            render::Log().error("texture {}: its file changed while the game ran", job.file->path.string());
            job.lost = true;
        }
        if (job.lost)
        {
            std::vector<uint8_t>().swap(job.input);
            job.state = Job::Failed;
            return;
        }
    }
    job.format = choose_gpu_format(job.layout.format, job.input.data(), job.input.size(), job.bc);
    const auto start = std::chrono::steady_clock::now();
    Blob blob = transcode_to_ktx(job.layout, job.input.data(), job.format);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    uint64_t pixels = 0;
    const Layout out = output_layout(job.layout);
    for (uint32_t level = 0; level < out.levels; ++level)
        pixels += uint64_t(out.level_width(level)) * out.level_height(level);
    encoded_pixels_ += pixels * job.layout.faces;
    encode_nanoseconds_ += std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
    bool stored = false;
    if (!config_.directory.empty())
        if (const uint64_t written = write_cache_file(config_.directory, job.key, out, job.format, blob))
        {
            stored = true;
            cache_bytes_ += written;
            if (++writes_ % kEvictEveryWrites == 0 || cache_bytes_ > cache_limit_)
                evict_requested_ = true;
        }
    std::vector<uint8_t>().swap(job.input);
    // A job without a file cannot be made again if its cache file goes: its result stays.
    const uint64_t size = blob.size;
    if (!stored || !job.file || *result_bytes_ + size <= kMaxResultBytes)
    {
        *result_bytes_ += size;
        job.result =
            std::shared_ptr<const Blob>(new Blob(std::move(blob)), [size, held = result_bytes_](const Blob *b) {
                *held -= size;
                delete b;
            });
    }
    ++transcoded_;
    job.state = Job::Done;
}

void Service::finished(const std::shared_ptr<Job> &job)
{
    if (auto it = in_flight_.find(job->key); it != in_flight_.end() && it->second.lock() == job)
        in_flight_.erase(it);
    done_.notify_all();
}

void Service::release(std::shared_ptr<Job> &job)
{
    if (!job)
        return;
    {
        std::lock_guard lock(mutex_); // submit must not hand out a job that is being cancelled
        if (--job->holders == 0)
            job->cancelled = true;
    }
    job.reset();
}

unsigned Service::worker_count()
{
    return std::clamp(std::max(1u, std::thread::hardware_concurrency()) / 4, 1u, 2u);
}

uint64_t Service::automatic_limit(uint64_t available, uint64_t used)
{
    return std::clamp<uint64_t>((available + used) / 10, 3ull << 30, 16ull << 30);
}

void Service::start_workers()
{
    const unsigned count = config_.max_workers ? config_.max_workers : worker_count();
    for (unsigned i = 0; i < count; ++i)
        workers_.emplace_back(&Service::worker, this, i);
}

bool Service::transcode_fits() const
{
    return running_transcodes_ < kAlwaysRunning ||
           running_bytes_ + decoded_bytes(queue_.front()->layout) <= kMaxRunningBytes;
}

void Service::worker(unsigned index)
{
    storm::platform::system::LowerThreadPriority();
    auto last_report = std::chrono::steady_clock::now();
    std::unique_lock lock(mutex_);
    while (!stopping_)
    {
        if (index == 0 && evict_requested_ && !config_.directory.empty())
        {
            evict_requested_ = false;
            const auto directory = config_.directory;
            uint64_t max_bytes = config_.max_bytes;
            lock.unlock();
            uint64_t total = scan_cache(directory);
            if (!max_bytes)
            {
                std::error_code error;
                std::filesystem::path disk = directory; // made by the first file written into it
                while (!std::filesystem::exists(disk, error) && disk.has_relative_path())
                    disk = disk.parent_path();
                const auto space = std::filesystem::space(disk.empty() ? std::filesystem::path(".") : disk, error);
                if (error)
                    render::Log().warn("texture cache: the free space of {} is unknown ({}): kept at its smallest size",
                                       directory.string(), error.message());
                max_bytes = automatic_limit(error ? 0 : space.available, total);
            }
            if (cache_limit_ == UINT64_MAX)
                render::Log().info("texture cache: {:.1f} MiB on disk, at most {:.1f} MiB", total / 1048576.0,
                                   max_bytes / 1048576.0);
            cache_limit_ = max_bytes;
            // The Android app cache is emptied by the system at any time (low storage, «Очистить кэш»): whatever is
            // missing is made again on use; said once each time it is found empty.
            if (total == 0 && !empty_logged_)
                render::Log().info("texture cache: {} is empty (first start, or the system cleared the cache): "
                                   "textures and baked maps are made again",
                                   directory.string());
            empty_logged_ = total == 0;
            if (total > max_bytes)
                total = evict_cache(directory, max_bytes / 10 * 9, kCacheExtension);
            cache_bytes_ = total;
            lock.lock();
            continue;
        }
        const bool admitted = busy_workers_ < (config_.share ? config_.share() : worker_count());
        std::deque<Task> *const tasks = !urgent_tasks_.empty()              ? &urgent_tasks_
                                        : queue_.empty() && !tasks_.empty() ? &tasks_
                                                                            : nullptr;
        if (admitted && tasks)
        {
            auto task = std::move(tasks->front());
            tasks->pop_front();
            ++running_;
            ++busy_workers_;
            lock.unlock();
            task.work();
            lock.lock();
            --busy_workers_;
            --running_;
            wake_.notify_all(); // a worker kept back by the share
            continue;
        }
        if (!admitted || queue_.empty() || !transcode_fits())
        {
            wake_.wait_for(lock, std::chrono::seconds(1));
            if (index == 0 && std::chrono::steady_clock::now() - last_report >= kReportInterval)
            {
                last_report = std::chrono::steady_clock::now();
                lock.unlock();
                report("progress");
                lock.lock();
            }
            continue;
        }
        std::shared_ptr<Job> job = std::move(queue_.front());
        queue_.pop_front();
        queued_bytes_ -= job->input.size();
        const uint64_t bytes = decoded_bytes(job->layout);
        running_bytes_ += bytes;
        ++running_transcodes_;
        ++running_;
        ++busy_workers_;
        lock.unlock();

        run(*job);

        if (index == 0 && std::chrono::steady_clock::now() - last_report >= kReportInterval)
        {
            last_report = std::chrono::steady_clock::now();
            report("progress");
        }
        lock.lock();
        --busy_workers_;
        --running_;
        --running_transcodes_;
        running_bytes_ -= bytes;
        finished(job);
        wake_.notify_all(); // a worker kept back by the share or by the decoded bytes
    }
}

void Service::report(const char *when)
{
    size_t queued;
    {
        std::lock_guard lock(mutex_);
        queued = queue_.size();
    }
    const uint64_t transcoded = transcoded_;
    // progress lines only while something is happening
    if (std::string_view(when) == "progress" && queued == 0 && running_ == 0 && transcoded == reported_transcoded_)
        return;
    reported_transcoded_ = transcoded;
    const double seconds = encode_nanoseconds_ / 1e9;
    render::Log().info("texture cache ({}): hits {}, misses {}, transcoded {}, {:.1f} MP/s per worker, cache {:.1f} "
                       "MiB, queue {}, fallback textures {:.1f} MiB",
                       when, hits_.load(), misses_.load(), transcoded,
                       seconds > 0 ? encoded_pixels_ / 1e6 / seconds : 0.0, cache_bytes_ / 1048576.0, queued + running_,
                       fallback_bytes_ / 1048576.0);
}

} // namespace storm::texture
