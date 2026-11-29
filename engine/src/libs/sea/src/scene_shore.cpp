#include "scene_shore.hpp"

#include "string_compare.hpp"
#include "v_file_service.h"

#include <spdlog/spdlog.h>

#include <string>

namespace storm::sea
{
namespace
{
SceneShore &Shore()
{
    static SceneShore shore;
    return shore;
}
} // namespace

const SceneShore &CurrentSceneShore()
{
    return Shore();
}

void OfferSceneSurf(std::string_view models_dir)
{
    SceneShore &shore = Shore();
    while (!models_dir.empty() && (models_dir.back() == '\\' || models_dir.back() == '/'))
        models_dir.remove_suffix(1);
    if (shore.surf || models_dir.empty())
        return;
    const size_t slash = models_dir.find_last_of("\\/");
    const std::string_view folder = slash == std::string_view::npos ? models_dir : models_dir.substr(slash + 1);
    const std::string file = "resource\\models\\" + std::string(models_dir) + "\\" + std::string(folder) + "_surf.json";
    if (!fio->_FileOrDirectoryExists(file.c_str()))
        return;
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->LoadFile(file.c_str(), &data, &size))
    {
        spdlog::error("sea: {} could not be read", file);
        return;
    }
    const std::unique_ptr<char[]> owned(data);
    scene_data::Report report;
    scene_data::SurfMap surf = scene_data::ParseSurfMap(std::string_view(data, size), report);
    if (!report.ok())
    {
        spdlog::error("sea: {}: {}; the place has no surf", file, report.errors.front());
        return;
    }
    if (!report.unknown_keys.empty())
        spdlog::info("sea: {}: {} keys not used, the first {}", file, report.unknown_keys.size(),
                     report.unknown_keys.front());
    spdlog::info("sea: surf of {} ({} strokes)", file, surf.strokes.size());
    shore.surf = std::make_shared<const scene_data::SurfMap>(std::move(surf));
    ++shore.revision;
}

void SetSceneLand(SceneLand land)
{
    SceneShore &shore = Shore();
    shore.land = std::make_shared<const SceneLand>(std::move(land));
    ++shore.revision;
}

void SetSceneSeaFloor(std::vector<glm::vec3> triangles)
{
    SceneShore &shore = Shore();
    if (triangles.empty() && !shore.floor)
        return;
    shore.floor = triangles.empty() ? nullptr : std::make_shared<const std::vector<glm::vec3>>(std::move(triangles));
    ++shore.revision;
}

bool IsSeabedModel(std::string_view model)
{
    const size_t slash = model.find_last_of("\\/");
    if (slash != std::string_view::npos)
        model.remove_prefix(slash + 1);
    const size_t underscore = model.rfind('_');
    if (underscore == std::string_view::npos)
        return false;
    const std::string_view suffix = model.substr(underscore + 1);
    return storm::iEquals(suffix, std::string_view("sb")) || storm::iEquals(suffix, std::string_view("seabed"));
}

void ClearSceneShore()
{
    SceneShore &shore = Shore();
    if (!shore.surf && !shore.land && !shore.floor)
        return;
    shore.surf.reset();
    shore.land.reset();
    shore.floor.reset();
    ++shore.revision;
}
} // namespace storm::sea
