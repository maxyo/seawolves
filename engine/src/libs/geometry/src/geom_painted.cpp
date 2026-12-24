// A model's painted objects (scene_data::TerrainPaint): drawn from their own buffers with the painting's maps, while
// the model's own mesh stays what casts, occludes and collides.
#include "geom.h"
#include "painted_ground.hpp"
#include "painting.hpp"

#include <storm/render/effects.hpp>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <tuple>

namespace
{
namespace scene = storm::scene_data;
namespace painted_ground = storm::geometry::painted_ground;
using storm::render::EffectsPaintedGround;

std::string Lower(std::string text)
{
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

std::string BaseName(const std::string &path)
{
    return path.substr(path.find_last_of("\\/") + 1);
}
} // namespace

void GEOM::StartPainting(const char *fname)
{
    painting_ = labels_only_ || !srv.ModelMaterials() ? nullptr : srv.PaintingOf(fname);
    if (!painting_)
        return;
    const std::string model = Lower(BaseName(fname)) + "/";
    std::vector<const scene::PaintSurface *> surfaces(size_t(rhead.nobjects));
    bool any = false;
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        const auto found = painting_->paint.surfaces.find(model + std::to_string(o) + "/" + Lower(object[o].name));
        if (found == painting_->paint.surfaces.end())
            continue;
        surfaces[size_t(o)] = &found->second;
        any = true;
    }
    for (const auto &[key, surface] : painting_->paint.surfaces)
        if (key.starts_with(model) && std::ranges::find(surfaces, &surface) == surfaces.end())
            spdlog::error("painted ground: {} has no object {}: not painted", fname, key);
    if (!any)
    {
        painting_ = nullptr;
        return;
    }

    // The layers of the maps: the slots the model's surfaces use, by projection, then the roads' materials.
    auto ground = std::make_shared<EffectsPaintedGround>();
    std::array<bool, scene::kPaintSlots> used{};
    for (const scene::PaintSurface *surface : surfaces)
        if (surface)
            for (const scene::PaintPalette &palette : surface->palettes)
                for (size_t i = 0; i < palette.count; ++i)
                    used[palette.slots[i]] = true;
    paint_layers_.fill(painted_ground::kNoLayer);
    using Projection = scene::PaintSlot::Projection;
    for (const Projection projection : {Projection::ModelUv, Projection::WorldXz, Projection::Triplanar})
    {
        if (projection == Projection::WorldXz)
            ground->first_world = uint8_t(ground->colour.size());
        else if (projection == Projection::Triplanar)
            ground->first_triplanar = uint8_t(ground->colour.size());
        for (size_t s = 0; s < scene::kPaintSlots; ++s)
        {
            const scene::PaintSlot &slot = painting_->paint.slots[s];
            if (!used[s] || slot.albedo.empty() || slot.projection != projection)
                continue;
            paint_layers_[s] = uint8_t(ground->colour.size());
            ground->scale[ground->colour.size()] = slot.scale;
            ground->colour.push_back({slot.albedo, {}});
            ground->normal.push_back({slot.normal, {}});
        }
    }
    ground->first_road = uint8_t(ground->colour.size());
    ground->height_strength = painting_->paint.height_strength;
    std::vector<std::tuple<std::string, std::string, std::string>> materials;
    for (const scene::RoadPath &road : painting_->roads)
    {
        const std::tuple files{road.albedo, road.normal, road.edge_mask};
        const size_t m = size_t(std::ranges::find(materials, files) - materials.begin());
        if (m == materials.size())
        {
            // A vertex names a road's material in four bits.
            if (m == 15)
            {
                spdlog::error("painted ground: the roads of {} have more than 15 materials: road {} and those after "
                              "it are not drawn",
                              fname, road.id);
                break;
            }
            materials.push_back(files);
            ground->colour.push_back({road.albedo, road.edge_mask});
            ground->normal.push_back({road.normal, {}});
        }
        road_materials_.push_back(uint8_t(m + 1));
    }
    if (!srv.CreatePaintedMaps(*ground, fname))
    {
        painting_ = nullptr; // said there
        return;
    }
    painted_.resize(size_t(rhead.nobjects));
    for (size_t o = 0; o < surfaces.size(); ++o)
        if (surfaces[o])
        {
            painted_[o].surface = surfaces[o];
            painted_[o].ground = ground;
        }
}

