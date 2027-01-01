// Where the game thread's frame goes: always on, a clock read per phase change and two per entity stage.
//
// The frame interval the renderer reports (bgfx cpuTimeFrame, the effects profile's cpu_frame_ms) contains the wait
// for the render thread and for the display's slot, so it says nothing about the game thread's work. Here every
// frame is split into exclusive phases (Scope: a phase entered inside another takes its time out of the outer one,
// so script events raised from an entity's Execute count as script), and the Execute and Realize stages also per
// entity class (EntityScope, inclusive). EndFrame closes the frame into the windows of its readers:
//
//   * Summary: the "frame work:" line every 30 s next to "frame pacing:", in every session.
//
// A frame that took much longer than the ones around it is also kept by itself (TakeSlow): the "slow frame:" line, a
// stutter's own split at the moment it happened.
//
// A window keeps the means per phase, the per-frame work for percentiles, the slowest frame with its own split, its
// slowest entity and script event and whether a load was running (what a stutter was), and the classes that took the
// most. Work is everything but the two waits.
// The scopes are per thread; only the thread that calls EndFrame (the game thread) is reported. The game thread also
// publishes its running phase, load and entity for the stall watchdog (stall_watch.hpp). Time without a surface (the
// app in the background) is no frame: Restart drops it from the frame it would end in.
#pragma once

#include "loading_transaction.hpp"
#include "platform/stall_watch.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__GNUG__)
#include <cxxabi.h>
#endif

