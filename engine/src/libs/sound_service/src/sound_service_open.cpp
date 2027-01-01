#include "sound_service.h"
#include "core.h"
#include "platform/frame_work.hpp"
#include "storm_glm.h"
#include "v_file_service.h"
#include "fs.h"
#include "file_read.hpp"
#include "preload.hpp"
#include <atomic>
#include <format>
#include <fstream>
#include <thread>
#include <spdlog/spdlog.h>

namespace
{
// A sound in the preloading's list: its file, and a bank's sample from the cache's folder of them on, as the list
// outlives where the cache is.
constexpr std::string_view kBankSample = "bank:";
std::string BankSamples()
{
    return (fs::GetCachePath() / "Sounds" / "").string();
}
std::string ListedSound(const std::string &file)
{
    const std::string samples = BankSamples();
    return file.starts_with(samples) ? std::string(kBankSample) + file.substr(samples.size()) : file;
}
std::string SoundOfList(const std::string &name)
{
    return name.starts_with(kBankSample) ? BankSamples() + name.substr(kBankSample.size()) : name;
}
} // namespace

// The mixer as the sound events' voice sink: event voices are ordinary FX voices.
class SoundService::MixerVoices final : public storm::sound::VoiceSink
{
  public:
    explicit MixerVoices(SoundService &service) : service_(service)
    {
    }
    uint32_t play(const storm::sound::VoiceRequest &r) override
    {
        storm_audio::Play p;
        p.spatial = r.spatial;
        p.loop = r.loop;
        p.category = VOLUME_FX;
        p.volume = r.gain;
        p.pitch = r.pitch * service_.fPitch;
        p.fade = r.fade;
        p.minDistance = r.minDistance;
        p.maxDistance = r.maxDistance;
        p.position = r.position;
        const storm::platform::frame_work::SyncScope sync(storm::platform::frame_work::Sync::SoundStart);
        try
        {
            const uint32_t voice = service_.audio->play(r.file, p, r.make);
            storm::preload::Used(storm::preload::Kind::Sound, ListedSound(r.file));
            return voice;
        }
        catch (const storm_audio::MissingFile &e)
        {
            spdlog::error("Sound event sample '{}' cannot play: {}", r.file, e.what());
            return 0;
        }
    }
    void stop(uint32_t voice, float fade) override
    {
        service_.audio->stop(voice, fade);
    }
    void gain(uint32_t voice, float gain) override
    {
        service_.audio->volume(voice, gain);
    }
    void position(uint32_t voice, storm_audio::Vec3 p) override
    {
        const float xyz[3] = {p.x, p.y, p.z};
        service_.audio->spatial(voice, SM_POSITION, xyz);
    }
    void pause(uint32_t voice, bool paused) override
    {
        paused ? service_.audio->pause(voice) : service_.audio->resume(voice);
    }
    bool playing(uint32_t voice) const override
    {
        return service_.audio->playing(voice);
    }

  private:
    SoundService &service_;
};

namespace
{
std::string SoundFile(const std::string &name)
{
    return fio->ConvertPathResource(("resource\\sounds\\" + name).c_str());
}
} // namespace

class SoundService::Ahead final : public storm::preload::Provider
{
  public:
    Ahead(SoundService &service, uint64_t stream_bytes) : service_(service), stream_bytes_(stream_bytes)
    {
        storm::preload::Register(storm::preload::Kind::Sound, this);
    }
    ~Ahead() override
    {
        storm::preload::Register(storm::preload::Kind::Sound, nullptr);
    }
    // The files of the aliases; a bank's events have no rules, they are learnt.
    std::vector<Found> Find(std::string_view prefix) override
    {
        std::vector<Found> found;
        for (const tAlias &alias : service_.Aliases)
            if (alias.Name.starts_with(prefix))
                for (const std::string &file : alias.soundFiles.values())
                {
                    std::string path = SoundFile(file);
                    std::error_code ec;
                    // A wave file's size is about what the mixer holds of it; a long one it streams.
                    if (const auto size = std::filesystem::file_size(path, ec); !ec && size <= stream_bytes_)
                        found.push_back({std::move(path), {size, 2 + 4e-6f * static_cast<float>(size)}});
                }
        return found;
    }
    bool Prepare(const std::string &name) override
    {
        try
        {
            const std::string file = SoundOfList(name);
            service_.audio->prepareAhead(file, service_.BankSampleMake(file));
            return true;
        }
        catch (const storm_audio::MissingFile &)
        {
            return false;
        }
    }
    void Cancel() override
    {
        service_.audio->dropAhead();
    }
    bool InBackground() const override
    {
        return true;
    }

