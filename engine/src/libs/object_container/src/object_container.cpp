#include "object_container.hpp"

#include "geos.h"
#include "istring.hpp"
#include "v_file_service.h"

#include <spdlog/spdlog.h>

#include <memory>

namespace storm::location
{
namespace
{

std::optional<std::string> ReadText(const std::string &file)
{
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->_FileOrDirectoryExists(file.c_str()) || !fio->LoadFile(file.c_str(), &data, &size))
        return std::nullopt;
    const std::unique_ptr<char[]> owned(data);
    return std::string(data, size);
}

} // namespace

ObjectLibrary LoadObjectLibrary()
{
    const auto text = ReadText(kObjectLibraryFile);
    if (!text)
        return {{}, {"object library not found"}, false, {}};
    return ParseObjectLibrary(*text);
}

std::vector<ContainerLocator> ContainerLocators(const GEOS &container)
{
    std::vector<ContainerLocator> locators;
    GEOS::INFO info;
    container.GetInfo(info);
    for (int32_t i = 0; i < info.nlabels; i++)
    {
        GEOS::LABEL label;
        container.GetLabel(i, label);
        if (label.group_name && label.group_name[0])
            locators.push_back(PlacedLocator(label.group_name, label.name ? label.name : "",
                                             *reinterpret_cast<const glm::mat4 *>(label.m)));
    }
    return locators;
}

nlohmann::json LoadContainerState(const std::string &container)
{
    const std::string file = "resource\\models\\" + container + ".gm";
    const auto text = ReadText(file);
    if (!text)
    {
        spdlog::error("LocationObjects: cannot read the state of container '{}'", file);
        return nlohmann::json::object();
    }
    auto error = ContainerStateError::none;
    nlohmann::json state = ReadContainerState(*text, error);
    if (error != ContainerStateError::none)
        spdlog::error("LocationObjects: {}: {}; its placements start without their saved state", file, Describe(error));
    return state;
}

std::optional<std::string> PlacementPreset(const nlohmann::json &state, const std::string &container,
                                           const std::string &locator)
{
    const auto own = state.find(AsciiLower(locator));
    if (own == state.end() || !own->is_object())
        return std::nullopt;
    const auto preset = own->find("texture_preset");
    if (preset == own->end())
        return std::nullopt;
    if (!preset->is_string())
    {
        spdlog::error("LocationObjects: container '{}': placement {}: texture_preset is not a name", container,
                      locator);
        return std::nullopt;
    }
    return preset->get<std::string>();
}

} // namespace storm::location
