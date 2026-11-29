// The manager's material loader (effekseer/README.md, "Materials"): a material is compiled when the first effect that
// names it loads (material_compiler.hpp), on a texture worker; the result is kept in the texture cache directory.
// Until its programs are made its nodes are not drawn; a material that cannot be drawn is logged by name once.
#pragma once

#include "effekseer/material_compiler.hpp"

#include <Effekseer.h>
#include <EffekseerRendererCommon/EffekseerRenderer.Renderer.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace storm::render::effekseer
{
struct MaterialCounts
{
    uint32_t loaded = 0;     // resident
    uint32_t pending = 0;    // being compiled or read from the cache
    uint32_t compiled = 0;   // since start: compiled here
    uint32_t from_cache = 0; // since start: read from the cache
    uint32_t refused = 0;    // since start: not drawn (logged by name)
    double compile_ms = 0;   // since start: the workers' time on the compiled ones
};

class MaterialLoader final : public Effekseer::MaterialLoader
{
  public:
    MaterialLoader(EffekseerRenderer::RendererRef renderer, Effekseer::FileInterfaceRef files, MaterialBackend backend);
    ~MaterialLoader() override;
    Effekseer::MaterialRef Load(const char16_t *path) override;
    void Unload(Effekseer::MaterialRef material) override;
    // Game thread, once a frame: the finished materials get their programs.
    void Poll();
    MaterialCounts Counts() const;

    // A material's compile or cache read on a texture worker.
    struct Job
    {
        std::atomic<bool> done{false};
        std::optional<MaterialShaders> shaders; // valid once done
        std::string error;
        bool from_cache = false;
        bool cache_rebuilt = false; // a damaged or older entry was found and replaced
        double ms = 0;
    };

  private:
    struct Pending
    {
        Effekseer::MaterialRef material;
        std::shared_ptr<Job> job;
        std::string name;
        std::vector<uint8_t> file; // the .efkmat bytes, for the offsets and the samplers at attach time
    };

    void attach(Pending &pending);

    EffekseerRenderer::RendererRef renderer_;
    Effekseer::FileInterfaceRef files_;
    MaterialBackend backend_;
    std::vector<Pending> pending_;
    std::vector<Effekseer::MaterialRef> resident_;
    MaterialCounts counts_;
};
} // namespace storm::render::effekseer
