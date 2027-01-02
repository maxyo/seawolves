/******************************************************************************
File:  geom_static.cpp

Author:   Nick Chirkov
Copyright (C) 2000, 2001 Nick Chirkov

Comments:
Import library main file
******************************************************************************/
#include "geom.h"
#include "open_edges.hpp"
#include "geom_texture_names.hpp"
#include "texture_preset.hpp"
#include <storm/config.hpp>
#include <storm/render/effects.hpp>
#include <storm/render/effects_halo.hpp>
#include <storm/render/far_lod.hpp>
#include <storm/render/shadow_casters.hpp>
#include <storm/scene_data/scene_data.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fmt/format.h>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <spdlog/spdlog.h>
#include <string>
#include <vector>

#include "../../util/include/string_compare.hpp"

namespace
{
// Each problem of a vertex colour (.col) file is logged once per file: models are loaded again for every
// location visit.
bool firstReport(const std::string &key)
{
    static std::mutex mutex;
    static std::set<std::string> reported;
    std::lock_guard lock(mutex);
    return reported.insert(key).second;
}

std::vector<uint32_t> getColData(GEOM_SERVICE &srv, const std::string_view &file_name, bool &missing)
{
    std::vector<uint32_t> result;

    auto ltfl = srv.OpenFile(file_name.data());
    if (ltfl.size() >= sizeof(uint32_t))
    {
        result.resize(ltfl.size() / sizeof(uint32_t));
        srv.ReadFile(ltfl, result.data(), static_cast<int32_t>(result.size() * sizeof(uint32_t)));
    }
    missing = !ltfl.is_open();
    srv.CloseFile(ltfl);

    return result;
}

// The bones and weights of a file's animated vertex as GEOS::AVERTEX0 holds them: a 1.05 vertex's two bones are the
// first two (the second's weight is 1 - the first's, as the skinning blended them), the others weigh 0 and repeat the
// first bone; a 1.06 vertex's four bones are kept as they are.
void AnimatedBones(const RDF_AVERTEX0 &in, GEOS::AVERTEX0 &out)
{
    out.weight[0] = in.weight;
    out.weight[1] = 1.0f - in.weight;
    out.weight[2] = 0.0f;
    const uint32_t first = in.boneid & 0xFFu;
    out.boneid = first | (in.boneid & 0xFF00u) | first << 16 | first << 24;
}

void AnimatedBones(const RDF_AVERTEX4 &in, GEOS::AVERTEX0 &out)
{
    std::copy(std::begin(in.weight), std::end(in.weight), std::begin(out.weight));
    out.boneid = in.bones;
}

template <typename FileVertex> void ReadAnimatedVertices(GEOM_SERVICE &srv, GEOM_FILE &file, int32_t count, uint8_t *to)
{
    std::vector<FileVertex> file_vertices(static_cast<size_t>(count));
    srv.ReadFile(file, file_vertices.data(), int32_t(file_vertices.size() * sizeof(FileVertex)));
    auto *out = reinterpret_cast<GEOS::AVERTEX0 *>(to);
    for (size_t i = 0; i < file_vertices.size(); ++i)
    {
        const FileVertex &in = file_vertices[i];
        out[i] = {};
        out[i].pos = {in.pos.x, in.pos.y, in.pos.z};
        AnimatedBones(in, out[i]);
        out[i].nrm = {in.norm.x, in.norm.y, in.norm.z};
        out[i].color = in.color;
        out[i].tu0 = in.tu0;
        out[i].tv0 = in.tv0;
    }
}
} // namespace

// create geometry func
GEOS *CreateGeometry(const char *fname, const char *lightname, GEOM_SERVICE &srv, int32_t flags)
{
    return new GEOM(fname, lightname, srv, flags);
}

