// The sound events' decisions (src/libs/sound_service/src/sound_events.cpp) on bank data made here: which sounds
// start when, how loud, where and for how long. A recording sink stands in for the mixer.
#include "sound_events.hpp"

#include <catch2/catch.hpp>

#include <cmath>
#include <map>

using namespace storm::audio_import;
using storm::sound::SoundEvents;
using storm::sound::VoiceRequest;

namespace
{
struct Recorded
{
    VoiceRequest request;
    float gain;
    bool playing = true, paused = false;
    float stopFade = -1;
};

class Sink : public storm::sound::VoiceSink
{
  public:
    std::map<uint32_t, Recorded> voices;
    uint32_t play(const VoiceRequest &r) override
    {
        voices[++next] = {r, r.gain};
        return next;
    }
    void stop(uint32_t v, float fade) override
    {
        voices.at(v).stopFade = fade;
        voices.at(v).playing = false; // the fade ends at once here
    }
    void gain(uint32_t v, float g) override
    {
        voices.at(v).gain = g;
    }
    void position(uint32_t v, storm_audio::Vec3 p) override
    {
        voices.at(v).request.position = p;
    }
    void pause(uint32_t v, bool p) override
    {
        voices.at(v).paused = p;
    }
    bool playing(uint32_t v) const override
    {
        return voices.at(v).playing;
    }
    uint32_t next = 0;
};

Guid g(uint8_t id)
{
    Guid out;
    out.bytes[0] = id;
    return out;
}

// Event 1 ("test/shot"): waveform instrument 0 (sample 7) at frame 0 for 0.5 s on track 20; multi instrument 1
// (instruments 2 and 3) at frame 4800 for 1 s; a looping waveform 4 across the loop region when `loop` is set.
// Track 20 is +3 dB; master 21 is -2 dB; parameter 30 "Wind" (0..1) drives track 20 from -40 to 0 dB.
BankEvents bank(bool loop, bool distance)
{
    BankEvents b;
    BankInstrument w0;
    w0.guid = g(10);
    w0.waveform = {0, 7};
    w0.volumeDb = -6;
    w0.track = g(20);
    BankInstrument multi;
    multi.kind = BankInstrument::Kind::Multi;
    multi.guid = g(11);
    multi.playlist = {{2, 25}, {3, 75}};
    multi.pitchSemitones = 12;
    BankInstrument w2, w3, w4;
    w2.guid = g(12);
    w2.waveform = {0, 8};
    w3.guid = g(13);
    w3.waveform = {0, 9};
    w4.guid = g(14);
    w4.waveform = {0, 10};
    w4.loop = true;
    b.instruments = {w0, multi, w2, w3, w4};
    BankEvent e;
    e.guid = g(1);
    e.master = g(21);
    e.minDistance = 2;
    e.maxDistance = 30;
    e.placements = {{0, 0, 24000}, {1, 4800, 48000}};
    if (loop)
    {
        e.placements.push_back({4, 0, 96000});
        e.loopRegion = std::make_pair(0u, 96000u);
    }
    b.events = {e};
    b.tracks = {{g(20), 3}, {g(21), -2}};
    BankParameter wind;
    wind.guid = g(30);
    wind.name = "Wind";
    b.parameters = {wind};
    b.automations = {{g(30), g(20), 0, {{0, -40}, {1, 0}}}};
    if (distance)
    {
        BankParameter d;
        d.guid = g(31);
        d.name = "Distance";
        d.kind = 16;
        d.maximum = 1200;
        b.parameters.push_back(d);
        b.automations.push_back({g(31), g(21), 0, {{0, 0}, {100, -40}}});
    }
    return b;
}

std::vector<StringEntry> names()
{
    return {{"event:/Test/Shot", g(1)}, {"bus:/SFX", g(99)}};
}

SoundEvents::Sample file(size_t bank, const BankWaveform &w)
{
    return {std::to_string(bank) + ":" + std::to_string(w.image) + ":" + std::to_string(w.sample), {}};
}

float db(float gain)
{
    return 20 * std::log10(gain);
}
} // namespace

