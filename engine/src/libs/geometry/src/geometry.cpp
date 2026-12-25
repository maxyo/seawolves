#include "storm/render/pipelines.hpp"
#include "background_read.hpp"
#include "core.h"
#include "platform/frame_work.hpp"
#include "fs.h"
#include "game_profile.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <utility>

#include <fmt/format.h>
#include <spdlog/spdlog.h>

#include "composed_model.hpp"
#include "far_lod.hpp"
#include "geometry_r.h"
#include "geom_deferred.h"
#include "lods.hpp"
#include "texture_base_name.hpp"
#include "string_compare.hpp"

CREATE_SERVICE(GEOMETRY)

char technique[256] = "";
char RenderServiceName[] = "renderer";
GEOM_SERVICE_R GSR;
ModelTextures modelTextures;

const int32_t SHIFT_VALUE = 999999999;
#define AVB_MAX 1024
VGEOMETRY::ANIMATION_VB avb[AVB_MAX]; //!!! temporary

GEOMETRY::GEOMETRY()
{
    modelTextures = {};
}

const ModelTextures &GEOMETRY::GetTextures() const
{
    return modelTextures;
}

void GEOMETRY::SetTextures(ModelTextures textures)
{
    modelTextures = std::move(textures);
}

// Block 1
void GEOMETRY::SetTechnique(const char *name)
{
    strcpy_s(technique, name);
}

GEOMETRY::ANIMATION_VB GEOMETRY::GetAnimationVBDesc(int32_t vb)
{
    if (vb < SHIFT_VALUE || vb - SHIFT_VALUE >= AVB_MAX)
        return {}; // a buffer of vertices that are not animated
    return avb[vb - SHIFT_VALUE];
}

VERTEX_TRANSFORM transform_func = nullptr;
void *transform_context = nullptr;

void GEOMETRY::SetVBConvertFunc(VERTEX_TRANSFORM _transform_func, void *context)
{
    transform_func = _transform_func;
    transform_context = _transform_func ? context : nullptr;
}

static bool geoLog = false;

bool GEOMETRY::Init()
{
    RenderService = static_cast<VRenderer *>(core.GetService(RenderServiceName));
    if (!RenderService)
    {
        core.Trace("No service: %s", RenderServiceName);
        return false;
    }
    GSR.SetRenderService(RenderService);

    auto ini = fio->OpenIniFile(core.EngineIniFileName());
    if (ini)
    {
        geoLog = ini->GetInt(nullptr, "geometry_log", 0) == 1;
    }

    return true;
}

void GEOMETRY::SetCausticMode(bool bSet)
{
    GSR.SetCausticMode(bSet);
}

bool GEOMETRY::LoadState(ENTITY_STATE *state)
{
    return true;
}

char lightPath[256];
int vrtSize;

// A place that names no light set (Caribbean Legend's, which ship no lightmaps) has no lightmaps to look for.
void SetModelLightPath(const char *file_name, const char *lmPath)
{
    if (lmPath == nullptr || lmPath[0] == '\0')
    {
        lightPath[0] = '\0';
        return;
    }
    sprintf_s(lightPath, "%s\\%s", lmPath, file_name);
    auto *const bs = strrchr(lightPath, '\\');
    if (bs != nullptr)
        *bs = 0;
}

std::string ModelFile(const char *file_name)
{
    return fmt::format("resource\\models\\{}.gm", file_name);
}

std::string ModelColoursFile(const char *file_name, const char *light_file_name)
{
    if (light_file_name == nullptr || light_file_name[0] == 0)
        return {};
    const auto *elf = light_file_name;
    if (elf[0] == '\\')
        elf++;
    if (elf[0] == '\\')
        elf++;
    return fmt::format("resource\\models\\{}_{}.col", file_name, elf);
}

GEOS *GEOMETRY::CreateGeometry(const char *file_name, const char *light_file_name, int32_t flags, const char *lmPath)
{
    const storm::platform::frame_work::SyncScope sync(storm::platform::frame_work::Sync::ModelLoad);
    if (light_file_name != nullptr)
        SetModelLightPath(file_name, lmPath);

    static auto first = 0;
    FILE *fl;
    if (geoLog)
    {
        vrtSize = 0;
        // the geometry log (ini geometry_log): in the engine's log folder, never in the game folder
        std::error_code error;
        std::filesystem::create_directories(fs::GetLogsPath(), error);
        const std::string log = (fs::GetLogsPath() / "geoLoad.txt").string();
        fl = fopen(log.c_str(), first == 0 ? "w" : "a");
    }

    GEOS *gp;
    const std::string fnt = ModelFile(file_name);
    try
    {
        const std::string lfn = ModelColoursFile(file_name, light_file_name);
        gp = ::CreateGeometry(fnt.c_str(), lfn.empty() ? nullptr : lfn.c_str(), GSR, flags);
        if (GSR.Composed(fnt) && GSR.ModelMaterials())
            gp->SetTexturePreset(storm::geometry::kComposedPreset);
    }
    catch (const std::exception &e)
    {
        core.Trace("%s: %s", fnt.c_str(), e.what());
        return nullptr;
    }
    catch (...)
    {
        core.Trace("Invalid model: %s", fnt.c_str());
        return nullptr;
    }

    if (geoLog)
    {
        // print statistics
        GEOS::INFO gi;
        gp->GetInfo(gi);
        first += gi.ntriangles * 2 * 3 + vrtSize;
        fprintf(fl, "%.2f, trgSize: %d, vrtSize: %d, tex: %d. obj: %d, %s\n", first / 1024.0f / 1024.0f,
                gi.ntriangles * 2 * 3, vrtSize, gi.ntextures, gi.nobjects, file_name);
        fclose(fl);
    }

    return gp;
}

