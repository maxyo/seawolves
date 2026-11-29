#include "wdm_map_sea.h"

#include "environment_data.hpp"
#include "geometry.h"
#include "math_inlines.h"
#include "string_compare.hpp"
#include "v_file_service.h"
#include "wdm_objects.h"

#include "storm/render/effects.hpp"

#include <spdlog/spdlog.h>

#include <memory>

namespace storm::worldmap
{
namespace
{
// Caribbean Legend's engine lays the map's sun on its arc at 13 o'clock whatever the time (WorldMap::Init).
constexpr float kMapHour = 13.0f;
// Its sea's foam strength is an engine uniform whose value is not known: full, as the shader's foam is authored.
constexpr float kFoamStrength = 1.0f;
} // namespace

int32_t FindObject(const GEOS &geo, const std::string &name)
{
    GEOS::INFO info;
    geo.GetInfo(info);
    GEOS::OBJECT object{};
    for (int32_t o = 0; o < info.nobjects; ++o)
    {
        geo.GetObj(o, object);
        if (object.name && storm::iEquals(object.name, name))
            return o;
    }
    return -1;
}

std::optional<MapSeaModel> FindMapSea(const std::string &name, const glm::mat4 &mtx)
{
    const std::string file = "resource\\models\\WorldMap\\islands\\" + name + ".json";
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->_FileOrDirectoryExists(file.c_str()) || !fio->LoadFile(file.c_str(), &data, &size))
        return std::nullopt;
    const std::unique_ptr<char[]> owned(data);
    scene_data::Report report;
    const scene_data::ModelSidecar sidecar = scene_data::ParseModelSidecar(std::string_view(data, size), report);
    for (const std::string &error : report.errors)
        spdlog::error("World map: {}: {}", file, error);
    // A material file may describe objects its model does not have (Caribbean Legend's mein.json repeats the sea's).
    GEOS *geo = nullptr;
    for (const auto &[object, material] : sidecar.models)
    {
        if (!material.wdm_material)
            continue;
        if (!geo && !(geo = wdmObjects->CreateGeometry(("islands\\" + name).c_str())))
            return std::nullopt;
        if (FindObject(*geo, object) >= 0)
            return MapSeaModel{name, object, mtx, material};
    }
    return std::nullopt;
}

std::optional<MapLight> EvaluateMapLight()
{
    const weather::EnvironmentData *data = weather::GameEnvironment();
    if (!data)
        return std::nullopt;
    const weather::PlacePreset *place = data->ForLocation("WorldMap");
    if (!place)
    {
        spdlog::error(
            "World map: no lighting preset lists the location WorldMap: the map keeps the last scene's light");
        return std::nullopt;
    }
    const environment::HourTable table = environment::BuildHourTable(
        place->hours, nullptr, false, false, [](const std::string &) -> const environment::Hours * { return nullptr; });
    environment::Inputs in{data->time_of_day};
    in.atmosphere = data->atmosphere ? &*data->atmosphere : nullptr;
    in.camera = data->camera ? &*data->camera : nullptr;
    in.table = &table;
    in.hour = kMapHour;
    // Lit by the preset's own sun, fill and exposure, as a place without the time of day's sky: no sky is drawn over
    // the map, and the day's light would wash out the colours the preset gives its sea.
    in.sky = false;
    MapLight light{environment::Evaluate(in), std::nullopt};
    // The sea's colours are not blended between the hours a preset gives: those of the last hour given up to this one.
    for (int step = 0; step < 24 && !light.sea; ++step)
    {
        const auto &sea = place->hours[size_t((int(kMapHour) - step + 24) % 24)].sea;
        if (sea && sea->deep_color && sea->shallow_color)
            light.sea = std::array{*sea->deep_color, *sea->shallow_color};
    }
    return light;
}
} // namespace storm::worldmap

WdmMapSea::WdmMapSea(const storm::worldmap::MapSeaModel &model, const std::optional<storm::worldmap::MapLight> &light)
    : mtx_(model.mtx)
{
    drawable_ = Load(model);
    if (!light)
    {
        spdlog::error("World map: the sea of {} has no light of the map: not drawn", model.model);
        drawable_ = false;
        return;
    }
    if (!light->sea)
    {
        spdlog::error("World map: the lighting preset of the map gives no sea colours: its sea is not drawn");
        drawable_ = false;
        return;
    }
    deep_ = glm::vec3((*light->sea)[0][0], (*light->sea)[0][1], (*light->sea)[0][2]);
    shallow_ = glm::vec3((*light->sea)[1][0], (*light->sea)[1][1], (*light->sea)[1][2]);
    towards_sun_ = light->state.light_dir;
    sun_ = storm::environment::SurfaceLight(light->state);
    fill_ = storm::render::SceneAmbient();
}

