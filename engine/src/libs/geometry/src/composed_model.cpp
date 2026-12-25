#include "composed_model.hpp"

#include "geom_texture_names.hpp"
#include "lods.hpp"
#include "mesh_lods.hpp"
#include "rdf.h"
#include "texture_base_name.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

namespace storm::geometry
{
namespace
{
constexpr size_t kMaxVertices = 65535; // of an object: its triangles count them in 16 bits

// The arrays of a model file one after another; every one is checked against the bytes left before it is taken.
class Arrays
{
  public:
    explicit Arrays(std::span<const char> bytes) : left_(bytes)
    {
    }
    template <typename T> std::vector<T> Take(int32_t count, const char *what)
    {
        if (count < 0 || size_t(count) > left_.size() / sizeof(T))
            throw std::runtime_error(fmt::format("the file ends before its {} ({})", what, count));
        std::vector<T> out(static_cast<size_t>(count));
        if (count > 0)
            std::memcpy(out.data(), left_.data(), out.size() * sizeof(T));
        left_ = left_.subspan(out.size() * sizeof(T));
        return out;
    }

  private:
    std::span<const char> left_;
};

struct Buffer
{
    int32_t type = 0;
    size_t stride = 0;
    std::vector<uint8_t> vertices;
};

struct Model
{
    std::vector<char> strings;
    std::vector<std::string> textures; // per slot, as GEOM would load it
    std::vector<RDF_MATERIAL> materials;
    std::vector<RDF_OBJECT> objects;
    std::vector<int32_t> drawn;                  // the objects a composed model takes
    std::vector<std::array<float, 2>> densities; // theirs (UvDensities)
    std::vector<RDF_TRIANGLE> triangles;
    std::vector<Buffer> buffers;
    scene_data::ModelSidecar look;