std::string GEOMETRY::ComposeModel(const std::string &name, std::vector<storm::geometry::ModelPart> parts,
                                   float nearest)
{
    const std::string model = std::string(storm::geometry::far_lod::kComposedFolder) + '\\' + name;
    GSR.SetComposed(ModelFile(model.c_str()), std::move(parts), nearest);
    return model;
}

void GEOMETRY::ForgetComposed(const std::string &name)
{
    GSR.ForgetComposed(ModelFile(name.c_str()));
}

GEOS *GEOMETRY::CreateGeometryDeferred(const char *file_name, const char *light_file_name, int32_t flags,
                                       const char *lmPath)
{
    // A model that does not exist is refused now, as CreateGeometry refuses it: the caller's script sees it fail.
    if (!fio->_FileOrDirectoryExists(ModelFile(file_name).c_str()))
        return CreateGeometry(file_name, light_file_name, flags, lmPath);
    auto *geometry = new DeferredGeometry(*this, file_name, light_file_name ? light_file_name : "", flags,
                                          lmPath ? lmPath : "", modelTextures);
    deferred_.push_back(geometry);
    return geometry;
}

void GEOMETRY::Forget(DeferredGeometry *geometry)
{
    std::erase(deferred_, geometry);
}

// The models loaded while the game is played whose files have all been read are built here, in the order asked, from
// the frame after the one that asked for them (that frame already ran the script that spawned them). One is always
// built; more only while the frame has spent less than kBuildBudget on them, so that a crowd that walks in at once
// is spread over a few frames.
void GEOMETRY::RunStart()
{
    GSR.NewFrame();
    constexpr auto kBuildBudget = std::chrono::microseconds(2000);
    if (deferred_.empty())
        return;
    const auto start = std::chrono::steady_clock::now();
    bool built = false;
    // Building can load another model (a child node): iterate over a copy; one forgotten meanwhile is skipped.
    const std::vector<DeferredGeometry *> pending = deferred_;
    for (DeferredGeometry *geometry : pending)
    {
        if (std::find(deferred_.begin(), deferred_.end(), geometry) == deferred_.end() || !geometry->Pending())
            continue;
        const bool asked = geometry->AskedThisFrame();
        if (!geometry->Advance() || asked)
            continue;
        if (built && std::chrono::steady_clock::now() - start >= kBuildBudget)
            continue; // the next frame (its reads still move on)
        geometry->Build();
        built = true;
    }
}

ANIMATION *GEOMETRY::LoadAnimation(const char *anim)
{
    return nullptr;
}

void GEOMETRY::DeleteGeometry(GEOS *gid)
{
    delete gid;
}

// Block 2