WdmMapSea::~WdmMapSea()
{
    for (const int32_t texture : textures_)
        if (texture >= 0)
            wdmObjects->rs->TextureRelease(texture);
}

bool WdmMapSea::Load(const storm::worldmap::MapSeaModel &model)
{
    VRenderer *rs = wdmObjects->rs;
    const std::string path = "islands\\" + model.model;
    GEOS *geo = wdmObjects->CreateGeometry(path.c_str());
    if (!geo)
    {
        spdlog::error("World map: the sea model {} cannot be loaded", path);
        return false;
    }
    GEOS::OBJECT object{};
    geo->GetObj(storm::worldmap::FindObject(*geo, model.object), object);
    vb_ = object.vertex_buff; // GetObj gives the renderer's buffer
    ib_ = geo->GetIndexBuffer();
    const uint32_t fvf = vb_ >= 0 ? static_cast<uint32_t>(rs->GetVertexBufferFVF(vb_)) : 0;
    const uint32_t sets = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    if (vb_ < 0 || ib_ < 0 || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || sets < 2)
    {
        spdlog::error("World map: the sea object {} of {} has no position and two texture coordinates (fvf {:#x})",
                      model.object, path, fvf);
        return false;
    }
    stride_ = 12 + ((fvf & D3DFVF_NORMAL) ? 12 : 0) + ((fvf & D3DFVF_DIFFUSE) ? 4 : 0) + 8 * int32_t(sets);
    start_vertex_ = object.start_vertex;
    num_vertices_ = object.num_vertices;
    start_index_ = object.striangle * 3;
    triangles_ = object.ntriangles;

    const storm::scene_data::ModelMaterial &m = model.material;
    const std::array<const std::string *, 4> files{&m.ocean_mask, &m.medium_normal_map, &m.small_normal_map,
                                                   &m.foam_noise_map};
    bool complete = true;
    for (size_t i = 0; i < files.size(); ++i)
    {
        const std::optional<std::string> name = storm::scene_data::MaterialTextureName(*files[i]);
        textures_[i] = name ? rs->TextureCreate(name->c_str()) : -1;
        if (textures_[i] < 0)
        {
            spdlog::error("World map: the sea's map '{}' of {}.json cannot be loaded: the sea is not drawn", *files[i],
                          path);
            complete = false;
            continue;
        }
        // The mask and the normal maps are numbers: their mips are averaged as such.
        storm::render::DeclareMaterialMap(rs->GetTextureFromID(textures_[i]));
    }
    return complete;
}

void WdmMapSea::Update(float dltTime)
{
    time_ += dltTime;
}

void WdmMapSea::LRender(VRenderer *rs)
{
    if (!drawable_)
        return;
    glm::mat4 view, projection;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    rs->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(projection));
    glm::mat4 worldViewProjection = projection * view * mtx_;
    rs->SetVertexShaderConstantF(0, storm::math::data(worldViewProjection), 4);
    rs->SetVertexShaderConstantF(4, storm::math::data(mtx_), 4);
    storm::math::invertRigid(view);
    const glm::vec3 eye = storm::math::pos(view);
    const float constants[6][4] = {{deep_.x, deep_.y, deep_.z, time_},
                                   {shallow_.x, shallow_.y, shallow_.z, storm::worldmap::kFoamStrength},
                                   {towards_sun_.x, towards_sun_.y, towards_sun_.z, 0.0f},
                                   {sun_.x, sun_.y, sun_.z, 0.0f},
                                   {fill_.x, fill_.y, fill_.z, 0.0f},
                                   {eye.x, eye.y, eye.z, 0.0f}};
    rs->SetPixelShaderConstantF(0, &constants[0][0], 6);
    for (size_t i = 0; i < textures_.size(); ++i)
        rs->TextureSet(int32_t(i), textures_[i]);
    rs->DrawBuffer(vb_, stride_, ib_, start_vertex_, num_vertices_, start_index_, triangles_, "WdmMapSea");
}