    std::string_view Text(int32_t offset) const
    {
        if (offset < 0 || size_t(offset) >= strings.size())
            throw std::runtime_error("a name outside the file's names");
        const size_t most = strings.size() - size_t(offset);
        const size_t length = strnlen(strings.data() + offset, most);
        if (length == most)
            throw std::runtime_error("a name without its end");
        return {strings.data() + offset, length};
    }
};

void CheckObject(const Model &model, const RDF_OBJECT &object)
{
    const auto inside = [](int32_t first, int32_t count, size_t size) {
        return first >= 0 && count >= 0 && size_t(first) + size_t(count) <= size;
    };
    if (object.material < 0 || size_t(object.material) >= model.materials.size())
        throw std::runtime_error("an object of no material");
    if (object.vertex_buff < 0 || size_t(object.vertex_buff) >= model.buffers.size())
        throw std::runtime_error("an object of no vertex buffer");
    const Buffer &buffer = model.buffers[size_t(object.vertex_buff)];
    if (!inside(object.svertex, object.nvertices, buffer.vertices.size() / buffer.stride) ||
        !inside(object.striangle, object.ntriangles, model.triangles.size()))
        throw std::runtime_error("an object outside the file's vertices or triangles");
    if (size_t(object.nvertices) > kMaxVertices)
        throw std::runtime_error("an object of more vertices than its triangles can count");
    for (int32_t t = 0; t < object.ntriangles; ++t)
        for (const unsigned short corner : model.triangles[size_t(object.striangle + t)].vindex)
            if (corner >= object.nvertices)
                throw std::runtime_error("a triangle outside its object's vertices");
}

// How dense the object's first and second texture coordinates lie on it (0: none).
std::array<float, 2> UvDensities(const Model &model, const RDF_OBJECT &object)
{
    const Buffer &buffer = model.buffers[size_t(object.vertex_buff)];
    const uint8_t *vertices = buffer.vertices.data() + size_t(object.svertex) * buffer.stride;
    const auto density = [&](size_t uv_offset) {
        if (uv_offset + sizeof(glm::vec2) > buffer.stride)
            return 0.0f;
        std::vector<foliage::UvTriangle> triangles;
        for (int32_t t = 0; t < object.ntriangles; ++t)
        {
            std::array<glm::vec3, 3> corners;
            std::array<glm::vec2, 3> uv;
            for (size_t c = 0; c < 3; ++c)
            {
                const uint8_t *vertex =
                    vertices + size_t(model.triangles[size_t(object.striangle + t)].vindex[c]) * buffer.stride;
                std::memcpy(&corners[c], vertex + offsetof(RDF_VERTEX0, pos), sizeof(glm::vec3));
                std::memcpy(&uv[c], vertex + uv_offset, sizeof(glm::vec2));
            }
            // One that lies on a single point of the texture shows any level of it alike.
            if (const auto triangle = foliage::MakeUvTriangle(corners, uv); triangle.density > 1e-4f)
                triangles.push_back(triangle);
        }
        return foliage::UvDensity(std::move(triangles));
    };
    return {density(offsetof(RDF_VERTEX0, tu0)), density(offsetof(RDF_VERTEX1, tu1))};
}

Model ReadModel(PartFile file)
{
    if (!file.bytes)
        throw std::runtime_error("the file cannot be read");
    Arrays arrays(*file.bytes);
    const RDF_HEAD head = arrays.Take<RDF_HEAD>(1, "header")[0];
    if (!RdfVersionSupported(head.version))
        throw std::runtime_error("not a model file of a version the engine reads");
    Model model;
    model.look = std::move(file.materials);
    model.strings = arrays.Take<char>(head.name_size, "names");
    arrays.Take<int32_t>(head.names, "name indices");
    std::vector<std::string_view> slots;
    for (const int32_t name : arrays.Take<int32_t>(head.ntextures, "textures"))
        slots.push_back(model.Text(name));
    model.materials = arrays.Take<RDF_MATERIAL>(head.nmaterials, "materials");
    std::vector<bool> referenced(slots.size(), false);
    for (const RDF_MATERIAL &material : model.materials)
        for (int stage = 0; stage < 4; ++stage)
            if (material.texture_type[stage] != TEXTURE_NONE && material.texture[stage] >= 0)
            {
                if (size_t(material.texture[stage]) >= slots.size())
                    throw std::runtime_error("a material of no texture");
                referenced[size_t(material.texture[stage])] = true;
            }
    for (const int32_t slot : TextureSlotsToLoad(slots, referenced))
        model.textures.emplace_back(slot >= 0 ? slots[size_t(slot)] : std::string_view());
    arrays.Take<RDF_LIGHT>(head.nlights, "lights");
    arrays.Take<RDF_LABEL>(head.nlabels, "labels");
    model.objects = arrays.Take<RDF_OBJECT>(head.nobjects, "objects");
    model.triangles = arrays.Take<RDF_TRIANGLE>(head.ntriangles, "triangles");
    const auto buffers = arrays.Take<RDF_VERTEXBUFF>(head.nvrtbuffs, "vertex buffers");
    for (const RDF_VERTEXBUFF &buffer : buffers)
        model.buffers.push_back({buffer.type, size_t(RdfVertexStride(head.version, buffer.type)),
                                 arrays.Take<uint8_t>(buffer.size, "vertices")});

    std::vector<std::string_view> names;
    for (const RDF_OBJECT &object : model.objects)
        names.push_back(model.Text(object.name));
    const MeshLods lods = FindMeshLods(names);
    for (size_t o = 0; o < model.objects.size(); ++o)
    {
        const RDF_OBJECT &object = model.objects[o];
        if (!(object.flags & VISIBLE) || object.ntriangles == 0 || (lods.chain[o] >= 0 && lods.level[o] > 0))
            continue;
        CheckObject(model, object);
        if (model.buffers[size_t(object.vertex_buff)].type & 4)
            throw std::runtime_error("an animated object: it moves by itself");
        model.drawn.push_back(int32_t(o));
        model.densities.push_back(UvDensities(model, object));
    }
    return model;
}

// All that makes two objects draw alike.
struct Look
{
    int32_t flags = 0, vertices = 0; // the object's flags, its vertices' type
    std::array<float, 4> numbers{};  // the material's diffuse, specular, gloss, self illumination
    std::array<int32_t, 4> texture_types{};
    std::array<std::string, 4> textures;
    std::optional<scene_data::ModelMaterial> material;
    std::optional<scene_data::PresetMaterial> preset;