void GEOM_SERVICE_R::SetRenderService(VRenderer *render_service)
{
    bCaustic = false;
    RenderService = render_service;
    CurentIndexBuffer = INVALID_BUFFER_ID;
    CurentVertexBuffer = INVALID_BUFFER_ID;
    CurentVertexBufferSize = 0;

    const D3DVERTEXELEMENT9 VertexElements[] = {
        {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        {0, 24, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
        {0, 28, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
        D3DDECL_END()};
    // GSR is a global that outlives each renderer: the declaration id belongs to this renderer.
    vertexDecl_ = RenderService->CreateVertexDeclaration(VertexElements);
}

void GEOM_SERVICE_R::SetComposed(const std::string &file, std::vector<storm::geometry::ModelPart> parts, float nearest)
{
    composed_[file] = {std::move(parts), nearest, {}};
}

void GEOM_SERVICE_R::ForgetComposed(const std::string &file)
{
    composed_.erase(file);
}

bool GEOM_SERVICE_R::Composed(const std::string &file) const
{
    return composed_.contains(file);
}

GEOM_FILE GEOM_SERVICE_R::Compose(const std::string &file, ComposedParts &composed)
{
    const auto started = std::chrono::steady_clock::now();
    auto made = storm::geometry::Compose(composed.parts, [this](const std::string &model) {
        const std::string part = ModelFile(model.c_str());
        storm::geometry::PartFile read;
        read.bytes = OpenFile(part.c_str()).bytes;
        storm::scene_data::Report report;
        read.materials = ReadMaterials(part.c_str(), report);
        for (const std::string &error : report.errors)
            spdlog::error("materials: {}: {}", part, error);
        return read;
    });
    for (const std::string &problem : made.problems)
        spdlog::error("geometry: {}: {}", file, problem);
    spdlog::info("geometry: {}: {} of {} models composed, {} objects into {}, {} KiB in {:.0f} ms", file, made.placed,
                 composed.parts.size(), made.objects, made.written, made.bytes.size() / 1024,
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
    composed.uv_density = std::move(made.uv_density);
    composed_materials_ = {file, std::move(made.materials)};
    return {std::make_shared<const std::vector<char>>(std::move(made.bytes))};
}

GEOM_FILE GEOM_SERVICE_R::OpenFile(const char *fname)
{
    if (const auto composed = composed_.find(fname); composed != composed_.end())
        return Compose(composed->first, composed->second);
    if (RenderService)
    {
        RenderService->ProgressView();
    }
    GEOM_FILE file;
    const std::string resolved = fio->ConvertPathResource(fname);
    if (const storm::io::Prefetched *prefetched = storm::io::FindPrefetched(resolved))
    {
        file.bytes = prefetched->bytes; // read by the background reader (none: it found no such file)
    }
    else if (std::ifstream stream(std::filesystem::u8path(resolved), std::ios::binary | std::ios::ate); stream.is_open())
    {
        const std::streamoff size = stream.tellg();
        auto bytes = std::make_shared<std::vector<char>>(size > 0 ? static_cast<size_t>(size) : 0);
        stream.seekg(0);
        if (size < 0 || !stream.read(bytes->data(), static_cast<std::streamsize>(bytes->size())))
            throw std::runtime_error("can't read geometry file");
        file.bytes = std::move(bytes);
    }
    // A missing vertex colour (.col) file is reported by the caller (geom_static.cpp getColData); a missing model
    // is an error.
    if (!file.is_open() && !storm::iEquals(&fname[strlen(fname) - 4], ".col"))
        throw std::runtime_error("can't open geometry file");

    return file;
}

bool GEOM_SERVICE_R::ReadFile(GEOM_FILE &file, void *data, int32_t bytes)
{
    const size_t wanted = bytes > 0 ? static_cast<size_t>(bytes) : 0;
    const size_t available = file.position < file.size() ? file.size() - file.position : 0;
    const size_t copied = std::min(wanted, available);
    if (copied)
        std::memcpy(data, file.bytes->data() + file.position, copied);
    file.position += copied;
    if (copied == wanted)
        return true;
    std::memset(static_cast<char *>(data) + copied, 0, wanted - copied);
    spdlog::error("geometry: a model file ends {} bytes early (zeroes read instead)", wanted - copied);
    return false;
}

void GEOM_SERVICE_R::CloseFile(GEOM_FILE &file)
{
    file = {};
}

void *GEOM_SERVICE_R::malloc(int32_t bytes)
{
    return new char[bytes];
}

void GEOM_SERVICE_R::free(void *ptr)
{
    delete[] static_cast<char*>(ptr);
}

std::string GEOM_SERVICE_R::TextureFile(const char *fname) const
{
    if (storm::iEquals(fname, "shadow.tga"))
        return lightPath[0] == '\0' ? std::string() : std::string("lighting\\") + lightPath + "\\" + fname;
    if (!modelTextures.replaced.empty())
        if (const auto found = modelTextures.replaced.find(storm::geometry::TextureBaseName(fname));
            found != modelTextures.replaced.end())
            return found->second;
    return modelTextures.folder + fname;
}

int32_t GEOM_SERVICE_R::LoadTexture(const char *file, const char *requester)
{
    if (const auto model = composed_.find(requester); model != composed_.end())
        if (const auto density = model->second.uv_density.find(storm::geometry::TextureBaseName(file));
            density != model->second.uv_density.end() && density->second > 0.0f)
            return RenderService->TextureCreateFar(file, storm::foliage::kPixelsPerMetre / model->second.nearest /
                                                             density->second);
    return RenderService->TextureCreate(file);
}

GEOS::ID GEOM_SERVICE_R::CreateTexture(const char *fname, const char *requester)
{
    const std::string tex = TextureFile(fname);
    if (tex.empty())
        return INVALID_TEXTURE_ID; // a lightmap of a place without a light set
    if (RenderService)
    {
        RenderService->ProgressView();
        auto texture = LoadTexture(tex.c_str(), requester);
        // A name with a folder of its own may be relative to the textures root rather than to the model's texture
        // path (Caribbean Legend's "MainMenu\hut4.tga" under the path "MainMenu\"): taken when that file exists.
        if (texture < 0 && tex != fname && std::strchr(fname, '\\') &&
            (texture = LoadTexture(fname, requester)) >= 0)
            spdlog::info("texture {} of {}: under the textures root, not the model's path", fname, requester);
        // Mandatory model material, unlike optional interface probes through generic TextureCreate.
        if (texture < 0) storm::render::FailSceneTexture(tex.c_str(), requester);
        return texture;
    }
    return INVALID_TEXTURE_ID;
}

GEOS::ID GEOM_SERVICE_R::MissingTexture()
{
    return RenderService ? RenderService->TextureMissing() : INVALID_TEXTURE_ID;
}

void GEOM_SERVICE_R::SetCausticMode(bool bSet)
{
    bCaustic = bSet;
}

void GEOM_SERVICE_R::SetMaterial(const GEOS::MATERIAL &mt)
{
    RenderService->TextureSet(0, mt.texture[0]);

    if (bCaustic)
    {
        return;
    }

    if (mt.texture_type[1] != GEOS::TEXTURE_NONE)
    {
        // path BASE texture through
        RenderService->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);

        // stage #2
        RenderService->TextureSet(1, mt.texture[1]);
        // COLOR = BASE_C + DETAIL_C - 0.5
        RenderService->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_MODULATE2X);

        // COLOR = CURRENT_C * VERTEX_C * 2
        RenderService->TextureSet(2, 0);
        RenderService->SetTextureStageState(2, D3DTSS_COLOROP, D3DTOP_MODULATE2X);
    }
    else
    {
        RenderService->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE2X);

        RenderService->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        RenderService->SetTextureStageState(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    }

    RenderService->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    RenderService->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    RenderService->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_CURRENT);
    RenderService->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    RenderService->SetTextureStageState(2, D3DTSS_COLORARG1, D3DTA_CURRENT);
    RenderService->SetTextureStageState(2, D3DTSS_COLORARG2, D3DTA_DIFFUSE);

    RenderService->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);

    D3DMATERIAL9 m;
    m.Diffuse.r = m.Diffuse.g = m.Diffuse.b = mt.diffuse;
    m.Diffuse.a = 1.0f;
    m.Ambient.r = m.Ambient.g = m.Ambient.b = m.Ambient.a = 0.0f;
    m.Specular.r = m.Specular.g = m.Specular.b = mt.specular;
    m.Specular.a = 1.0f;
    m.Emissive.r = m.Emissive.g = m.Emissive.b = m.Emissive.a = 0.0f;
    m.Power = mt.gloss;

    RenderService->SetMaterial(m);
}

