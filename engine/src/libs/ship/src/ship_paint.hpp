// The paint of a ship's hull: a folder of its textures, "ships\Brig1\common\Hull2\", which its model is loaded with,
// and in it what the paint makes of the loose fittings (manifest.json: storm::scene_data::HullDecor).
#pragma once

#include <storm/scene_data/scene_data.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>

class MODEL;

namespace storm::ship
{

// The folder of a paint of the ship, named "<collection>/<paint>" ("common/Hull2"); nullopt: not such a name.
std::optional<std::string> HullPaintFolder(std::string_view ship, std::string_view paint);

// What a paint makes of the props, by their model ("ship_plate_04").
std::map<std::string, scene_data::HullDecor> ReadHullDecor(const std::string &paintFolder);

// Paints a ship already standing: its nodes of the current paint and its fittings get their textures from the new
// one. False, reported: the game has no such paint, or a part of the ship could not be loaded with it.
bool PaintHull(MODEL &model, const std::string &paintFolder);

} // namespace storm::ship
