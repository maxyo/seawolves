// The renderer's bgfx::CallbackI (storm/render/program_cache.hpp): what the driver compiled, in files, plus bgfx's
// fatal errors and traces into the engine log. OpenGL ES: linked program binaries, one per program. Vulkan: the
// device's one VkPipelineCache as a single entry (patches/bgfx-vulkan-pipeline-cache.patch: loaded at init, every
// pipeline is created with it, saved when pipelines were added), so neither a pipeline nor a shader of one is
// compiled again in a later run; its file is written on a thread of its own, the render thread only hands the bytes
// over. Next to it, pipelines.bin: the scenes' recorded pipelines (pipeline_sets.hpp: every creation timed and
// logged when slow, the scene's prewarmed while it loads).
//
// Layout: <directory>/<device key>/<bgfx id>.bin. The device key hashes the device and its driver (OpenGL ES:
// GL_VENDOR, GL_RENDERER, GL_VERSION; Vulkan: name, driver version, ids and the driver's pipelineCacheUUID) and
// BGFX_API_VERSION; bgfx's id already hashes both shaders (Vulkan: one fixed id). A file carries the key,
// the id, the size and a checksum of the binary: anything that does not match is logged, removed and reported as
// missing, and bgfx links the program (patches/bgfx-program-binary-cache.patch: also when the driver rejects a
// binary, which programCache() then replaces). Writes go to a temporary file renamed into place.
#pragma once

#include "storm/render/program_cache.hpp"

#include <bgfx/bgfx.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace storm::shim
{

class ProgramCache final : public bgfx::CallbackI
{
  public:
    static ProgramCache &instance();

    void configure(const render::ProgramCacheConfig &config);
    // Before bgfx::init on a real backend (bgfx's Vulkan backend reads its pipeline cache in it): opens the directory
    // of this device; the binaries of other devices or drivers are removed. `vulkan`: the entry is the device's
    // pipeline cache, written again whenever pipelines were added (a write of the bytes already stored is skipped);
    // on OpenGL ES a write of a program this run loaded means the driver refused the binary.
    void attach_device(const std::string &device, bool vulkan);
    void detach_device();
    render::ProgramCacheStats stats();
    // Logs what changed since the last call (once per presented frame that loaded or stored programs).
    void log_activity();

    // An effect material's program is compiled from game data at run time, the engine's own ship with it. The name
    // its shaders are given (bgfx::setName) for `label` tells them apart: the driver's refusal of such a program is
    // logged once and its draws are left out, the refusal of any other is bgfx's fatal error.
    std::string name_from_game_data(const std::string &label);
    // The backends' refusal of a program (patches/bgfx-program-parallel-link.patch, bgfx-vulkan-pipeline-cache.patch),
    // on the render thread: true when it is made from game data or an Effekseer effect's (kEffectProgram) and its draws
    // are left out.
    static bool program_refused(const char *vs, const char *fs, const char *reason);

    // bgfx::CallbackI
    void fatal(const char *file, uint16_t line, bgfx::Fatal::Enum code, const char *str) override;
    void traceVargs(const char *file, uint16_t line, const char *format, va_list args) override;
    // bgfx's own scopes (bgfx built with BGFX_CONFIG_PROFILER in Tracy builds) as Tracy zones; nothing otherwise.
    void profilerBegin(const char *name, uint32_t abgr, const char *file, uint16_t line) override;
    void profilerBeginLiteral(const char *name, uint32_t abgr, const char *file, uint16_t line) override;
    void profilerEnd() override;
    uint32_t cacheReadSize(uint64_t id) override;
    bool cacheRead(uint64_t id, void *data, uint32_t size) override;
    void cacheWrite(uint64_t id, const void *data, uint32_t size) override;
    // The renderer neither requests screenshots nor captures frames: a call is a bug, logged.
    void screenShot(const char *, uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, const void *, uint32_t,
                    bool) override;
    void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, bool) override;
    void captureEnd() override
    {
    }
    void captureFrame(const void *, uint32_t) override
    {
    }

  private:
    struct Entry
    {
        uint64_t bytes = 0;
        std::filesystem::file_time_type used{};
    };
    struct GameDataProgram
    {
        std::string label;
        bool logged = false;
    };
    std::filesystem::path file_of(uint64_t id) const;
    void forget(uint64_t id, const char *why);
    void evict();

    std::mutex mutex_;
    render::ProgramCacheConfig config_{};
    bool configured_ = false;
    bool unconfigured_logged_ = false;
    std::filesystem::path device_dir_; // empty: no device attached, nothing is read or written
    uint64_t key_ = 0;
    bool vulkan_ = false;
    std::map<uint64_t, uint64_t> served_checksums_; // Vulkan: what cacheRead handed out this run, by id
    std::thread writer_;                            // Vulkan: writes the pipeline cache's file
    std::map<uint64_t, Entry> entries_;
    uint64_t total_bytes_ = 0;
    // The binary read by cacheReadSize, handed out by the cacheRead that follows.
    uint64_t pending_id_ = 0;
    std::vector<uint8_t> pending_;
    std::set<uint64_t> served_; // ids loaded this run: a later write of one means the driver rejected it
    render::ProgramCacheStats stats_{};
    render::ProgramCacheStats logged_{};
    std::mutex game_data_mutex_;
    std::map<std::string, std::string> game_data_names_; // label -> shader name
    std::map<std::string, GameDataProgram> game_data_;   // shader name -> its program
    std::set<std::string> refused_effects_;              // effects' programs the driver refused, each logged once
};

} // namespace storm::shim
