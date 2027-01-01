#pragma once
// The facts the engine records for the diagnostics report beside its text logs: Logs/facts.log of each session, one
// JSON object a line (logging.cpp's facts sink). A fact is a line logged through the logger of its kind, whose name the
// sink records with the line's group, level and time; every logger's warnings and errors are recorded too, under
// that logger's name. The report reads kinds and levels, never the wording of a line.

#include <array>
#include <string_view>

#include <spdlog/spdlog.h>

namespace storm::facts
{
// Logs/<kFileBase>.log; it moves back with the session's other logs (log_rotation.hpp).
inline constexpr std::string_view kFileBase = "facts";

// How the report keeps a fact: the renderer's in its own section, periodic summaries thinned evenly over a long
// session, events always.
enum class Group
{
    Renderer,
    Periodic,
    Event,
};

struct Kind
{
    std::string_view logger;
    Group group;
};

inline constexpr Kind kSession{"fact.session", Group::Event};        // the start: build and pid
inline constexpr Kind kUncleanEnd{"fact.unclean_end", Group::Event}; // how the session before this one ended
inline constexpr Kind kStallWatchdog{"fact.stall_watchdog", Group::Event};
inline constexpr Kind kDiagnostics{"fact.diagnostics", Group::Event}; // detailed diagnostics on or off
// The graphics driver had no memory left and the engine ended the process: the launcher reads it by this logger's name
// (DiagnosticsReport.GPU_OUT_OF_MEMORY) and says it to the player.
inline constexpr Kind kGpuOutOfMemory{"fact.gpu_out_of_memory", Group::Event};
inline constexpr Kind kMemoryAtStart{"fact.memory_at_start", Group::Event};
inline constexpr Kind kSurface{"fact.surface", Group::Event};
inline constexpr Kind kThermalLoad{"fact.thermal_load", Group::Event};
inline constexpr Kind kBench{"fact.bench", Group::Event};
inline constexpr Kind kRenderer{"fact.renderer", Group::Renderer}; // the device and its caps
inline constexpr Kind kRenderBackend{"fact.render_backend", Group::Renderer};
inline constexpr Kind kEffectsSupport{"fact.effects_support", Group::Renderer};
inline constexpr Kind kEffectsPreset{"fact.effects_preset", Group::Renderer};
inline constexpr Kind kFramePacing{"fact.frame_pacing", Group::Renderer};
inline constexpr Kind kFrameWork{"fact.frame_work", Group::Periodic};
inline constexpr Kind kSlowFrame{"fact.slow_frame", Group::Periodic};    // one stutter: what its frame was
inline constexpr Kind kReadInPlay{"fact.read_in_play", Group::Periodic}; // what was not preloaded (core/preload.hpp)
inline constexpr Kind kGpuPasses{"fact.gpu_passes", Group::Periodic};
inline constexpr Kind kScriptWork{"fact.script_work", Group::Periodic};
inline constexpr Kind kMemory{"fact.memory", Group::Periodic};
inline constexpr Kind kThermalStatus{"fact.thermal_status", Group::Periodic};
inline constexpr Kind kBackgroundWork{"fact.background_work", Group::Periodic};
inline constexpr Kind kUpscale{"fact.upscale", Group::Periodic};
inline constexpr Kind kTextureRealize{"fact.texture_realize", Group::Periodic};
inline constexpr Kind kRenderThread{"fact.render_thread", Group::Periodic};

inline constexpr std::array kKinds{kSession,        kUncleanEnd,    kStallWatchdog,  kDiagnostics,    kMemoryAtStart,
                                   kSurface,        kThermalLoad,   kBench,          kRenderer,       kRenderBackend,
                                   kEffectsSupport, kEffectsPreset, kFramePacing,    kFrameWork,      kGpuPasses,
                                   kScriptWork,     kMemory,        kThermalStatus,  kBackgroundWork, kUpscale,
                                   kTextureRealize, kRenderThread,  kGpuOutOfMemory, kSlowFrame,      kReadInPlay};

inline const Kind *Find(std::string_view logger)
{
    for (const Kind &kind : kKinds)
        if (kind.logger == logger)
            return &kind;
    return nullptr;
}

inline constexpr std::string_view GroupName(Group group)
{
    switch (group)
    {
    case Group::Renderer:
        return "renderer";
    case Group::Periodic:
        return "periodic";
    case Group::Event:
        return "event";
    }
    return "event";
}

// The engine's logger of `kind` (logging.cpp registers them with the system log's sinks); spdlog's default logger
// where none is registered (tools and checks without the engine's logs), which records no fact.
inline spdlog::logger &Log(const Kind &kind)
{
    if (auto logger = spdlog::get(std::string(kind.logger)))
        return *logger;
    return *spdlog::default_logger_raw();
}
} // namespace storm::facts