// geometry constructor does all init
GEOM::GEOM(const char *fname, const char *lightname, GEOM_SERVICE &_srv, int32_t flags)
    : srv(_srv), labels_only_((flags & LOAD_LABELS_ONLY) != 0)
{
    std::vector<uint32_t> colData;
    bool colMissing = false;
    if (lightname != nullptr)
    {
        colData = getColData(srv, lightname, colMissing);
    }

    auto file = srv.OpenFile(fname);
    // read header
    srv.ReadFile(file, &rhead, sizeof(RDF_HEAD));
    if (!RdfVersionSupported(rhead.version))
    {
        const auto *v = reinterpret_cast<const char *>(&rhead.version);
        throw std::runtime_error(
            fmt::format("model format version {:?}: only 1.05 and 1.06 are read", std::string{v[3], v[2], v[1], v[0]}));
    }

    // read names
    globname = static_cast<char *>(srv.malloc(rhead.name_size));
    srv.ReadFile(file, globname, rhead.name_size);

    names = static_cast<int32_t *>(srv.malloc(rhead.names * sizeof(int32_t)));
    srv.ReadFile(file, names, rhead.names * sizeof(int32_t));

    // load textures
    tname = static_cast<int32_t *>(srv.malloc(rhead.ntextures * sizeof(int32_t)));
    tlookup = static_cast<int32_t *>(srv.malloc(rhead.ntextures * sizeof(int32_t)));
    srv.ReadFile(file, tname, rhead.ntextures * sizeof(int32_t));

    // read materials
    auto *rmat = static_cast<RDF_MATERIAL *>(srv.malloc(sizeof(RDF_MATERIAL) * rhead.nmaterials));
    srv.ReadFile(file, rmat, sizeof(RDF_MATERIAL) * rhead.nmaterials);
    material = static_cast<MATERIAL *>(srv.malloc(sizeof(MATERIAL) * rhead.nmaterials));

    // read lights
    auto *rlig = static_cast<RDF_LIGHT *>(srv.malloc(sizeof(RDF_LIGHT) * rhead.nlights));
    srv.ReadFile(file, rlig, sizeof(RDF_LIGHT) * rhead.nlights);
    light = static_cast<LIGHT *>(srv.malloc(sizeof(LIGHT) * rhead.nlights));
    for (int32_t l = 0; l < rhead.nlights; l++)
    {
        light[l].flags = rlig[l].flags;
        light[l].type = static_cast<LIGHT_TYPE>(rlig[l].type);
        light[l].name = &globname[rlig[l].name];
        light[l].r = rlig[l].r;
        light[l].g = rlig[l].g;
        light[l].b = rlig[l].b;
        light[l].range = rlig[l].range;
        light[l].pos.x = rlig[l].pos.x;
        light[l].pos.y = rlig[l].pos.y;
        light[l].pos.z = rlig[l].pos.z;
        light[l].atten[0] = rlig[l].atten[0];
        light[l].atten[1] = rlig[l].atten[1];
        light[l].atten[2] = rlig[l].atten[2];
        light[l].inner = rlig[l].inner;
        light[l].outer = rlig[l].outer;
        light[l].falloff = rlig[l].falloff;
        light[l].dir.x = rlig[l].dir.x;
        light[l].dir.y = rlig[l].dir.y;
        light[l].dir.z = rlig[l].dir.z;
        light[l].id = srv.CreateLight(light[l]);
        srv.ActivateLight(light[l].id);
    }
    srv.free(rlig);

    // read labels
    auto *lab = static_cast<RDF_LABEL *>(srv.malloc(sizeof(RDF_LABEL) * rhead.nlabels));
    srv.ReadFile(file, lab, sizeof(RDF_LABEL) * rhead.nlabels);
    label = static_cast<LABEL *>(srv.malloc(sizeof(LABEL) * rhead.nlabels));
    for (int32_t lb = 0; lb < rhead.nlabels; lb++)
    {
        label[lb].flags = lab[lb].flags;
        label[lb].name = &globname[lab[lb].name];
        label[lb].group_name = &globname[lab[lb].group_name];
        memcpy(&label[lb].m[0][0], &lab[lb].m[0][0], sizeof(lab[lb].m));
        memcpy(&label[lb].bones[0], &lab[lb].bones[0], sizeof(lab[lb].bones));
        memcpy(&label[lb].weight[0], &lab[lb].weight[0], sizeof(lab[lb].weight));
    }
    srv.free(lab);

    // read objects
    auto *obj = static_cast<RDF_OBJECT *>(srv.malloc(sizeof(RDF_OBJECT) * rhead.nobjects));
    atriangles = static_cast<int32_t *>(srv.malloc(sizeof(int32_t) * rhead.nobjects));
    srv.ReadFile(file, obj, sizeof(RDF_OBJECT) * rhead.nobjects);
    object = static_cast<OBJECT *>(srv.malloc(sizeof(OBJECT) * rhead.nobjects));
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        object[o].flags = obj[o].flags;
        object[o].center.x = obj[o].center.x;
        object[o].center.y = obj[o].center.y;
        object[o].center.z = obj[o].center.z;
        object[o].radius = obj[o].radius;
        object[o].material = obj[o].material;
        object[o].ntriangles = obj[o].ntriangles;
        object[o].striangle = obj[o].striangle;
        object[o].name = &globname[obj[o].name];
        object[o].group_name = &globname[obj[o].group_name];
        object[o].vertex_buff = obj[o].vertex_buff;
        object[o].start_vertex = obj[o].svertex;
        object[o].num_vertices = obj[o].nvertices;
        atriangles[o] = obj[o].atriangles;
    }
    srv.free(obj);
    {
        std::vector<std::string_view> object_names;
        for (int32_t o = 0; o < rhead.nobjects; o++)
            object_names.emplace_back(object[o].name);
        mesh_lods_ = storm::geometry::FindMeshLods(object_names);
    }

    StartPainting(fname);
    drawn_as_.assign(size_t(rhead.nobjects), nullptr);
    if (srv.ModelMaterials())
        for (int32_t o = 0; o < rhead.nobjects; o++)
            if (const RDF_MATERIAL &named = rmat[object[o].material]; named.texture_type[0] == TEXTURE_BASE &&
                                                                      named.texture[0] >= 0 &&
                                                                      named.texture[0] < rhead.ntextures)
                drawn_as_[size_t(o)] =
                    srv.PlaceholderDrawnAs(fname, object[o].name, &globname[tname[named.texture[0]]]);

    // read triangles; the device buffers are made once the open edges are closed
    std::vector<uint16_t> triangles(3 * size_t(rhead.ntriangles));
    srv.ReadFile(file, triangles.data(), triangles.size() * sizeof(uint16_t));
    // By the objects, not by the header's count: a file may hold triangles that none of its objects draws.
    const bool draws = std::any_of(&object[0], &object[0] + rhead.nobjects,
                                   [](const OBJECT &drawn) { return drawn.ntriangles > 0; });
    bool lods = !labels_only_ && storm::render::far_lod::pixels > 0.f &&
                GeomFarLod::Wanted(fname, rhead.radius, false) && draws;

    auto nvertices = 0;
    // read vertex buffers
    auto *rvb = static_cast<RDF_VERTEXBUFF *>(srv.malloc(rhead.nvrtbuffs * sizeof(RDF_VERTEXBUFF)));
    srv.ReadFile(file, rvb, rhead.nvrtbuffs * sizeof(RDF_VERTEXBUFF));
    vbuff = static_cast<VERTEX_BUFFER *>(srv.malloc(rhead.nvrtbuffs * sizeof(VERTEX_BUFFER)));
    int32_t v;
    // The bytes of each buffer in the file: animated vertices (1.05 two-bone, 1.06 four-bone) take another size in
    // memory (GEOS::AVERTEX0).
    std::vector<int32_t> file_strides(size_t(rhead.nvrtbuffs));
    for (v = 0; v < rhead.nvrtbuffs; v++)
    {
        vbuff[v].type = rvb[v].type;
        vbuff[v].stride = rvb[v].type & 4 ? int32_t(sizeof(GEOS::AVERTEX0))
                                          : int32_t(sizeof(RDF_VERTEX0)) + (rvb[v].type & 3) * 8;
        file_strides[v] = RdfVertexStride(rhead.version, rvb[v].type);
        vbuff[v].nverts = rvb[v].size / file_strides[v];
        vbuff[v].size = vbuff[v].nverts * vbuff[v].stride;
        if (rvb[v].size % file_strides[v] != 0)
            throw std::runtime_error(fmt::format("{}: vertex buffer {} of {} bytes is not a whole number of {}-byte "
                                                 "vertices",
                                                 fname, v, rvb[v].size, file_strides[v]));
        nvertices += vbuff[v].nverts;
    }
    srv.free(rvb);
    bool animated = false;
    for (v = 0; v < rhead.nvrtbuffs; v++)
        animated = animated || (vbuff[v].type & 4) != 0;
    lods = lods && !animated;
    // The game has no baked lighting of this model for this light set (weather): the model's own vertex colours are
    // drawn, as in the original engine. Reported for models with vertices (locator models have none).
    if (colMissing && nvertices > 0)
    {
        // Baked for noon (every baked model of the game is) but not for this light set: the bake has a hole here.
        std::string noon = lightname;
        if (const size_t set = noon.rfind('_'); set != std::string::npos)
        {
            noon.replace(set, std::string::npos, "_day12.col");
            auto probe = srv.OpenFile(noon.c_str());
            lostBakedLight_ = probe.is_open();
            srv.CloseFile(probe);
        }
        if (firstReport(lightname))
            spdlog::warn("geometry: no vertex colour file {} for {}: {}", lightname, fname,
                         lostBakedLight_ ? "the game baked this model for other light sets, not for this one"
                                         : "the model's own vertex colours are used");
    }
    // A vertex colour file baked for another version of the model (another vertex count) cannot be matched to these
    // vertices: as in the original engine it is not applied, and the model keeps its own colours. Reported.
    if (!colData.empty() && colData.size() != nvertices && firstReport(std::string(lightname)))
        spdlog::error("geometry: {} has {} vertices but its vertex colour file {} has {} entries: not applied, the "
                      "model's own vertex colours are used",
                      fname, nvertices, lightname, colData.size());
    // read vertices; each object's lowest and highest vertex y (GuessSway)
    std::vector<glm::vec2> heights(size_t(rhead.nobjects), glm::vec2(FLT_MAX, -FLT_MAX));
    auto itColData = colData.begin();
    std::vector<std::vector<uint8_t>> vertices(size_t(rhead.nvrtbuffs));
    for (v = 0; v < rhead.nvrtbuffs; v++)
    {
        vertices[v].resize(size_t(vbuff[v].size));
        auto *vrt = reinterpret_cast<RDF_VERTEX0 *>(vertices[v].data());
        if (!(vbuff[v].type & 4))
            srv.ReadFile(file, vrt, vbuff[v].size);
        else if (file_strides[v] == int32_t(sizeof(RDF_AVERTEX4)))
            ReadAnimatedVertices<RDF_AVERTEX4>(srv, file, vbuff[v].nverts, vertices[v].data());
        else
            ReadAnimatedVertices<RDF_AVERTEX0>(srv, file, vbuff[v].nverts, vertices[v].data());
        PaintObjects(fname, v, triangles, vertices[v]);
        // A vertex's colour: animated vertices keep it further on.
        const size_t colour_at = vbuff[v].type & 4 ? offsetof(GEOS::AVERTEX0, color) : offsetof(RDF_VERTEX0, color);
        const auto colour_of = [&](int32_t vr) { return vertices[v].data() + size_t(vbuff[v].stride) * vr + colour_at; };
        if (colData.size() == nvertices)
            for (int32_t vr = 0; vr < vbuff[v].nverts; vr++)
            {
                std::memcpy(colour_of(vr), &*itColData, sizeof(uint32_t));
                ++itColData;
            }
        // The game marks the surfaces that give light (lantern glass, braziers, flames) with a self illumination,
        // but its light sets bake them by the light that falls on them: a lit lantern's glass faces away from its
        // flame and is baked dark. A baked vertex of such a material is at least its self illumination (1: the
        // texture as painted, 0x80 on the bake's modulate-twice scale).
        if (colData.size() == size_t(nvertices))
            for (int32_t o = 0; o < rhead.nobjects; o++)
            {
                const int32_t m = object[o].material;
                if (object[o].vertex_buff != v || m < 0 || m >= rhead.nmaterials || !(rmat[m].selfIllum > 0.f))
                    continue;
                const uint32_t floor = uint32_t(std::lround(std::min(rmat[m].selfIllum, 1.f) * 128.f));
                for (int32_t vr = object[o].start_vertex;
                     vr < object[o].start_vertex + object[o].num_vertices && vr < vbuff[v].nverts; vr++)
                {
                    uint32_t colour;
                    std::memcpy(&colour, colour_of(vr), sizeof(colour));
                    for (const int shift : {0, 8, 16})
                        if (((colour >> shift) & 0xFFu) < floor)
                            colour = (colour & ~(0xFFu << shift)) | (floor << shift);
                    std::memcpy(colour_of(vr), &colour, sizeof(colour));
                }
            }
        WhitenPainted(v, vertices[v]);
        for (int32_t o = 0; o < rhead.nobjects; o++)
            if (object[o].vertex_buff == v)
                for (int32_t vr = object[o].start_vertex;
                     vr < object[o].start_vertex + object[o].num_vertices && vr < vbuff[v].nverts; vr++)
                {
                    const float y = reinterpret_cast<const RDF_VERTEX0 *>(reinterpret_cast<const uint8_t *>(vrt) +
                                                                          size_t(vbuff[v].stride) * vr)
                                        ->pos.y;
                    heights[o] = {std::min(heights[o].x, y), std::max(heights[o].y, y)};
                }
    }
    // read BSP
    if (rhead.flags & FLAGS_BSP_PRESENT)
    {
        RDF_BSPHEAD bhead;
        srv.ReadFile(file, &bhead, sizeof(RDF_BSPHEAD));

        sroot = std::vector<BSP_NODE>(bhead.nnodes);
        srv.ReadFile(file, sroot.data(), sroot.size() * sizeof(BSP_NODE));

        vrt = std::vector<glm::vec3>(bhead.nvertices);
        srv.ReadFile(file, vrt.data(), vrt.size() * sizeof(RDF_BSPVERTEX));

        btrg = std::vector<RDF_BSPTRIANGLE>(bhead.ntriangles);
        srv.ReadFile(file, btrg.data(), btrg.size() * sizeof(RDF_BSPTRIANGLE));

        if constexpr (storm::kValidateCollisionData)  {
            const bool valid = std::all_of(std::begin(btrg), std::end(btrg), [this](const auto &triangle) {
                return triangle.getIndex(0) < vrt.size() && triangle.getIndex(1) < vrt.size() &&
                       triangle.getIndex(2) < vrt.size();
            });
            if (!valid)
            {
                throw std::runtime_error(fmt::format("Detected invalid collision data while loading file '{}'", fname));
            }
        }
    }

    srv.CloseFile(file);

    if (labels_only_)
        for (v = 0; v < rhead.nvrtbuffs; v++)
            vbuff[v].dev_buff = -1;
    else
    {
        if (!animated && storm::geometry::open_edges::Wanted(GeomFarLod::ModelPath(fname)))
            CloseOpenEdges(fname, triangles, vertices);
        MakeDeviceBuffers(fname, triangles, vertices);
    }

    if (lods)
    {
        try
        {
            // The LODs take the loaded data, which the model no longer needs: the vertices packed in place to
            // position and normal (24 bytes) and uv0 at 28 (GeomFarLod::kSourceStride; the colour between is unused).
            GeomFarLod::Source lod_source;
            lod_source.name = fname;
            lod_source.triangles = std::move(triangles);
            for (v = 0; v < rhead.nvrtbuffs; v++)
            {
                auto &packed = lod_source.buffers.emplace_back(std::move(vertices[v]));
                const size_t stride = size_t(vbuff[v].stride);
                for (size_t vr = 0; vr < size_t(vbuff[v].nverts); vr++)
                {
                    uint8_t *to = packed.data() + vr * GeomFarLod::kSourceStride;
                    const uint8_t *from = packed.data() + vr * stride;
                    std::memmove(to, from, 24);
                    std::memmove(to + 28, from + 28, 8);
                }
                packed.resize(size_t(vbuff[v].nverts) * GeomFarLod::kSourceStride);
                lod_source.strides.push_back(GeomFarLod::kSourceStride);
            }
            lod_source.objects.resize(rhead.nobjects);
            for (int32_t o = 0; o < rhead.nobjects; o++)
                lod_source.objects[o] = {static_cast<uint32_t>(object[o].vertex_buff), static_cast<uint32_t>(object[o].start_vertex),
                                         static_cast<uint32_t>(object[o].num_vertices), static_cast<uint32_t>(object[o].striangle),
                                         static_cast<uint32_t>(object[o].ntriangles)};
            std::vector<uint32_t> vertex_counts;
            for (const auto &buffer : lod_source.buffers)
                vertex_counts.push_back(static_cast<uint32_t>(buffer.size() / lod_source.strides[vertex_counts.size()]));
            if (const auto problem = storm::geometry::far_lod::CheckMeshLayout(lod_source.objects, vertex_counts,
                                                                               lod_source.triangles))
                spdlog::error("far LOD: {} gets none: {}", fname, *problem);
            else
                far_lod_ = std::make_unique<GeomFarLod>(std::move(lod_source), srv);
        }
        catch (const std::exception &error)
        {
            spdlog::error("far LOD: preparing {} failed ({}): it is drawn whole", fname, error.what());
        }
    }

    std::vector<bool> referenced(rhead.ntextures, false);
    for (int32_t m = 0; m < rhead.nmaterials; m++)
        for (int32_t tl = 0; tl < 4; tl++)
            if (rmat[m].texture_type[tl] != TEXTURE_NONE && rmat[m].texture[tl] >= 0 &&
                rmat[m].texture[tl] < rhead.ntextures)
                referenced[rmat[m].texture[tl]] = true;
    std::vector<std::string_view> slot_names;
    for (int32_t t = 0; t < rhead.ntextures; t++)
        slot_names.emplace_back(&globname[tname[t]]);
    const std::vector<int32_t> load = storm::geometry::TextureSlotsToLoad(slot_names, referenced);
    // A base texture on the first stage (the surface's colour, GEOM_SERVICE_R::SetMaterial) that cannot be created
    // draws the missing-texture stand-in instead of the unbound-texture fallback's black hole. The other stages keep
    // -1: a detail or light map stage that samples nothing adds nothing or darkens as before, and the lightmap
    // (shadow.tga) is the location's to report.
    std::vector<bool> base(rhead.ntextures, false);
    for (int32_t m = 0; m < rhead.nmaterials; m++)
        if (rmat[m].texture_type[0] == TEXTURE_BASE && rmat[m].texture[0] >= 0 && rmat[m].texture[0] < rhead.ntextures)
            base[rmat[m].texture[0]] = true;
    std::vector<bool> stand_in(rhead.ntextures, false); // base textures that draw the missing-texture stand-in
    for (int32_t t = 0; t < rhead.ntextures; t++)
    {
        tlookup[t] = -1;
        if (load[t] < 0)
            continue;
        const char *name = &globname[tname[load[t]]];
        tlookup[t] = srv.CreateTexture(name, fname);
        const bool lightmap = storm::iEquals(name, "shadow.tga");
        if (tlookup[t] < 0 && base[t] && !lightmap)
        {
            tlookup[t] = srv.MissingTexture(); // released with the others (~GEOM)
            stand_in[t] = true;
        }
        if (const std::string file = lightmap ? srv.TextureFile(name) : std::string(); !file.empty())
        {
            lightmap_file_ = "resource\\textures\\" + file + ".tx";
            lightmap_id_ = tlookup[t]; // -1 when it cannot be created: the location says so
        }
    }
    std::vector<bool> plants(size_t(rhead.nmaterials)); // a material with a plant's texture (GuessSway)
    std::vector<bool> bare(size_t(rhead.nmaterials));   // one without a colour texture of its own (LoadSurfaces)
    for (int32_t m = 0; m < rhead.nmaterials; m++)
    {
        material[m].group_name = &globname[rmat[m].group_name];
        material[m].name = &globname[rmat[m].name];
        material[m].diffuse = rmat[m].diffuse;
        material[m].specular = rmat[m].specular;
        material[m].gloss = rmat[m].gloss;
        material[m].selfIllum = rmat[m].selfIllum;

        const int32_t base = rmat[m].texture_type[0] == TEXTURE_BASE ? rmat[m].texture[0] : -1;
        bare[size_t(m)] = base < 0 || base >= rhead.ntextures || stand_in[size_t(base)] ||
                          storm::geometry::TextureBaseName(&globname[tname[base]]) == "checker";

        // relink textures
        for (int32_t tl = 0; tl < 4; tl++)
        {
            material[m].texture_type[tl] = static_cast<TEXTURE_TYPE>(rmat[m].texture_type[tl]);
            if (rmat[m].texture_type[tl] != TEXTURE_NONE)
            {
                material[m].texture[tl] = tlookup[rmat[m].texture[tl]];
                plants[size_t(m)] = plants[size_t(m)] ||
                                    storm::geometry::VegetationTexture(&globname[tname[rmat[m].texture[tl]]]);
            }
            else
                material[m].texture[tl] = -1;
        }
    }
    // A coarser level of a LOD chain whose own base texture the game does not ship, or is the modelling tool's test
    // pattern ("checker.tga", ShipLantern_06 levels 1-3), draws with its finest level's material: the same surface.
    // Caribbean Legend's Jrock_01..04 levels 1-4 name the albedo the rock was authored with
    // ("tixecdmfa_4K_Albedo.jpg"), their level 0 the shipped Location\\Jrock_04.dds.
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        const int32_t chain = mesh_lods_.chain[o];
        if (chain < 0 || mesh_lods_.level[o] == 0)
            continue;
        const RDF_MATERIAL &own = rmat[object[o].material];
        const int32_t finest = object[mesh_lods_.measured[size_t(chain)]].material;
        if (own.texture_type[0] == TEXTURE_BASE && own.texture[0] >= 0 && own.texture[0] < rhead.ntextures &&
            (stand_in[own.texture[0]] ||
             storm::geometry::TextureBaseName(&globname[tname[own.texture[0]]]) == "checker") &&
            finest != object[o].material)
        {
            spdlog::warn("textures: {} level {} of {} draws with level 0's material: its texture {} is a stand-in",
                         object[o].name, mesh_lods_.level[o], fname, &globname[tname[own.texture[0]]]);
            object[o].material = finest;
        }
    }
    LoadSurfaces(fname, bare);
    srv.free(rmat);
    for (size_t o = 0; o < painted_.size(); ++o)
    {
        painted_[o].surface = nullptr; // the painting's
        if (!painted_[o].parts.empty())
            surface_[o].painted = painted_[o].ground;
    }
    painting_ = nullptr;
    if (!srv.ModelMaterials())
        GuessSway(heights, plants);
    if (HasMeshLods())
    {
        lod_profile_ = srv.MeshLodProfile(lod_profile_name_.empty() ? "Default" : lod_profile_name_);
        lod_chosen_.assign(mesh_lods_.measured.size(), {});
        for (auto &passes : lod_chosen_)
            passes.fill(-1);
        lod_drawn_.assign(mesh_lods_.measured.size(), 0);
        lod_fade_.assign(mesh_lods_.measured.size(), {});
        lod_progress_.assign(mesh_lods_.measured.size(), 1.0f);
    }
}