namespace storm::platform::frame_work
{

enum class Phase : uint8_t
{
    Other,    // the main loop outside the phases below: platform events, input
    Hud,      // Android: the UI host's input and the HUD adapters
    Script,   // the script VM: its frame, its events (also those entities raise)
    Load,     // save/load state
    Services, // services' RunStart
    Execute,  // entities' Execute: game logic, physics
    Realize,  // entities' Realize: draw submission
    Controls,
    Present,     // services' RunEnd: the renderer's end of frame (post chain, composite)
    Ui,          // the UI clients' render
    WaitRender,  // bgfx::frame(): the render thread still draws the previous frame (GPU or driver bound), hand-over
    WaitPresent, // the frame gate: the display's slot of the paced frame
    Count,
};

inline constexpr size_t kPhases = static_cast<size_t>(Phase::Count);
inline constexpr const char *kPhaseNames[kPhases] = {"other",    "hud",     "script",      "load",
                                                     "services", "execute", "realize",     "controls",
                                                     "present",  "ui",      "wait_render", "wait_present"};

inline bool IsWork(Phase phase)
{
    return phase != Phase::WaitRender && phase != Phase::WaitPresent;
}

// Synchronous work that makes a frame long wherever it is called from (a script's CreateEntity, an entity's first
// Realize): counted beside the phases, exclusive among themselves (a model's textures count as texture loads), so a
// slow frame says whether it was the game's script or a load inside it.
enum class Sync : uint8_t
{
    None,
    TextureLoad,   // a texture file read and prepared on the game thread (Renderer::TextureLoad)
    ModelLoad,     // a model file (GEOMETRY::CreateGeometry), without its textures
    AnimationLoad, // an animation file (AnimationServiceImp::LoadAnimation)
    ReadBack,      // a render target read back: the queued frame is executed and waited for
    SoundStart,    // a sound started (SoundService): its file found, and what the mixer needs of it at once
    EffectLoad,    // an Effekseer effect read with its materials (efk::LoadEffect), without its textures
    Count,
};
inline constexpr size_t kSyncs = static_cast<size_t>(Sync::Count);
inline constexpr const char *kSyncNames[kSyncs] = {"none",      "texture_load", "model_load", "animation_load",
                                                   "read_back", "sound_start",  "effect_load"};

enum class Reader : uint8_t
{
    Profile,
    Summary,
    Count,
};

using Clock = std::chrono::steady_clock;
using ClassTimes = std::unordered_map<const std::type_info *, int64_t>;

struct Window
{
    uint32_t frames = 0;
    std::array<int64_t, kPhases> sum{}; // ns
    std::vector<float> work_ms;         // per frame, for percentiles
    int64_t worst_work = 0;             // ns: the frame with the most work
    std::array<int64_t, kPhases> worst{};
    const std::type_info *worst_entity = nullptr; // that frame's slowest entity class, its stage and time
    bool worst_entity_realize = false;
    int64_t worst_entity_ns = 0;
    ClassTimes execute, realize;                      // ns per entity class over the window
    std::array<int64_t, kSyncs> sync{}, worst_sync{}; // ns: over the window, of the slowest frame
    std::array<uint32_t, kSyncs> sync_count{}, worst_sync_count{};
    std::string worst_event; // that frame's slowest script event ("" none), where it was raised, its time in the frame
    Phase worst_event_origin = Phase::Script;
    int64_t worst_event_ns = 0;
    bool worst_loading = false; // that frame ended inside a load (the loading transaction or the loading screen)
};

// A slow frame is at least kSlowFrameNs long (five refreshes of 60: a stutter to the eye at any rate the game runs at)
// and kSlowFrameRatio times the frames before it: a scene that is slow throughout has none.
inline constexpr int64_t kSlowFrameNs = 80'000'000;
inline constexpr double kSlowFrameRatio = 1.7;

struct SlowFrame
{
    Window window; // of this frame alone: its worst_* fields
    int64_t frame_ns = 0;
    double usual_ns = 0.0; // the running mean of the frames before it
};

struct State
{
    Clock::time_point mark = Clock::now();
    Clock::time_point restarted{}; // the last Restart: an entity stage open across it counts from there
    Phase current = Phase::Other;
    std::array<int64_t, kPhases> frame{};
    Sync sync = Sync::None; // the synchronous work running now
    Clock::time_point sync_mark{};
    std::array<int64_t, kSyncs> sync_ns{}; // this frame
    std::array<uint32_t, kSyncs> sync_count{};
    ClassTimes execute, realize; // this frame
    const char *event = nullptr; // the outermost script event running (its caller's name, valid while it runs)
    Phase event_origin = Phase::Script;
    Clock::time_point event_mark{}; // the start of its part in this frame
    std::string slowest_event;      // this frame's slowest part of an event
    Phase slowest_event_origin = Phase::Script;
    int64_t slowest_event_ns = 0;
    std::array<Window, static_cast<size_t>(Reader::Count)> windows;
    double usual_ns = 0.0; // the running mean of the frames' whole length, over about 16 of them
    std::optional<SlowFrame> slow;
};

inline State &state()
{
    thread_local State value;
    return value;
}

// Charges the time since the last change to the phase that ran, and makes `phase` the running one.
inline Phase Enter(Phase phase)
{
    State &s = state();
    const Clock::time_point now = Clock::now();
    s.frame[static_cast<size_t>(s.current)] +=
        std::chrono::duration_cast<std::chrono::nanoseconds>(now - s.mark).count();
    s.mark = now;
    if (stall_watch::Publishing())
        stall_watch::PublishPhase(static_cast<uint8_t>(phase),
                                  std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count());
    return std::exchange(s.current, phase);
}

class Scope
{
  public:
    explicit Scope(Phase phase) : previous_(Enter(phase))
    {
    }
    ~Scope()
    {
        Enter(previous_);
    }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

  private:
    Phase previous_;
};

inline Sync EnterSync(Sync sync)
{
    State &s = state();
    const Clock::time_point now = Clock::now();
    if (s.sync != Sync::None)
        s.sync_ns[static_cast<size_t>(s.sync)] +=
            std::chrono::duration_cast<std::chrono::nanoseconds>(now - s.sync_mark).count();
    s.sync_mark = now;
    if (stall_watch::Publishing())
        stall_watch::PublishSync(static_cast<uint8_t>(sync),
                                 std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count());
    return std::exchange(s.sync, sync);
}

class SyncScope
{
  public:
    explicit SyncScope(Sync sync) : previous_(EnterSync(sync))
    {
        ++state().sync_count[static_cast<size_t>(sync)];
    }
    ~SyncScope()
    {
        EnterSync(previous_);
    }
    SyncScope(const SyncScope &) = delete;
    SyncScope &operator=(const SyncScope &) = delete;

