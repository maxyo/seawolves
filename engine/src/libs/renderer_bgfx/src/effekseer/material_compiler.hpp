// An Effekseer material (.efkmat) made into bgfx shaders (effekseer/README.md, "Materials"): Effekseer's own GLSL
// generator writes the GLSL ES 3.0 of a sprite and a model program; the text is fitted to bgfx (attribute names,
// highp, the one output function of the Effekseer draws) and checked by glslang; on Vulkan glslang makes the SPIR-V in
// bgfx's binding layout. The result is bgfx's shader container, ready for bgfx::createShader. No GPU, any thread.
#pragma once

#include <Effekseer/Material/Effekseer.MaterialFile.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace storm::render::effekseer
{
enum class MaterialBackend : uint8_t
{
    Gles,
    Vulkan,
};

// Bump when the fitting or the container layout changes: it seeds the cache key with MaterialCompilerInputs(), so an
// older entry is not found.
inline constexpr uint32_t kMaterialCompilerVersion = 3;

// A hash of what else shapes the containers: the scene-output text every fragment stage ends in, the generator's and
// glslang's pins and bgfx's API version.
uint64_t MaterialCompilerInputs();

// Why the renderer cannot draw this material (a feature none of the supported games' materials use), or empty.
std::string MaterialRefusal(const Effekseer::MaterialFile &file);

// The byte offset of each uniform the generated code declares in the constant buffers Effekseer's renderers fill
// (EffekseerRenderer::MaterialShaderParameterGenerator), and the buffers' sizes.
struct MaterialUniforms
{
    std::vector<std::pair<std::string, int>> vertex, pixel;
    int vertex_size = 0, pixel_size = 0;
};
MaterialUniforms MaterialUniformOffsets(const Effekseer::MaterialFile &file, bool model);
// The texture unit of each sampler: the material's textures by their index, then the background and the scene depth.
std::vector<std::pair<std::string, int>> MaterialSamplers(const Effekseer::MaterialFile &file);

// bgfx shader containers: [0] the sprite program (sprites, ribbons, rings, tracks), [1] the model program.
struct MaterialShaders
{
    std::array<std::vector<uint8_t>, 2> vertex, fragment;
};

struct MaterialCompileResult
{
    std::optional<MaterialShaders> shaders;
    std::string error; // what failed, when shaders is empty
};
MaterialCompileResult CompileMaterial(const Effekseer::MaterialFile &file, MaterialBackend backend);

// The cache's payload: the four containers, each with its size.
std::vector<uint8_t> SerializeMaterialShaders(const MaterialShaders &shaders);
std::optional<MaterialShaders> DeserializeMaterialShaders(std::span<const uint8_t> bytes);
} // namespace storm::render::effekseer
