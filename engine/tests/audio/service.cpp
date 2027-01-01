#include "service_backend.hpp"
#include <atomic>
#include <filesystem>
#include <iostream>
#include <cmath>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
using namespace storm_audio;
void require(bool c, const char *m)
{
    if (!c)
        throw std::runtime_error(m);
}
double render(Mixer &m, unsigned frames)
{
    float pcm[512];
    double e = 0;
    while (frames)
    {
        unsigned n = std::min(256u, frames);
        m.read(pcm, n);
        for (unsigned i = 0; i < n * 2; ++i)
        {
            require(std::isfinite(pcm[i]), "finite PCM");
            e += pcm[i] * pcm[i];
        }
        frames -= n;
    }
    return e;
}
int main(int argc, char **argv)
try
{
    require(argc == 2, "fixture directory required");
    std::string dir = argv[1];
    Mixer m(true, 2);
    Play p;
    p.loop = true;
    auto a = m.play(dir + "/tone.wav", p);
    p.priority = 200;
    auto b = m.play(dir + "/tone.wav", p);
    p.priority = 0;
    auto c = m.play(dir + "/tone.wav", p);
    require(m.physicalCount() == 2 && m.logicalCount() == 3, "voice budget");
    require(m.find(a)->physical && !m.find(b)->physical && m.find(c)->physical, "priority order");
    require(render(m, 4800) > 1, "real PCM");
    require(m.find(b)->cursor >= 4790, "virtual cursor advances");
    m.stop(a);
    require(m.find(b)->physical != nullptr, "virtual promotion");
    m.update();
    require(m.find(b)->cursor >= 4790, "control update preserves pending seek");
    render(m, 512);
    require(m.find(b)->cursor > 4800, "promotion preserves cursor");
    m.stop(b);
    auto replacement = m.play(dir + "/tone.wav", p);
    require(replacement != b, "new stamp");
    m.stop(b);
    require(m.playing(replacement), "stale stop ignored");
    m.volume(0, .5f);
    m.categories(.2f, .3f, .4f);
    require(m.find(c)->parameters.volume == .5f && m.find(replacement)->parameters.volume == .5f,
            "master volume does not compound");
    m.active(false, .01f);
    auto cursor = m.find(c)->cursor;
    require(render(m, 1024) == 0 && m.find(c)->cursor == cursor, "background freezes cursor");
    m.active(true, .01f);
    require(render(m, 2048) > 0, "foreground resumes");
    m.stop(0);
    require(m.logicalCount() == 0, "stop all");
    p = {};
    p.paused = true;
    auto paused = m.play(dir + "/tone.wav", p);
    render(m, 1024);
    require(m.find(paused)->cursor == 0, "simple cache paused");
    m.resume(paused);
    require(render(m, 1024) > .01, "cached resume");
    m.stop(0);
    p = {};
    p.stream = true;
    p.loop = true;
    auto music1 = m.play(dir + "/tone.mp3", p);
    require(music1 == 1, "first music ID");
    p.fade = .1f;
    auto music2 = m.play(dir + "/tone.ogg", p);
    require(music2 == 2 && m.logicalCount() == 2, "two music slots");
    render(m, 9600);
    require(!m.playing(music1) && m.playing(music2), "music crossfade finishes");
    auto music3 = m.play(dir + "/tone.mp3", p);
    require(music3 == 1, "music slot reuse");
    render(m, 9600);
    require(m.logicalCount() == 1, "rapid switch cleanup");
    {
        Mixer music(true, 2);
        Play stream;
        stream.stream = stream.loop = true;
        stream.start = .05f;
        const auto from = music.play(dir + "/tone.mp3", stream);
        const double rate = music.find(from)->resource->rate;
        require(std::abs(music.find(from)->cursor - .05 * rate) < 2, "music starts where it is asked to");
        render(music, 4800);
        const double stopped = music.find(from)->cursor;
        music.stop(from);
        stream.start = -1;
        require(music.find(music.play(dir + "/tone.mp3", stream))->cursor == stopped, "music resumes where it stopped");
    }
    m.stop(0);
    p = {};
    p.loop = true;
    p.paused = true;
    for (unsigned i = 2; i < Mixer::capacity; i++)
        m.play(dir + "/tone.wav", p);
    bool rejected = false;
    try
    {
        m.play(dir + "/tone.wav", p);
    }
    catch (const std::runtime_error &)
    {
        rejected = true;
    }
    require(rejected, "logical overflow rejected");
    m.stop(0);
    for (int i = 0; i < 100; ++i)
    {
        Mixer cycle(true, 2);
        Play effect;
        auto id = cycle.play(dir + "/tone.wav", effect);
        render(cycle, 256);
        cycle.active(false, 0);
        auto saved = cycle.find(id)->cursor;
        require(render(cycle, 256) == 0 && cycle.find(id)->cursor == saved, "cycle suspended");
        cycle.active(true, 0);
        require(render(cycle, 512) > 0, "cycle resumed");
    }
    { // A device that refuses to start or stop on a focus change (an AAudio error, which once crashed
        // the app) is reported, never thrown: the mixer stays suspended and silent, and the
        // next active(true) starts the device again.
        static int starts = 0;
        Mixer device(true, 2);
        Play effect;
        effect.loop = true;
        auto id = device.play(dir + "/tone.wav", effect);
        render(device, 256);
        require(device.active(false, 0) == MA_SUCCESS, "device stop");
        device.deviceControl([](ma_engine *, bool start) {
            if (start)
            {
                ++starts;
                return MA_ERROR;
            }
            return MA_SUCCESS;
        });
        auto saved = device.find(id)->cursor;
        require(device.active(true, 0) == MA_ERROR, "start failure reported");
        require(render(device, 512) == 0 && device.find(id)->cursor == saved, "silent and frozen after a failed start");
        require(device.active(true, 0) == MA_ERROR && starts == 2, "start retried on the next foreground");
        device.deviceControl(noDevice);
        require(device.active(true, 0) == MA_SUCCESS && render(device, 512) > 0, "sound after the device starts");
        device.deviceControl([](ma_engine *, bool start) { return start ? MA_SUCCESS : MA_ERROR; });
        require(device.active(false, 0) == MA_ERROR, "stop failure reported");
        require(render(device, 512) == 0, "silent after a failed stop: the master has faded out");
        require(device.active(true, 0) == MA_SUCCESS && render(device, 512) > 0, "resumes after a failed stop");
    }
    Mixer levels(true, 2);
    p = {};
    p.loop = true;
    auto level = levels.play(dir + "/tone.wav", p);
    levels.categories(0, 1, 1);
    require(render(levels, 1024) == 0, "FX category mute");
    levels.categories(1, 1, 1);
    require(render(levels, 1024) > 1, "FX category unmute");
    levels.pitch(0);
    auto frozen = levels.find(level)->cursor;
    render(levels, 1024);
    require(levels.find(level)->cursor == frozen, "zero pitch freezes");
    levels.pitch(1);
    require(render(levels, 1024) > 1, "pitch resumes");
    { // A script's per-voice gain updates must not repeatedly steal physical
        // voices within a frame. The final ranking is selected by update().
        Mixer batch(true, 2);
        Play fx;
        fx.loop = true;
        auto first = batch.play(dir + "/tone.wav", fx);
        fx.volume = .8f;
        auto second = batch.play(dir + "/tone.wav", fx);
        fx.volume = .4f;
        fx.category = 2;
        auto third = batch.play(dir + "/tone.wav", fx);
        auto *firstSound = batch.find(first)->physical.get();
        auto *secondSound = batch.find(second)->physical.get();
        require(firstSound && secondSound && !batch.find(third)->physical, "initial gain ranking");
        for (unsigned i = 0; i < 128; ++i)
        {
            batch.volume(first, i % 2 ? .1f : 1.f);
            batch.volume(third, i % 2 ? 1.f : .1f);
            require(batch.find(first)->physical.get() == firstSound &&
                        batch.find(second)->physical.get() == secondSound && !batch.find(third)->physical,
                    "gain batch defers physical voice selection");
        }
        require(std::abs(ma_sound_get_volume(&firstSound->sound) - .05f) < .00001f,
                "physical gain changes immediately");
        batch.update(false); // SoundService::RunStart: clocks/events, no selection.
        require(batch.find(first)->physical.get() == firstSound && batch.find(second)->physical.get() == secondSound &&
                    !batch.find(third)->physical,
                "frame start leaves pending gain selection for frame end");
        batch.volume(first, .05f); // A further adjustment during the same game frame.
        batch.update();            // SoundService::RunEnd: final selection.
        require(!batch.find(first)->physical && batch.find(second)->physical && batch.find(third)->physical,
                "frame update ranks final gains");
        batch.categories(1, 0, 1);
        require(batch.find(third)->physical && ma_sound_get_volume(&batch.find(third)->physical->sound) == 0,
                "category mute is immediate without rebalancing");
        batch.update(false);
        require(!batch.find(first)->physical && batch.find(third)->physical, "frame start defers category promotion");
        batch.update();
        require(batch.find(first)->physical && batch.find(second)->physical && !batch.find(third)->physical,
                "category ranking updates at frame boundary");
        batch.categories(1, 1, 1);
        batch.volume(first, 0);
        batch.stop(second);
        require(!batch.playing(second) && batch.find(third)->physical,
                "stop promotes with pending gain changes immediately");
        batch.stop(0);
        fx = {};
        fx.loop = true;
        fx.paused = true;
        auto paused = batch.play(dir + "/tone.wav", fx);
        batch.volume(paused, .25f);
        batch.resume(paused);
        require(batch.find(paused)->physical && ma_sound_get_volume(&batch.find(paused)->physical->sound) == .25f,
                "resume applies pending gain immediately");
        require(render(batch, 1024) > .01, "batched gain voices render PCM");
    }
    for (std::string ext : {"wav", "mp3", "ogg"})
    {
        Mixer rates(true, 2);
        p = {};
        p.stream = ext != "wav";
        p.loop = true;
        auto id = rates.play(dir + "/tone441." + ext, p);
        render(rates, 4800);
        require(rates.find(id)->resource->rate == 48000, "resource cursor sample rate");
        require(std::abs(rates.positionSeconds(id) - .1f) < .01f, "44100 Hz time conversion");
    }
    { // Size-capped LRU: six distinct ~0.25 MiB samples, room for two.
        const char *files[] = {"tone.wav", "tone.mp3", "tone.ogg", "tone441.wav", "tone441.mp3", "tone441.ogg"};
        Mixer probe(true, 8);
        Play one;
        auto first = probe.play(dir + "/tone.wav", one);
        const uint64_t each = probe.find(first)->resource->bytes;
        const uint64_t file = std::filesystem::file_size(dir + "/tone.wav");
        require(each <= file && each + 200 > file && probe.cachedBytes() == each,
                "a 16-bit wave takes its file's size, its header aside");
        Limits small;
        small.cacheBytes = each * 2 + each / 2;
        Mixer lru(true, 8, small);
        std::vector<uint32_t> ids;
        for (auto *f : files)
        {
            auto id = lru.play(dir + "/" + f, one);
            render(lru, 256);
            lru.stop(id);
            require(lru.cachedBytes() <= small.cacheBytes, "cache stays within budget");
        }
        require(lru.cachedCount() == 2 && lru.cachedBytes() == each * 2, "only the two most recent samples remain");
        // Most recently used survive: replaying them neither decodes nor evicts.
        auto a1 = lru.play(dir + "/tone441.mp3", one);
        auto a2 = lru.play(dir + "/tone441.ogg", one);
        require(lru.cachedCount() == 2 && lru.cachedBytes() == each * 2, "recent entries were cache hits");
        // Samples in use are never evicted, even over budget...
        auto a3 = lru.play(dir + "/tone.wav", one);
        auto a4 = lru.play(dir + "/tone.mp3", one);
        require(lru.cachedBytes() == each * 4 && lru.physicalCount() == 4, "in-use samples are pinned");
        require(render(lru, 2048) > 1, "pinned samples keep playing");
        // ...and the overshoot is released as soon as their voices end.
        lru.stop(a1);
        lru.stop(a2);
        require(lru.cachedBytes() == each * 2 && lru.playing(a3) && lru.playing(a4), "overshoot released, LRU order");
        require(render(lru, 1024) > 1, "survivors unaffected by eviction");
        lru.stop(0);
        require(lru.trim(0) == each * 2 && lru.cachedBytes() == 0 && lru.cachedCount() == 0,
                "trim releases every unused sample");
        auto again = lru.play(dir + "/tone.wav", one);
        require(render(lru, 1024) > 1 && lru.playing(again), "evicted sample reloads");
    }
    { // Long samples are streamed instead of decoded into memory.
        Limits tiny;
        tiny.streamBytes = 100000;
        Mixer longs(true, 4, tiny);
        Play fx;
        fx.loop = true;
        auto id = longs.play(dir + "/tone.wav", fx);
        require(longs.find(id)->resource->streamed && longs.cachedBytes() == 0, "oversized sample is streamed");
        require(id > 2, "streamed effect keeps an effect ID, not a music slot");
        // Until the stream's worker has refilled: on its progress, no budget (run.py's deadlock guard reports a hang).
        double energy = 0;
        while (energy < 1)
        {
            energy += render(longs, 1024);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(longs.find(id)->cursor > 0, "streamed effect renders PCM");
        longs.stop(0);
        require(longs.logicalCount() == 0, "streamed effect stops");
    }
    { // Samples prepared ahead wait for everything that is to be heard now; another place drops them.
        namespace fs = std::filesystem;
        Limits async;
        async.asyncDecode = 1;
        Mixer bg(true, 8, async);
        std::mutex lock;
        std::vector<std::string> made; // in the worker's order
        std::atomic<bool> open = false;
        std::atomic<int> begun = 0;
        const auto path = [&](const std::string &name) { return dir + "/ahead-" + name + ".wav"; };
        const auto make = [&](const std::string &name) {
            fs::remove(path(name));
            return [&, name] {
                ++begun;
                while (!open)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                fs::copy_file(dir + "/tone.wav", path(name));
                std::lock_guard guard(lock);
                made.push_back(name);
            };
        };
        const auto settle = [&] {
            open = true;
            while (bg.pendingDecodes())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                bg.update();
            }
            open = false;
        };
        Play fx, music;
        music.stream = true;
        const auto stand = [&](const std::string &name) { // the worker stands in its making
            const int before = begun;
            bg.play(path(name), fx, make(name));
            while (begun == before)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        };
        stand("first");
        bg.prepareAhead(path("later"), make("later"));
        bg.prepareAhead(path("wanted"), make("wanted"));
        bg.play(path("shot"), fx, make("shot"));
        bg.play(path("wanted"), fx); // asked for while it waits
        bg.play(path("music"), music, make("music"));
        settle();
        require(made == std::vector<std::string>{"first", "music", "shot", "wanted", "later"},
                "what sounds now overtakes what is prepared ahead, music first");
        std::vector<std::string> ahead;
        for (const auto &read : bg.takeReads())
            if (read.ahead)
                ahead.push_back(read.path);
        require(ahead == std::vector{path("later")}, "a sample asked for meanwhile counts as read while playing");
        require(bg.takeReads().empty(), "reads are told once");

        made.clear();
        const size_t cached = bg.cachedCount();
        stand("first2");
        bg.prepareAhead(path("dropped"), make("dropped"));
        bg.dropAhead();
        bg.prepareAhead(path("next"), make("next"));
        settle();
        require(made == std::vector<std::string>{"first2", "next"}, "a dropped sample is not read");
        require(bg.cachedCount() == cached + 2, "a dropped sample leaves nothing in the cache");
        bg.stop(0);
        for (const char *name : {"first", "later", "wanted", "shot", "music", "first2", "next"})
            fs::remove(path(name));
    }
    { // Background decoding: play() returns before the sample is decoded.
        Limits async;
        async.asyncDecode = 1;
        Mixer bg(true, 8, async);
        Play fx;
        auto id = bg.play(dir + "/tone441.ogg", fx);
        require(bg.playing(id), "voice exists while decoding");
        while (bg.pendingDecodes())
        {
            require(bg.find(id)->cursor == 0, "cursor held while decoding");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            bg.update();
        }
        require(bg.pendingDecodes() == 0 && bg.cachedBytes() > 0, "decode completes");
        require(render(bg, 4800) > 1, "decoded sample plays from the start");
        require(std::abs(bg.find(id)->cursor - 4800) < 600, "no audio skipped during decode");
        // Stop before the decode finishes: the voice ends, the sample is still cached afterwards.
        auto early = bg.play(dir + "/tone441.mp3", fx);
        bg.stop(early);
        bg.update();
        require(!bg.playing(early), "stop while decoding");
        while (bg.pendingDecodes())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            bg.update();
        }
        require(bg.pendingDecodes() == 0 && bg.takeFailures().empty(), "abandoned decode is collected");
        bool missing = false;
        try
        {
            bg.play(dir + "/missing.wav", fx);
        }
        catch (const storm_audio::MissingFile &)
        {
            missing = true;
        }
        require(missing, "missing file still fails synchronously");
        bg.duck(.5f);
        double ducked = render(bg, 2400);
        bg.duck(1);
        double full = render(bg, 2400);
        require(ducked > 0 && ducked < full * .5, "ducking attenuates the master group");
    }
    { // A stream is opened by the worker: play() returns before, the voice stands at its place and sounds from there.
        Limits async;
        async.asyncDecode = 1;
        async.streamBytes = 100000;
        Mixer bg(true, 8, async);
        const auto sounds = [&](uint32_t id) {
            while (bg.playing(id) && !bg.find(id)->physical)
            {
                require(bg.find(id)->cursor < 1 || bg.find(id)->stream, "the cursor waits for the stream");
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                render(bg, 480); // the mixer's clock runs meanwhile
            }
            require(bg.playing(id), "the stream opens");
        };
        // Holds the worker, so that what play() leaves to it is not done before the check looks.
        std::atomic<bool> held{false}, released{false};
        const auto hold = [&] {
            held = released = false;
            bg.play(dir + "/held.wav", Play{}, [&] {
                held = true;
                while (!released)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                throw std::runtime_error("held");
            });
            while (!held)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        };
        Play fx;
        hold();
        const auto id = bg.play(dir + "/tone.wav", fx);
        require(bg.playing(id) && !bg.find(id)->physical, "play() does not wait for the file");
        released = true;
        sounds(id);
        require(bg.find(id)->resource->streamed && bg.find(id)->cursor <= 480, "a streamed sample starts at its start");
        bg.stop(id);
        // Its file known by now, the stream alone is waited for.
        hold();
        const auto again = bg.play(dir + "/tone.wav", fx);
        require(bg.playing(again) && !bg.find(again)->physical, "play() does not wait for the stream of a known file");
        released = true;
        sounds(again);
        Play music;
        music.stream = true;
        music.start = 0.5f;
        hold();
        const auto track = bg.play(dir + "/tone.ogg", music);
        require(bg.playing(track) && !bg.find(track)->physical, "play() does not wait for the music");
        released = true;
        sounds(track);
        require(std::abs(bg.positionSeconds(track) - 0.5f) <= 0.01f, "music starts where it is asked to");
        // Dropped before it opens, and destroyed while it does.
        bg.stop(bg.play(dir + "/tone.wav", fx));
        bg.play(dir + "/tone.mp3", music);
        for (const auto &failure : bg.takeFailures())
            require(failure.reason == "held", "no failures");
    }
    { // A file play() names is made by the worker; one it cannot make ends the voice and says why.
        Limits async;
        async.asyncDecode = 1;
        Mixer bg(true, 8, async);
        std::atomic<bool> released{false};
        const auto caller = std::this_thread::get_id();
        std::atomic<bool> elsewhere{false};
        const std::string made = dir + "/made.wav";
        std::filesystem::remove(made);
        const auto id = bg.play(made, Play{}, [&] {
            elsewhere = std::this_thread::get_id() != caller;
            while (!released)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            std::filesystem::copy_file(dir + "/tone.wav", made);
        });
        bg.update();
        require(bg.playing(id) && bg.pendingDecodes() == 1, "play() does not wait for the file to be made");
        released = true;
        while (bg.pendingDecodes())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            bg.update();
        }
        require(elsewhere && bg.playing(id) && render(bg, 2400) > 0, "the made file plays");
        const auto broken = bg.play(dir + "/never.wav", Play{}, [] { throw std::runtime_error("no such sample"); });
        while (bg.pendingDecodes())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            bg.update();
        }
        const auto failures = bg.takeFailures();
        require(!bg.playing(broken) && failures.size() == 1 && failures[0].reason == "no such sample",
                "a file that cannot be made is reported");
        std::filesystem::remove(made);
    }
    for (int i = 0; i < 50; ++i)
    { // Destroy with decodes queued or running.
        Limits async;
        async.asyncDecode = 1;
        if (i % 3)
            async.streamBytes = 100000;
        Mixer racing(true, 4, async);
        Play fx;
        for (const char *f : {"tone.wav", "tone.mp3", "tone.ogg", "tone441.wav"})
            racing.play(dir + "/" + f, fx);
        if (i % 2)
            render(racing, 256);
    }
    { // Who sounds: an inaudible voice takes no place, a stream does not change places with every shot near its level.
        Limits streaming;
        streaming.streamBytes = 100000;
        Mixer mixer(true, 2, streaming);
        Play loop;
        loop.loop = true;
        loop.volume = .0005f;
        const auto distant = mixer.play(dir + "/tone.ogg", loop);
        render(mixer, 4800);
        require(mixer.physicalCount() == 0 && !mixer.find(distant)->stream && mixer.find(distant)->cursor >= 4500,
                "an inaudible voice passes in time without its file");
        loop.volume = .02f;
        const auto near = mixer.play(dir + "/tone.ogg", loop), other = mixer.play(dir + "/tone.ogg", loop);
        const auto sounding = mixer.find(near)->stream;
        require(sounding && mixer.find(other)->stream, "audible loops are open");
        Play shot;
        shot.volume = .05f;
        mixer.play(dir + "/tone.wav", shot);
        render(mixer, 512);
        require(mixer.find(near)->stream == sounding && mixer.find(other)->physical,
                "a shot near a stream's level waits");
        shot.volume = 1;
        const auto loud = mixer.play(dir + "/tone.wav", shot);
        require(mixer.find(loud)->physical && mixer.physicalCount() == 2, "a much louder one takes the place");
        mixer.stop(0);
        mixer.update();
        const auto leaving = mixer.play(dir + "/tone.ogg", loop);
        mixer.volume(leaving, .0014f); // halved by the category
        mixer.update();
        require(mixer.find(leaving)->physical != nullptr, "a voice at the boundary goes on");
        mixer.volume(leaving, .0008f);
        mixer.update();
        require(!mixer.find(leaving)->physical, "a voice gone silent leaves its place");
        Play music;
        music.stream = true;
        music.fade = 1;
        require(mixer.find(mixer.play(dir + "/tone.mp3", music))->stream != nullptr, "music opens as its fade begins");
    }
    { // PCM stream (video soundtracks): played-frame clock, underrun silence, pause, stop(0) immunity.
        Mixer mixer(true, 2);
        auto stream = mixer.stream(4800);
        std::vector<float> tone(2400 * 2);
        for (size_t i = 0; i < tone.size(); i += 2)
            tone[i] = tone[i + 1] = 0.5f * std::sin(i * 0.02f);
        require(stream->write(tone.data(), 2400) == 2400 && stream->write(tone.data(), 2400) == 2400,
                "stream accepts its capacity");
        require(stream->write(tone.data(), 2400) == 0, "full stream refuses more");
        require(render(mixer, 2400) > 1 && stream->played() == 2400, "stream plays and counts frames");
        mixer.stop(0);
        require(render(mixer, 2400) > 1 && stream->played() == 4800, "stop(0) leaves the stream alone");
        // The engine has already pulled the next block from the stream: only that short tail sounds.
        require(render(mixer, 1024) < 2 && stream->played() == 4800, "underrun is silent and not counted");
        stream->write(tone.data(), 2400);
        stream->pause(true);
        require(render(mixer, 1024) == 0 && stream->played() == 4800, "paused stream holds its clock");
        stream->pause(false);
        require(render(mixer, 1024) > 0 && stream->played() == 5824, "resumed stream continues");
        mixer.active(false, 0);
        require(render(mixer, 512) == 0 && stream->played() == 5824, "background suspends the stream");
        // Without the device (another application has the audio focus) the stream passes unheard in real time.
        stream->write(tone.data(), 2400);
        const auto from = std::chrono::steady_clock::now();
        const uint64_t before = stream->played();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const uint64_t unheard = stream->played() - before;
        const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        require(unheard >= 900 && double(unheard) <= waited * 48000 + 1, "a stopped device does not hold the clock");
        stream->pause(true);
        const uint64_t held = stream->played();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        require(stream->played() == held, "a paused stream holds its clock without the device");
        stream->pause(false);
        mixer.active(true, 0);
        stream->volume(0);
        render(mixer, 512);
        require(render(mixer, 512) == 0, "stream volume");
    }
    std::cout << "service: inaudible voices/streams keep their places PASS\n";
    std::cout << "service: PCM stream clock/underrun/pause/background PASS\n";
    std::cout << "service: LRU cache/streamed long samples/background decode/ducking PASS\n";
    std::cout << "service: batched voice/category gains and immediate stop/resume PASS\n";
    std::cout << "service: priority/virtualization/stale IDs/categories/lifecycle/cache/two streams/overflow PASS\n";
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