// A game without wind marks: an object whose textures are a plant's bends by its height (with the renderer's guess
// switched on). The objects of a location model hold many plants, so the lowest point is the whole object's.
void GEOM::GuessSway(const std::vector<glm::vec2> &heights, const std::vector<bool> &plants)
{
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        const glm::vec2 h = heights[size_t(o)];
        if (object[o].material < 0 || !plants[size_t(object[o].material)] || h.y <= h.x)
            continue;
        if (sway_.empty())
            sway_.resize(size_t(rhead.nobjects));
        sway_[size_t(o)] = storm::render::EffectsSway{
            .kind = storm::render::EffectsSway::Kind::Height, .base = h.x, .height = h.y - h.x};
    }
}

// A game whose models draw with their own materials: every object takes its entry of the material file beside the
// model, the default one where the file names none (or there is no file). Keys the material programs do not draw are
// named once a session.
void GEOM::LoadSurfaces(const char *fname, const std::vector<bool> &bare)
{
    if (!srv.ModelMaterials())
        return;
    namespace scene = storm::scene_data;
    scene::Report report;
    scene::ModelSidecar file = srv.ReadMaterials(fname, report);
    lod_profile_name_ = file.lod_profile;
    material_file_ = fname;
    texture_presets_ = file.texture_presets;
    decor_paint_atlas_ = file.decor_paint_atlas;
    for (const std::string &error : report.errors)
        spdlog::error("materials: {}: {}", fname, error);
    if (!labels_only_)
        MakeTextSlots(std::move(file.text_locators));
    static std::set<std::string> reported;
    const auto undrawn = [&](const std::string &key) {
        if (reported.insert(key).second)
            spdlog::warn("materials: {} is not drawn (first in {})", key, fname);
    };
    for (const std::string &path : report.unknown_keys)
        undrawn(path.substr(path.rfind('.') + 1));
    std::map<std::string, ID> made; // by name: objects share maps
    const auto texture = [&](const std::string &path, bool map) {
        if (path.empty())
            return ID(-1);
        const std::optional<std::string> name = scene::MaterialTextureName(path);
        if (!name)
        {
            spdlog::error("materials: {} names {}, which is not under resource\\textures", fname, path);
            return ID(-1);
        }
        const auto [entry, fresh] = made.try_emplace(*name, -1);
        if (fresh && (entry->second = srv.CreateMaterialTexture(name->c_str(), map, fname)) >= 0)
            surface_textures_.push_back(entry->second);
        return entry->second;
    };
    // The flow of a strip of running water: 0 where its vertices carry it, else the plain strip's; nullopt: no such strip.
    const auto running_water = [&](const OBJECT &strip) -> std::optional<float> {
        const VERTEX_BUFFER &buffer = vbuff[strip.vertex_buff];
        if ((buffer.type & 7) > 1 || strip.num_vertices <= 0) // skinned, or a layout without a strip's numbers
            return std::nullopt;
        const auto *data = static_cast<const uint8_t *>(srv.ReadVertexBuffer(buffer.dev_buff));
        if (!data)
            throw std::runtime_error(fmt::format("materials: {}: the vertices cannot be read", fname));
        const uint8_t *const first = data + size_t(buffer.stride) * strip.start_vertex;
        std::optional<float> flow;
        if ((buffer.type & 7) == 1 && scene::RunningWaterStrip(reinterpret_cast<const RDF_VERTEX1 *>(first)->tu1))
            flow = 0.0f;
        else if (bare[size_t(strip.material)])
        {
            std::vector<std::array<float, 2>> course; // v and the height
            course.reserve(size_t(strip.num_vertices));
            for (int32_t v = 0; v < strip.num_vertices; ++v)
            {
                const auto &vertex = *reinterpret_cast<const RDF_VERTEX0 *>(first + size_t(buffer.stride) * v);
                course.push_back({vertex.tv0, vertex.pos.y});
            }
            flow = scene::PlainStripFlow(course);
        }
        srv.UnlockVertexBuffer(buffer.dev_buff);
        return flow;
    };
    surface_.resize(rhead.nobjects);
    std::string placeholders; // the objects whose placeholder another texture is drawn in place of
    // Caribbean Legend's location geometry: a model whose path lies under a "locations" folder.
    std::string path = fname;
    std::transform(path.begin(), path.end(), path.begin(),
                   [](char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    const bool location_geometry = path.find("\\locations\\") != std::string::npos;
    std::vector<glm::vec3> lights; // the model's own, for the glow of a lamp without an emission map
    for (int32_t l = 0; l < rhead.nlabels; ++l)
    {
        if (scene::IsLightGroup(label[l].group_name))
            lights.emplace_back(label[l].m[3][0], label[l].m[3][1], label[l].m[3][2]);
    }
    std::optional<int32_t> lights_part;
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        SURFACE &surface = surface_[o];
        surface.terrain_source = location_geometry; // the default material's
        const MATERIAL &m = material[object[o].material];
        surface.occlusion_uv1 = m.texture_type[1] != TEXTURE_NONE && m.texture[1] >= 0;
        if (const char *drawn_as = drawn_as_[size_t(o)])
        {
            surface.albedo = texture(drawn_as, false); // one the game lacks is an error, and the placeholder stays
            if (surface.albedo >= 0)
                placeholders += (placeholders.empty() ? "" : ", ") + fmt::format("{} {}", object[o].name, drawn_as);
        }
        const auto find = [&](int32_t of) -> const scene::ModelMaterial * {
            const auto found = file.models.find(object[of].name);
            return found == file.models.end() ? nullptr : &found->second;
        };
        if (const scene::ModelMaterial *const written = find(o); written && written->floor)
        {
            floor_.resize(size_t(rhead.nobjects));
            floor_[size_t(o)] = true;
        }
        // A level of detail draws as the object it stands in for unless its entry says otherwise.
        const int32_t chain = mesh_lods_.chain[o];
        const bool level_of_detail = chain >= 0 && mesh_lods_.level[o] > 0;
        const std::optional<scene::ModelMaterial> lod =
            level_of_detail ? scene::LodMaterial(find(mesh_lods_.measured[size_t(chain)]), find(o)) : std::nullopt;
        const scene::ModelMaterial *const own = level_of_detail ? (lod ? &*lod : nullptr) : find(o);
        if (!own)
            continue;
        const scene::ModelMaterial &entry = *own;
        if (entry.seabed)
        {
            seabed_.resize(rhead.nobjects);
            seabed_[o] = true;
        }
        const std::optional<float> strip = entry.animation == "river" ? running_water(object[o]) : std::nullopt;
        for (const std::string &key : scene::UndrawnMaterialKeys(entry, strip.has_value()))
            undrawn(key);
        surface.normal = texture(entry.normal_texture, true);
        surface.rma = texture(entry.rma_texture, true);
        surface.emission = texture(entry.emission_texture, false);
        srv.DeclareEmissionMap(surface.emission);
        if (!entry.albedo_texture.empty())
            surface.albedo = texture(entry.albedo_texture, false);
        surface.packed_normal = entry.packed_normal && surface.normal >= 0;
        if (surface.packed_normal)
            srv.DeclareOcclusionAlpha(surface.albedo >= 0 ? surface.albedo : m.texture[0]);
        surface.albedo_uv = entry.albedo_uv.value_or(surface.albedo_uv);
        surface.roughness = entry.roughness.value_or(1.0f);
        surface.metallic = entry.metallic.value_or(0.0f);
        surface.emission_strength = entry.emission.value_or(0.0f);
        surface.blended = entry.alpha || entry.alpha_ccw;
        surface.shore_wetness = entry.shore_wetness;
        surface.point_shadow = entry.point_shadow;
        surface.characters_wetness = entry.characters_wetness;
        surface.terrain_source = scene::TerrainSource(entry, location_geometry);
        if (entry.terrain_blending)
        {
            // The ground reaches the material programs of plain static objects only (renderer_bgfx README,
            // "Terrain blending"): a layered or skinned one keeps its own foot.
            if (entry.layer_material || (object[o].flags & VERTEX_WEIGHT))
                spdlog::warn("materials: {} {}: terrain blending of a {} material is not drawn", fname,
                             object[o].name, entry.layer_material ? "layered" : "skinned");
            else
            {
                const scene::TerrainBlending &b = *entry.terrain_blending;
                surface.terrain_blending = std::make_shared<const storm::render::EffectsTerrainBlending>(
                    storm::render::EffectsTerrainBlending{b.height, b.strength, b.noise, b.depth, b.preserve_luminance});
            }
        }
        surface.reversed_cull = entry.alpha_ccw; // Caribbean Legend's models_alpha_ccw: the other front-face winding
        if (entry.animation == "plant" || entry.animation == "tent")
        {
            // Caribbean Legend draws its animated objects' leaves and cloth from both sides.
            surface.two_sided = true;
            if (sway_.empty())
                sway_.resize(size_t(rhead.nobjects));
            sway_[size_t(o)] = storm::render::EffectsSway{.kind = entry.animation == "plant"
                                                                      ? storm::render::EffectsSway::Kind::Plant
                                                                      : storm::render::EffectsSway::Kind::Tent};
        }
        if (strip)
        {
            surface.river_flow = *strip;
            surface.river = surface.blended = surface.two_sided = true;
            surface.terrain_source = false; // what stands in it does not blend into it
        }
        // A lamp with an emission map glows by what of it shines (none of it: not at all), one without at its model's lights,
        // or as a point of its own where the game placed it by an offset or the model names no light.
        std::optional<storm::fx::HaloSurface> shining;
        if (entry.fonar && !entry.emission_texture.empty() && !labels_only_ &&
            !srv.MeasureHaloSurface(surface.emission, HaloTriangles(o), shining))
            spdlog::error("materials: {} {}: its emission map cannot be read: drawn without its glow", fname,
                          object[o].name);
        if (entry.fonar && (entry.emission_texture.empty() || shining))
        {
            const scene::Fonar &f = *entry.fonar;
            const auto &c = object[o].center;
            std::vector<glm::vec3> points{{c.x + f.offset[0], c.y + f.offset[1], c.z + f.offset[2]}};
            // Its centre is no flame: a lamp that names no light glows at the place's light it holds, and an object far
            // wider than its glow is several lamps drawn as one (the church's candles): their lights have glows.
            const bool unlit = !shining && lights.empty() && f.offset == std::array<float, 3>{};
            if (shining || (unlit && object[o].radius > 2.0f * f.halo_size))
                points.clear();
            else if (!lights.empty() && f.offset == std::array<float, 3>{})
            {
                // The parts of one lamp share its lights: the first of them has their glow, at every level of detail.
                const int32_t part = level_of_detail ? mesh_lods_.measured[size_t(chain)] : o;
                points = part == lights_part.value_or(part) ? storm::fx::HaloPoints(lights, f.halo_size)
                                                            : std::vector<glm::vec3>{};
                lights_part = lights_part.value_or(part);
            }
            surface.halo = std::make_shared<const storm::render::EffectsHalo>(storm::render::EffectsHalo{
                .points = std::move(points),
                .size = f.halo_size,
                .body = std::min(object[o].radius, f.halo_size),
                .light_within = unlit ? object[o].radius : 0.0f,
                .color = {f.halo_color[0] * f.halo_intensity, f.halo_color[1] * f.halo_intensity,
                          f.halo_color[2] * f.halo_intensity},
                .max_distance = f.max_distance,
                .group = entry.light_group,
                .surface = shining});
        }
        if (entry.layer_material)
            LoadLayers(entry, surface, texture, fname);
        else if (entry.puddle_material)
        {
            surface.puddle_mask = texture(entry.puddle_mask_texture, true);
            surface.puddle_normal = texture(entry.puddle_normal_texture, true);
            if (surface.puddle_mask < 0 || surface.puddle_normal < 0)
            {
                spdlog::error("materials: a puddle of {} lacks its mask or normal map: drawn as its ground", fname);
                surface.puddle_mask = surface.puddle_normal = -1;
            }
            surface.blended |= surface.puddle_mask >= 0; // lies over its ground, nothing of it when dry
        }
    }
    // Seen by nobody where its data is whole: a fault of a material's data or of how it is read here (a painted ground
    // without its painting, a ditch's water without its flow). Left out, as no player sees their colour: x_* and lb, the
    // shells that keep the light out of a room; a triangle or two, what a model that only holds locators is made with;
    // the models *_jump* (where a character may jump, never drawn: Location::LoadJumpPatch) and *_watermask (drawn into
    // the depth alone).
    std::string flat;
    const bool drawn = location_geometry && !labels_only_ && path.find("_jump") == std::string::npos &&
                       path.find("_watermask") == std::string::npos;
    for (int32_t o = 0; drawn && o < rhead.nobjects; ++o)
    {
        const SURFACE &surface = surface_[o];
        const bool painted = size_t(o) < painted_.size() && !painted_[size_t(o)].parts.empty();
        if (bare[size_t(object[o].material)] && surface.albedo < 0 && !surface.river && !painted &&
            surface.puddle_mask < 0 && object[o].ntriangles > 2 && !std::string_view(object[o].name).starts_with("x_") &&
            std::string_view(object[o].name) != "lb")
            flat += (flat.empty() ? "" : ", ") + std::string(object[o].name);
    }
    static std::set<std::string> flat_reported;
    if (!flat.empty() && flat_reported.insert(path).second)
        spdlog::error("materials: {} has objects without a colour texture, drawn in one flat colour: {}", fname, flat);
    static std::set<std::string> repaired;
    if (!placeholders.empty() && repaired.insert(path).second)
        spdlog::warn("materials: known game data defect: {} was left with a placeholder for its colour: drawn as {}",
                     fname, placeholders);
}

std::vector<storm::fx::HaloTriangle> GEOM::HaloTriangles(int32_t o) const
{
    const OBJECT &lamp = object[o];
    const VERTEX_BUFFER &buffer = vbuff[lamp.vertex_buff];
    const auto *triangles = static_cast<const RDF_TRIANGLE *>(srv.ReadIndexBuffer(idx_buff));
    const auto *vertices = static_cast<const uint8_t *>(srv.ReadVertexBuffer(buffer.dev_buff));
    std::vector<storm::fx::HaloTriangle> out;
    if (!triangles || !vertices)
    {
        spdlog::error("geometry: the triangles of {} {} cannot be read", material_file_, lamp.name);
        srv.UnlockIndexBuffer(idx_buff);
        srv.UnlockVertexBuffer(buffer.dev_buff);
        return out;
    }
    const size_t uv_at = buffer.type & 4 ? offsetof(GEOS::AVERTEX0, tu0) : offsetof(RDF_VERTEX0, tu0);
    out.resize(size_t(lamp.ntriangles));
    for (int32_t t = 0; t < lamp.ntriangles; ++t)
        for (size_t c = 0; c < 3; ++c)
        {
            const uint8_t *vertex = vertices + size_t(buffer.stride) * (size_t(lamp.start_vertex) +
                                                                       triangles[lamp.striangle + t].vindex[c]);
            std::memcpy(&out[size_t(t)].corners[c], vertex, sizeof(glm::vec3));
            std::memcpy(&out[size_t(t)].uv[c], vertex + uv_at, sizeof(glm::vec2));
        }
    srv.UnlockIndexBuffer(idx_buff);
    srv.UnlockVertexBuffer(buffer.dev_buff);
    return out;
}

// A preset puts its maps in place of an object's (ApplyTexturePreset); a level of detail takes its base object's unless
// it is named itself.
void GEOM::SetTexturePreset(const std::string &id)
{
    namespace scene = storm::scene_data;
    const auto preset = texture_presets_.find(id);
    if (surface_.empty())
    {
        spdlog::error("materials: {} draws without material files: texture preset '{}' is not drawn", material_file_,
                      id);
        return;
    }
    if (preset == texture_presets_.end())
    {
        spdlog::error("materials: {} has no texture preset '{}': drawn with its default textures", material_file_, id);
        return;
    }
    const auto texture = [&](const std::string &path, bool map) {
        const std::optional<std::string> name = scene::MaterialTextureName(path);
        if (!name)
        {
            spdlog::error("materials: {} preset '{}' names {}, which is not under resource\\textures", material_file_,
                          id, path);
            return ID(-1);
        }
        const ID made = srv.CreateMaterialTexture(name->c_str(), map, material_file_.c_str());
        if (made >= 0)
            surface_textures_.push_back(made);
        return made;
    };
    for (int32_t o = 0; o < rhead.nobjects && o < static_cast<int32_t>(surface_.size()); o++)
    {
        auto entry = preset->second.find(object[o].name);
        const int32_t chain = mesh_lods_.chain[o];
        if (entry == preset->second.end() && chain >= 0 && mesh_lods_.level[o] > 0)
            entry = preset->second.find(object[mesh_lods_.measured[size_t(chain)]].name);
        if (entry == preset->second.end())
            continue;
        if (!storm::geometry::ApplyTexturePreset(entry->second, surface_[o], texture))
            spdlog::error("materials: {} preset '{}' gives {} an ao_texture, but its material has no second texture: "
                          "not drawn",
                          material_file_, id, object[o].name);
    }
}

// A layered material: the mask as one of the model's maps, the layers' files as a set the renderer makes arrays of.
void GEOM::LoadLayers(const storm::scene_data::ModelMaterial &entry, SURFACE &surface,
                      const std::function<ID(const std::string &, bool)> &texture, const char *fname)
{
    namespace scene = storm::scene_data;
    // One of neither mask nor layers is its base by intent (the sand of Trinidad's beaches).
    if (entry.mask_texture.empty() && std::ranges::any_of(entry.layers, [](const scene::LayerTextures &layer) {
            return !layer.albedo.empty() || !layer.normal.empty() || !layer.rma.empty();
        }))
        spdlog::error("materials: a layered material of {} names layers but no mask: drawn as its base", fname);
    surface.layer_mask = texture(entry.mask_texture, true); // a missing file is reported there
    surface.layer_tiling[0] = entry.base_tiling;
    surface.normal_strength = entry.normal_strength;
    if (surface.layer_mask < 0)
    {
        // Every weight is zero, as in Caribbean Legend: the base alone, still with its tiling and its normals' strength.
        surface.layers = srv.CreateLayerSet({}, fname);
        return;
    }
    std::array<std::array<std::string, 3>, 3> names;
    for (size_t layer = 0; layer < 3; ++layer)
    {
        const scene::LayerTextures &files = entry.layers[layer];
        const std::string *paths[3] = {&files.albedo, &files.rma, &files.normal};
        for (size_t kind = 0; kind < 3; ++kind)
            if (!paths[kind]->empty())
            {
                if (const std::optional<std::string> name = scene::MaterialTextureName(*paths[kind]))
                    names[kind][layer] = *name;
                else
                    spdlog::error("materials: {} names {}, which is not under resource\\textures", fname,
                                  *paths[kind]);
            }
        surface.layer_tiling[layer + 1] = files.tiling;
    }
    surface.layers = srv.CreateLayerSet(names, fname);
}

// delete all textures, buffers, memory
// Islands: their land's open edges at the waterline get skirts under the sea and the slits between their pieces are
// joined (open_edges.hpp), before the device buffers, the reflections and the far LODs take the geometry.
void GEOM::CloseOpenEdges(const char *fname, std::vector<uint16_t> &triangles,
                          std::vector<std::vector<uint8_t>> &vertices)
{
    namespace open_edges = storm::geometry::open_edges;
    const auto start = std::chrono::steady_clock::now();
    open_edges::Model model;
    for (int32_t o = 0; o < rhead.nobjects; o++)
        model.objects.push_back({uint32_t(object[o].vertex_buff), uint32_t(object[o].start_vertex),
                                 uint32_t(object[o].num_vertices), uint32_t(object[o].striangle),
                                 uint32_t(object[o].ntriangles)});
    std::vector<uint32_t> counts;
    for (int32_t v = 0; v < rhead.nvrtbuffs; v++)
        counts.push_back(uint32_t(vbuff[v].nverts));
    if (const auto problem = storm::geometry::far_lod::CheckMeshLayout(model.objects, counts, triangles))
    {
        spdlog::error("geometry: the open edges of {} stay open: {}", fname, *problem);
        return;
    }
    for (int32_t v = 0; v < rhead.nvrtbuffs; v++)
        model.buffers.push_back({std::move(vertices[v]), uint32_t(vbuff[v].stride), 1u + uint32_t(vbuff[v].type & 3)});
    model.triangles = std::move(triangles);
    const auto result = open_edges::Close(model);
    triangles = std::move(model.triangles);
    for (int32_t v = 0; v < rhead.nvrtbuffs; v++)
    {
        vertices[v] = std::move(model.buffers[v].vertices);
        vbuff[v].size = int32_t(vertices[v].size());
        vbuff[v].nverts = vbuff[v].size / vbuff[v].stride;
    }
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        object[o].num_vertices = int32_t(model.objects[o].vertex_count);
        object[o].striangle = int32_t(model.objects[o].first_triangle);
        object[o].ntriangles = int32_t(model.objects[o].triangle_count);
    }
    rhead.ntriangles = int32_t(triangles.size() / 3);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (result.skirted + result.joined > 0 && firstReport(std::string("open edges ") + fname))
        spdlog::info("geometry: {}: {} open edges skirted under the sea, {} joined across a slit; +{} vertices, "
                     "+{} triangles in {:.1f} ms",
                     fname, result.skirted, result.joined, result.vertices, result.triangles, ms);
    if (result.refused > 0)
        spdlog::error("geometry: {}: {} open edges stay open, their objects have no 16-bit index left", fname,
                      result.refused);
}