bool GEOM_SERVICE_R::ModelMaterials() const
{
    return !storm::gameProfileFacts().generates_texture_maps;
}

storm::scene_data::ModelSidecar GEOM_SERVICE_R::ReadMaterials(const char *model, storm::scene_data::Report &report)
{
    if (composed_materials_.first == model)
        return std::exchange(composed_materials_, {}).second;
    std::string name(model);
    if (name.size() > 3 && storm::iEquals(name.substr(name.size() - 3), ".gm"))
        name.replace(name.size() - 3, 3, ".json");
    std::ifstream stream(std::filesystem::u8path(fio->ConvertPathResource(name.c_str())), std::ios::binary);
    if (!stream.is_open())
        return {};
    return storm::scene_data::ParseModelSidecar(std::string(std::istreambuf_iterator<char>(stream), {}), report);
}

const storm::scene_data::MeshLodProfile *GEOM_SERVICE_R::MeshLodProfile(const std::string &name)
{
    constexpr const char *kFile = "resource\\ini\\mesh_lod_profiles.json";
    if (!lod_profiles_)
    {
        lod_profiles_.emplace();
        std::ifstream stream(std::filesystem::u8path(fio->ConvertPathResource(kFile)), std::ios::binary);
        if (stream.is_open())
        {
            storm::scene_data::Report report;
            *lod_profiles_ = storm::scene_data::ParseMeshLodProfiles(
                std::string(std::istreambuf_iterator<char>(stream), {}), report);
            for (const std::string &error : report.errors)
                spdlog::error("mesh LODs: {}: {}", kFile, error);
            for (const std::string &key : report.unknown_keys)
                spdlog::warn("mesh LODs: {}: {} is not read", kFile, key);
        }
    }
    const auto found = lod_profiles_->profiles.find(name);
    if (found != lod_profiles_->profiles.end())
        return &found->second;
    if (lod_missing_.insert(name).second)
        spdlog::error("mesh LODs: {} has no profile '{}': models with LOD objects draw their finest level", kFile, name);
    return nullptr;
}

const storm::scene_data::TextureLibrary &GEOMETRY::TextureLibrary()
{
    using storm::scene_data::TextureKind;
    constexpr const char *kFile = "resource\\texture_library.json";
    // The kinds something draws: Grass, SAIL (its normal map), ROPE, Blood (its albedo).
    constexpr std::array kDrawn = {TextureKind::Grass, TextureKind::Sail, TextureKind::Rope, TextureKind::Blood};
    if (texture_library_)
        return *texture_library_;
    texture_library_.emplace();
    std::ifstream stream(std::filesystem::u8path(fio->ConvertPathResource(kFile)), std::ios::binary);
    if (!stream.is_open())
        return *texture_library_;
    storm::scene_data::Report report;
    *texture_library_ =
        storm::scene_data::ParseTextureLibrary(std::string(std::istreambuf_iterator<char>(stream), {}), report);
    for (const std::string &error : report.errors)
        spdlog::error("texture library: {}: {}", kFile, error);
    for (const std::string &key : report.unknown_keys)
        spdlog::warn("texture library: {}: {} is not read", kFile, key);
    for (size_t i = 0; i < texture_library_->kinds.size(); ++i)
    {
        const auto kind = static_cast<TextureKind>(i);
        if (!texture_library_->kinds[i].empty() && std::ranges::find(kDrawn, kind) == kDrawn.end())
            spdlog::warn("texture library: {} is not drawn", storm::scene_data::TextureKindKey(kind));
    }
    return *texture_library_;
}