  private:
    Sync previous_;
};

// One entity's stage, or a service's run in the stage, by its class (inclusive: the script events it raises are in it
// too).
class EntityScope
{
  public:
    EntityScope(const std::type_info &type, bool realize) : type_(&type), realize_(realize), start_(Clock::now())
    {
        if ((published_ = stall_watch::Publishing()))
            previous_ = stall_watch::PublishEntity(
                type_, realize_,
                std::chrono::duration_cast<std::chrono::nanoseconds>(start_.time_since_epoch()).count());
    }
    ~EntityScope()
    {
        if (published_)
            stall_watch::RestoreEntity(previous_);
        State &s = state();
        (realize_ ? s.realize : s.execute)[type_] +=
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - std::max(start_, s.restarted)).count();
    }
    EntityScope(const EntityScope &) = delete;
    EntityScope &operator=(const EntityScope &) = delete;

  private:
    const std::type_info *type_;
    bool realize_;
    Clock::time_point start_;
    bool published_ = false;
    stall_watch::EntityState previous_{};
};

// The event's part since its mark, as the frame's slowest if it is.
inline void ChargeEvent(State &s, Clock::time_point now)
{
    const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - s.event_mark).count();
    if (ns <= s.slowest_event_ns)
        return;
    s.slowest_event_ns = ns;
    s.slowest_event = s.event;
    s.slowest_event_origin = s.event_origin;
}

// The outermost script event, raised from `origin` (core compiler ProcessEvent), from its start to its end. One that
// spans presents (a load under the loading screen) counts in each frame for its part.
inline void BeginEvent(const char *name, Phase origin, Clock::time_point start)
{
    State &s = state();
    s.event = name;
    s.event_origin = origin;
    s.event_mark = start;
}

inline void EndEvent(Clock::time_point end)
{
    State &s = state();
    if (!s.event)
        return;
    ChargeEvent(s, end);
    s.event = nullptr;
}

// The presented frame ends here (the game thread, after its wait for the display's slot).
inline void EndFrame()
{
    stall_watch::Progress();
    State &s = state();
    Enter(s.current);
    if (s.event)
    {
        ChargeEvent(s, s.mark);
        s.event_mark = s.mark;
    }
    const bool loading = storm::loading::active || storm::loading::screen_up;
    int64_t work = 0;
    for (size_t i = 0; i < kPhases; ++i)
        if (IsWork(static_cast<Phase>(i)))
            work += s.frame[i];
    const std::type_info *slowest = nullptr;
    bool slowest_realize = false;
    int64_t slowest_ns = 0;
    for (const bool realize : {false, true})
        for (const auto &[type, ns] : realize ? s.realize : s.execute)
            if (ns > slowest_ns)
            {
                slowest = type;
                slowest_realize = realize;
                slowest_ns = ns;
            }
    const auto keep = [&](Window &window) {
        window.worst_work = work;
        window.worst = s.frame;
        window.worst_sync = s.sync_ns;
        window.worst_sync_count = s.sync_count;
        window.worst_entity = slowest;
        window.worst_entity_realize = slowest_realize;
        window.worst_entity_ns = slowest_ns;
        window.worst_event.assign(s.slowest_event_ns ? s.slowest_event : std::string());
        window.worst_event_origin = s.slowest_event_origin;
        window.worst_event_ns = s.slowest_event_ns;
        window.worst_loading = loading;
    };
    int64_t whole = 0;
    for (const int64_t ns : s.frame)
        whole += ns;
    s.slow.reset();
    if (!loading && s.usual_ns > 0.0 && whole >= kSlowFrameNs && whole >= kSlowFrameRatio * s.usual_ns)
    {
        keep(s.slow.emplace().window);
        s.slow->frame_ns = whole;
        s.slow->usual_ns = s.usual_ns;
    }
    s.usual_ns = s.usual_ns > 0.0 ? s.usual_ns + (static_cast<double>(whole) - s.usual_ns) / 16.0 : whole;
    for (Window &window : s.windows)
    {
        // A reader that never takes its window (the profile line is off) costs nothing more than this bound.
        if (window.frames >= 4096)
            window = {};
        ++window.frames;
        for (size_t i = 0; i < kPhases; ++i)
            window.sum[i] += s.frame[i];
        window.work_ms.push_back(static_cast<float>(work * 1e-6));
        for (size_t i = 0; i < kSyncs; ++i)
        {
            window.sync[i] += s.sync_ns[i];
            window.sync_count[i] += s.sync_count[i];
        }
        if (work > window.worst_work)
            keep(window);
        for (const auto &[type, ns] : s.execute)
            window.execute[type] += ns;
        for (const auto &[type, ns] : s.realize)
            window.realize[type] += ns;
    }
    s.frame = {};
    s.sync_ns = {};
    s.sync_count = {};
    s.slowest_event_ns = 0;
    // The classes stay as keys (the same ones run every frame); only their times start again.
    for (auto &[type, ns] : s.execute)
        ns = 0;
    for (auto &[type, ns] : s.realize)
        ns = 0;
}