void GEOM::MakeDeviceBuffers(const char *fname, const std::vector<uint16_t> &triangles,
                             const std::vector<std::vector<uint8_t>> &vertices)
{
    idx_buff = srv.CreateIndexBuffer(int32_t(triangles.size() * sizeof(uint16_t)));
    if (!triangles.empty())
    {
        auto *indices = srv.LockIndexBuffer(idx_buff);
        // The renderer is out of buffers (or has none): writing into no buffer would crash.
        if (indices == nullptr)
            throw std::runtime_error(fmt::format("cannot create the index buffer of {} ({} triangles)", fname,
                                                 triangles.size() / 3));
        std::memcpy(indices, triangles.data(), triangles.size() * sizeof(uint16_t));
        srv.UnlockIndexBuffer(idx_buff);
    }
    for (int32_t v = 0; v < rhead.nvrtbuffs; v++)
    {
        vbuff[v].dev_buff = vbuff[v].nverts > 0 ? srv.CreateVertexBuffer(vbuff[v].type, vbuff[v].size) : -1;
        if (vbuff[v].nverts == 0)
            continue;
        auto *data = srv.LockVertexBuffer(vbuff[v].dev_buff);
        if (data == nullptr)
            throw std::runtime_error(fmt::format("cannot create vertex buffer {} of {} ({} bytes)", v, fname,
                                                 vbuff[v].size));
        std::memcpy(data, vertices[v].data(), vertices[v].size());
        srv.UnlockVertexBuffer(vbuff[v].dev_buff);
    }
}