  private:
    SoundService &service_;
    uint64_t stream_bytes_;
};

SoundService::SoundService()
    : bShowDebugInfo(false), initialized(false), fFXVolume(.5f), fMusicVolume(.5f), fSpeechVolume(.5f), fPitch(1)
{
}
SoundService::~SoundService() = default;
bool SoundService::Init()
{
    rs = static_cast<VRenderer *>(core.GetService("Renderer"));
    if (!rs)
        return false;
    try
    {
        unsigned budget = 64;
        auto ini = fio->OpenIniFile(core.EngineIniFileName());
        if (ini)
        {
            fadeTimeInSeconds = ini->GetFloat("sound", "fade_time", .5f);
            budget = std::clamp(ini->GetInt("sound", "physical_voices", 64), 2, 128);
        }
        // [sound] cache_mb: decoded samples kept for reuse (LRU). stream_threshold_mb:
        // longer samples are streamed instead of decoded. async_decode=0 restores
        // decoding inside SoundPlay. See android/audio/README.md.
        storm_audio::Limits limits;
        if (ini)
        {
            limits.cacheBytes = uint64_t(std::clamp(ini->GetInt("sound", "cache_mb", 48), 4, 512)) * 1024 * 1024;
            limits.streamBytes =
                uint64_t(std::clamp(ini->GetInt("sound", "stream_threshold_mb", 2), 1, 64)) * 1024 * 1024;
            limits.asyncDecode = ini->GetInt("sound", "async_decode", 1) != 0;
        }
        try
        {
            audio = std::make_unique<storm_audio::Mixer>(false, budget, limits);
        }
        catch (const std::exception &e)
        {
            // No output device the process can open: the game runs silent, said once. Init still succeeds: a refused
            // Init drops the service (core InitService) and every later GetService("SoundService") would try again.
            spdlog::error("Audio: no output device ({}): the game runs without sound", e.what());
            return true;
        }
        core.Trace("Open audio: miniaudio 0.11.23 + stb_vorbis, %u physical voices, %u MiB sample cache, stream above "
                   "%u MiB, %s decode",
                   budget, unsigned(limits.cacheBytes >> 20), unsigned(limits.streamBytes >> 20),
                   limits.asyncDecode ? "background" : "inline");
        InitAliases();
        LoadSoundBanks();
        CreateEntityIfNeed();
        ahead = std::make_unique<Ahead>(*this, limits.streamBytes);
        initialized = true;
        return true;
    }
    catch (const std::exception &e)
    {
        core.Trace("Audio initialization failed: %s", e.what());
        audio.reset();
        return false;
    }
}
void SoundService::RunStart()
{
    if (!audio)
        return;
    glm::mat4 view;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    storm::math::invertRigid(view);
    SetCameraPosition(storm::math::pos(view));
    SetCameraOrientation(storm::math::vz(view), storm::math::vy(view));
    try
    {
        if (events)
        {
            const auto now = std::chrono::steady_clock::now();
            const float seconds = lastEventUpdate == std::chrono::steady_clock::time_point{}
                                      ? 0
                                      : std::chrono::duration<float>(now - lastEventUpdate).count();
            lastEventUpdate = now;
            events->update(seconds, listenerPos);
        }
        audio->update(false); // RunEnd ranks the frame's final gains once.
        for (unsigned slot : audio->takeEnded())
            core.Event("SoundEnded", "l", slot + 2); // Preserve legacy event payload.
        for (const auto &failure : audio->takeFailures())
            core.Trace("Audio decode failed '%s': %s", failure.path.c_str(), failure.reason.c_str());
        for (const auto &read : audio->takeReads())
        {
            if (!read.bytes)
                continue; // streamed: nothing to keep
            const storm::preload::Cost cost{read.bytes, static_cast<float>(read.ms)};
            const std::string name = ListedSound(read.path);
            read.ahead ? storm::preload::Prepared(storm::preload::Kind::Sound, name, cost)
                       : storm::preload::Read(storm::preload::Kind::Sound, name, cost);
        }
        ProcessSoundSchemes();
    }
    catch (const std::exception &e)
    {
        core.Trace("Audio update failed: %s", e.what());
    }
}
void SoundService::RunEnd()
{
    if (audio)
    {
        try
        {
            audio->update();
        }
        catch (const std::exception &e)
        {
            core.Trace("Audio update failed: %s", e.what());
        }
    }
}
TSD_ID SoundService::SoundPlay(const char *name, eSoundType type, eVolumeType category, bool simpleCache, bool looped,
                               bool cached, int32_t time, const glm::vec3 *pos, float minDistance, float maxDistance,
                               int32_t loopPause, float volume, int32_t priority, int32_t startMs)
{
    // The game's scripts pass "" for "no sound" (e.g. CreateLocationParticles(..., "")).
    if (!audio || !name || !*name)
        return 0;
    std::string file = name;
    if (!strchr(name, '\\'))
    {
        int index = GetAliasIndexByName(name);
        if (index >= 0 && !Aliases[index].soundFiles.empty())
        {
            auto &a = Aliases[index];
            file = GetRandomName(&a);
            minDistance = a.fMinDistance;
            maxDistance = a.fMaxDistance;
            priority = a.iPrior;
            if (a.fVolume > 0)
                volume = a.fVolume;
        }
    }
    file = SoundFile(file);
    if (missingFiles.count(file))
        return 0;
    storm_audio::Play p;
    p.stream = type == MP3_STEREO;
    p.spatial = type == PCM_3D; // MP3_3D retains its legacy non-spatial behavior.
    p.category = category;
    p.loop = looped;
    p.paused = simpleCache;
    p.volume = volume;
    p.pitch = fPitch;
    p.priority = priority;
    p.fade = std::max(0, time) * .001f;
    p.start = static_cast<float>(startMs) * .001f;
    // Legacy defaults were zero/zero (undefined attenuation). Use explicit
    // finite defaults; retain alias/caller distances when supplied.
    p.minDistance = minDistance > 0 ? minDistance : 1.f;
    p.maxDistance = maxDistance > p.minDistance ? maxDistance : 10000.f;
    if (pos)
        p.position = {pos->x, pos->y, pos->z};
    const storm::platform::frame_work::SyncScope sync(storm::platform::frame_work::Sync::SoundStart);
    try
    {
        const TSD_ID voice(audio->play(file, p));
        // Music is streamed, and a line of speech is heard once.
        if (category == VOLUME_FX && !p.stream)
            storm::preload::Used(storm::preload::Kind::Sound, file);
        return voice;
    }
    catch (const storm_audio::MissingFile &e)
    {
        missingFiles.insert(file);
        core.Trace("Audio load/play failed '%s': %s (requested as '%s'; reported once, not retried)", file.c_str(),
                   e.what(), name);
        return 0;
    }
    catch (const std::exception &e)
    {
        core.Trace("Audio load/play failed '%s': %s", file.c_str(), e.what());
        return 0;
    }
}
void SoundService::SoundSet3DParam(TSD_ID id, eSoundMessage message, const void *value)
{
    if (audio)
        audio->spatial(uint32_t(int32_t(id)), message, value);
}
void SoundService::SoundStop(TSD_ID id, int32_t time)
{
    if (audio)
        audio->stop(uint32_t(int32_t(id)), std::max(0, time) * .001f);
}
void SoundService::SoundSetVolume(TSD_ID id, float value)
{
    if (audio)
        audio->volume(uint32_t(int32_t(id)), value);
}
bool SoundService::SoundIsPlaying(TSD_ID id)
{
    return audio && audio->playing(uint32_t(int32_t(id)));
}
void SoundService::SoundResume(TSD_ID id, int32_t)
{
    if (audio)
        audio->resume(id.master() || id.index() == 0 || int32_t(id) == -1 ? 0 : uint32_t(int32_t(id)));
}
void SoundService::SoundPause(TSD_ID id)
{
    if (audio)
        audio->pause(id.master() || id.index() == 0 || int32_t(id) == -1 ? 0 : uint32_t(int32_t(id)));
}

