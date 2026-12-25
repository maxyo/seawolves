#include "open_edges.hpp"
#include "mesh_keys.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <tuple>
#include <unordered_map>

namespace storm::geometry::open_edges
{
namespace
{
// Cell of the grid that finds the open edges near another (metres).
constexpr float kCell = 8.f;

struct Corner
{
    uint32_t object = 0;
    uint32_t vertex = 0; // in the object's numbering
};

struct OpenEdge
{
    Corner a, b;           // in the order of their triangle
    uint32_t triangle = 0; // in the model's numbering
    glm::vec3 pa{}, pb{};
    glm::vec3 facing{}; // the triangle's normal, not normalised
};

// A new strip under an open edge: its corners moved to `ta`, `tb`.
struct Flap
{
    OpenEdge edge;
    glm::vec3 ta{}, tb{};
};

glm::vec3 &position(Buffer &buffer, uint32_t vertex)
{
    return *reinterpret_cast<glm::vec3 *>(&buffer.vertices[size_t(vertex) * buffer.stride]);
}

glm::vec2 &uv(Buffer &buffer, uint32_t vertex, uint32_t set)
{
    return *reinterpret_cast<glm::vec2 *>(&buffer.vertices[size_t(vertex) * buffer.stride + 28 + 8 * set]);
}

glm::vec3 closestOnSegment(const glm::vec3 &p, const glm::vec3 &a, const glm::vec3 &b)
{
    const glm::vec3 ab = b - a;
    const float length2 = glm::dot(ab, ab);
    const float t = length2 > 0.f ? std::clamp(glm::dot(p - a, ab) / length2, 0.f, 1.f) : 0.f;
    return a + t * ab;
}

// The model's vertices by position: those at one place are one point, whatever their buffer. Each position is looked up
// once, for all that asks which vertices meet.
struct Points
{
    std::vector<uint32_t> buffer_first;
    std::vector<uint32_t> of; // each vertex's point
    std::vector<glm::vec3> at;