GEOM::~GEOM()
{
    for (int32_t v = 0; v < rhead.nvrtbuffs; v++)
        srv.ReleaseVertexBuffer(vbuff[v].dev_buff);
    srv.free(vbuff);
    ReleasePainted();
    ReleaseTexts();

    srv.ReleaseIndexBuffer(idx_buff);

    srv.free(label);
    srv.free(object);
    srv.free(atriangles);
    srv.free(light);

    srv.free(material);

    for (int32_t t = 0; t < rhead.ntextures; t++)
        srv.ReleaseTexture(tlookup[t]);
    for (const ID texture : surface_textures_)
        srv.ReleaseTexture(texture);
    srv.free(tlookup);
    srv.free(tname);

    srv.free(names);
    srv.free(globname);
}

// visible analyze and draw all objects
// Each chain's level for this draw, by the size its level 0 takes on screen; without a view or a profile, level 0.
void GEOM::ChooseMeshLods() const
{
    namespace render_lod = storm::render::far_lod;
    const render_lod::View &view = render_lod::view;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    for (size_t c = 0; c < mesh_lods_.measured.size(); ++c)
    {
        lod_progress_[c] = 1.0f;
        if (!view.valid || !lod_profile_)
        {
            lod_drawn_[c] = 0;
            continue;
        }
        const OBJECT &measured = object[mesh_lods_.measured[c]];
        const glm::vec3 center{measured.center.x, measured.center.y, measured.center.z};
        float screen = measured.radius * view.scale * view.screen_scale;
        if (!view.ortho)
            screen /= std::max(glm::distance(center, view.camera) * view.scale, 0.01f);
        int8_t &chosen = lod_chosen_[c][render_lod::pass];
        const bool first = chosen < 0; // the first level a pass shows comes in whole
        chosen = int8_t(storm::geometry::MeshLodLevel(screen, chosen, lod_profile_->screen_size, lod_profile_->hysteresis));
        lod_drawn_[c] = uint8_t(storm::geometry::MeshLodDrawn(chosen, mesh_lods_.levels[c]));
        LodFade &fade = lod_fade_[c][render_lod::pass];
        if (first)
            fade = {lod_drawn_[c], lod_drawn_[c], now};
        if (fade.to != lod_drawn_[c])
        {
            fade.from = fade.to;
            fade.to = lod_drawn_[c];
            fade.start = now;
        }
        if (fade.from != fade.to && lod_profile_->transition_ms > 0.0f)
            lod_progress_[c] = float((now - fade.start) * 1000.0 / lod_profile_->transition_ms);
    }
}

