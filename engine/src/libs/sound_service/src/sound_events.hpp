#pragma once
// Sound events: a game's FMOD Studio banks played by event name (README.md "Sound events"). The bank data says which
// sounds an event plays, when, how loud and how a parameter changes that; this class turns it into mixer voices.
// It never touches the mixer itself: a VoiceSink plays, and a function names the file of a bank sample.

#include "audio_import/audio_import.hpp"
#include "service_backend.hpp"

#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace storm::sound
{
struct VoiceRequest
{
    std::string file;
    storm_audio::Make make; // writes the file, if it does not exist yet
    bool loop = false, spatial = false;
    float gain = 1, pitch = 1, fade = 0; // fade: seconds of fade-in
    float minDistance = 1, maxDistance = 10000;
    storm_audio::Vec3 position;
};

class VoiceSink
{
  public:
    virtual ~VoiceSink() = default;
    // 0 when the voice cannot play (the sink reports why).
    virtual uint32_t play(const VoiceRequest &) = 0;
    virtual void stop(uint32_t voice, float fadeSeconds) = 0;
    virtual void gain(uint32_t voice, float gain) = 0;
    virtual void position(uint32_t voice, storm_audio::Vec3 position) = 0;
    virtual void pause(uint32_t voice, bool paused) = 0;
    virtual bool playing(uint32_t voice) const = 0;
};

class SoundEvents
{
  public:
    struct Sample
    {
        std::string file;
        storm_audio::Make make; // writes the file, if it does not exist yet
    };
    // The file of sample `waveform` of bank `bank` (an index of addBank's order).
    using SampleFile = std::function<Sample(size_t bank, const audio_import::BankWaveform &)>;

    SoundEvents(VoiceSink &sink, SampleFile sampleFile, uint32_t seed);

    // Event names come from the string table (path/GUID pairs); lookups ignore case and the "event:/" prefix.
    void addStrings(const std::vector<audio_import::StringEntry> &strings);
    void addBank(audio_import::BankEvents bank);
    bool empty() const
    {
        return events_.empty();
    }

    // Instance id, or 0 for an event no bank holds (logged once per name).
    uint32_t play(const std::string &name, std::optional<storm_audio::Vec3> position, float fadeSeconds, float volume);
    void stop(uint32_t instance, float fadeSeconds);
    void volume(uint32_t instance, float volume);
    void pause(uint32_t instance, bool paused);
    void parameter(uint32_t instance, const std::string &name, float value);
    void position(uint32_t instance, storm_audio::Vec3 position);
    // Stops every instance of the event.
    void release(const std::string &name);
    // The oldest playing instance of the event, or 0.
    uint32_t find(const std::string &name) const;
    bool playing(uint32_t instance) const;
    bool has(const std::string &name) const
    {
        return lookup(name).has_value();
    }

    // Advances the timelines by `seconds`: starts placements that are due, laps loop regions, follows the parameters
    // and the listener distance, and forgets instances whose sounds have all ended.
    void update(float seconds, storm_audio::Vec3 listener);

  private:
    struct EventRef
    {
        size_t bank, event;
    };
    struct Voice
    {
        size_t placement;
        uint32_t id;
        uint32_t instrument; // the waveform instrument that sounds (a playlist's pick)
        double end;          // timeline frame at which the placement's clip ends
        bool cut = false;    // its clip ended: fading out
    };
    struct Instance
    {
        uint32_t id;
        EventRef event;
        std::optional<storm_audio::Vec3> position;
        float volume = 1;
        float fadeIn = 0, elapsed = 0; // seconds
        bool paused = false, stopping = false;
        double cursor = 0; // timeline frames at 48 kHz within the current lap
        std::vector<bool> started;
        std::vector<Voice> voices;
        std::map<std::string, float> parameters; // lower-case name -> value
    };

    const audio_import::BankEvent &event(const EventRef &ref) const;
    std::optional<EventRef> lookup(const std::string &name) const;
    void start(Instance &instance, size_t placement, storm_audio::Vec3 listener);
    float gain(const Instance &instance, const Voice &voice, storm_audio::Vec3 listener) const;
    float parameterValue(const Instance &instance, const audio_import::BankParameter &parameter,
                         storm_audio::Vec3 listener) const;
    Instance *instance(uint32_t id);

    VoiceSink &sink_;
    SampleFile sampleFile_;
    std::mt19937 random_;
    std::vector<audio_import::BankEvents> banks_;
    std::map<std::string, audio_import::Guid> names_; // lower-case path without "event:/" -> GUID
    std::map<audio_import::Guid, EventRef> events_;
    std::map<uint32_t, Instance> instances_;
    std::set<std::string> reported_, played_;
    uint32_t next_ = 1;
};
} // namespace storm::sound