    explicit Points(Model &model)
    {
        for (const Buffer &buffer : model.buffers)
        {
            buffer_first.push_back(uint32_t(of.size()));
            of.resize(of.size() + buffer.vertices.size() / buffer.stride);
        }
        std::unordered_map<PositionKey, uint32_t, PositionHash> known;
        known.reserve(of.size());
        auto point = of.begin();
        for (Buffer &buffer : model.buffers)
            for (uint32_t v = 0; v < buffer.vertices.size() / buffer.stride; ++v)
            {
                const glm::vec3 &p = position(buffer, v);
                const auto [found, made] = known.try_emplace(key(p), uint32_t(at.size()));
                if (made)
                    at.push_back(p);
                *point++ = found->second;
            }
    }
    uint32_t operator()(const far_lod::MeshObject &object, uint32_t vertex) const
    {
        return of[buffer_first[object.vertex_buffer] + object.first_vertex + vertex];
    }
};

std::vector<OpenEdge> openEdges(Model &model, const Points &points)
{
    constexpr uint32_t kNone = std::numeric_limits<uint32_t>::max();
    // The edges from each point to those numbered above it, in lists.
    struct Use
    {
        uint32_t other, next;
        uint32_t count;
    };
    std::vector<uint32_t> first(points.at.size(), kNone);
    std::vector<Use> uses;
    std::vector<std::pair<OpenEdge, uint32_t>> candidates; // an edge at its first use, and that use
    for (uint32_t o = 0; o < model.objects.size(); ++o)
    {
        const auto &object = model.objects[o];
        Buffer &buffer = model.buffers[object.vertex_buffer];
        for (uint32_t t = object.first_triangle; t < object.first_triangle + object.triangle_count; ++t)
            for (uint32_t k = 0; k < 3; ++k)
            {
                const uint32_t a = model.triangles[3 * t + k], b = model.triangles[3 * t + (k + 1) % 3];
                const auto [low, high] = std::minmax({points(object, a), points(object, b)});
                if (points.at[low] == points.at[high])
                    continue;
                uint32_t use = first[low];
                while (use != kNone && uses[use].other != high)
                    use = uses[use].next;
                if (use != kNone)
                {
                    ++uses[use].count;
                    continue;
                }
                candidates.push_back({OpenEdge{{o, a}, {o, b}, t}, uint32_t(uses.size())});
                uses.push_back({high, first[low], 1});
                first[low] = uint32_t(uses.size() - 1);
            }
    }
    std::vector<OpenEdge> edges;
    for (auto &[edge, use] : candidates)
        if (uses[use].count == 1)
        {
            const auto &object = model.objects[edge.a.object];
            Buffer &buffer = model.buffers[object.vertex_buffer];
            const auto corner = [&](uint32_t k) {
                return position(buffer, object.first_vertex + model.triangles[3 * edge.triangle + k]);
            };
            edge.pa = position(buffer, object.first_vertex + edge.a.vertex);
            edge.pb = position(buffer, object.first_vertex + edge.b.vertex);
            edge.facing = glm::cross(corner(1) - corner(0), corner(2) - corner(0));
            edges.push_back(edge);
        }
    return edges;
}

// The corner of the triangle that is not on the edge.
glm::vec3 opposite(Model &model, const OpenEdge &edge)
{
    const auto &object = model.objects[edge.a.object];
    Buffer &buffer = model.buffers[object.vertex_buffer];
    for (uint32_t k = 0; k < 3; ++k)
        if (const uint16_t v = model.triangles[3 * edge.triangle + k]; v != edge.a.vertex && v != edge.b.vertex)
            return position(buffer, object.first_vertex + v);
    return edge.pa;
}

// How far each open edge's piece reaches, the longer side of its box from above (metres). A piece: the triangles of the
// model joined by the positions of their corners.
std::vector<float> pieceSizes(const Model &model, const Points &points, const std::vector<OpenEdge> &edges)
{
    struct Piece
    {
        uint32_t parent;
        glm::vec2 low, high; // x, z
    };
    std::vector<Piece> pieces;
    pieces.reserve(points.at.size());
    for (const glm::vec3 &p : points.at)
        pieces.push_back({uint32_t(pieces.size()), {p.x, p.z}, {p.x, p.z}});
    const auto root = [&](uint32_t i) {
        while (pieces[i].parent != i)
            i = pieces[i].parent = pieces[pieces[i].parent].parent;
        return i;
    };
    for (const auto &object : model.objects)
        for (uint32_t t = object.first_triangle; t < object.first_triangle + object.triangle_count; ++t)
        {
            const uint32_t to = root(points(object, model.triangles[3 * t]));
            for (uint32_t k = 1; k < 3; ++k)
                if (const uint32_t from = root(points(object, model.triangles[3 * t + k])); from != to)
                {
                    pieces[from].parent = to;
                    pieces[to].low = glm::min(pieces[to].low, pieces[from].low);
                    pieces[to].high = glm::max(pieces[to].high, pieces[from].high);
                }
        }
    std::vector<float> sizes;
    for (const OpenEdge &e : edges)
    {
        const Piece &piece = pieces[root(points(model.objects[e.a.object], e.a.vertex))];
        sizes.push_back(std::max(piece.high.x - piece.low.x, piece.high.y - piece.low.y));
    }
    return sizes;
}

// Open edges facing each other across a slit narrower than kSeamGap: each pair once. Edges of triangles that turn
// their backs to each other (a sheet drawn from both sides) leave no slit.
std::vector<Flap> joins(const std::vector<OpenEdge> &edges)
{
    std::unordered_map<uint64_t, std::vector<uint32_t>> grid;
    const auto cell = [](float x, float z) {
        return (uint64_t(uint32_t(int32_t(std::floor(x / kCell)))) << 32) | uint32_t(int32_t(std::floor(z / kCell)));
    };
    for (uint32_t i = 0; i < edges.size(); ++i)
    {
        const glm::vec3 lo = glm::min(edges[i].pa, edges[i].pb) - kSeamGap,
                        hi = glm::max(edges[i].pa, edges[i].pb) + kSeamGap;
        for (float x = std::floor(lo.x / kCell) * kCell; x <= hi.x; x += kCell)
            for (float z = std::floor(lo.z / kCell) * kCell; z <= hi.z; z += kCell)
                grid[cell(x, z)].push_back(i);
    }
    std::vector<uint32_t> partner(edges.size(), std::numeric_limits<uint32_t>::max());
    for (uint32_t i = 0; i < edges.size(); ++i)
    {
        const OpenEdge &e = edges[i];
        const glm::vec3 mid = (e.pa + e.pb) * 0.5f;
        float best = kSeamGap;
        for (const uint32_t j : grid[cell(mid.x, mid.z)])
        {
            const OpenEdge &f = edges[j];
            if (j == i || f.pa == e.pa || f.pa == e.pb || f.pb == e.pa || f.pb == e.pb ||
                glm::dot(e.pb - e.pa, f.pb - f.pa) >= 0.f || glm::dot(e.facing, f.facing) <= 0.f)
                continue;
            const float gap = std::max(glm::distance(e.pa, closestOnSegment(e.pa, f.pa, f.pb)),
                                       glm::distance(e.pb, closestOnSegment(e.pb, f.pa, f.pb)));
            if (gap < best)
                best = gap, partner[i] = j;
        }
    }
    std::vector<Flap> flaps;
    for (uint32_t i = 0; i < edges.size(); ++i)
    {
        const uint32_t j = partner[i];
        if (j == std::numeric_limits<uint32_t>::max() || (partner[j] == i && j < i))
            continue;
        const OpenEdge &f = edges[j];
        flaps.push_back(
            {edges[i], closestOnSegment(edges[i].pa, f.pa, f.pb), closestOnSegment(edges[i].pb, f.pa, f.pb)});
    }
    return flaps;
}

// The texture coordinates' change for a move `d` from a corner over the plane of the triangle (least squares).
glm::vec2 uvStep(Model &model, uint32_t triangle, uint32_t object_index, uint32_t set, const glm::vec3 &d)
{
    const auto &object = model.objects[object_index];
    Buffer &buffer = model.buffers[object.vertex_buffer];
    const uint32_t v0 = object.first_vertex + model.triangles[3 * triangle],
                   v1 = object.first_vertex + model.triangles[3 * triangle + 1],
                   v2 = object.first_vertex + model.triangles[3 * triangle + 2];
    const glm::vec3 e1 = position(buffer, v1) - position(buffer, v0), e2 = position(buffer, v2) - position(buffer, v0);
    const float a = glm::dot(e1, e1), b = glm::dot(e1, e2), c = glm::dot(e2, e2), det = a * c - b * b;
    if (!(det > 1e-12f * a * c))
        return {};
    const float s = (c * glm::dot(d, e1) - b * glm::dot(d, e2)) / det,
                t = (a * glm::dot(d, e2) - b * glm::dot(d, e1)) / det;
    return s * (uv(buffer, v1, set) - uv(buffer, v0, set)) + t * (uv(buffer, v2, set) - uv(buffer, v0, set));
}

} // namespace

bool Wanted(std::string_view model)
{
    return far_lod::InFolder(model, "islands");
}

Result Close(Model &model)
{
    const Points points(model);
    const std::vector<OpenEdge> edges = openEdges(model, points);
    std::vector<Flap> flaps;
    std::vector<OpenEdge> rest;
    for (const OpenEdge &e : edges)
    {
        const float top = std::max(e.pa.y, e.pb.y);
        if (top <= kSkirtTop && top > kSkirtBottom && opposite(model, e).y > top)
            flaps.push_back({e,
                             {e.pa.x, std::min(e.pa.y, kSkirtBottom), e.pa.z},
                             {e.pb.x, std::min(e.pb.y, kSkirtBottom), e.pb.z}});
        else
            rest.push_back(e);
    }
    // Only land leaves slits to join: palm leaves, fences and the like end in the air next to each other.
    const std::vector<float> sizes = pieceSizes(model, points, rest);
    size_t at = 0;
    std::erase_if(rest, [&](const OpenEdge &) { return sizes[at++] < kSeamPiece; });
    Result result;
    result.skirted = uint32_t(flaps.size());
    for (const Flap &flap : joins(rest))
        if (glm::distance(flap.edge.pa, flap.ta) > 1e-3f || glm::distance(flap.edge.pb, flap.tb) > 1e-3f)
            flaps.push_back(flap), ++result.joined;

    // New vertices at the end of their buffers, new triangles per object.
    std::vector<std::vector<uint16_t>> added(model.objects.size());
    std::vector<uint32_t> buffer_end(model.buffers.size());
    for (size_t b = 0; b < model.buffers.size(); ++b)
        buffer_end[b] = uint32_t(model.buffers[b].vertices.size() / model.buffers[b].stride);
    for (const Flap &flap : flaps)
    {
        const uint32_t o = flap.edge.a.object;
        auto &object = model.objects[o];
        Buffer &buffer = model.buffers[object.vertex_buffer];
        const uint32_t first_new = uint32_t(buffer.vertices.size() / buffer.stride);
        if (first_new + 2 - object.first_vertex > 0x10000u)
        {
            ++result.refused;
            continue;
        }
        for (const auto &[corner, from, to] :
             {std::tuple{flap.edge.a, flap.edge.pa, flap.ta}, std::tuple{flap.edge.b, flap.edge.pb, flap.tb}})
        {
            const size_t at = buffer.vertices.size();
            buffer.vertices.resize(at + buffer.stride);
            std::memcpy(&buffer.vertices[at],
                        &buffer.vertices[size_t(object.first_vertex + corner.vertex) * buffer.stride], buffer.stride);
            const uint32_t vertex = uint32_t(at / buffer.stride);
            position(buffer, vertex) = to;
            for (uint32_t set = 0; set < buffer.uv_sets; ++set)
                uv(buffer, vertex, set) += uvStep(model, flap.edge.triangle, o, set, to - from);
        }
        const auto a = uint16_t(flap.edge.a.vertex), b = uint16_t(flap.edge.b.vertex);
        const auto ta = uint16_t(first_new - object.first_vertex), tb = uint16_t(first_new + 1 - object.first_vertex);
        // The strip runs along the edge the other way round, as a neighbour of its triangle would.
        if (flap.ta != flap.edge.pa)
            added[o].insert(added[o].end(), {b, a, ta}), ++result.triangles;
        if (flap.tb != flap.edge.pb)
            added[o].insert(added[o].end(), {b, ta, tb}), ++result.triangles;
        result.vertices += 2;
        object.vertex_count = std::max(object.vertex_count, first_new + 2 - object.first_vertex);
    }

    // The triangle array again, each object's new triangles after its own; triangles of no object stay in place.
    std::vector<uint32_t> order(model.objects.size());
    for (uint32_t o = 0; o < order.size(); ++o)
        order[o] = o;
    std::ranges::sort(order, {}, [&](uint32_t o) { return model.objects[o].first_triangle; });
    std::vector<uint16_t> triangles;
    triangles.reserve(model.triangles.size() + 3 * size_t(result.triangles));
    uint32_t copied = 0;
    for (const uint32_t o : order)
    {
        auto &object = model.objects[o];
        if (const uint32_t end = object.first_triangle + object.triangle_count; end > copied)
        {
            triangles.insert(triangles.end(), model.triangles.begin() + 3 * size_t(copied),
                             model.triangles.begin() + 3 * size_t(end));
            copied = end;
        }
        object.first_triangle += uint32_t(triangles.size() / 3) - copied;
        triangles.insert(triangles.end(), added[o].begin(), added[o].end());
        object.triangle_count += uint32_t(added[o].size() / 3);
    }
    triangles.insert(triangles.end(), model.triangles.begin() + 3 * size_t(copied), model.triangles.end());
    model.triangles = std::move(triangles);
    return result;
}

} // namespace storm::geometry::open_edges
