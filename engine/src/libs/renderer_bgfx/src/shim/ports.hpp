// Hand-ported programmable shaders of src/techniques, looked up by the technique shader key
// (`<fx base name>_<shader name>`, lower case) that CTechnique passes in a reference blob.
#pragma once
#include <cstdint>
#include <string_view>

namespace storm::shim
{
struct ShaderPort
{
    const char *key;
    bool vertex;
    const char *shader_name; // embedded bgfx shader
    uint8_t sampler_count;   // pixel ports: texture stages to bind
    uint8_t vsc_count;       // vertex ports: constant registers c0.. the shader declares (port_registers.sh)
    bool slope_bias = false; // pixel ports compiled with STORM_SLOPE_BIAS (their technique sets the bias)
    bool sea_fx =
        false; // the Sea2 ports: effects::Host::prepare_sea sets u_seaFx / s_seaDepth and the wakes (sea_wakes.sh)
    // vertex ports that read D3DVERTEXTEXTURESAMPLER0 (s_vtex at kVertexTextureUnit): the sea's height field
    // (sea_surface.sh)
    bool vertex_texture = false;
    // vertex ports that lay out v_fog as the fixed-function vertex does for the effects' aerial fog (distance, clip,
    // the port's own z, height above the eye): they take it for the game's exp fog as the fixed-function draws do (the
    // grass, its z the cosine of the azimuth to the sun's), and for the port's own fog factor where the scene's fog is
    // a game's height fog (the sea, its surface fogged as the land is)
    bool aerial_fog = false;
    // vertex ports that also read D3DVERTEXTEXTURESAMPLER1 (s_vtex1 at kShoreTextureUnit): the sea's shore
    bool shore_texture = false;
    // vertex ports whose draws in the scene of a game lit by its hours take this pair, lit as that game's surfaces are
    // (effects::Lighting::prepare_port), instead of the fixed-function stages: the port's twin that also writes what
    // the lit fragment reads (bgfx links only a fragment shader reading exactly the vertex shader's outputs)
    const char *lit_vertex = nullptr;
    const char *lit_fragment = nullptr;          // without the sun's shadow maps (a preset that has none)
    const char *lit_fragment_shadowed = nullptr; // with them
    uint32_t shader_id() const;
};
// Reference blob: kShaderRefMagic, the key bytes zero-padded to whole DWORDs, 0x0000FFFF.
inline constexpr uint32_t kShaderRefMagic = 0x4D525453; // "STRM"
const ShaderPort *find_port(std::string_view key, bool vertex);
} // namespace storm::shim
