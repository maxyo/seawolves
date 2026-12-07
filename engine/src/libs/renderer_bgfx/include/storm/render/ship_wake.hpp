// A game's FFT ship wake as the sea hands it to the renderer (render::EffectsSeaFrame::ship_wake), apart so the sea's
// emitter builder and its check need no more of the renderer.
#pragma once

#include <storm_glm.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace storm::render
{

// One hull's wake as a game's FFT ship wake describes it (the sea's storm::sea::BuildShipWakeEmitter), thirteen
// vectors the wake's pass evaluates per texel (shaders/fs_ship_wake.sc reads them in this order). Places (pose.xy,
// bounds) are metres from EffectsShipWake::centre.
struct EffectsShipWakeEmitter
{
    glm::vec4 pose{}; // xy the hull's middle, zw its heading
    glm::vec4 hull{}; // its length, beam, strength, how far the bow's arm follows the hull's side
    glm::vec4 bow{};  // per arm: the ridge's height, half width, length, slope off the keel (tangent)
    glm::vec4 stern{};
    glm::vec4 keel{};
    glm::vec4 decay{}; // the arms' decays along their length; w the hull's contact foam (its strength times the foam's)
    glm::vec4 shape{}; // the bow's flare start, the stern arms' separation, the keel wash's crest and trough
    glm::vec4 offsets{};  // the arms' offsets along the hull, the bow tip's
    glm::vec4 geometry{}; // the bow arm's whole length, its reach and flare along the hull, the keel trough's length
    glm::vec4 widths{};   // the arms' tail widths, the keel crest's length
    glm::vec4 bounds{};   // the square around everything it draws: smallest x, z, largest x, z
    // The waterline's half beam at eight stations, at (k + 0.5) / 8 of its length from the stern.
    std::array<glm::vec4, 2> waterline{};
};
// One foam patch a hull laid on the water (the sea's storm::sea::ShipFoamPatches), as the wake's pass draws it into
// the foam: a rectangle of one cell of the patch atlas, places in metres from EffectsShipWake::centre.
struct EffectsShipFoamPatch
{
    glm::vec4 place{}; // xy its centre, zw its unit axis (the atlas cell's u)
    glm::vec4 shape{}; // x half extent along the axis, y across it, z density (faded), w seed 0..1 (the atlas cell)
    glm::vec4 state{}; // x its age over its lifetime (0..1), y its age in seconds, z 1: laid by the stern, 0: a bow
};
// The ships' foam patches this frame (scene_data FftShipFoamPatches): the patches, the atlas of their shapes (8 x 8
// cells, its green channel) and the noise that eats them away (bgfx::TextureHandle::idx of the game's textures, kept
// alive by the sea), how much it eats (`breakup_amount`) and the power a patch's clearness is raised to (`strength`).
struct EffectsShipFoam
{
    std::span<const EffectsShipFoamPatch> patches;
    uint16_t atlas = UINT16_MAX, breakup = UINT16_MAX;
    float breakup_amount = 0.0f, strength = 0.0f;
    // the detail square the patches are drawn in again at fine texels: its centre (absolute world x, z), its side in
    // metres and the camera distances over which the sea goes from it to the coarse square
    glm::dvec2 detail_centre{};
    float detail_side = 0.0f, detail_near = 0.0f, detail_far = 0.0f;
    // the hour's old foam colour (linear, times its brightness: the patches go to EffectsShipWake::fresh_color as
    // they are younger) and how strongly the bubbles under them tint the water
    glm::vec3 old_color{};
    float subsurface = 0.0f;
};

// A game's ship wake this frame (scene_data FftShipWake): the hulls' emitters around a square of the sea's choosing
// (centred on the player's hull, at least the settings' smallest size), the waves' height scale and the crest foam's
// numbers, the hour's fresh foam colour (linear, times its brightness), its opacity and pattern size. The renderer
// draws it into its target around `centre` (the preset's size; none on «Низкая») and the sea reads it.
struct EffectsShipWake
{
    // The emitters the wake's pass holds: 16 x 13 vectors and its own 5 fit the 224 fragment uniform vectors OpenGL ES
    // 3.0 guarantees.
    static constexpr size_t kMaxEmitters = 16;
    glm::dvec2 centre{}; // absolute world x, z
    float size = 0.0f;   // metres the square spans
    float wave_height = 0.0f, foam_strength = 0.0f, crest_threshold = 0.0f;
    glm::vec4 bow_foam{};   // the bow's foam strength, width, extra decay; the keel's foam strength
    glm::vec4 stern_foam{}; // the stern's foam strength, width, extra decay
    glm::vec3 fresh_color{};
    float opacity = 0.0f;
    float pattern_size = 0.0f;   // metres of one repeat of the foam pattern
    float contact_radius = 0.0f; // metres from the waterline the hull's contact foam reaches
    std::span<const EffectsShipWakeEmitter> emitters;
    // the foam as patches in place of the crest foam (foam_strength 0): drawn into the same foam
    std::optional<EffectsShipFoam> foam;
};

} // namespace storm::render
