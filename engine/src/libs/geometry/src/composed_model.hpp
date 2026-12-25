// Many small models that never move against each other (the houses of a town seen from the sea) put together into one:
// the objects of one material become one object, whatever models they come from, so that the renderer draws them with
// one call, and the far LODs (far_lod/README.md) simplify them as they do an island's.
//
// The result is a model file's bytes (rdf.h) and its material file, which GEOM loads as any other. Left out: labels,
// lights and collision, and the coarser objects of mesh LOD chains (mesh_lods.hpp), whose work the far LODs do. A
// lamp's object (a material with a glow) stays one of its own per placement: its glow hangs on the object's centre.
#pragma once

#include "model_part.hpp"

#include <storm/scene_data/scene_data.hpp>

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace storm::geometry
{

// The texture preset of a composed model's material file that holds its placements' looks.
inline constexpr const char *kComposedPreset = "placed";

struct PartFile
{
    std::shared_ptr<const std::vector<char>> bytes; // of the .gm; null: it cannot be read
    scene_data::ModelSidecar materials;
};
using ReadPart = std::function<PartFile(const std::string &model)>;

struct ComposedModel
{
    std::vector<char> bytes;
    // Where a placement's look differs from its model's, the object's is the one of the preset kComposedPreset.
    scene_data::ModelSidecar materials;
    // How dense each texture lies where it lies loosest, its coordinates' units per metre, by its base name
    // (TextureBaseName); 0: not known. One that is not here is not known either.
    std::map<std::string, float> uv_density;
    size_t placed = 0;                 // the parts put in
    size_t objects = 0, written = 0;   // the objects of theirs, and those they became
    std::vector<std::string> problems; // one line per model or part left out
};

ComposedModel Compose(std::span<const ModelPart> parts, const ReadPart &read);

} // namespace storm::geometry