int32_t GEOMETRY::CreateLibraryTexture(const std::string &path, bool map, const char *requester)
{
    const std::optional<std::string> name = storm::scene_data::MaterialTextureName(path);
    if (!name)
    {
        spdlog::error("texture library: {} of {} is not under resource\\textures", path, requester);
        return -1;
    }
    return GSR.CreateMaterialTexture(name->c_str(), map, requester);
}

const char *GEOM_SERVICE_R::PlaceholderDrawnAs(const char *model, const char *object, const char *texture) const
{
    return storm::render::GamePlaceholderDrawnAs(model, object, texture);
}

GEOS::ID GEOM_SERVICE_R::CreateMaterialTexture(const char *name, bool map, const char *requester)
{
    if (!RenderService)
        return INVALID_TEXTURE_ID;
    const int32_t texture = LoadTexture(name, requester);
    if (texture < 0)
    {
        if (const char *namedBy = storm::render::KnownMissingGameTexture(name))
        {
            // The same in every session and scene: one line per texture per session.
            static std::set<std::string, std::less<>> reported;
            if (reported.emplace(name).second)
                spdlog::warn("materials: known game data defect: {} of {} is not shipped by the game (named by {}): "
                             "drawn without it",
                             name, requester, namedBy);
        }
        else
            spdlog::error("materials: {} of {} cannot be loaded: drawn without it", name, requester);
        return INVALID_TEXTURE_ID;
    }
    if (map)
        storm::render::DeclareMaterialMap(RenderService->GetTextureFromID(texture));
    return texture;
}

bool GEOM_SERVICE_R::MakeText(const storm::scene_data::TextLocator &locator, const std::string &text,
                              const char *requester, GEOS::ID &colour, GEOS::ID &normal)
{
    namespace geometry = storm::geometry;
    if (!RenderService || std::exchange(text_made_, true))
        return false;
    colour = normal = INVALID_TEXTURE_ID;
    const int32_t font = RenderService->LoadFont(locator.font.c_str());
    if (font < 0)
    {
        spdlog::error("model texts: {} asks for the font {}, which the game has not", requester, locator.font);
        return true;
    }
    if (const std::string sheet = RenderService->FontTextureName(font); sheet != font_sheet_name_)
    {
        font_sheet_name_ = sheet;
        font_sheet_ = {};
        if (const auto image = RenderService->ReadTextureImage(sheet.c_str())) // else logged
        {
            font_sheet_ = {image->width, image->height, std::vector<float>(image->rgba.size() / 4)};
            for (size_t i = 0; i < font_sheet_.values.size(); ++i)
                font_sheet_.values[i] = float(image->rgba[i * 4 + 3]) / 255.0f;
        }
    }
    const auto glyphs = geometry::SetText(
        text, locator, [&](std::string_view line) { return RenderService->LayOutText(font, line); });
    RenderService->UnloadFont(font);
    if (font_sheet_.values.empty())
        return true;
    const geometry::Coverage coverage = geometry::DrawGlyphs(glyphs, font_sheet_, uint32_t(locator.texture_width),
                                                             uint32_t(locator.texture_height));
    colour = RenderService->TextureCreate(geometry::TextColour(coverage, locator.color), false);
    if (locator.relief != storm::scene_data::TextLocator::Relief::Flat)
        normal = RenderService->TextureCreate(geometry::TextNormals(coverage, locator), true);
    return true;
}

GEOS::ID GEOM_SERVICE_R::CreatePaintedDecor(const std::string &atlas, const std::array<uint8_t, 3> &color,
                                            const char *requester)
{
    const std::optional<std::string> name = storm::scene_data::MaterialTextureName(atlas);
    auto image = name && RenderService ? RenderService->ReadTextureImage(name->c_str()) : std::nullopt;
    if (!image)
    {
        spdlog::error("model paint: {} of {} cannot be read: drawn unpainted", atlas, requester);
        return INVALID_TEXTURE_ID;
    }
    storm::geometry::PaintDecor(*image, color);
    return RenderService->TextureCreate(*image, false);
}

glm::vec3 GEOM_SERVICE_R::EyeInModel() const
{
    glm::mat4 world, view;
    RenderService->GetTransform(D3DTS_WORLD, storm::math::d3dMatrix(world));
    RenderService->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    return glm::vec3(glm::inverse(view * world)[3]);
}

void GEOM_SERVICE_R::DeclareEmissionMap(GEOS::ID texture)
{
    if (RenderService && texture >= 0)
        storm::render::DeclareEmissionMap(RenderService->GetTextureFromID(texture));
}

std::optional<std::vector<storm::fx::HaloEmitter>> GEOM_SERVICE_R::MeasureHaloEmitters(
    GEOS::ID texture, std::span<const storm::fx::HaloTriangle> triangles, float strength, float apart)
{
    if (!RenderService || texture < 0)
        return std::nullopt;
    return storm::render::MeasureHaloEmitters(RenderService->GetTextureFromID(texture), triangles, strength, apart);
}