void GEOM::Draw(const PLANE *pl, int32_t np, MATERIAL_FUNC mtf) const
{
    if (labels_only_)
    {
        if (firstReport("draw of a labels-only model"))
            spdlog::error("geometry: a model loaded for its labels only (LOAD_LABELS_ONLY) is not drawn");
        return;
    }
    srv.SetIndexBuffer(idx_buff);
    const bool lods = far_lod_ && far_lod_->Ready();
    if (HasMeshLods())
        ChooseMeshLods();
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        if (!(object[o].flags & VISIBLE))
            continue;
        // A chain shows its chosen level; while it fades from the one before, both, each on its share of a dither.
        float fade = -1.0f;
        bool incoming = false;
        if (const int32_t chain = mesh_lods_.chain[o]; chain >= 0)
        {
            const size_t c = size_t(chain);
            incoming = mesh_lods_.level[o] == lod_drawn_[c];
            const bool fading = lod_progress_[c] < 1.0f;
            if (!incoming &&
                !(fading && mesh_lods_.level[o] == lod_fade_[c][storm::render::far_lod::pass].from))
                continue;
            if (fading)
                fade = lod_progress_[c];
        }
        // clip by external planes
        int32_t cp;
        for (cp = 0; cp < np; cp++)
        {
            const auto dist = object[o].center.x * pl[cp].nrm.x + object[o].center.y * pl[cp].nrm.y +
                              object[o].center.z * pl[cp].nrm.z - pl[cp].d;
            if (dist > object[o].radius)
                break;
        }
        // An object the camera rejects may still cast into the picture: the frame's shadow volumes decide, and it is
        // drawn for them only.
        std::optional<storm::render::ShadowCasterOnly> casts_only;
        if (cp < np)
        {
            if (!storm::render::ShadowCasterReachLocal({object[o].center.x, object[o].center.y, object[o].center.z},
                                                       object[o].radius))
                continue;
            casts_only.emplace();
        }

        auto *const vb = &vbuff[object[o].vertex_buff];
        srv.SetVertexBuffer(vb->stride, vb->dev_buff);
        srv.SetMaterial(material[object[o].material]);
        if (!surface_.empty())
            srv.SetSurface(&surface_[o]);
        if (!sway_.empty())
            srv.SetSway(sway_[size_t(o)] ? &*sway_[size_t(o)] : nullptr);
        if (mtf != nullptr)
            mtf(material[object[o].material]);
        if (!painted_.empty() && !painted_[size_t(o)].parts.empty())
        {
            DrawPainted(painted_[size_t(o)]);
            continue;
        }
        if (lods && far_lod_->Draw(o, object[o], vb->stride))
        {
            srv.SetIndexBuffer(idx_buff);
            continue;
        }
        if (fade >= 0.0f)
            srv.SetLodFade(fade, incoming);
        srv.DrawIndexedPrimitive(object[o].start_vertex, object[o].num_vertices, vb->stride, object[o].striangle * 3,
                                 object[o].ntriangles);
        if (fade >= 0.0f)
            srv.SetLodFade(-1.0f, false);
    }
    if (!surface_.empty())
        srv.SetSurface(nullptr);
    if (!sway_.empty())
        srv.SetSway(nullptr);
    DrawTexts();
}

