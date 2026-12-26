#ifndef STORM_TOUCH_UI
#include "game_settings.hpp"

#include "platform/layer_files.hpp"
#include "platform/storage.hpp"
#include "script_segments.hpp"
#include "v_file_service.h"
#include "core.h"

#include <stdexcept>

namespace storm::game_settings
{
namespace
{
std::string ReadList()
{
    const auto &layer = storm::storage::folders().layers.gameSettings;
    auto list = layer->read("scripts.json");
    if (!list)
        throw std::runtime_error("Cannot read " + layer->where("scripts.json"));
    return std::move(*list);
}
} // namespace

void AttachScripts()
{
    // The game draws its screens itself: the list names no screens of ours, and nothing here is kept per program.
    static storm::ui_scripts::Attacher attacher(
        {.read_list = ReadList,
         .file_exists = [](const std::string &path) { return fio->_FileOrDirectoryExists(path.c_str()); },
         .attached = [](const std::vector<storm::ui::ScriptScreen> &) {},
         .released = [] {},
         .unloaded = [](const std::string &) {}});
    storm::script::SetAttacher(&attacher);
}
} // namespace storm::game_settings
#endif