std::shared_ptr<storm::render::EffectsLayerSet> GEOM_SERVICE_R::CreateLayerSet(
    const std::array<std::array<std::string, 3>, 3> &names, const char *requester)
{
    if (!RenderService)
        return nullptr;
    static std::set<std::string> reported;
    storm::render::EffectsLayerFiles files;
    for (size_t kind = 0; kind < names.size(); ++kind)
        for (size_t layer = 0; layer < 3; ++layer)
        {
            const std::string &name = names[kind][layer];
            if (name.empty())
                continue;
            if (std::optional<std::string> file = RenderService->TextureFilePath(name.c_str()))
                files[kind][layer] = std::move(*file);
            else if (reported.insert(name).second)
                spdlog::error("materials: {} of {} is missing: its layer is drawn from the base", name, requester);
        }
    return storm::render::MakeEffectsLayerSet(files, uint32_t(std::max(RenderService->TextureLevelsSkipped(), 0)));
}

const storm::geometry::Painting *GEOM_SERVICE_R::PaintingOf(const char *model)
{
    namespace scene = storm::scene_data;
    const std::string_view path(model);
    const size_t end = path.find_last_of("\\/");
    const std::string folder(path.substr(0, end == std::string_view::npos ? 0 : end + 1));
    if (folder == painting_folder_)
        return painting_ ? &*painting_ : nullptr;
    painting_folder_ = folder;
    painting_.reset();
    const auto read = [&](const char *name) {
        std::ifstream stream(std::filesystem::u8path(fio->ConvertPathResource((folder + name).c_str())),
                             std::ios::binary);
        return stream.is_open() ? std::string(std::istreambuf_iterator<char>(stream), {}) : std::string();
    };
    const auto tell = [&](const char *name, const scene::Report &report) {
        for (const std::string &error : report.errors)
            spdlog::error("painted ground: {}{}: {}", folder, name, error);
        for (const std::string &key : report.unknown_keys)
            spdlog::warn("painted ground: {}{}: {} is not read", folder, name, key);
    };
    constexpr const char *kPaint = "terrain-paint.json", *kRoads = "spline-roads.json";
    const std::string paint = read(kPaint);
    if (paint.empty())
        return nullptr; // the game draws roads into painted ground only
    scene::Report report;
    std::optional<scene::TerrainPaint> parsed = scene::ParseTerrainPaint(paint, report);
    tell(kPaint, report);
    if (!parsed)
        return nullptr;
    painting_.emplace().paint = std::move(*parsed);
    if (const std::string roads = read(kRoads); !roads.empty())
    {
        scene::Report road_report;
        painting_->roads = scene::ParseSplineRoads(roads, road_report);
        tell(kRoads, road_report);
    }
    return &*painting_;
}

bool GEOM_SERVICE_R::CreatePaintedMaps(storm::render::EffectsPaintedGround &ground, const char *requester)
{
    if (!RenderService)
        return false;
    bool found = true;
    const auto resolve = [&](std::string &path) {
        if (path.empty())
            return;
        const std::optional<std::string> name = storm::scene_data::MaterialTextureName(path);
        std::optional<std::string> file = name ? RenderService->TextureFilePath(name->c_str()) : std::nullopt;
        if (file)
            path = std::move(*file);
        else
        {
            spdlog::error("painted ground: {} of {} is missing: drawn with its model's own material", path, requester);
            found = false;
        }
    };
    for (auto *files : {&ground.colour, &ground.normal})
        for (storm::render::EffectsLayerFile &layer : *files)
        {
            resolve(layer.file);
            resolve(layer.alpha);
        }
    if (found)
        ground.maps = storm::render::MakeEffectsPaintedMaps(
            ground, uint32_t(std::max(RenderService->TextureLevelsSkipped(), 0)));
    return found;
}