void GEOM::AppendObstacles(std::vector<glm::vec3> &corners) const
{
    if (!(rhead.flags & FLAGS_BSP_PRESENT))
        return;
    size_t triangle = 0;
    for (int32_t o = 0; o < rhead.nobjects; ++o)
    {
        const size_t end = std::min(static_cast<size_t>(std::max(atriangles[o], 0)), btrg.size());
        if (!floor_.empty() && floor_[size_t(o)])
            triangle = std::max(triangle, end);
        for (; triangle < end; ++triangle)
            for (size_t corner = 0; corner < 3; ++corner)
                corners.push_back(vrt[btrg[triangle].getIndex(corner)]);
    }
}

bool GEOM::GetCollisionDetails(TRACE_INFO &ti) const
{
    if (!(rhead.flags & FLAGS_BSP_PRESENT) || traceid == -1)
    {
        ti.a = ti.b = -1.0;
        ti.obj = ti.trg = -1;
        memset(&ti.plane, 0, sizeof(PLANE));
        return false;
    }

    // triangle-based coord
    int32_t vindex[3];
    vindex[0] =
        (btrg[traceid].vindex[0][0] << 0) | (btrg[traceid].vindex[0][1] << 8) | (btrg[traceid].vindex[0][2] << 16);
    vindex[1] =
        (btrg[traceid].vindex[1][0] << 0) | (btrg[traceid].vindex[1][1] << 8) | (btrg[traceid].vindex[1][2] << 16);
    vindex[2] =
        (btrg[traceid].vindex[2][0] << 0) | (btrg[traceid].vindex[2][1] << 8) | (btrg[traceid].vindex[2][2] << 16);

    const auto ve = dst - src;
    const glm::dvec3 a = vrt[vindex[1]] - vrt[vindex[0]];
    const glm::dvec3 b = vrt[vindex[2]] - vrt[vindex[0]];
    const auto pvec = glm::cross(ve, b);
    const double det = glm::dot(a, pvec);
    const double invdet = 1.0 / det;
    const glm::dvec3 c = src - glm::dvec3(vrt[vindex[0]]);

    ti.a = static_cast<float>(glm::dot(c, pvec) * invdet);
    ti.b = static_cast<float>(glm::dot(ve, glm::cross(c, a)) * invdet);

    // plane info
    const glm::dvec3 nrm = glm::normalize(glm::cross(a, b));
    const double pldist = glm::dot(nrm, glm::dvec3(vrt[vindex[0]]));
    ti.plane.nrm.x = static_cast<float>(nrm.x);
    ti.plane.nrm.y = static_cast<float>(nrm.y);
    ti.plane.nrm.z = static_cast<float>(nrm.z);
    ti.plane.d = static_cast<float>(pldist);

    // object and triangle
    for (int32_t o = 0; o < rhead.nobjects; o++)
        if (atriangles[o] > traceid)
        {
            ti.obj = o;
            ti.trg = traceid;
            if (o > 0)
                ti.trg -= atriangles[o - 1];
            break;
        }

    // vertices
    for (int32_t v = 0; v < 3; v++)
    {
        ti.vrt[v].x = vrt[vindex[v]].x;
        ti.vrt[v].y = vrt[vindex[v]].y;
        ti.vrt[v].z = vrt[vindex[v]].z;
    }
    return true;
}

void GEOM::GetMaterial(int32_t m, MATERIAL &mt) const
{
    mt = material[m];
}

void GEOM::SetMaterial(int32_t m, const MATERIAL &mt)
{
    material[m].diffuse = mt.diffuse;
    material[m].gloss = mt.gloss;
    material[m].selfIllum = mt.selfIllum;
    material[m].specular = mt.specular;

    for (int32_t t = 0; t < 4; t++)
    {
        material[m].texture_type[t] = mt.texture_type[t];
        material[m].texture[t] = mt.texture[t];
    }
}

void GEOM::SetObj(int32_t o, const OBJECT &ob)
{
    object[o].flags = ob.flags;
    object[o].material = ob.material;
}

void GEOM::GetObj(int32_t o, OBJECT &ob) const
{
    ob = object[o];
    ob.vertex_buff = vbuff[object[o].vertex_buff].dev_buff;
}

void GEOM::GetInfo(INFO &i) const
{
    i.ntextures = rhead.ntextures;
    i.nmaterials = rhead.nmaterials;
    i.nlights = rhead.nlights;
    i.nobjects = rhead.nobjects;
    i.ntriangles = rhead.ntriangles;
    i.nvrtbuffs = rhead.nvrtbuffs;
    i.nlabels = rhead.nlabels;
    i.boxcenter.x = rhead.bbox_center.x;
    i.boxcenter.y = rhead.bbox_center.y;
    i.boxcenter.z = rhead.bbox_center.z;
    i.boxsize.x = rhead.bbox_size.x;
    i.boxsize.y = rhead.bbox_size.y;
    i.boxsize.z = rhead.bbox_size.z;
    i.radius = rhead.radius;
}

int32_t GEOM::GetVertexBuffer(int32_t vb) const
{
    return vbuff[vb].dev_buff;
}

int32_t GEOM::GetIndexBuffer() const
{
    return idx_buff;
}

bool GEOM::HasCollision() const
{
    return !sroot.empty();
}

const std::string &GEOM::LightmapFile() const
{
    return lightmap_file_;
}

bool GEOM::AppendLightmapTriangles(std::vector<glm::vec3> &positions, std::vector<glm::vec2> &uvs,
                                   std::vector<uint32_t> &indices) const
{
    if (lightmap_id_ < 0)
        return false;
    const auto *triangles = static_cast<const RDF_TRIANGLE *>(srv.ReadIndexBuffer(idx_buff));
    if (!triangles)
        return false;
    const size_t first_position = positions.size(), first_index = indices.size();
    bool ok = true;
    for (int32_t v = 0; v < rhead.nvrtbuffs && ok; ++v)
    {
        // The objects of this buffer whose material carries the lightmap, and at which stage (= texture coordinate set).
        std::vector<std::pair<int32_t, int32_t>> covered;
        for (int32_t o = 0; o < rhead.nobjects; ++o)
        {
            if (object[o].vertex_buff != v || !(object[o].flags & VISIBLE) || object[o].material < 0 ||
                object[o].material >= rhead.nmaterials)
                continue;
            for (int32_t stage = 0; stage < 4; ++stage)
                if (material[object[o].material].texture_type[stage] != TEXTURE_NONE &&
                    material[object[o].material].texture[stage] == lightmap_id_ && stage <= (vbuff[v].type & 3))
                {
                    covered.emplace_back(o, stage);
                    break;
                }
        }
        if (covered.empty() || vbuff[v].nverts == 0)
            continue;
        const auto *data = static_cast<const uint8_t *>(srv.ReadVertexBuffer(vbuff[v].dev_buff));
        if (!data)
        {
            ok = false;
            break;
        }
        for (const auto &[o, stage] : covered)
        {
            // Each object's vertices with that object's texture coordinate set.
            const size_t base = positions.size();
            for (int32_t i = 0; i < object[o].num_vertices; ++i)
            {
                const uint32_t vertex = static_cast<uint32_t>(object[o].start_vertex + i);
                if (vertex >= static_cast<uint32_t>(vbuff[v].nverts))
                {
                    ok = false;
                    break;
                }
                const uint8_t *p = data + static_cast<size_t>(vbuff[v].stride) * vertex;
                positions.push_back(reinterpret_cast<const RDF_VERTEX0 *>(p)->pos);
                const float *uv = reinterpret_cast<const float *>(p + offsetof(RDF_VERTEX0, tu0)) + 2 * stage;
                uvs.emplace_back(uv[0], uv[1]);
            }
            for (int32_t t = 0; t < object[o].ntriangles && ok; ++t)
                for (const unsigned short index : triangles[object[o].striangle + t].vindex)
                {
                    if (index >= object[o].num_vertices)
                    {
                        ok = false;
                        break;
                    }
                    indices.push_back(static_cast<uint32_t>(base) + index);
                }
        }
        srv.UnlockVertexBuffer(vbuff[v].dev_buff);
    }
    srv.UnlockIndexBuffer(idx_buff);
    if (!ok)
    {
        positions.resize(first_position);
        uvs.resize(first_position);
        indices.resize(first_index);
    }
    return ok;
}

