#include "service_backend.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <thread>
#include <limits>
#include <utility>
namespace storm_audio
{
namespace
{
float nonnegative(float x)
{
    return std::isfinite(x) ? std::max(0.0f, x) : 0.0f;
}
float seconds(float x)
{
    return std::min(nonnegative(x), 60.0f);
}
const ma_uint32 decodeFlags = MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_DECODE;
// -60 dB. A quieter voice is not mixed and takes no place: it passes in time, as one over the budget does. One that
// sounds goes on down to half of it, so that a level at the boundary does not start and stop it.
constexpr float kInaudible = 1e-3f;
// A stream gives its place only to a voice this many times louder: reopening its file costs the worker tens of
// milliseconds, and the sounds of a broadside would take the place of a ship's loop and return it at every shot.
constexpr float kStreamKeeps = 4;
} // namespace
PcmStream::PcmStream(Backend &backend, ma_sound_group *group, unsigned capacityFrames) : backend(backend)
{
    check(ma_pcm_rb_init(ma_format_f32, 2, std::max(capacityFrames, 1024u), nullptr, nullptr, &ring));
    // onRead, onSeek, onGetDataFormat, onGetCursor, onGetLength, onSetLooping, flags
    static const ma_data_source_vtable vtable{&PcmStream::read, nullptr, &PcmStream::format, nullptr, nullptr,
                                              nullptr,          0};
    auto config = ma_data_source_config_init();
    config.vtable = &vtable;
    source.owner = this;
    ma_result result = ma_data_source_init(&config, &source.base);
    if (result == MA_SUCCESS)
    {
        result = ma_sound_init_from_data_source(&backend.engine, &source.base, MA_SOUND_FLAG_NO_SPATIALIZATION, group,
                                                &sound);
        if (result != MA_SUCCESS)
            ma_data_source_uninit(&source.base);
    }
    if (result == MA_SUCCESS && (result = ma_sound_start(&sound)) != MA_SUCCESS)
    {
        ma_sound_uninit(&sound);
        ma_data_source_uninit(&source.base);
    }
    if (result != MA_SUCCESS)
    {
        ma_pcm_rb_uninit(&ring);
        check(result);
    }
}
PcmStream::~PcmStream()
{
    ma_sound_uninit(&sound);
    ma_data_source_uninit(&source.base);
    ma_pcm_rb_uninit(&ring);
}
unsigned PcmStream::write(const float *pcm, unsigned frames)
{
    unsigned done = 0;
    while (done < frames)
    { // two passes at most: up to the end of the ring, then from its start
        ma_uint32 count = frames - done;
        void *target = nullptr;
        if (ma_pcm_rb_acquire_write(&ring, &count, &target) != MA_SUCCESS || !count)
            break;
        std::copy_n(pcm + size_t(done) * 2, size_t(count) * 2, static_cast<float *>(target));
        check(ma_pcm_rb_commit_write(&ring, count));
        done += count;
    }
    return done;
}
ma_result PcmStream::read(ma_data_source *source, void *out, ma_uint64 frames, ma_uint64 *read)
{
    auto *self = reinterpret_cast<Source *>(source)->owner;
    auto *pcm = static_cast<float *>(out);
    ma_uint64 done = 0;
    while (done < frames)
    {
        ma_uint32 count = ma_uint32(std::min<ma_uint64>(frames - done, 0xFFFFFFFFu));
        void *data = nullptr;
        if (ma_pcm_rb_acquire_read(&self->ring, &count, &data) != MA_SUCCESS || !count)
            break;
        std::copy_n(static_cast<const float *>(data), size_t(count) * 2, pcm + done * 2);
        ma_pcm_rb_commit_read(&self->ring, count);
        done += count;
    }
    self->consumed.fetch_add(done, std::memory_order_release);
    // Underrun: silence, and the sound keeps running (a short read would end it).
    std::fill(pcm + done * 2, pcm + frames * 2, 0.0f);
    *read = frames;
    return MA_SUCCESS;
}
ma_result PcmStream::format(ma_data_source *, ma_format *format, ma_uint32 *channels, ma_uint32 *rate, ma_channel *map,
                            size_t mapCapacity)
{
    *format = ma_format_f32;
    *channels = 2;
    *rate = 48000;
    if (map)
        ma_channel_map_init_standard(ma_standard_channel_map_default, map, mapCapacity, 2);
    return MA_SUCCESS;
}
uint64_t PcmStream::played()
{
    if (paused || !backend.stopped())
        unheardSince.reset();
    else
    {
        const auto now = std::chrono::steady_clock::now();
        const auto since = unheardSince.value_or(now);
        const auto frames = uint64_t(std::chrono::duration<double>(now - since).count() * 48000);
        // The stopped device reads nothing: this thread is the ring's only reader.
        skip(frames);
        unheardSince = since + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                   std::chrono::duration<double>(double(frames) / 48000));
    }
    return consumed.load(std::memory_order_acquire);
}
void PcmStream::skip(uint64_t frames)
{
    while (frames)
    {
        ma_uint32 count = ma_uint32(std::min<uint64_t>(frames, 0xFFFFFFFFu));
        void *data = nullptr;
        if (ma_pcm_rb_acquire_read(&ring, &count, &data) != MA_SUCCESS || !count)
            break;
        check(ma_pcm_rb_commit_read(&ring, count));
        consumed.fetch_add(count, std::memory_order_release);
        frames -= count;
    }
}
void PcmStream::pause(bool pause)
{
    check(pause ? ma_sound_stop(&sound) : ma_sound_start(&sound));
    paused = pause;
    unheardSince.reset();
}
void PcmStream::volume(float gain)
{
    ma_sound_set_volume(&sound, std::clamp(nonnegative(gain), 0.0f, 1.0f));
}
std::unique_ptr<PcmStream> Mixer::stream(unsigned capacityFrames)
{
    return std::make_unique<PcmStream>(backend, &master, capacityFrames);
}
Mixer::Mixer(bool off, unsigned limit, Limits policy)
    : backend(off), budget(std::clamp(limit, 2u, capacity)), offline(off), limits(policy)
{
    check(ma_sound_group_init(&backend.engine, 0, nullptr, &master));
    lastFrame = ma_engine_get_time_in_pcm_frames(&backend.engine);
    // Storm/FMOD default uses left-handed coordinates. Reflect Z consistently.
    ma_engine_listener_set_direction(&backend.engine, 0, 0, 0, -1);
    asyncDecode = limits.asyncDecode < 0 ? !offline : limits.asyncDecode != 0;
    if (asyncDecode)
    {
        try
        {
            worker = std::thread([this] { workLoop(); });
        }
        catch (...)
        {
            ma_sound_group_uninit(&master);
            throw;
        }
    }
}
Mixer::~Mixer()
{
    if (worker.joinable())
    {
        {
            std::lock_guard<std::mutex> lock(workMutex);
            workQuit = true;
        }
        workWake.notify_all();
        worker.join();
        work.clear();
        aheadWork.clear();
    }
    for (auto &voice : voices)
        if (voice)
        {
            silence(*voice);
            voice.reset();
        }
    for (auto &entry : cache)
        release(*entry.second);
    cache.clear();
    ma_sound_group_uninit(&master);
}
Mixer::Stream::~Stream()
{
    if (state.load(std::memory_order_acquire) == Open)
        ma_resource_manager_data_source_uninit(&source);
}
// Worker: one job at a time, each destroyed here with what it holds.
void Mixer::workLoop()
{
    for (;;)
    {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(workMutex);
            workWake.wait(lock, [this] { return workQuit || !work.empty() || !aheadWork.empty(); });
            if (workQuit)
                return;
            if (!work.empty())
            {
                job = std::move(work.front());
                work.pop_front();
            }
            else
            {
                job = std::move(aheadWork.front().job);
                aheadWork.pop_front();
            }
        }
        job();
    }
}
// The job on the worker, at once without one.
void Mixer::post(std::function<void()> job, bool first)
{
    if (!worker.joinable())
        return job();
    {
        std::lock_guard<std::mutex> lock(workMutex);
        first ? work.push_front(std::move(job)) : work.push_back(std::move(job));
    }
    workWake.notify_one();
}
// A stream goes ahead of the samples waiting to be decoded: its voice sounds as soon as it is open.
void Mixer::open(Voice &v)
{
    v.stream = std::make_shared<Stream>();
    v.stream->from = ma_uint64(v.cursor);
    post(
        [stream = v.stream, path = v.resource->path, manager = ma_engine_get_resource_manager(&backend.engine)] {
            auto config = ma_resource_manager_data_source_config_init();
            config.pFilePath = path.c_str();
            config.initialSeekPointInPCMFrames = stream->from;
            config.flags = MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_STREAM | MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_WAIT_INIT;
            const ma_result r = ma_resource_manager_data_source_init_ex(manager, &config, &stream->source);
            stream->state.store(r == MA_SUCCESS ? Stream::Open : Stream::Failed, std::memory_order_release);
        },
        true);
}
// The voice no longer sounds; its stream closes on the worker, after the job that opens it.
void Mixer::silence(Voice &v)
{
    v.physical.reset();
    if (v.stream)
        post([stream = std::move(v.stream)] {});
}
// Game thread: account finished decodes, drop failed ones.
void Mixer::collectDecodes()
{
    for (size_t i = 0; i < decoding.size();)
    {
        auto &r = decoding[i];
        int state = r->state.load(std::memory_order_acquire);
        if (state == Resource::Pending)
        {
            ++i;
            continue;
        }
        if (state == Resource::Ready)
        {
            account(*r);
            reads.push_back({r->path, r->bytes, r->ms, r->ahead});
        }
        else
        {
            failures.push_back({r->path, r->failure});
            forget(*r); // a later play() retries (and reports) the file
        }
        decoding[i] = std::move(decoding.back());
        decoding.pop_back();
    }
}
void Mixer::forget(const Resource &r)
{
    const auto it =
        std::find_if(cache.begin(), cache.end(), [&](const auto &entry) { return entry.second.get() == &r; });
    if (it != cache.end())
        cache.erase(it);
}
void Mixer::release(Resource &r)
{
    if (!r.accounted)
        return;
    ma_resource_manager_unregister_file(ma_engine_get_resource_manager(&backend.engine), r.path.c_str());
    r.accounted = false;
    cacheBytes -= r.bytes;
}
// Least recently used first; entries referenced by a voice or still decoding stay.
void Mixer::evict(uint64_t targetBytes)
{
    while (cacheBytes > targetBytes || cache.size() > limits.maxEntries)
    {
        auto victim = cache.end();
        bool needBytes = cacheBytes > targetBytes;
        for (auto it = cache.begin(); it != cache.end(); ++it)
        {
            auto &r = *it->second;
            if (it->second.use_count() != 1 || r.state.load(std::memory_order_acquire) != Resource::Ready)
                continue;
            if (needBytes && !r.accounted)
                continue;
            if (victim == cache.end() || r.lastUse < victim->second->lastUse)
                victim = it;
        }
        if (victim == cache.end())
            return; // everything left is in use
        release(*victim->second);
        cache.erase(victim);
    }
}
uint64_t Mixer::trim(uint64_t targetBytes)
{
    update(false);
    uint64_t before = cacheBytes;
    evict(targetBytes);
    return before - cacheBytes;
}
std::vector<Mixer::Failure> Mixer::takeFailures()
{
    return std::exchange(failures, {});
}
std::vector<Mixer::Read> Mixer::takeReads()
{
    return std::exchange(reads, {});
}
void Mixer::duck(float gain)
{
    // Group volume is separate from the fade envelope used by active().
    ma_sound_group_set_volume(&master, std::clamp(nonnegative(gain), 0.0f, 1.0f));
}
// What the mixer needs of a file before a voice of it sounds: on the worker, inside play() without one.
void Mixer::prepare(Resource &r, bool stream, const Make &make)
{
    if (make && !std::filesystem::exists(r.path))
        make();
    // Header-only probe: fails here for missing or unsupported files. The built-in decoders try the file first, then
    // FFmpeg (the same backend the resource manager has).
    ma_decoder decoder{};
    FfmpegRefusal refusal;
    ma_decoding_backend_vtable *custom[] = {ffmpegDecodingBackend()};
    auto config = ma_decoder_config_init(ma_format_f32, 0, 48000);
    config.ppCustomBackendVTables = custom;
    config.customBackendCount = 1;
    config.pCustomBackendUserData = &refusal;
    const ma_result opened = ma_decoder_init_file(r.path.c_str(), &config, &decoder);
    if (opened == MA_DOES_NOT_EXIST)
        throw MissingFile(ma_result_description(opened));
    if (opened != MA_SUCCESS && !refusal.reason.empty())
        throw std::runtime_error("no decoder opens the file (miniaudio: " + std::string(ma_result_description(opened)) +
                                 "; " + refusal.reason + ")");
    check(opened);
    r.rate = decoder.outputSampleRate;
    r.channels = decoder.outputChannels;
    // A file opened by path decodes Vorbis in stb's pull mode, which knows the length.
    const ma_result length = ma_decoder_get_length_in_pcm_frames(&decoder, &r.frames);
    ma_decoder_uninit(&decoder);
    if (length != MA_SUCCESS || !r.frames || !r.rate)
        throw std::runtime_error("audio resource has no seekable duration: " + r.path);
    r.bytes = r.frames * std::max(1u, r.channels) * sizeof(ma_int16);
    r.streamed = stream || r.bytes > limits.streamBytes;
    if (r.streamed)
        r.bytes = 0;
    else
        check(ma_resource_manager_register_file(ma_engine_get_resource_manager(&backend.engine), r.path.c_str(),
                                                decodeFlags));
}
void Mixer::account(Resource &r)
{
    if (r.streamed)
        return;
    r.accounted = true;
    cacheBytes += r.bytes;
}
// A sample prepareAhead() left in its queue is waited for now.
void Mixer::hasten(const Resource &r)
{
    std::lock_guard<std::mutex> lock(workMutex);
    const auto it = std::find_if(aheadWork.begin(), aheadWork.end(),
                                 [&](const Ahead &entry) { return entry.resource.get() == &r; });
    if (it == aheadWork.end())
        return;
    work.push_back(std::move(it->job));
    aheadWork.erase(it);
}
std::shared_ptr<Mixer::Resource> Mixer::load(const std::string &path, bool stream, const Make &make, bool ahead)
{
    auto key = path + (stream ? "\nstream" : "\nsample");
    auto it = cache.find(key);
    if (it != cache.end())
    {
        it->second->lastUse = ++useClock;
        if (!ahead && std::exchange(it->second->ahead, false))
            hasten(*it->second);
        return it->second;
    }
    auto r = std::make_shared<Resource>();
    r->path = path;
    r->lastUse = ++useClock;
    r->ahead = ahead;
    std::error_code ec;
    if (!make && !std::filesystem::exists(path, ec))
        throw MissingFile(ma_result_description(MA_DOES_NOT_EXIST));
    if (asyncDecode)
    {
        r->state.store(Resource::Pending, std::memory_order_release);
        decoding.push_back(r);
        auto job = [this, r, stream, make] {
            const auto started = std::chrono::steady_clock::now();
            int state = Resource::Ready;
            try
            {
                prepare(*r, stream, make);
            }
            catch (const std::exception &e)
            {
                r->failure = e.what();
                state = Resource::Failed;
            }
            r->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            r->state.store(state, std::memory_order_release);
        };
        if (ahead)
        {
            {
                std::lock_guard<std::mutex> lock(workMutex);
                aheadWork.push_back({r, std::move(job)});
            }
            workWake.notify_one();
        }
        else
            post(std::move(job), stream); // music before the samples waiting, as its stream
    }
    else
    {
        prepare(*r, stream, make);
        account(*r);
    }
    cache.emplace(key, r);
    evict(limits.cacheBytes);
    return r;
}
void Mixer::prepareAhead(const std::string &path, const Make &make)
{
    load(path, false, make, true);
}
void Mixer::dropAhead()
{
    std::deque<Ahead> dropped;
    {
        std::lock_guard<std::mutex> lock(workMutex);
        dropped.swap(aheadWork);
    }
    for (const Ahead &entry : dropped)
    {
        decoding.erase(std::remove(decoding.begin(), decoding.end(), entry.resource), decoding.end());
        forget(*entry.resource);
    }
}
Mixer::Voice *Mixer::find(uint32_t id)
{
    unsigned index = (id & 0xffffu) - 1;
    if (index >= capacity || !voices[index] || voices[index]->id != id)
        return nullptr;
    return voices[index].get();
}
const Mixer::Voice *Mixer::find(uint32_t id) const
{
    return const_cast<Mixer *>(this)->find(id);
}
bool Mixer::playing(uint32_t id) const
{
    auto v = find(id);
    return v && !v->stopped;
}
float Mixer::positionSeconds(uint32_t id) const
{
    auto v = find(id);
    return v && v->ranked ? float(v->cursor / v->resource->rate) : 0;
}
void Mixer::fade(Voice &v, float target, float duration, bool stopAfter)
{
    v.fadeStart = v.envelope;
    v.fadeTarget = target;
    v.fadeBegin = ma_engine_get_time_in_pcm_frames(&backend.engine);
    v.fadeFrames = uint64_t(seconds(duration) * 48000);
    v.stopAfterFade = stopAfter;
    if (!v.fadeFrames)
    {
        v.envelope = target;
        if (stopAfter)
            v.stopped = true;
    }
}
uint32_t Mixer::play(const std::string &path, const Play &input, const Make &make)
{
    update(false);
    auto resource = load(path, input.stream, make); // A missing file fails before replacing an existing music slot.
    unsigned index = capacity;
    if (input.stream)
        index = nextMusic;
    else
        for (unsigned i = 2; i < capacity; ++i)
            if (!voices[i])
            {
                index = i;
                break;
            }
    if (index == capacity)
        throw std::runtime_error("audio logical voice limit reached");
    auto v = std::make_unique<Voice>();
    v->resource = resource;
    v->parameters = input;
    v->parameters.volume = nonnegative(input.volume);
    v->parameters.pitch = nonnegative(input.pitch);
    v->parameters.priority = std::clamp(input.priority, 0, 255);
    v->parameters.minDistance = std::max(0.001f, nonnegative(input.minDistance));
    v->parameters.maxDistance = std::max(v->parameters.minDistance + 0.001f, nonnegative(input.maxDistance));
    v->order = ++sequence;
    if (input.stream)
    {
        v->id = index + 1;
        v->parameters.priority = 0;
        if (input.start < 0)
            v->cursor = musicPosition[path];
    }
    else
    {
        if (++stamp == 0)
            ++stamp;
        v->id = (uint32_t(stamp) << 16) | (index + 1);
    }
    if (input.fade > 0)
    {
        v->envelope = 0;
        fade(*v, 1, input.fade, false);
    }
    if (input.stream)
    {
        if (voices[index])
            finish(index);
        unsigned previous = 1 - index;
        if (voices[previous])
            fade(*voices[previous], 0, input.fade, true);
        nextMusic = previous;
    }
    auto id = v->id;
    voices[index] = std::move(v);
    try
    {
        rebalance();
    }
    catch (...)
    {
        finish(index);
        throw;
    }
    return id;
}
void Mixer::finish(unsigned i)
{
    if (!voices[i])
        return;
    auto &v = *voices[i];
    if (v.parameters.stream && v.ranked)
        musicPosition[v.resource->path] = std::fmod(v.cursor, double(v.resource->frames));
    silence(v);
    voices[i].reset();
    ended.push_back(i);
}
float Mixer::gain(const Voice &v, float envelope) const
{
    int c = v.parameters.category;
    return v.parameters.volume * envelope * (c >= 1 && c <= 3 ? gains[c - 1] : 1.0f);
}
float Mixer::audibility(const Voice &v, float envelope) const
{
    float a = gain(v, envelope);
    if (!v.parameters.spatial)
        return a;
    auto p = v.parameters.position;
    float dx = p.x - listenerPosition.x, dy = p.y - listenerPosition.y, dz = p.z - listenerPosition.z;
    float d = std::sqrt(dx * dx + dy * dy + dz * dz);
    return a * std::clamp(1 - (d - v.parameters.minDistance) / (v.parameters.maxDistance - v.parameters.minDistance),
                          0.0f, 1.0f);
}
void Mixer::apply(Voice &v)
{
    if (!v.physical)
        return;
    auto &s = v.physical->sound;
    auto &p = v.parameters;
    ma_sound_set_looping(&s, p.loop);
    ma_sound_set_volume(&s, gain(v, v.envelope));
    ma_sound_set_pitch(&s, std::max(0.001f, p.pitch));
    ma_sound_set_attenuation_model(&s, ma_attenuation_model_linear);
    ma_sound_set_min_distance(&s, p.minDistance);
    ma_sound_set_max_distance(&s, p.maxDistance);
    ma_sound_set_position(&s, p.position.x, p.position.y, -p.position.z);
    if (p.paused || p.pitch == 0)
        v.physical->pause();
    else
        v.physical->play();
}
void Mixer::rebalance()
{
    struct Candidate
    {
        Voice *voice;
        float level;
    };
    std::vector<Candidate> ranking;
    for (auto &v : voices)
        if (v && !v->stopped && !v->parameters.paused && v->parameters.pitch > 0 &&
            v->resource->state.load(std::memory_order_acquire) == Resource::Ready)
        {
            if (!std::exchange(v->ranked, true) && v->parameters.stream && v->parameters.start >= 0)
                v->cursor = std::fmod(double(v->parameters.start) * v->resource->rate, double(v->resource->frames));
            // A voice fading in counts with the level it is going to.
            const float level = audibility(*v, std::max(v->envelope, v->fadeTarget));
            const bool sounding = v->physical || v->stream;
            if (level < (sounding ? kInaudible / 2 : kInaudible))
                continue;
            ranking.push_back({v.get(), v->stream ? level * kStreamKeeps : level});
        }
    std::sort(ranking.begin(), ranking.end(), [](const Candidate &a, const Candidate &b) {
        if (a.voice->parameters.priority != b.voice->parameters.priority)
            return a.voice->parameters.priority < b.voice->parameters.priority;
        if (a.level != b.level)
            return a.level > b.level;
        return a.voice->order < b.voice->order;
    });
    std::vector<Voice *> eligible;
    for (const Candidate &c : ranking)
        if (eligible.size() < budget)
            eligible.push_back(c.voice);
    for (auto &v : voices)
        if (v && (v->physical || v->stream) && std::find(eligible.begin(), eligible.end(), v.get()) == eligible.end())
        {
            if (v->physical && ma_engine_get_time_in_pcm_frames(&backend.engine) > v->physicalAtFrame)
                v->cursor = v->physical->cursor();
            if (v->parameters.loop)
                v->cursor = std::fmod(v->cursor, double(v->resource->frames));
            silence(*v);
        }
    for (auto *v : eligible)
    {
        if (!v->physical)
        {
            if (v->resource->streamed)
            {
                if (!v->stream)
                    open(*v);
                if (v->stream->state.load(std::memory_order_acquire) != Stream::Open)
                    continue; // still opening, or failed: update() ends the voice
                v->physical = std::make_unique<Sound>(backend, &v->stream->source, v->parameters.spatial, &master);
            }
            else
            {
                v->physical =
                    std::make_unique<Sound>(backend, v->resource->path.c_str(), false, v->parameters.spatial, &master);
                v->physical->seek(uint64_t(v->cursor));
            }
            v->physicalAtFrame = ma_engine_get_time_in_pcm_frames(&backend.engine);
        }
        apply(*v);
    }
}
void Mixer::update(bool rebalanceVoices)
{
    uint64_t now = ma_engine_get_time_in_pcm_frames(&backend.engine), delta = now - lastFrame;
    lastFrame = now;
    if (!decoding.empty())
        collectDecodes();
    for (unsigned i = 0; i < capacity; ++i)
    {
        if (!voices[i])
            continue;
        auto &v = *voices[i];
        int state = v.resource->state.load(std::memory_order_acquire);
        if (state == Resource::Failed)
        {
            finish(i);
            continue;
        }
        const bool opening = v.stream && !v.physical; // until rebalance() finds the stream open
        if (opening && v.stream->state.load(std::memory_order_acquire) == Stream::Failed)
        {
            failures.push_back({v.resource->path, "the stream does not open"});
            finish(i);
            continue;
        }
        if (state == Resource::Pending || !v.ranked || opening)
        {
            // Still decoding, or opening: hold the cursor at the start so the sound is delayed, not clipped.
            // Fades are restarted so a fade-in is heard in full once playback begins.
            // A voice stopped before it ever played simply ends.
            if (v.stopped || v.stopAfterFade)
            {
                finish(i);
                continue;
            }
            if (v.fadeFrames)
                v.fadeBegin = now;
            continue;
        }
        if (v.physical && !v.parameters.paused)
        {
            if (now > v.physicalAtFrame)
                v.cursor = v.physical->cursor();
            if (ma_sound_at_end(&v.physical->sound) && !v.parameters.loop)
                v.stopped = true;
        }
        else if (!v.parameters.paused && !suspended)
            v.cursor += double(delta) * v.resource->rate / 48000 * v.parameters.pitch;
        if (v.cursor >= v.resource->frames)
        {
            if (v.parameters.loop)
                v.cursor = std::fmod(v.cursor, double(v.resource->frames));
            else
                v.stopped = true;
        }
        if (v.fadeFrames)
        {
            float t = std::min(1.0, double(now - v.fadeBegin) / v.fadeFrames);
            v.envelope = v.fadeStart + (v.fadeTarget - v.fadeStart) * t;
            if (t >= 1)
            {
                v.fadeFrames = 0;
                if (v.stopAfterFade)
                    v.stopped = true;
            }
        }
        if (v.stopped)
            finish(i);
        else if (!rebalanceVoices && v.physical)
            ma_sound_set_volume(&v.physical->sound, gain(v, v.envelope));
    }
    if (rebalanceVoices)
        rebalance();
    // Voices that ended above released their samples; keep the cache within budget.
    if (cacheBytes > limits.cacheBytes)
        evict(limits.cacheBytes);
}
void Mixer::stop(uint32_t id, float duration)
{
    update(false);
    for (auto &v : voices)
        if (v && (id == 0 || v->id == id))
            fade(*v, 0, duration, true);
    update(false);
    rebalance();
}
void Mixer::resume(uint32_t id)
{
    for (auto &v : voices)
        if (v && (id == 0 || v->id == id))
            v->parameters.paused = false;
    rebalance();
}
void Mixer::pause(uint32_t id)
{
    for (auto &v : voices)
        if (v && (id == 0 || v->id == id))
            v->parameters.paused = true;
    rebalance();
}
void Mixer::volume(uint32_t id, float value)
{
    value = nonnegative(value);
    for (auto &v : voices)
        if (v && (id == 0 || v->id == id))
        {
            v->parameters.volume = value;
            if (v->physical)
                ma_sound_set_volume(&v->physical->sound, gain(*v, v->envelope));
        }
    // Scripts can adjust every voice in a frame. Keep gain changes immediate,
    // but rank the final values together in update(), rather than sorting and
    // creating/destroying physical sounds after each individual adjustment.
}
void Mixer::categories(float a, float b, float c)
{
    gains = {std::clamp(nonnegative(a), 0.f, 1.f), std::clamp(nonnegative(b), 0.f, 1.f),
             std::clamp(nonnegative(c), 0.f, 1.f)};
    for (auto &v : voices)
        if (v && v->physical)
            ma_sound_set_volume(&v->physical->sound, gain(*v, v->envelope));
}
void Mixer::pitch(float p)
{
    update(false);
    for (auto &v : voices)
        if (v)
            v->parameters.pitch = nonnegative(p);
    rebalance();
}
void Mixer::spatial(uint32_t id, int message, const void *value)
{
    auto v = find(id);
    if (!v || !value)
        return;
    if (message == 1)
        v->parameters.maxDistance =
            std::max(v->parameters.minDistance + 0.001f, nonnegative(*static_cast<const float *>(value)));
    if (message == 2)
        v->parameters.minDistance =
            std::clamp(nonnegative(*static_cast<const float *>(value)), 0.001f, v->parameters.maxDistance - 0.001f);
    if (message == 3)
    {
        auto p = static_cast<const float *>(value);
        v->parameters.position = {p[0], p[1], p[2]};
    }
    apply(*v);
}
void Mixer::listener(Vec3 p, Vec3 f, Vec3 up)
{
    listenerPosition = p;
    ma_engine_listener_set_position(&backend.engine, 0, p.x, p.y, -p.z);
    ma_engine_listener_set_direction(&backend.engine, 0, f.x, f.y, -f.z);
    ma_engine_listener_set_world_up(&backend.engine, 0, up.x, up.y, -up.z);
}
ma_result Mixer::active(bool enabled, float duration)
{
    if (enabled == !suspended)
        return MA_SUCCESS;
    // Control thread owns stop/start. Background transition waits at most 1s for
    // the audio-frame fade, then stops the device; no audio callback blocks.
    uint64_t frames = uint64_t(std::min(seconds(duration), 1.0f) * 48000);
    if (enabled)
    {
        // A device that does not start leaves the mixer suspended (silent, cursors frozen):
        // the next active(true) starts it again.
        const ma_result started = backend.resume();
        if (started != MA_SUCCESS)
            return started;
        ma_sound_group_set_fade_in_pcm_frames(&master, 0, 1, frames);
        suspended = false;
        return MA_SUCCESS;
    }
    ma_sound_group_set_fade_in_pcm_frames(&master, ma_sound_group_get_current_fade_volume(&master), 0, frames);
    uint64_t end = ma_engine_get_time_in_pcm_frames(&backend.engine) + frames;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);
    while (ma_engine_get_time_in_pcm_frames(&backend.engine) < end && std::chrono::steady_clock::now() < deadline)
    {
        if (offline)
        {
            float pcm[512];
            backend.read(pcm, 256);
        }
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    update(false);
    // The mixer is suspended either way: the master has faded out, so a device that did not
    // stop plays silence, and the next active(true) starts it (a no-op on a running device).
    suspended = true;
    return backend.suspend();
}
void Mixer::read(float *pcm, unsigned frames)
{
    backend.read(pcm, frames);
    update();
}
unsigned Mixer::physicalCount() const
{
    unsigned n = 0;
    for (auto &v : voices)
        if (v && v->physical)
            ++n;
    return n;
}
unsigned Mixer::logicalCount() const
{
    unsigned n = 0;
    for (auto &v : voices)
        if (v)
            ++n;
    return n;
}
std::vector<unsigned> Mixer::takeEnded()
{
    auto result = std::move(ended);
    ended.clear();
    return result;
}
} // namespace storm_audio