void GEOM_SERVICE_R::SetSurface(const GEOS::SURFACE *surface)
{
    // A two-sided surface draws without culling, a reversed one with the other faces culled; the cull mode before it
    // comes back with the next ordinary surface.
    const CullOverride override = !surface             ? CullOverride::None
                                  : surface->two_sided ? CullOverride::TwoSided
                                  : surface->reversed_cull ? CullOverride::Reversed
                                                           : CullOverride::None;
    if (override != cull_override_)
    {
        if (cull_before_override_)
            RenderService->SetRenderState(D3DRS_CULLMODE, *cull_before_override_);
        cull_before_override_.reset();
        if (override != CullOverride::None)
        {
            uint32_t cull = D3DCULL_CCW;
            RenderService->GetRenderState(D3DRS_CULLMODE, &cull);
            cull_before_override_ = cull;
            RenderService->SetRenderState(D3DRS_CULLMODE, override == CullOverride::TwoSided ? D3DCULL_NONE
                                                          : cull == D3DCULL_CW                ? D3DCULL_CCW
                                                          : cull == D3DCULL_CCW               ? D3DCULL_CW
                                                                                              : cull);
        }
        cull_override_ = override;
    }
    // What draws after a blended surface writes depth again.
    if (std::exchange(blended_, surface && surface->blended) && !blended_)
    {
        RenderService->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        RenderService->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    }
    if (!surface)
    {
        storm::render::SetEffectsSurfaceMaterial(nullptr);
        return;
    }
    if (surface->albedo >= 0)
        RenderService->TextureSet(0, surface->albedo);
    if (surface->occlusion >= 0)
        RenderService->TextureSet(1, surface->occlusion);
    const auto texture = [this](GEOS::ID id) { return id >= 0 ? RenderService->GetTextureFromID(id) : nullptr; };
    surface_ = {.normal = texture(surface->normal),
                .rma = texture(surface->rma),
                .emission = texture(surface->emission),
                .roughness = surface->roughness,
                .metallic = surface->metallic,
                .emission_strength = surface->emission_strength,
                .albedo_uv = surface->albedo_uv,
                .occlusion_uv1 = surface->occlusion_uv1,
                .two_sided = surface->two_sided,
                .point_shadow = surface->point_shadow,
                .shore_wetness = surface->shore_wetness,
                .characters_wetness = surface->characters_wetness,
                .terrain_source = surface->terrain_source,
                .terrain_blending = surface->terrain_blending
                                        ? std::optional<storm::render::EffectsTerrainBlending>(*surface->terrain_blending)
                                        : std::nullopt,
                .river = surface->river,
                .layers = surface->layers.get(),
                .layer_mask = texture(surface->layer_mask),
                .layer_tiling = surface->layer_tiling,
                .normal_strength = surface->normal_strength,
                .painted = surface->painted.get(),
                .puddle_mask = texture(surface->puddle_mask),
                .puddle_normal = texture(surface->puddle_normal),
                .halo = surface->halo.get()};
    storm::render::SetEffectsSurfaceMaterial(&surface_);
    // SetMaterial left blending off; techniques that set these states still override them for their passes.
    RenderService->SetRenderState(D3DRS_ALPHABLENDENABLE, surface->blended);
    RenderService->SetRenderState(D3DRS_ZWRITEENABLE, !surface->blended);
    if (surface->blended)
    {
        RenderService->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        RenderService->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    }
}

void GEOM_SERVICE_R::ReleaseTexture(GEOS::ID tex)
{
    if (RenderService)
        RenderService->TextureRelease(tex);
}

GEOS::ID GEOM_SERVICE_R::CreateVertexBuffer(int32_t type, int32_t size)
{
    if (size == 0)
        return INVALID_BUFFER_ID;
    if (!RenderService)
        return INVALID_BUFFER_ID;

    int32_t texset[4] = {D3DFVF_TEX1, D3DFVF_TEX2, D3DFVF_TEX3, D3DFVF_TEX4};
    const int32_t fvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEXTUREFORMAT2;
    const auto FVF = fvf | texset[type & 3];

    // animated vertices
    if (type & 4)
    {
        int32_t a;
        for (a = 0; a < AVB_MAX; a++)
            if (avb[a].nvertices == 0)
                break;
        if (a == AVB_MAX) return INVALID_BUFFER_ID;
        auto lifetime = std::make_shared<storm::render::VertexSourceLifetime>();
        avb[a].buff = new char[size];
        avb[a].lifetime = std::move(lifetime);
        avb[a].stride = sizeof(GEOS::VERTEX0);
        avb[a].nvertices = size / sizeof(GEOS::AVERTEX0);
        avb[a].fvf = FVF;
        return a + SHIFT_VALUE;
    }

    vrtSize += size;
    return RenderService->CreateVertexBuffer(FVF, size, D3DUSAGE_WRITEONLY);
}

GEOS::ID GEOM_SERVICE_R::CreatePaintedVertexBuffer(int32_t size)
{
    // A layout of the fixed vertex pipeline: the weights and the slots' numbers in its two colours, four coordinates.
    return RenderService ? RenderService->CreateVertexBuffer(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE |
                                                                 D3DFVF_SPECULAR | D3DFVF_TEX4 | D3DFVF_TEXTUREFORMAT2,
                                                             size, D3DUSAGE_WRITEONLY)
                         : INVALID_BUFFER_ID;
}

void *GEOM_SERVICE_R::LockVertexBuffer(GEOS::ID vb)
{
    if (vb == INVALID_BUFFER_ID)
        return nullptr;
    if (RenderService == nullptr)
        return nullptr;
    if (vb >= SHIFT_VALUE)
        return avb[vb - SHIFT_VALUE].buff;
    return RenderService->LockVertexBuffer(vb);
}

const void *GEOM_SERVICE_R::ReadVertexBuffer(GEOS::ID vb)
{
    if (vb == INVALID_BUFFER_ID || RenderService == nullptr)
        return nullptr;
    if (vb >= SHIFT_VALUE)
        return avb[vb - SHIFT_VALUE].buff;
    return RenderService->LockVertexBuffer(vb, D3DLOCK_READONLY);
}

const void *GEOM_SERVICE_R::ReadIndexBuffer(GEOS::ID ib)
{
    if (ib == INVALID_BUFFER_ID || RenderService == nullptr)
        return nullptr;
    return RenderService->LockIndexBuffer(ib, D3DLOCK_READONLY);
}