    bool operator==(const Look &) const = default;
};

Look LookOf(const Model &model, const RDF_OBJECT &object, const std::string &preset)
{
    Look look;
    look.flags = object.flags;
    look.vertices = model.buffers[size_t(object.vertex_buff)].type;
    const RDF_MATERIAL &material = model.materials[size_t(object.material)];
    look.numbers = {material.diffuse, material.specular, material.gloss, material.selfIllum};
    for (size_t stage = 0; stage < 4; ++stage)
        if (material.texture_type[stage] != TEXTURE_NONE && material.texture[stage] >= 0)
        {
            look.texture_types[stage] = material.texture_type[stage];
            look.textures[stage] = model.textures[size_t(material.texture[stage])];
        }
    const std::string name(model.Text(object.name));
    if (const auto own = model.look.models.find(name); own != model.look.models.end())
        look.material = own->second;
    if (const auto variant = model.look.texture_presets.find(preset); variant != model.look.texture_presets.end())
        if (const auto own = variant->second.find(name); own != variant->second.end())
            look.preset = own->second;
    return look;
}

// Notes how dense the look's textures lie on an object of `density` (UvDensities). The materials that lay their maps
// in ways of their own (layers, puddles, the world map) leave theirs unknown.
void NoteDensities(std::map<std::string, float> &known, const Look &look, std::array<float, 2> density)
{
    if (look.material &&
        (look.material->layer_material || look.material->puddle_material || look.material->wdm_material))
        density = {0.0f, 0.0f};
    const auto note = [&](const std::string &texture, float value) {
        if (texture.empty())
            return;
        const auto [entry, fresh] = known.try_emplace(TextureBaseName(texture), value);
        if (!fresh)
            entry->second = std::min(entry->second, value);
    };
    const auto albedo = [&](const std::string &texture, const std::optional<std::array<float, 4>> &region) {
        note(texture, density[0] * (region ? std::min(std::abs((*region)[0]), std::abs((*region)[1])) : 1.0f));
    };
    for (size_t stage = 0; stage < look.textures.size(); ++stage)
        note(look.textures[stage], density[stage == 0 ? 0 : 1]);
    if (look.material)
    {
        albedo(look.material->albedo_texture, look.material->albedo_uv);
        for (const std::string *map :
             {&look.material->normal_texture, &look.material->rma_texture, &look.material->emission_texture})
            note(*map, density[0]);
    }
    if (look.preset)
    {
        albedo(look.preset->albedo_texture.value_or(""), look.preset->albedo_uv);
        note(look.preset->normal_texture.value_or(""), density[0]);
        note(look.preset->rma_texture.value_or(""), density[0]);
        note(look.preset->ao_texture.value_or(std::nullopt).value_or(""), density[1]);
    }
}

struct Box
{
    glm::vec3 low{std::numeric_limits<float>::max()}, high{std::numeric_limits<float>::lowest()};
    void Add(const glm::vec3 &point)
    {
        low = glm::min(low, point);
        high = glm::max(high, point);
    }
    glm::vec3 Center() const
    {
        return (low + high) * 0.5f;
    }
};

struct Object
{
    size_t look;
    std::string name;
    std::vector<uint8_t> vertices;
    std::vector<uint16_t> corners;
    Box box;
};

void Append(Object &to, const Model &model, const RDF_OBJECT &object, const glm::mat4 &place)
{
    const Buffer &buffer = model.buffers[size_t(object.vertex_buff)];
    const size_t stride = buffer.stride, first = to.vertices.size() / stride;
    const uint8_t *from = buffer.vertices.data() + size_t(object.svertex) * stride;
    to.vertices.insert(to.vertices.end(), from, from + size_t(object.nvertices) * stride);
    const glm::mat3 turn(place);
    const bool mirrored = glm::determinant(turn) < 0.0f;
    const glm::mat3 normals = glm::transpose(glm::inverse(turn));
    for (size_t v = first; v < to.vertices.size() / stride; ++v)
    {
        RDF_VERTEX0 vertex; // every plain vertex starts with it
        std::memcpy(&vertex, to.vertices.data() + v * stride, sizeof(vertex));
        vertex.pos = glm::vec3(place * glm::vec4(vertex.pos, 1.0f));
        if (const glm::vec3 normal = normals * vertex.norm; glm::dot(normal, normal) > 0.0f)
            vertex.norm = glm::normalize(normal);
        std::memcpy(to.vertices.data() + v * stride, &vertex, sizeof(vertex));
        to.box.Add(vertex.pos);
    }
    for (int32_t t = 0; t < object.ntriangles; ++t)
    {
        const auto &corners = model.triangles[size_t(object.striangle + t)].vindex;
        for (const size_t corner : mirrored ? std::array<size_t, 3>{0, 2, 1} : std::array<size_t, 3>{0, 1, 2})
            to.corners.push_back(uint16_t(first + corners[corner]));
    }
}

template <typename T> void Put(std::vector<char> &out, std::span<const T> values)
{
    const auto *bytes = reinterpret_cast<const char *>(values.data());
    out.insert(out.end(), bytes, bytes + values.size_bytes());
}
template <typename T> void Put(std::vector<char> &out, const std::vector<T> &values)
{
    Put(out, std::span<const T>(values));
}

// The model file of the objects: one vertex buffer per type of vertex.
std::vector<char> WriteModel(const std::vector<Object> &objects, const std::vector<Look> &looks)
{
    std::vector<char> strings(1, '\0');
    const auto text = [&](const std::string &value) {
        const auto at = int32_t(strings.size());
        strings.insert(strings.end(), value.c_str(), value.c_str() + value.size() + 1);
        return at;
    };
    std::vector<int32_t> texture_names;
    std::map<std::string, int32_t> texture_slots;
    std::vector<RDF_MATERIAL> materials;
    for (const Look &look : looks)
    {
        RDF_MATERIAL material{};
        material.diffuse = look.numbers[0];
        material.specular = look.numbers[1];
        material.gloss = look.numbers[2];
        material.selfIllum = look.numbers[3];
        for (size_t stage = 0; stage < 4; ++stage)
        {
            material.texture_type[stage] = RDF_TEXTURE_TYPE(look.texture_types[stage]);
            material.texture[stage] = -1;
            if (look.texture_types[stage] == TEXTURE_NONE)
                continue;
            const auto [slot, fresh] = texture_slots.try_emplace(look.textures[stage], int32_t(texture_names.size()));
            if (fresh)
                texture_names.push_back(text(slot->first));
            material.texture[stage] = slot->second;
        }
        materials.push_back(material);
    }

    std::vector<RDF_VERTEXBUFF> buffers;
    std::vector<int32_t> filled;          // vertices of each buffer so far
    std::map<int32_t, int32_t> buffer_of; // by vertex type
    std::vector<RDF_OBJECT> table;
    int32_t triangles = 0;
    Box whole;
    for (const Object &object : objects)
    {
        const int32_t type = looks[object.look].vertices;
        const auto [buffer, fresh] = buffer_of.try_emplace(type, int32_t(buffers.size()));
        if (fresh)
        {
            buffers.push_back({type, 0});
            filled.push_back(0);
        }
        const auto count = int32_t(object.vertices.size() / size_t(RdfVertexStride(RDF_VERSION, type)));
        RDF_OBJECT out{};
        out.name = text(object.name);
        out.flags = looks[object.look].flags;
        out.center = object.box.Center();
        out.radius = glm::distance(object.box.low, object.box.high) * 0.5f;
        out.vertex_buff = buffer->second;
        out.ntriangles = int32_t(object.corners.size() / 3);
        out.striangle = triangles;
        out.nvertices = count;
        out.svertex = filled[size_t(buffer->second)];
        out.material = int32_t(object.look);
        table.push_back(out);
        triangles += out.ntriangles;
        filled[size_t(buffer->second)] += count;
        buffers[size_t(buffer->second)].size += int32_t(object.vertices.size());
        whole.Add(object.box.low);
        whole.Add(object.box.high);
    }

    RDF_HEAD head{};
    head.version = RDF_VERSION;
    head.flags = FLAGS_VISIBLE_PRESENT;
    head.name_size = int32_t(strings.size());
    head.ntextures = int32_t(texture_names.size());
    head.nmaterials = int32_t(materials.size());
    head.nobjects = int32_t(table.size());
    head.ntriangles = triangles;
    head.nvrtbuffs = int32_t(buffers.size());
    if (!table.empty())
    {
        head.bbox_size = whole.high - whole.low;
        head.bbox_center = whole.Center();
        head.radius = glm::length(head.bbox_size) * 0.5f;
    }
    std::vector<char> out;
    Put(out, std::span<const RDF_HEAD>(&head, 1));
    Put(out, strings);
    Put(out, texture_names);
    Put(out, materials);
    Put(out, table);
    for (const Object &object : objects)
        Put(out, object.corners);
    Put(out, buffers);
    for (const RDF_VERTEXBUFF &buffer : buffers)
        for (const Object &object : objects)
            if (looks[object.look].vertices == buffer.type)
                Put(out, object.vertices);
    return out;
}

} // namespace

ComposedModel Compose(std::span<const ModelPart> parts, const ReadPart &read)
{
    ComposedModel composed;
    std::map<std::string, std::optional<Model>> models; // by name; nothing: left out, said once
    std::vector<Look> looks;
    std::vector<Object> objects;
    std::vector<size_t> open; // per look: the object that takes more of it
    std::map<std::pair<const Model *, std::string>, std::vector<size_t>> known; // the looks of a model's drawn objects
    for (const ModelPart &part : parts)
    {
        const auto [entry, fresh] = models.try_emplace(part.model);
        if (fresh)
            try
            {
                entry->second = ReadModel(read(part.model));
            }
            catch (const std::exception &error)
            {
                composed.problems.push_back(fmt::format("{} is left out: {}", part.model, error.what()));
            }
        if (!entry->second)
            continue;
        const Model &model = *entry->second;
        const auto [looks_of, unseen] = known.try_emplace({&model, part.preset});
        if (unseen)
        {
            if (!part.preset.empty() && !model.look.texture_presets.contains(part.preset))
                composed.problems.push_back(fmt::format(
                    "{} has no texture preset '{}': drawn with its default textures", part.model, part.preset));
            for (const int32_t o : model.drawn)
            {
                Look look = LookOf(model, model.objects[size_t(o)], part.preset);
                const auto same = std::ranges::find(looks, look);
                looks_of->second.push_back(size_t(same - looks.begin()));
                if (same == looks.end())
                {
                    looks.push_back(std::move(look));
                    open.push_back(SIZE_MAX);
                }
            }
        }
        // The placement's largest scale: how much looser the textures lie than on the part's own model.
        const glm::mat3 turn(part.place);
        const float scale = std::max({glm::length(turn[0]), glm::length(turn[1]), glm::length(turn[2])});
        for (size_t d = 0; d < model.drawn.size(); ++d)
        {
            const RDF_OBJECT &object = model.objects[size_t(model.drawn[d])];
            const size_t look = looks_of->second[d];
            NoteDensities(composed.uv_density, looks[look],
                          {model.densities[d][0] / scale, model.densities[d][1] / scale});
            const size_t stride = size_t(RdfVertexStride(RDF_VERSION, looks[look].vertices));
            const bool lamp = looks[look].material && looks[look].material->fonar;
            if (lamp || open[look] == SIZE_MAX ||
                objects[open[look]].vertices.size() / stride + size_t(object.nvertices) > kMaxVertices)
            {
                open[look] = objects.size();
                // A name of its own: a material file knows an object by it.
                objects.push_back({look, fmt::format("{}#{}", model.Text(object.name), objects.size()), {}, {}, {}});
            }
            Object &to = objects[open[look]];
            Append(to, model, object, part.place);
            ++composed.objects;
            if (lamp)
            {
                scene_data::ModelMaterial own = *looks[look].material;
                // From the centre the written object has to where its glow was.
                const glm::vec3 glow =
                    object.center + glm::vec3(own.fonar->offset[0], own.fonar->offset[1], own.fonar->offset[2]);
                const glm::vec3 offset = glm::vec3(part.place * glm::vec4(glow, 1.0f)) - to.box.Center();
                own.fonar->offset = {offset.x, offset.y, offset.z};
                composed.materials.models[to.name] = std::move(own);
            }
        }
        ++composed.placed;
    }
    auto &placed_looks = composed.materials.texture_presets[kComposedPreset];
    for (const Object &object : objects)
    {
        const Look &look = looks[object.look];
        if (look.material && !look.material->fonar)
            composed.materials.models[object.name] = *look.material;
        if (look.preset)
            placed_looks[object.name] = *look.preset;
    }
    composed.written = objects.size();
    composed.bytes = WriteModel(objects, looks);
    return composed;
}

} // namespace storm::geometry