// The objects of vertex buffer `v`, whose vertices are as the file has them: their colours are the painting's weights.
// Once painted they become white: what reads the model's mesh takes them for baked light.
void GEOM::PaintObjects(const char *fname, int32_t v, const std::vector<uint16_t> &triangles,
                        const std::vector<uint8_t> &vertices)
{
    if (!painting_)
        return;
    for (int32_t o = 0; o < rhead.nobjects; o++)
    {
        PaintedObject &painted = painted_[size_t(o)];
        const OBJECT &of = object[o];
        if (!painted.surface || of.vertex_buff != v)
            continue;
        const auto refuse = [&](const std::string &problem) {
            spdlog::error("painted ground: {} {}: {}: drawn with its model's own material", fname, of.name, problem);
            painted = {};
        };
        if ((vbuff[v].type & 4) || of.start_vertex < 0 || of.num_vertices < 0 || of.striangle < 0 ||
            of.ntriangles < 0 || int64_t(of.start_vertex) + of.num_vertices > vbuff[v].nverts ||
            3 * (int64_t(of.striangle) + of.ntriangles) > int64_t(triangles.size()))
        {
            refuse("it is no still mesh of its buffers");
            continue;
        }
        std::vector<painted_ground::Vertex> mesh(size_t(of.num_vertices));
        for (size_t i = 0; i < mesh.size(); ++i)
        {
            const uint8_t *at = vertices.data() + size_t(vbuff[v].stride) * (size_t(of.start_vertex) + i);
            RDF_VERTEX0 vertex;
            std::memcpy(&vertex, at, sizeof(vertex));
            mesh[i].position = vertex.pos;
            mesh[i].normal = vertex.norm;
            std::memcpy(mesh[i].weights.data(), at + offsetof(RDF_VERTEX0, color), 4);
            mesh[i].uv0 = {vertex.tu0, vertex.tv0};
            if (vbuff[v].type & 3)
                std::memcpy(&mesh[i].uv1, at + sizeof(vertex), sizeof(mesh[i].uv1));
        }
        const painted_ground::Ground ground = painted_ground::Paint(
            {.vertices = mesh,
             .triangles = std::span(triangles).subspan(3 * size_t(of.striangle), 3 * size_t(of.ntriangles)),
             .surface = painted.surface,
             .layers = paint_layers_,
             .roads = std::span(painting_->roads).first(road_materials_.size()),
             .road_materials = road_materials_});
        if (!ground.problem.empty())
        {
            refuse(ground.problem);
            continue;
        }
        size_t painted_triangles = 0, painted_vertices = 0;
        for (const painted_ground::Part &part : ground.parts)
        {
            const size_t bytes = part.vertices.size() * sizeof(part.vertices[0]);
            const size_t index_bytes = part.triangles.size() * sizeof(uint16_t);
            PaintedPart &made = painted.parts.emplace_back();
            made.vertices = int32_t(part.vertices.size());
            made.triangles = int32_t(part.triangles.size() / 3);
            made.vertex_buffer = srv.CreatePaintedVertexBuffer(int32_t(bytes));
            made.index_buffer = srv.CreateIndexBuffer(int32_t(index_bytes));
            void *const to = srv.LockVertexBuffer(made.vertex_buffer);
            void *const to_indices = srv.LockIndexBuffer(made.index_buffer);
            if (!to || !to_indices) // out of buffers, as MakeDeviceBuffers
                throw std::runtime_error(fmt::format("cannot create the painted ground's buffers of {} ({} bytes)",
                                                     fname, bytes + index_bytes));
            std::memcpy(to, part.vertices.data(), bytes);
            std::memcpy(to_indices, part.triangles.data(), index_bytes);
            srv.UnlockVertexBuffer(made.vertex_buffer);
            srv.UnlockIndexBuffer(made.index_buffer);
            painted_triangles += size_t(made.triangles);
            painted_vertices += part.vertices.size();
        }
        spdlog::info("painted ground: {} {}: {} vertices and {} triangles of {} and {}, {} under roads", fname, of.name,
                     painted_vertices, painted_triangles, of.num_vertices, of.ntriangles, ground.road_triangles);
    }
}

void GEOM::WhitenPainted(int32_t v, std::vector<uint8_t> &vertices) const
{
    for (size_t o = 0; o < size_t(rhead.nobjects); ++o)
        if (((!painted_.empty() && !painted_[o].parts.empty()) || drawn_as_[o]) && object[o].vertex_buff == v)
            for (int32_t i = 0; i < object[o].num_vertices; i++)
                std::memset(vertices.data() + size_t(vbuff[v].stride) * size_t(object[o].start_vertex + i) +
                                offsetof(RDF_VERTEX0, color),
                            0xFF, 4);
}

void GEOM::DrawPainted(const PaintedObject &painted) const
{
    for (const PaintedPart &part : painted.parts)
    {
        constexpr int32_t stride = sizeof(storm::render::PaintedVertex);
        srv.SetVertexBuffer(stride, part.vertex_buffer);
        srv.SetIndexBuffer(part.index_buffer);
        srv.DrawIndexedPrimitive(0, part.vertices, stride, 0, part.triangles);
    }
    srv.SetIndexBuffer(idx_buff);
}

void GEOM::ReleasePainted()
{
    for (const PaintedObject &painted : painted_)
        for (const PaintedPart &part : painted.parts)
        {
            srv.ReleaseVertexBuffer(part.vertex_buffer);
            srv.ReleaseIndexBuffer(part.index_buffer);
        }
}