void GEOM_SERVICE_R::UnlockVertexBuffer(GEOS::ID vb)
{
    if (vb == INVALID_BUFFER_ID)
        return;
    if (RenderService && vb < SHIFT_VALUE)
        RenderService->UnLockVertexBuffer(vb);
}

void GEOM_SERVICE_R::ReleaseVertexBuffer(GEOS::ID vb)
{
    if (vb == INVALID_BUFFER_ID)
        return;
    if (vb >= SHIFT_VALUE)
    {
        auto& source = avb[vb - SHIFT_VALUE];
        // Invalidate every model's dependent stream before source bytes can be
        // freed/reused, including direct NODE replacement and descriptor copies.
        if (source.lifetime) source.lifetime->invalidate();
        source.lifetime.reset();
        delete[] static_cast<char*>(source.buff);
        source.buff = nullptr;
        source.nvertices = 0;
    }
    else if (RenderService)
        RenderService->ReleaseVertexBuffer(vb);
}

GEOS::ID GEOM_SERVICE_R::CreateIndexBuffer(int32_t size, bool progress)
{
    if (RenderService && progress)
        RenderService->ProgressView();
    if (size == 0)
        return INVALID_BUFFER_ID;
    if (RenderService)
        return RenderService->CreateIndexBuffer(size);
    return INVALID_BUFFER_ID;
}

void *GEOM_SERVICE_R::LockIndexBuffer(GEOS::ID ib)
{
    if (ib == INVALID_BUFFER_ID)
        return nullptr;
    if (RenderService)
        return RenderService->LockIndexBuffer(ib);
    return nullptr;
}

void GEOM_SERVICE_R::UnlockIndexBuffer(GEOS::ID ib)
{
    if (ib == INVALID_BUFFER_ID)
        return;
    if (RenderService)
        RenderService->UnLockIndexBuffer(ib);
}

void GEOM_SERVICE_R::ReleaseIndexBuffer(GEOS::ID ib)
{
    if (ib == INVALID_BUFFER_ID)
        return;
    if (RenderService)
        RenderService->ReleaseIndexBuffer(ib);
}

void GEOM_SERVICE_R::SetIndexBuffer(GEOS::ID ibuff)
{
    CurentIndexBuffer = ibuff;
}

void GEOM_SERVICE_R::SetVertexBuffer(int32_t vsize, GEOS::ID vbuff)
{
    CurentVertexBuffer = vbuff;
    CurentVertexBufferSize = vsize;
}

void GEOM_SERVICE_R::DrawIndexedPrimitive(int32_t minv, int32_t numv, int32_t vrtsize, int32_t startidx, int32_t numtrg)
{
    if (!RenderService)
        return;

    if (bCaustic)
    {
        glm::mat4 mWorld, mView, mProjection;
        RenderService->GetTransform(D3DTS_WORLD, storm::math::d3dMatrix(mWorld));
        RenderService->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(mProjection));
        RenderService->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(mView));

        auto mWVP = mProjection * (mView * mWorld);

        mWVP = glm::transpose(mWVP);

        // constants
        // 0 - World * View * Projection
        // 4 - World

        RenderService->SetVertexShaderConstantF(0, storm::math::data(mWVP), 4);
        RenderService->SetVertexShaderConstantF(4, storm::math::data(mWorld), 4);

        RenderService->SetVertexDeclaration(vertexDecl_);

    }

    // draw animation
    if (transform_func != nullptr)
    {
        auto *cavb = &avb[CurentVertexBuffer - SHIFT_VALUE];

        const auto transformed = transform_func(transform_context,cavb->buff,cavb->lifetime,minv,numv,cavb->nvertices,!bCaustic);
        if (!transformed) return;
        if (!bCaustic)
            RenderService->DrawBuffer(transformed.value,sizeof(GEOS::AVERTEX0),CurentIndexBuffer,minv,numv,startidx,numtrg,technique);
        else
            RenderService->DrawIndexedPrimitiveNoVShader(D3DPT_TRIANGLELIST,transformed.value,cavb->stride,
                CurentIndexBuffer,minv,numv,startidx,numtrg,"caustic");
        return;
    }
    if (CurentIndexBuffer != INVALID_BUFFER_ID)
    {
        if (!bCaustic)
            RenderService->DrawBuffer(CurentVertexBuffer, vrtsize, CurentIndexBuffer, minv, numv, startidx, numtrg,
                                      technique);
        else
            RenderService->DrawIndexedPrimitiveNoVShader(D3DPT_TRIANGLELIST, CurentVertexBuffer, vrtsize,
                                                         CurentIndexBuffer, minv, numv, startidx, numtrg, "caustic");
    }

}

GEOS::ID GEOM_SERVICE_R::CreateLight(const GEOS::LIGHT)
{
    if (!RenderService)
        return INVALID_LIGHT_ID;
    return INVALID_LIGHT_ID;
}

void GEOM_SERVICE_R::ActivateLight(GEOS::ID n)
{
}
