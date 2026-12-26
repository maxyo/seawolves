#include "game_pictures.hpp"

#include "renderer_impl.h"
#include "core.h"
#include "save_thumbnail.hpp"
#include "v_file_service.h"

#include <storm/render/d3d_interop.hpp>

#include <spdlog/spdlog.h>

#include <string>
#include <memory>

namespace storm
{

bool GamePictures::Load(std::string_view path, Loaded &out)
{
    int32_t id = -1;
    if (path.starts_with(save::thumbnail::kPrefix))
    {
        const std::string record = save::thumbnail::Path(path);
        const auto written = save::thumbnail::Written(path);
        if (record.empty() || !written || !fio->_FileOrDirectoryExists(record.c_str()) ||
            static_cast<uint64_t>(fio->_GetLastWriteTime(record.c_str()).time_since_epoch().count()) != *written)
            return false;
        int32_t size = 0;
        const std::unique_ptr<char[]> data(static_cast<char *>(core.GetSaveData(record.c_str(), size)));
        if (!data || size <= 0 || !fio->_FileOrDirectoryExists(record.c_str()) ||
            static_cast<uint64_t>(fio->_GetLastWriteTime(record.c_str()).time_since_epoch().count()) != *written)
            return false;
        const auto picture = save::thumbnail::ReadPicture(
            save::thumbnail::Decode({reinterpret_cast<const uint8_t *>(data.get()), static_cast<size_t>(size)}));
        if (picture.width == 0)
        {
            spdlog::error("Save '{}': no picture to show: {}", record,
                          picture.problem.empty() ? "it carries none" : picture.problem);
            return false;
        }
        id = renderer_.TextureCreate(picture.width, picture.height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED);
        D3DLOCKED_RECT lock{};
        if (id < 0)
            return false;
        if (!renderer_.TextureLock(id, 0, lock, 0))
        {
            renderer_.TextureRelease(id);
            return false;
        }
        const bool fits = lock.pBits && lock.Pitch >= static_cast<int32_t>(picture.width * 4);
        if (fits)
            save::thumbnail::CopyRows(picture, lock.pBits, static_cast<size_t>(lock.Pitch));
        renderer_.TextureUnlock(id, 0);
        if (!fits)
        {
            renderer_.TextureRelease(id);
            return false;
        }
    }
    else
    {
        // A game picture is a texture name as a model's (an interface's "x" shipped as x.tga.tx, Caribbean Legend's
        // "x.dds"): the texture service resolves it.
        id = renderer_.TextureCreate(std::string(path).c_str());
    }
    if (id < 0)
        return false;
    uint16_t width = 0, height = 0;
    const uint16_t handle = render::BgfxTextureOf(renderer_.GetTextureFromID(id), &width, &height);
    if (handle == UINT16_MAX)
    {
        renderer_.TextureRelease(id);
        return false;
    }
    out.token = static_cast<uint32_t>(id);
    out.bgfx_texture = handle;
    out.width = width;
    out.height = height;
    return true;
}

void GamePictures::Unload(uint32_t token)
{
    renderer_.TextureRelease(static_cast<int32_t>(token));
}

} // namespace storm
