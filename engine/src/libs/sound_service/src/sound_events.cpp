#include "sound_events.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace storm::sound
{
namespace
{
using namespace storm::audio_import;

constexpr double kFrameRate = 48000; // FMOD Studio timeline positions
constexpr double kNever = std::numeric_limits<double>::infinity();
// A clip that ends cuts its sound with this fade, so the cut does not click.
constexpr float kClipFade = 0.02f;
// Volume curves of the banks bottom out at -80 dB (silence).
constexpr float kSilentDb = -80;

std::string key(std::string name)
{
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    if (name.starts_with("event:/"))
        name.erase(0, 7);
    return name;
}

float evaluate(const std::vector<BankCurvePoint> &points, float x)
{
    if (points.empty())
        return 0;
    if (x <= points.front().x)
        return points.front().y;
    for (size_t i = 1; i < points.size(); ++i)
        if (x <= points[i].x)
        {
            const auto &a = points[i - 1], &b = points[i];
            const float t = b.x > a.x ? (x - a.x) / (b.x - a.x) : 1;
            return a.y + (b.y - a.y) * t; // the points' shape field is not read: straight segments in dB
        }
    return points.back().y;
}

float distance(storm_audio::Vec3 a, storm_audio::Vec3 b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}
} // namespace

SoundEvents::SoundEvents(VoiceSink &sink, SampleFile sampleFile, uint32_t seed)
    : sink_(sink), sampleFile_(std::move(sampleFile)), random_(seed)
{
}

void SoundEvents::addStrings(const std::vector<StringEntry> &strings)
{
    for (const auto &s : strings)
        if (s.path.starts_with("event:/"))
            names_[key(s.path)] = s.guid;
}

void SoundEvents::addBank(BankEvents bank)
{
    const size_t index = banks_.size();
    for (size_t e = 0; e < bank.events.size(); ++e)
        events_[bank.events[e].guid] = {index, e};
    banks_.push_back(std::move(bank));
}

const BankEvent &SoundEvents::event(const EventRef &ref) const
{
    return banks_[ref.bank].events[ref.event];
}

std::optional<SoundEvents::EventRef> SoundEvents::lookup(const std::string &name) const
{
    const auto n = names_.find(key(name));
    if (n == names_.end())
        return std::nullopt;
    const auto e = events_.find(n->second);
    if (e == events_.end())
        return std::nullopt;
    return e->second;
}

SoundEvents::Instance *SoundEvents::instance(uint32_t id)
{
    const auto it = instances_.find(id);
    return it == instances_.end() ? nullptr : &it->second;
}

uint32_t SoundEvents::play(const std::string &name, std::optional<storm_audio::Vec3> position, float fadeSeconds,
                           float volume)
{
    const auto ref = lookup(name);
    if (!ref)
    {
        if (reported_.insert(key(name)).second)
            spdlog::warn("Sound event '{}': no sound bank of the game holds it; not played", name);
        return 0;
    }
    Instance inst;
    inst.fadeIn = std::max(0.0f, fadeSeconds);
    inst.id = next_++;
    inst.event = *ref;
    inst.position = position;
    inst.volume = volume;
    inst.started.assign(event(*ref).placements.size(), false);
    const uint32_t id = inst.id;
    instances_.emplace(id, std::move(inst));
    if (played_.insert(key(name)).second) // once per event: which events a session used, without a line per shot
        spdlog::info("Sound event '{}' plays ({} placements{}{})", name, event(*ref).placements.size(),
                     position ? ", positioned" : "", event(*ref).loopRegion ? ", looping" : "");
    return id;
}

void SoundEvents::start(Instance &inst, size_t placement, storm_audio::Vec3 listener)
{
    const BankEvents &bank = banks_[inst.event.bank];
    const BankEvent &ev = event(inst.event);
    const BankPlacement &p = ev.placements[placement];
    const BankInstrument &placed = bank.instruments[p.instrument];
    inst.started[placement] = true;
    if (placed.probability < 100 && std::uniform_real_distribution<float>(0, 100)(random_) >= placed.probability)
        return;
    uint32_t sounding = p.instrument;
    for (int depth = 0; bank.instruments[sounding].kind == BankInstrument::Kind::Multi; ++depth)
    {
        const auto &list = bank.instruments[sounding].playlist;
        if (list.empty() || depth > 8)
        {
            spdlog::error("Sound event {}: playlist {} has nothing to play", ev.guid.toString(),
                          bank.instruments[sounding].guid.toString());
            return;
        }
        float total = 0;
        for (const auto &[index, weight] : list)
            total += weight;
        float pick = std::uniform_real_distribution<float>(0, total)(random_);
        sounding = list.back().first;
        for (const auto &[index, weight] : list)
            if ((pick -= weight) < 0)
            {
                sounding = index;
                break;
            }
    }
    const BankInstrument &sound = bank.instruments[sounding];
    VoiceRequest request;
    try
    {
        Sample sample = sampleFile_(inst.event.bank, sound.waveform);
        request.file = std::move(sample.file);
        request.make = std::move(sample.make);
    }
    catch (const std::exception &e)
    {
        spdlog::error("Sound event {}: sample {}:{} unavailable: {}", ev.guid.toString(), sound.waveform.image,
                      sound.waveform.sample, e.what());
        return;
    }
    request.loop = placed.loop || sound.loop;
    request.pitch = std::exp2((placed.pitchSemitones + (sounding != p.instrument ? sound.pitchSemitones : 0)) / 12);
    if (inst.position)
    {
        // The event's spatializer attenuates (gain()); the mixer only places the sound.
        request.spatial = true;
        request.position = *inst.position;
        request.minDistance = 1e7f;
        request.maxDistance = 1e7f + 1;
    }
    Voice voice{placement, 0, sounding, static_cast<double>(p.start) + p.length};
    if (request.loop && ev.loopRegion && p.start <= ev.loopRegion->first && p.start + p.length >= ev.loopRegion->second)
        voice.end = kNever; // a looping sound across the whole loop region plays until the event stops
    request.gain = gain(inst, voice, listener);
    request.fade = std::max(0.0f, inst.fadeIn - inst.elapsed);
    voice.id = sink_.play(request);
    if (voice.id != 0)
        inst.voices.push_back(voice);
}

float SoundEvents::parameterValue(const Instance &inst, const BankParameter &parameter,
                                  storm_audio::Vec3 listener) const
{
    if (parameter.kind == 16)
        return inst.position ? distance(*inst.position, listener) : 0;
    const auto it = inst.parameters.find(key(parameter.name));
    return std::clamp(it == inst.parameters.end() ? parameter.minimum : it->second, parameter.minimum,
                      parameter.maximum);
}

float SoundEvents::gain(const Instance &inst, const Voice &voice, storm_audio::Vec3 listener) const
{
    const BankEvents &bank = banks_[inst.event.bank];
    const BankEvent &ev = event(inst.event);
    const BankInstrument &placed = bank.instruments[ev.placements[voice.placement].instrument];
    const BankInstrument &sound = bank.instruments[voice.instrument];
    float db = placed.volumeDb + (voice.instrument != ev.placements[voice.placement].instrument ? sound.volumeDb : 0);
    for (const auto &t : bank.tracks)
        if (t.guid == placed.track || t.guid == ev.master)
            db += t.volumeDb;
    for (const auto &a : bank.automations)
    {
        if (a.property != 0 ||
            !(a.target == placed.track || a.target == ev.master || a.target == placed.guid || a.target == sound.guid))
            continue;
        const auto p = std::find_if(bank.parameters.begin(), bank.parameters.end(),
                                    [&](const BankParameter &bp) { return bp.guid == a.parameter; });
        if (p == bank.parameters.end())
            continue; // readBankEvents keeps only automations of the bank's own parameters
        db += evaluate(a.points, parameterValue(inst, *p, listener));
    }
    if (inst.position)
    {
        // Spatializer rolloff between the event's minimum and maximum distance: inverse (FMOD Studio's default
        // curve; the bank's spatializer settings are not read), constant beyond the maximum.
        const float d = std::clamp(distance(*inst.position, listener), ev.minDistance, ev.maxDistance);
        db += 20 * std::log10(ev.minDistance / d);
    }
    if (db <= kSilentDb)
        return 0;
    return std::pow(10.0f, db / 20) * inst.volume;
}

void SoundEvents::stop(uint32_t id, float fadeSeconds)
{
    if (Instance *inst = instance(id))
    {
        inst->stopping = true;
        for (const auto &v : inst->voices)
            sink_.stop(v.id, fadeSeconds);
    }
}

void SoundEvents::volume(uint32_t id, float volume)
{
    if (Instance *inst = instance(id))
        inst->volume = std::max(0.0f, volume);
}

void SoundEvents::pause(uint32_t id, bool paused)
{
    if (Instance *inst = instance(id))
    {
        inst->paused = paused;
        for (const auto &v : inst->voices)
            sink_.pause(v.id, paused);
    }
}

void SoundEvents::parameter(uint32_t id, const std::string &name, float value)
{
    Instance *inst = instance(id);
    if (!inst)
        return;
    const BankEvents &bank = banks_[inst->event.bank];
    const bool known = std::any_of(bank.parameters.begin(), bank.parameters.end(),
                                   [&](const BankParameter &p) { return key(p.name) == key(name); });
    if (!known && reported_.insert("parameter " + key(name)).second)
        spdlog::warn("Sound event parameter '{}': the event's bank has no such parameter; ignored", name);
    inst->parameters[key(name)] = value;
}

void SoundEvents::position(uint32_t id, storm_audio::Vec3 position)
{
    if (Instance *inst = instance(id))
    {
        inst->position = position;
        for (const auto &v : inst->voices)
            sink_.position(v.id, position);
    }
}

void SoundEvents::release(const std::string &name)
{
    const auto ref = lookup(name);
    if (!ref)
        return;
    for (auto &[id, inst] : instances_)
        if (inst.event.bank == ref->bank && inst.event.event == ref->event)
            stop(id, 0);
}

uint32_t SoundEvents::find(const std::string &name) const
{
    const auto ref = lookup(name);
    if (!ref)
        return 0;
    for (const auto &[id, inst] : instances_)
        if (inst.event.bank == ref->bank && inst.event.event == ref->event && !inst.stopping)
            return id;
    return 0;
}

bool SoundEvents::playing(uint32_t id) const
{
    return instances_.count(id) != 0;
}

void SoundEvents::update(float seconds, storm_audio::Vec3 listener)
{
    for (auto it = instances_.begin(); it != instances_.end();)
    {
        Instance &inst = it->second;
        const BankEvent &ev = event(inst.event);
        if (!inst.paused && !inst.stopping)
        {
            inst.cursor += seconds * kFrameRate;
            inst.elapsed += seconds;
            for (auto &v : inst.voices)
                if (!v.cut && v.end <= inst.cursor)
                {
                    sink_.stop(v.id, kClipFade);
                    v.cut = true;
                }
            if (ev.loopRegion && inst.cursor >= ev.loopRegion->second)
            {
                inst.cursor = ev.loopRegion->first + std::fmod(inst.cursor - ev.loopRegion->second,
                                                               double(ev.loopRegion->second - ev.loopRegion->first));
                for (size_t i = 0; i < ev.placements.size(); ++i)
                {
                    const auto &p = ev.placements[i];
                    const bool sustained = std::any_of(inst.voices.begin(), inst.voices.end(), [&](const Voice &v) {
                        return v.placement == i && v.end == kNever && !v.cut && sink_.playing(v.id);
                    });
                    if (p.start >= ev.loopRegion->first && p.start < ev.loopRegion->second && !sustained)
                        inst.started[i] = false;
                }
            }
            for (size_t i = 0; i < ev.placements.size(); ++i)
                if (!inst.started[i] && ev.placements[i].start <= inst.cursor)
                    start(inst, i, listener);
        }
        std::erase_if(inst.voices, [&](const Voice &v) { return !sink_.playing(v.id); });
        for (const auto &v : inst.voices)
            if (!v.cut && !inst.stopping)
                sink_.gain(v.id, gain(inst, v, listener));
        const bool allStarted = std::all_of(inst.started.begin(), inst.started.end(), [](bool s) { return s; });
        if (inst.voices.empty() && (inst.stopping || (!ev.loopRegion && allStarted)))
            it = instances_.erase(it);
        else
            ++it;
    }
}
} // namespace storm::sound