// The frame running now starts again from here, its time so far dropped: the presentation resumes after a stay
// without a surface (the game thread paused by SDL in the background, or looping without presenting). The open
// scopes go on from here.
inline void Restart()
{
    State &s = state();
    s.mark = s.sync_mark = s.restarted = s.event_mark = Clock::now();
    s.frame = {};
    s.sync_ns = {};
    s.slowest_event_ns = 0;
    for (auto &[type, ns] : s.execute)
        ns = 0;
    for (auto &[type, ns] : s.realize)
        ns = 0;
}

// The reader's window since its last take.
inline Window Take(Reader reader)
{
    return std::exchange(state().windows[static_cast<size_t>(reader)], {});
}

// The frame that just ended, if it was a slow one.
inline std::optional<SlowFrame> TakeSlow()
{
    return std::exchange(state().slow, std::nullopt);
}

inline std::string ClassName(const std::type_info *type)
{
    if (!type)
        return "none";
    std::string name = type->name();
#if defined(__GNUG__)
    int status = 0;
    if (char *demangled = abi::__cxa_demangle(type->name(), nullptr, nullptr, &status))
    {
        if (status == 0)
            name = demangled;
        std::free(demangled);
    }
#endif
    name.erase(std::remove(name.begin(), name.end(), ' '), name.end()); // one token of a key=value line
    return name;
}

// "Class:ms,Class:ms": the `count` classes with the most time, in ms per frame of the window.
inline std::string TopClasses(const ClassTimes &times, uint32_t frames, size_t count)
{
    std::vector<std::pair<int64_t, const std::type_info *>> order;
    for (const auto &[type, ns] : times)
        if (ns > 0)
            order.emplace_back(ns, type);
    count = std::min(count, order.size());
    std::partial_sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(count), order.end(),
                      [](const auto &a, const auto &b) { return a.first > b.first; });
    std::string text;
    for (size_t i = 0; i < count; ++i)
    {
        char item[32];
        snprintf(item, sizeof(item), ":%.2f", static_cast<double>(order[i].first) * 1e-6 / std::max(frames, 1u));
        text += (i ? "," : "") + ClassName(order[i].second) + item;
    }
    return text.empty() ? "none" : text;
}