void SoundService::LoadSoundBanks()
{
    const std::filesystem::path dir = fio->ConvertPathResource("resource\\sounds\\banks");
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec))
        return; // the game has no sound banks: no sound events (its sounds are the aliases' files)
    const auto started = std::chrono::steady_clock::now();
    std::vector<storm::audio_import::BankEvents> loaded;
    std::vector<storm::audio_import::StringEntry> strings;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(dir))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".bank")
            continue;
        try
        {
            const auto file = storm::io::ReadFile<storm::audio_import::Bytes>(entry.path());
            if (!file)
                throw storm::audio_import::ImportError("the file cannot be read");
            const storm::audio_import::Bytes &bytes = *file;
            if (entry.path().filename().string().ends_with(".strings.bank"))
            {
                auto table = storm::audio_import::readStringTable(bytes);
                strings.insert(strings.end(), table.begin(), table.end());
                continue;
            }
            auto data = storm::audio_import::readBankEvents(bytes);
            if (data.events.empty())
                continue; // Master.bank: buses only
            std::vector<std::vector<BankSample>> images;
            for (const auto image : storm::audio_import::findFsb5(bytes))
            {
                const auto fsb = storm::audio_import::parseFsb5(image);
                if (fsb.codec != static_cast<uint32_t>(storm::audio_import::Fsb5Codec::Vorbis))
                    throw storm::audio_import::ImportError(
                        std::format("FSB5 codec {} is not supported (only Vorbis)", fsb.codec));
                auto &samples = images.emplace_back();
                for (auto sample : fsb.samples)
                {
                    const uint64_t offset = static_cast<uint64_t>(sample.data.data() - bytes.data());
                    const uint64_t size = sample.data.size();
                    sample.data = {};
                    samples.push_back({std::move(sample), offset, size});
                }
            }
            loaded.push_back(std::move(data));
            bankFiles.push_back(entry.path());
            // Named by the bank's size and time, so a changed bank converts again.
            bankFolders.push_back(fs::GetCachePath() / "Sounds" /
                                  std::format("{}-{}-{}", entry.path().stem().string(), entry.file_size(),
                                              entry.last_write_time().time_since_epoch().count()));
            bankSamples.push_back(std::move(images));
        }
        catch (const std::exception &e)
        {
            core.Trace("Sound bank '%s' unreadable, its events will not play: %s", entry.path().string().c_str(),
                       e.what());
        }
    }
    if (loaded.empty())
    {
        core.Trace("Sound banks folder '%s' holds no events", dir.string().c_str());
        return;
    }
    eventVoices = std::make_unique<MixerVoices>(*this);
    events = std::make_unique<storm::sound::SoundEvents>(
        *eventVoices, [this](size_t bank, const auto &waveform) { return BankSampleFile(bank, waveform); },
        std::random_device{}());
    events->addStrings(strings);
    size_t count = 0;
    for (auto &bank : loaded)
    {
        count += bank.events.size();
        events->addBank(std::move(bank));
    }
    core.Trace("Sound events: %zu events in %zu banks, %zu names, read in %.0f ms", count, bankFiles.size(),
               strings.size(),
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
}

