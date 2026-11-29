#include "effekseer/materials.hpp"

#include "shim/program_cache.hpp"

#include "storm/render/log.hpp"
#include "storm/render/perf_stats.hpp"
#include "storm/render/texture_cache.hpp"
#include "texture/core/cache.hpp"
#include "texture/core/service.hpp"

#include <bgfx/bgfx.h>
#include <EffekseerRendererCommon/EffekseerRenderer.ShaderBase.h>
#include <bgfxrenderer.h>

#include <algorithm>
#include <chrono>
#include <filesystem>

namespace storm::render::effekseer
{
namespace
{
// The cache entry: the four containers (SerializeMaterialShaders) of one material file for one backend.
constexpr DerivedDataShape kCacheShape{{'E', 'F', 'K', 'M', 'A', 'T', 0, 0}, kMaterialCompilerVersion, 0, 0, 0};
// The largest entry read back: the largest of the 91 materials of Caribbean Legend 28.11 makes about 60 KB on Vulkan.
constexpr size_t kMaxCacheBytes = 1 << 20;
// Seeds of the key (with MaterialCompilerInputs()): the same file makes different containers on the two backends.
constexpr uint64_t kKeySeedGles = 0x45464b4d47ull;   // "EFKMG"
constexpr uint64_t kKeySeedVulkan = 0x45464b4d56ull; // "EFKMV"

std::string utf8(const char16_t *path)
{
    char buffer[1024];
    Effekseer::ConvertUtf16ToUtf8(buffer, sizeof(buffer), path);
    return buffer;
}

const char *backend_name(MaterialBackend backend)
{
    return backend == MaterialBackend::Vulkan ? "Vulkan" : "OpenGL ES";
}

// The cache entry of the file, or the material compiled (and stored). Any thread.
void produce(MaterialLoader::Job &job, const std::vector<uint8_t> &bytes, MaterialBackend backend)
{
    const uint64_t key = DerivedDataHash(bytes.data(), bytes.size(),
                                         (backend == MaterialBackend::Vulkan ? kKeySeedVulkan : kKeySeedGles) +
                                             kMaterialCompilerVersion + MaterialCompilerInputs());
    const std::filesystem::path &directory = texture::Service::instance().cache_directory();
    if (!directory.empty())
    {
        std::error_code ec;
        const bool present = std::filesystem::exists(texture::cache_file_path(directory, key), ec);
        if (const std::optional<std::vector<uint8_t>> blob = ReadDerivedData(key, kCacheShape, kMaxCacheBytes))
        {
            if (std::optional<MaterialShaders> shaders = DeserializeMaterialShaders(*blob))
            {
                job.shaders = std::move(shaders);
                job.from_cache = true;
                return;
            }
        }
        job.cache_rebuilt = present;
    }
    const auto start = std::chrono::steady_clock::now();
    Effekseer::MaterialFile file;
    file.Load(bytes.data(), static_cast<int32_t>(bytes.size())); // Load() checked it already
    MaterialCompileResult result = CompileMaterial(file, backend);
    job.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (!result.shaders)
    {
        job.error = std::move(result.error);
        return;
    }
    if (!directory.empty())
        WriteDerivedData(key, kCacheShape, SerializeMaterialShaders(*result.shaders));
    job.shaders = std::move(result.shaders);
}

void destroy_programs(Effekseer::Material &material)
{
    delete static_cast<EffekseerRenderer::ShaderBase *>(material.UserPtr);
    delete static_cast<EffekseerRenderer::ShaderBase *>(material.ModelUserPtr);
    material.UserPtr = nullptr;
    material.ModelUserPtr = nullptr;
}
} // namespace

MaterialLoader::MaterialLoader(EffekseerRenderer::RendererRef renderer, Effekseer::FileInterfaceRef files,
                               MaterialBackend backend)
    : renderer_(std::move(renderer)), files_(std::move(files)), backend_(backend)
{
}

MaterialLoader::~MaterialLoader()
{
    for (Pending &pending : pending_)
        destroy_programs(*pending.material.Get());
    for (const Effekseer::MaterialRef &material : resident_)
        destroy_programs(*material.Get());
}

Effekseer::MaterialRef MaterialLoader::Load(const char16_t *path)
{
    const std::string name = utf8(path);
    const Effekseer::FileReaderRef reader = files_->OpenRead(path);
    if (reader == nullptr)
    {
        ++counts_.refused;
        return nullptr; // GameFiles logged it
    }
    std::vector<uint8_t> bytes(reader->GetLength());
    reader->Read(bytes.data(), bytes.size());
    Effekseer::MaterialFile file;
    if (!file.Load(bytes.data(), static_cast<int32_t>(bytes.size())))
    {
        Log().error("effekseer: material {}: not a material file Effekseer reads; its nodes are not drawn", name);
        ++counts_.refused;
        return nullptr;
    }
    if (const std::string refusal = MaterialRefusal(file); !refusal.empty())
    {
        Log().error("effekseer: material {} is not drawn: {}", name, refusal);
        ++counts_.refused;
        return nullptr;
    }
    auto material = Effekseer::MakeRefPtr<Effekseer::Material>();
    material->IsSimpleVertex = false;
    material->IsRefractionRequired = false;
    material->ShadingModel = file.GetShadingModel();
    material->CustomData1 = 0;
    material->CustomData2 = 0;
    material->TextureCount = file.GetTextureCount();
    material->UniformCount = file.GetUniformCount();
    for (int32_t i = 0; i < material->TextureCount; ++i)
        material->TextureWrapTypes.at(size_t(i)) = file.GetTextureWrap(i);
    auto job = std::make_shared<Job>();
    texture::Service::instance().post(
        [job, bytes, backend = backend_] {
            produce(*job, bytes, backend);
            job->done.store(true, std::memory_order_release);
        },
        [job] {
            job->error = "the texture service stopped before compiling it";
            job->done.store(true, std::memory_order_release);
        });
    pending_.push_back({material, job, name, std::move(bytes)});
    return material;
}

void MaterialLoader::Unload(Effekseer::MaterialRef material)
{
    if (material == nullptr)
        return;
    destroy_programs(*material.Get());
    std::erase_if(pending_, [&](const Pending &p) { return p.material == material; });
    std::erase(resident_, material);
}

void MaterialLoader::attach(Pending &pending)
{
    Job &job = *pending.job;
    if (job.cache_rebuilt)
        Log().warn("effekseer: material {}: its cache entry was damaged or of an older compiler; compiled again",
                   pending.name);
    if (!job.shaders)
    {
        Log().error("effekseer: material {} is not drawn: {}", pending.name, job.error);
        ++counts_.refused;
        return;
    }
    if (job.from_cache)
        ++counts_.from_cache;
    else
    {
        ++counts_.compiled;
        counts_.compile_ms += job.ms;
        Log().info("effekseer: material {} compiled for {} in {:.1f} ms", pending.name, backend_name(backend_), job.ms);
    }
    NoteEffectMaterial(job.from_cache ? 0.0 : job.ms, job.from_cache);
    Effekseer::MaterialFile file;
    file.Load(pending.file.data(), static_cast<int32_t>(pending.file.size()));
    const std::vector<std::pair<std::string, int>> samplers = MaterialSamplers(file);
    std::vector<EffekseerRendererBGFX::MaterialBinding> sampler_bindings;
    for (const auto &[name, unit] : samplers)
        sampler_bindings.push_back({name.c_str(), unit});
    EffekseerRenderer::ShaderBase *programs[2] = {};
    for (int model = 0; model < 2; ++model)
    {
        const MaterialUniforms uniforms = MaterialUniformOffsets(file, model == 1);
        std::vector<EffekseerRendererBGFX::MaterialBinding> vertex, pixel;
        for (const auto &[name, offset] : uniforms.vertex)
            vertex.push_back({name.c_str(), offset});
        for (const auto &[name, offset] : uniforms.pixel)
            pixel.push_back({name.c_str(), offset});
        const std::vector<uint8_t> &vs = job.shaders->vertex[size_t(model)];
        const std::vector<uint8_t> &fs = job.shaders->fragment[size_t(model)];
        const bgfx::ShaderHandle vsh = bgfx::createShader(bgfx::copy(vs.data(), uint32_t(vs.size())));
        const bgfx::ShaderHandle fsh = bgfx::createShader(bgfx::copy(fs.data(), uint32_t(fs.size())));
        const std::string label = pending.name + (model ? " (model)" : " (sprite)");
        // Marks the program as made from game data: a driver's refusal of it leaves its nodes undrawn.
        const std::string name = storm::shim::ProgramCache::instance().name_from_game_data(label);
        bgfx::setName(vsh, name.c_str(), int32_t(name.size()));
        bgfx::setName(fsh, name.c_str(), int32_t(name.size()));
        programs[model] = EffekseerRendererBGFX::CreateMaterialShader(
            renderer_, {vsh.idx}, {fsh.idx}, uniforms.vertex_size, uniforms.pixel_size, vertex.data(),
            int(vertex.size()), pixel.data(), int(pixel.size()), sampler_bindings.data(), int(sampler_bindings.size()),
            label.c_str());
        if (!programs[model])
        {
            delete programs[0];
            Log().error("effekseer: material {} is not drawn: bgfx refused its {} program", pending.name,
                        model ? "model" : "sprite");
            ++counts_.refused;
            return;
        }
    }
    pending.material->UserPtr = programs[0];
    pending.material->ModelUserPtr = programs[1];
    resident_.push_back(pending.material);
}

void MaterialLoader::Poll()
{
    for (auto it = pending_.begin(); it != pending_.end();)
    {
        if (!it->job->done.load(std::memory_order_acquire))
        {
            ++it;
            continue;
        }
        attach(*it);
        it = pending_.erase(it);
    }
}

MaterialCounts MaterialLoader::Counts() const
{
    MaterialCounts counts = counts_;
    counts.pending = uint32_t(pending_.size());
    counts.loaded = uint32_t(pending_.size() + resident_.size());
    return counts;
}
} // namespace storm::render::effekseer