TEST_CASE("an event's placements start on its timeline")
{
    Sink sink;
    SoundEvents events(sink, file, 1);
    events.addStrings(names());
    events.addBank(bank(false, false));
    CHECK(events.play("not/there", std::nullopt, 0, 1) == 0);
    const uint32_t id = events.play("TEST/shot", std::nullopt, 0, 1);
    REQUIRE(id != 0);
    CHECK(events.find("event:/test/shot") == id);
    events.update(0, {});
    REQUIRE(sink.voices.size() == 1);
    const Recorded &first = sink.voices.at(1);
    CHECK((first.request.file == "0:0:7" && !first.request.spatial && !first.request.loop));
    // -6 (instrument) + 3 (track) - 2 (master) - 40 (Wind at its minimum on the track)
    CHECK(db(first.gain) == Approx(-45).margin(0.01));
    events.update(0.05f, {});
    CHECK(sink.voices.size() == 1);
    events.update(0.06f, {}); // past 4800 frames: the playlist plays one of its two sounds an octave up
    REQUIRE(sink.voices.size() == 2);
    const Recorded &second = sink.voices.at(2);
    CHECK((second.request.file == "0:0:8" || second.request.file == "0:0:9"));
    CHECK(second.request.pitch == Approx(2));

    events.parameter(id, "wind", 1);
    events.update(0.01f, {});
    CHECK(db(sink.voices.at(1).gain) == Approx(-5).margin(0.01));
    events.volume(id, 0.5f);
    events.update(0.01f, {});
    CHECK(sink.voices.at(1).gain == Approx(std::pow(10.f, -5 / 20.f) * 0.5f));

    events.update(0.5f, {}); // past 24000 frames: the first clip ends and its sound is cut
    CHECK(sink.voices.at(1).stopFade > 0);
    CHECK(events.playing(id));
    events.update(1.0f, {}); // every clip has ended
    CHECK(!events.playing(id));
}

TEST_CASE("a positioned event: distance curves and the spatializer's inverse rolloff attenuate, the mixer pans")
{
    for (const bool curve : {false, true})
    {
        Sink sink;
        SoundEvents events(sink, file, 2);
        events.addStrings(names());
        events.addBank(bank(false, curve));
        const uint32_t id = events.play("test/shot", storm_audio::Vec3{25, 0, 0}, 0, 1);
        events.update(0, {});
        const Recorded &v = sink.voices.at(1);
        CHECK((v.request.spatial && v.request.minDistance > 1e6f));
        const float rolloff = 20 * std::log10(2.f / 25); // minimum 2 m, at 25 m (inside the 30 m maximum)
        CHECK(db(v.gain) == Approx(-45 + rolloff + (curve ? -10 : 0)).margin(0.01)); // the curve: -10 dB at 25 m
        events.position(id, {100, 0, 0});
        events.update(0.01f, {});
        CHECK(sink.voices.at(1).request.position.x == 100);
        if (curve)
            CHECK(sink.voices.at(1).gain == 0); // below -80 dB at 100 m: silent
        else
            CHECK(db(sink.voices.at(1).gain) == Approx(-45 + 20 * std::log10(2.f / 30)).margin(0.01));
    }
}

TEST_CASE("a loop region repeats until the event stops")
{
    Sink sink;
    SoundEvents events(sink, file, 3);
    events.addStrings(names());
    events.addBank(bank(true, false));
    const uint32_t id = events.play("test/shot", std::nullopt, 0.25f, 1);
    events.update(0, {});
    REQUIRE(sink.voices.size() == 2);
    CHECK(sink.voices.at(1).request.fade == Approx(0.25f));
    const Recorded &looping = sink.voices.at(2);
    CHECK((looping.request.file == "0:0:10" && looping.request.loop));
    for (int i = 0; i < 25; ++i)
        events.update(0.1f, {});      // 2.5 s: two laps of the 2 s region
    CHECK(sink.voices.at(2).playing); // the looping sound is not restarted
    size_t firsts = 0, loops = 0;
    for (const auto &[v, r] : sink.voices)
    {
        firsts += r.request.file == "0:0:7";
        loops += r.request.file == "0:0:10";
    }
    CHECK(firsts == 2); // the one-shot at frame 0 played once per lap
    CHECK(loops == 1);
    events.pause(id, true);
    CHECK(sink.voices.at(2).paused);
    events.pause(id, false);
    events.stop(id, 0.5f);
    CHECK(sink.voices.at(2).stopFade == 0.5f);
    events.update(0.01f, {});
    CHECK(!events.playing(id));
    CHECK(events.find("test/shot") == 0);
}