namespace
{
// The sample's bytes in the bank as an Ogg file: a few milliseconds, on the mixer's worker.
void ConvertBankSample(const std::filesystem::path &bank, uint64_t offset, uint64_t size,
                       storm::audio_import::Fsb5Sample sample, const std::filesystem::path &ogg)
{
    namespace ai = storm::audio_import;
    const auto started = std::chrono::steady_clock::now();
    ai::Bytes data(size);
    std::ifstream in(bank, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(offset));
    if (!in.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(data.size())))
        throw ai::ImportError("cannot read the sample from " + bank.string());
    sample.data = data;
    const ai::Bytes bytes = ai::remuxFsb5Vorbis(sample, ai::VorbisSetupTable::builtIn());
    std::filesystem::create_directories(ogg.parent_path());
    const auto part = std::filesystem::path(ogg).concat(".part");
    std::ofstream out(part, std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out)
    {
        // A full storage: no cut file is left to be taken for the sample later.
        std::error_code ignored;
        std::filesystem::remove(part, ignored);
        throw ai::ImportError("cannot write the sample to " + part.string());
    }
    std::filesystem::rename(part, ogg);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    static std::atomic<double> slowest{0};
    if (ms > slowest)
    {
        slowest = ms; // each new slowest one, to see the cost of a first play
        spdlog::info("Sound sample '{}' of '{}' converted into the cache in {:.1f} ms ({} KB)", sample.name,
                     bank.filename().string(), ms, bytes.size() / 1024);
    }
}
} // namespace

