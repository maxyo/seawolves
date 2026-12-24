// A tree's impostor (README.md, "Impostors"): the views of its billboard level as the quads an impostor draws.
#pragma once

#include "foliage_files.hpp"

#include <array>
#include <optional>
#include <string>

namespace storm::foliage
{

inline constexpr size_t kViews = 8; // view k is seen from the azimuth k·45° (atan2(z, x)) in the engine's frame

struct Impostor
{
    // Per view: the quad's range along cross(up, towards the viewer) and its height range (x0, x1, y0, y1, metres),
    // and the atlas coordinates there (u at x0, u at x1, v at y0, v at y1; v down, as the engine samples).
    std::array<glm::vec4, kViews> extent{}, uv{};
    float height = 0;       // the top of the tallest view
    uint32_t material = 0;  // the billboard material
    float alpha_cutoff = 0; // its
};
// The asset's billboard level: one vertical plane per view, its texture coordinates linear in its position. The asset's
// right-handed frame is mirrored into the engine's left-handed one (z negated).
std::optional<Impostor> MakeImpostor(const Asset &asset, std::string &error);

} // namespace storm::foliage