bool GEOM::AppendTriangles(std::vector<glm::vec3> &positions, std::vector<uint32_t> &indices, SurfaceData *surface) const
{
    return AppendObjects(positions, indices, surface, std::nullopt);
}

bool GEOM::Marked(MarkedObjects which, int32_t object) const
{
    switch (which)
    {
    case MarkedObjects::Seabed:
        return static_cast<size_t>(object) < seabed_.size() && seabed_[object];
    case MarkedObjects::ShoreWetness:
        return static_cast<size_t>(object) < surface_.size() && surface_[object].shore_wetness;
    }
    return false;
}

bool GEOM::AppendMarkedTriangles(MarkedObjects which, std::vector<glm::vec3> &positions,
                                 std::vector<uint32_t> &indices) const
{
    bool any = false;
    for (int32_t o = 0; o < rhead.nobjects && !any; ++o)
        any = Marked(which, o);
    return !any || AppendObjects(positions, indices, nullptr, which);
}

bool GEOM::AppendObjects(std::vector<glm::vec3> &positions, std::vector<uint32_t> &indices, SurfaceData *surface,
                         std::optional<MarkedObjects> only) const
{
    const auto *triangles = static_cast<const RDF_TRIANGLE *>(srv.ReadIndexBuffer(idx_buff));
    if (!triangles)
        return false;
    const size_t first_position = positions.size(), first_index = indices.size();
    const size_t first_color = surface ? surface->colors.size() : 0, first_uv = surface ? surface->uvs.size() : 0;
    const size_t first_run = surface ? surface->runs.size() : 0;
    bool ok = true;
    for (int32_t v = 0; v < rhead.nvrtbuffs && ok; ++v)
    {
        const size_t base = positions.size();
        if (vbuff[v].nverts == 0)
            continue;
        const auto *data = static_cast<const uint8_t *>(srv.ReadVertexBuffer(vbuff[v].dev_buff));
        if (!data)
        {
            ok = false;
            break;
        }
        for (int32_t i = 0; i < vbuff[v].nverts; ++i)
        {
            const auto *vertex = reinterpret_cast<const RDF_VERTEX0 *>(data + static_cast<size_t>(vbuff[v].stride) * i);
            positions.push_back(vertex->pos);
            if (surface)
            {
                surface->colors.push_back(static_cast<uint32_t>(vertex->color));
                surface->uvs.emplace_back(vertex->tu0, vertex->tv0);
            }
        }
        srv.UnlockVertexBuffer(vbuff[v].dev_buff);
        for (int32_t o = 0; o < rhead.nobjects; ++o)
        {
            // The still geometry (shadow casters, occlusion) is a chain's finest level.
            if (object[o].vertex_buff != v || !(object[o].flags & VISIBLE) || mesh_lods_.level[o] != 0 ||
                (only && !Marked(*only, o)))
                continue;
            const size_t run_first = indices.size();
            for (int32_t t = 0; t < object[o].ntriangles; ++t)
                for (const unsigned short index : triangles[object[o].striangle + t].vindex)
                {
                    const uint32_t vertex = static_cast<uint32_t>(object[o].start_vertex) + index;
                    if (vertex >= static_cast<uint32_t>(vbuff[v].nverts))
                    {
                        ok = false;
                        break;
                    }
                    indices.push_back(static_cast<uint32_t>(base) + vertex);
                }
            if (surface && indices.size() > run_first)
                surface->runs.push_back({static_cast<uint32_t>(run_first), static_cast<uint32_t>(indices.size() - run_first),
                                         material[object[o].material].texture[0]});
        }
    }
    srv.UnlockIndexBuffer(idx_buff);
    if (!ok)
    {
        positions.resize(first_position);
        indices.resize(first_index);
        if (surface)
        {
            surface->colors.resize(first_color);
            surface->uvs.resize(first_uv);
            surface->runs.resize(first_run);
        }
    }
    return ok;
}

int32_t GEOM::GetTexture(int32_t tx) const
{
    return tlookup[tx];
}

const char *GEOM::GetTextureName(int32_t tx) const
{
    return &globname[tname[tx]];
}

// ~!~
// leave it like that for now
// will think later
auto unbelievable_workaround(void *ptr)
{
    return reinterpret_cast<uint64_t>(ptr) & 0x7FFFFFFF;
}

int32_t GEOM::FindName(const char *name) const
{
    for (int32_t n = 0; n < rhead.names; n++)
        if (storm::iEquals(&globname[names[n]], name))
            return unbelievable_workaround(&globname[names[n]]);
    return -1;
}

// label functions
int32_t GEOM::FindLabelN(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nlabels; start_index++)
        if (unbelievable_workaround(label[start_index].name) == name_id)
            return start_index;
    return -1;
}

int32_t GEOM::FindLabelG(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nlabels; start_index++)
        if (unbelievable_workaround(label[start_index].group_name) == name_id)
            return start_index;
    return -1;
}

void GEOM::GetLabel(int32_t l, LABEL &lb) const
{
    lb.flags = label[l].flags;
    lb.group_name = label[l].group_name;
    lb.name = label[l].name;
    memcpy(&lb.bones[0], &label[l].bones[0], sizeof(lb.bones));
    memcpy(&lb.weight[0], &label[l].weight[0], sizeof(lb.weight));
    memcpy(&lb.m[0][0], &label[l].m[0][0], sizeof(lb.m));
}

void GEOM::SetLabel(int32_t l, const LABEL &lb)
{
    label[l].flags = lb.flags;
    memcpy(&label[l].bones[0], &lb.bones[0], sizeof(lb.bones));
    memcpy(&label[l].weight[0], &lb.weight[0], sizeof(lb.weight));
    memcpy(&label[l].m[0][0], &lb.m[0][0], sizeof(lb.m));
}

// object functions
int32_t GEOM::FindObjN(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nobjects; start_index++)
        if (unbelievable_workaround(object[start_index].name) == name_id)
            return start_index;
    return -1;
}

int32_t GEOM::FindObjG(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nobjects; start_index++)
        if (unbelievable_workaround(object[start_index].group_name) == name_id)
            return start_index;
    return -1;
}

int32_t GEOM::FindMaterialN(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nmaterials; start_index++)
        if (unbelievable_workaround(material[start_index].name) == name_id)
            return start_index;
    return -1;
}

int32_t GEOM::FindMaterialG(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nmaterials; start_index++)
        if (unbelievable_workaround(material[start_index].group_name) == name_id)
            return start_index;
    return -1;
}

int32_t GEOM::FindLightN(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nlights; start_index++)
        if (unbelievable_workaround(light[start_index].name) == name_id)
            return start_index;
    return -1;
}

int32_t GEOM::FindLightG(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.nlights; start_index++)
        if (unbelievable_workaround(light[start_index].group_name) == name_id)
            return start_index;
    return -1;
}

void GEOM::SetLight(int32_t l, const LIGHT &lt)
{
    light[l].atten[0] = lt.atten[0];
    light[l].atten[1] = lt.atten[1];
    light[l].atten[2] = lt.atten[2];
    light[l].r = lt.r;
    light[l].g = lt.g;
    light[l].b = lt.b;
    light[l].dir = lt.dir;
    light[l].falloff = lt.falloff;
    light[l].flags = lt.flags;
    light[l].inner = lt.inner;
    light[l].outer = lt.outer;
    light[l].pos = lt.pos;
    light[l].range = lt.range;
    light[l].type = lt.type;
}

int32_t GEOM::FindTexture(int32_t start_index, int32_t name_id)
{
    for (; start_index < rhead.ntextures; start_index++)
        if (globname[tlookup[start_index]] == name_id)
            return start_index;
    return -1;
}

void GEOM::GetLight(int32_t l, LIGHT &lt) const
{
    lt = light[l];
}