// The Ogg file of a bank sample under the cache root, made from the sample's bytes in the bank when it first plays.
storm::sound::SoundEvents::Sample SoundService::BankSampleFile(size_t bank,
                                                               const storm::audio_import::BankWaveform &waveform)
{
    const BankSample &entry = bankSamples.at(bank).at(waveform.image).at(waveform.sample);
    const auto ogg = bankFolders.at(bank) / std::format("{}-{}.ogg", waveform.image, waveform.sample);
    return {ogg.string(), [file = bankFiles.at(bank), entry, ogg] {
                ConvertBankSample(file, entry.offset, entry.size, entry.sample, ogg);
            }};
}

storm_audio::Make SoundService::BankSampleMake(const std::filesystem::path &ogg)
{
    const auto folder = std::ranges::find(bankFolders, ogg.parent_path());
    if (folder == bankFolders.end())
        return {};
    const size_t bank = static_cast<size_t>(folder - bankFolders.begin());
    const auto &images = bankSamples.at(bank);
    for (uint32_t image = 0; image < images.size(); ++image)
        for (uint32_t sample = 0; sample < images[image].size(); ++sample)
            if (ogg.filename() == std::format("{}-{}.ogg", image, sample))
                return BankSampleFile(bank, {.image = image, .sample = sample}).make;
    return {};
}

uint32_t SoundService::EventPlay(const char *name, const glm::vec3 *position, int32_t fadeMs, float volume)
{
    if (!events)
    {
        // Without an output device there are no banks either: that was said once at Init.
        if (audio && missingFiles.insert(std::string("event:") + name).second)
            spdlog::warn("Sound event '{}': the game has no sound banks; not played", name);
        return 0;
    }
    std::optional<storm_audio::Vec3> at;
    if (position)
        at = storm_audio::Vec3{position->x, position->y, position->z};
    return events->play(name, at, std::max(0, fadeMs) * .001f, volume);
}
void SoundService::EventStop(uint32_t id, int32_t fadeMs)
{
    if (events)
        events->stop(id, std::max(0, fadeMs) * .001f);
}
void SoundService::EventSetVolume(uint32_t id, float volume)
{
    if (events)
        events->volume(id, volume);
}
void SoundService::EventPause(uint32_t id, bool paused)
{
    if (events)
        events->pause(id, paused);
}
void SoundService::EventSetParameter(uint32_t id, const char *name, float value)
{
    if (events)
        events->parameter(id, name, value);
}
void SoundService::EventSetPosition(uint32_t id, const glm::vec3 &position)
{
    if (events)
        events->position(id, {position.x, position.y, position.z});
}
void SoundService::EventRelease(const char *name)
{
    if (events)
        events->release(name);
}
uint32_t SoundService::EventFind(const char *name)
{
    return events ? events->find(name) : 0;
}
bool SoundService::EventPlaying(uint32_t id)
{
    return events && events->playing(id);
}
bool SoundService::HasEvent(const char *name)
{
    return events && events->has(name);
}

