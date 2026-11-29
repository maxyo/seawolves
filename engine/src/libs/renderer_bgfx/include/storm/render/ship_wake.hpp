// A game's FFT ship wake as the sea hands it to the renderer (render::EffectsSeaFrame::ship_wake), apart so the sea's
// emitter builder and its check need no more of the renderer.
#pragma once

#include <storm_glm.h>

#include <array>
#include <cstddef>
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
// A game's ship wake this frame (scene_data FftShipWake): the hulls' emitters around a square of the sea's choosing
// (centred on the player's hull, at least the settings' smallest size), the waves' height scale and the crest foam's
// numbers, the hour's fresh foam colour (linear, times its brightness), its opacity and pattern size. The renderer
// draws it into its target around `centre` (the preset's size; none on «Низкая») and the sea reads it.
struct EffectsShipWake
{
    // The emitters the wake's pass holds: 16 x 13 vectors and its own 4 fit the 224 fragment uniform vectors OpenGL ES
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
};

} // namespace storm::render
