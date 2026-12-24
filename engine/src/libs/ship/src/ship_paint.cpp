#include "ship_paint.hpp"

#include "model.h"
#include "ship_fittings.hpp"
#include "v_file_service.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <memory>

namespace storm::ship
{

std::optional<std::string> HullPaintFolder(std::string_view ship, std::string_view paint)
{
    const size_t slash = paint.find('/');
    if (slash == std::string_view::npos)
        return std::nullopt;
    std::string folder = "ships\\";
    for (const std::string_view part : {ship, paint.substr(0, slash), paint.substr(slash + 1)})
    {
        // One folder's name each: the paint comes from a save.
        if (part.empty() || part.find_first_of("/\\:") != std::string_view::npos || part.front() == '.')
            return std::nullopt;
        folder.append(part) += '\\';
    }
    return folder;
}

std::map<std::string, scene_data::HullDecor> ReadHullDecor(const std::string &paintFolder)
{
    if (paintFolder.empty())
        return {};
    std::string file = "resource\\textures\\" + paintFolder;
    if (file.back() != '\\')
        file += '\\';
    file += "manifest.json";
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->_FileOrDirectoryExists(file.c_str()) || !fio->LoadFile(file.c_str(), &data, &size))
        return {}; // a paint that leaves the props alone
    const std::unique_ptr<char[]> owned(data);
    scene_data::Report report;
    auto decor = scene_data::ParseHullDecor(std::string_view(data, size), report);
    for (const std::string &error : report.errors)
        spdlog::error("ship paint: {}: {}", file, error);
    for (const std::string &key : report.unknown_keys)
        spdlog::warn("ship paint: {}: {} is not read", file, key);
    return decor;
}

bool PaintHull(MODEL &model, const std::string &paintFolder)
{
    const std::string current = model.GetNode(0)->TexturePath();
    if (current == paintFolder)
        return true;
    if (!fio->_FileOrDirectoryExists(("resource\\textures\\" + paintFolder).c_str()))
    {
        spdlog::error("ship paint: {} has no paint in resource\\textures\\{}", model.GetNode(0)->GetName(),
                      paintFolder);
        return false;
    }
    const auto before = ReadHullDecor(current), decor = ReadHullDecor(paintFolder);
    bool painted = true;
    for (int32_t i = 0; NODE *node = model.GetNode(i); i++)
    {
        if (const std::string prop = FittingModel(*node); !prop.empty())
        {
            const auto found = decor.find(prop);
            if (found == decor.end() && !before.contains(prop))
                continue; // neither paint touches it
            painted &=
                node->Repaint(node->TexturePath(), found != decor.end() ? found->second : scene_data::HullDecor{});
        }
        else if (node->TexturePath() == current)
            painted &= node->Repaint(paintFolder, {});
    }
    return painted;
}

} // namespace storm::ship