// These four legacy entry points intentionally retain their existing behavior.
TSD_ID SoundService::SoundDuplicate(TSD_ID)
{
    return 0;
}
void SoundService::SoundRestart(TSD_ID)
{
}
void SoundService::SoundRelease(TSD_ID)
{
}
float SoundService::SoundGetPosition(TSD_ID)
{
    return 0;
}
void SoundService::SetEnabled(bool)
{
}
void SoundService::SetMasterVolume(float fx, float music, float speech)
{
    fFXVolume = std::clamp(fx, 0.f, 1.f);
    fMusicVolume = std::clamp(music, 0.f, 1.f);
    fSpeechVolume = std::clamp(speech, 0.f, 1.f);
    if (audio)
        audio->categories(fFXVolume, fMusicVolume, fSpeechVolume);
}
void SoundService::GetMasterVolume(float *fx, float *music, float *speech)
{
    *fx = fFXVolume;
    *music = fMusicVolume;
    *speech = fSpeechVolume;
}
void SoundService::SetPitch(float value)
{
    fPitch = std::max(0.f, value);
    if (audio)
        audio->pitch(fPitch);
}
float SoundService::GetPitch()
{
    return fPitch;
}
void SoundService::SetCameraPosition(const glm::vec3 &p)
{
    listenerPos = {p.x, p.y, p.z};
    if (audio)
        audio->listener(listenerPos, listenerForward, listenerUp);
}
void SoundService::SetCameraOrientation(const glm::vec3 &nose, const glm::vec3 &head)
{
    auto f = storm::math::normalizeOrZero(nose);
    auto u = storm::math::normalizeOrZero(head);
    listenerForward = {f.x, f.y, f.z};
    listenerUp = {u.x, u.y, u.z};
    if (audio)
        audio->listener(listenerPos, listenerForward, listenerUp);
}
// Focus and lifecycle changes stop and start the audio device; the platform may refuse
// (AAudio/OpenSL error). The game goes on: a device that did not start leaves the game silent
// until the next focus change or resume starts it again.
void SoundService::SetActiveWithFade(bool active)
{
    if (!audio)
        return;
    if (const ma_result r = audio->active(active, fadeTimeInSeconds); r != MA_SUCCESS)
        spdlog::error("Audio device did not {}: {} ({}); {}", active ? "start" : "stop", ma_result_description(r),
                      int(r),
                      active ? "no sound until the next focus change or resume starts it"
                             : "the faded-out device keeps running silently");
}
void SoundService::SetDucking(float gain)
{
    if (audio)
        audio->duck(gain);
}
uint64_t SoundService::TrimCaches()
{
    if (!audio)
        return 0;
    try
    {
        return audio->trim(0);
    }
    catch (const std::exception &e)
    {
        core.Trace("Audio cache trim failed: %s", e.what());
        return 0;
    }
}
namespace
{
class OpenSoundStream final : public VSoundStream
{
  public:
    explicit OpenSoundStream(std::unique_ptr<storm_audio::PcmStream> stream) : stream(std::move(stream))
    {
    }
    uint32_t Write(const float *pcm, uint32_t frames) override
    {
        return stream->write(pcm, frames);
    }
    uint64_t PlayedFrames() override
    {
        return stream->played();
    }
    void SetPaused(bool paused) override
    {
        stream->pause(paused);
    }
    void SetVolume(float volume) override
    {
        stream->volume(volume);
    }

  private:
    std::unique_ptr<storm_audio::PcmStream> stream;
};
} // namespace
std::unique_ptr<VSoundStream> SoundService::CreatePcmStream()
{
    if (!audio)
        return nullptr;
    return std::make_unique<OpenSoundStream>(audio->stream(VSoundStream::kRate));
}
void SoundService::DebugDraw()
{
    if (core.Controls->GetDebugAsyncKeyState('J') < 0)
    {
        bShowDebugInfo = !bShowDebugInfo;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if (!bShowDebugInfo || !audio)
        return;
    rs->Print(0, 0, "Open audio: physical %u / logical %u; CPU/memory metrics unavailable", audio->physicalCount(),
              audio->logicalCount());
    rs->Print(0, 16, "Sound schemes %u", unsigned(SoundSchemeChannels.size()));
}