// "phase:ms,phase:ms": the slowest frame's phases of at least half a millisecond, the largest first.
inline std::string DescribeWorst(const Window &window, bool waits)
{
    std::vector<std::pair<int64_t, size_t>> phases;
    for (size_t i = 0; i < kPhases; ++i)
        if ((waits || IsWork(static_cast<Phase>(i))) && window.worst[i] >= 500000)
            phases.emplace_back(window.worst[i], i);
    std::sort(phases.begin(), phases.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    std::string text;
    char number[64];
    for (size_t i = 0; i < phases.size(); ++i)
    {
        snprintf(number, sizeof(number), "%s%s:%.1f", i ? "," : "", kPhaseNames[phases[i].second],
                 static_cast<double>(phases[i].first) * 1e-6);
        text += number;
    }
    return text.empty() ? "none" : text;
}

// "stage:Class:ms": the slowest frame's slowest entity or service.
inline std::string DescribeWorstEntity(const Window &window)
{
    if (!window.worst_entity)
        return "none";
    char ms[32];
    snprintf(ms, sizeof(ms), ":%.1f", static_cast<double>(window.worst_entity_ns) * 1e-6);
    return (window.worst_entity_realize ? "realize:" : "execute:") + ClassName(window.worst_entity) + ms;
}

// "kind:msxcount,...": the slowest frame's synchronous loads.
inline std::string DescribeWorstSync(const Window &window)
{
    std::string text;
    char number[64];
    for (size_t i = 1; i < kSyncs; ++i)
        if (window.worst_sync_count[i])
        {
            snprintf(number, sizeof(number), "%s%s:%.1fx%u", text.empty() ? "" : ",", kSyncNames[i],
                     static_cast<double>(window.worst_sync[i]) * 1e-6, window.worst_sync_count[i]);
            text += number;
        }
    return text.empty() ? "none" : text;
}

// The window as key=value pairs, ms per frame (empty without frames):
// game_work_ms game_work_p95_ms <phase>_ms... worst_work_ms worst=<phase:ms,...> worst_entity=<stage:Class:ms>
inline std::string Describe(const Window &window, size_t top = 4)
{
    if (window.frames == 0)
        return {};
    const double frames = window.frames;
    std::vector<float> sorted = window.work_ms;
    std::sort(sorted.begin(), sorted.end());
    double mean = 0.0;
    for (const float ms : sorted)
        mean += ms;
    mean /= frames;
    const float p95 = sorted[(sorted.size() * 95 + 99) / 100 - 1];
    char number[64];
    snprintf(number, sizeof(number), "game_work_ms=%.2f game_work_p95_ms=%.2f", mean, static_cast<double>(p95));
    std::string text = number;
    for (size_t i = 0; i < kPhases; ++i)
    {
        snprintf(number, sizeof(number), " %s_ms=%.2f", kPhaseNames[i],
                 static_cast<double>(window.sum[i]) * 1e-6 / frames);
        text += number;
    }
    snprintf(number, sizeof(number), " worst_work_ms=%.2f worst=", static_cast<double>(window.worst_work) * 1e-6);
    text += number;
    text += DescribeWorst(window, false);
    text += " worst_entity=" + DescribeWorstEntity(window);
    // The synchronous loads: per frame of the window, and those of the slowest frame with their counts.
    std::string sync;
    for (size_t i = 1; i < kSyncs; ++i)
    {
        if (window.sync_count[i])
        {
            snprintf(number, sizeof(number), "%s%s:%.2f", sync.empty() ? "" : ",", kSyncNames[i],
                     static_cast<double>(window.sync[i]) * 1e-6 / frames);
            sync += number;
        }
    }
    text += " sync=" + (sync.empty() ? std::string("none") : sync);
    text += " worst_sync=" + DescribeWorstSync(window);
    text += " execute_top=" + TopClasses(window.execute, window.frames, top);
    text += " realize_top=" + TopClasses(window.realize, window.frames, top);
    return text;
}

// "Event@origin:ms": the slowest frame's slowest script event.
inline std::string DescribeEvent(const Window &window)
{
    if (window.worst_event.empty())
        return "none";
    char ms[32];
    snprintf(ms, sizeof(ms), ":%.1f", static_cast<double>(window.worst_event_ns) * 1e-6);
    return window.worst_event + "@" + kPhaseNames[static_cast<size_t>(window.worst_event_origin)] + ms;
}

// The slowest frame's script event and load, appended to the "frame work:" line:
// worst_event=<Event@origin:ms|none> worst_loading=<yes|no>
inline std::string DescribeWorstEvent(const Window &window)
{
    return "worst_event=" + DescribeEvent(window) + " worst_loading=" + (window.worst_loading ? "yes" : "no");
}

// The slow frame as key=value pairs, ms: frame_ms usual_ms split=<phase:ms,...> entity=<stage:Class:ms>
// sync=<kind:msxcount,...> event=<Event@origin:ms>
inline std::string Describe(const SlowFrame &slow)
{
    char number[64];
    snprintf(number, sizeof(number), "frame_ms=%.1f usual_ms=%.1f", static_cast<double>(slow.frame_ns) * 1e-6,
             slow.usual_ns * 1e-6);
    return std::string(number) + " split=" + DescribeWorst(slow.window, true) +
           " entity=" + DescribeWorstEntity(slow.window) + " sync=" + DescribeWorstSync(slow.window) +
           " event=" + DescribeEvent(slow.window);
}

} // namespace storm::platform::frame_work
