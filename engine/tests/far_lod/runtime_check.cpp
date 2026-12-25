// The actual GEOM loader and GeomFarLod runtime, with only their external services replaced.
// PostBake keeps the production lambda: tests explicitly advance Load/Bake or drop the queue.
#include "geom.h"
#include "geom_texture_names.hpp"
#include <storm/render/effects_halo.hpp>
#include <storm/render/frame_owner.hpp>
#include <storm/render/far_lod.hpp>
#include <storm/render/shadow_casters.hpp>
#include <storm/render/texture_cache.hpp>
#include <storm/scene_data/scene_data.hpp>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/base_sink.h>
#include <mutex>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <new>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <catch2/catch.hpp>

namespace fixture
{
size_t allocations = 0, fail_size = 0, failures = 0;
bool count_allocations = false;
const void *watched_source = nullptr;
bool source_released = false;
void release(void *p) noexcept
{
    if (p && p == watched_source)
        source_released = true;
    std::free(p);
}
void *allocate(size_t size)
{
    if (count_allocations)
        ++allocations;
    if (fail_size && size == fail_size)
    {
        fail_size = 0;
        ++failures;
        throw std::bad_alloc();
    }
    if (void *p = std::malloc(std::max(size, size_t{1})))
        return p;
    throw std::bad_alloc();
}
struct Posted
{
    std::shared_ptr<storm::fx::detail::BakeState> state;
    storm::fx::BakeStep step;
};
std::vector<Posted> queue;
size_t posts = 0, parallel_calls = 0;
bool cancel_on_parallel = false;
std::shared_ptr<storm::fx::detail::BakeState> running;
void run()
{
    REQUIRE(queue.size() == 1); // expected exactly one queued production job
    Posted job = std::move(queue.front());
    queue.clear();
    REQUIRE(!job.state->cancelled); // attempted to execute a cancelled job
    running = job.state;
    // The bake may throw (an injected allocation failure): its caller expects that, not a failed check.
    if (!job.step(storm::fx::BakeStage::Load))
    {
        const bool baked = job.step(storm::fx::BakeStage::Bake);
        REQUIRE(baked);
    }
    running.reset();
}
enum class Read
{
    Missing,
    Damaged,
    Throw,
    Hit
};
Read read = Read::Missing;
bool write_throw = false, write_false = false;
uint64_t written_key = 0; // the key and the data of the last cache write
std::vector<uint8_t> written;
class Errors final : public spdlog::sinks::base_sink<std::mutex>
{
  public:
    std::vector<std::string> messages;
    std::vector<std::string> lines; // every level the logger passes
    bool has(std::string_view text) const
    {
        return std::ranges::any_of(messages,
                                   [&](const auto &message) { return message.find(text) != std::string::npos; });
    }

  protected:
    void sink_it_(const spdlog::details::log_msg &message) override
    {
        lines.emplace_back(message.payload.data(), message.payload.size());
        if (message.level >= spdlog::level::err)
            messages.emplace_back(message.payload.data(), message.payload.size());
    }
    void flush_() override
    {
    }
};
std::shared_ptr<Errors> errors;
bool detailed = false;

size_t reads = 0, writes = 0;
std::vector<uint8_t> payload;
void resetCache(Read mode = Read::Missing)
{
    read = mode;
    write_throw = write_false = false;
    reads = writes = 0;
    parallel_calls = 0;
    errors->messages.clear();
}
class Owner final : public storm::render::FrameOwner
{
  public:
    std::vector<storm::render::FrameClient *> clients;
    void AddClient(storm::render::FrameClient *c, int) override
    {
        REQUIRE(std::find(clients.begin(), clients.end(), c) == clients.end()); // duplicate frame registration
        clients.push_back(c);
    }
    void RemoveClient(storm::render::FrameClient *c) override
    {
        auto i = std::find(clients.begin(), clients.end(), c);
        REQUIRE(i != clients.end()); // missing frame client on destruction
        clients.erase(i);
    }
    void frame()
    {
        for (auto *c : clients)
            c->OnFrameBegin({});
    }
    storm::render::SurfaceMetrics Surface() const override
    {
        return {};
    }
    GameTarget CurrentGameTarget() const override
    {
        return {};
    }
    bool DeviceReady() const override
    {
        return true;
    }
    storm::render::TextureId CreateTexture(const storm::render::TextureDesc &, std::span<const std::byte>) override
    {
        return 0;
    }
    bool UpdateTexture(storm::render::TextureId, uint16_t, uint16_t, uint16_t, uint16_t,
                       std::span<const std::byte>) override
    {
        return false;
    }
    void DestroyTexture(storm::render::TextureId) override
    {
    }
    uint16_t BgfxTexture(storm::render::TextureId) const override
    {
        return 0xffff;
    }
    bool IsFormatSupported(storm::render::PixelFormat) const override
    {
        return false;
    }
    storm::render::GamePicture AcquireGamePicture(std::string_view) override
    {
        return {};
    }
    storm::render::GamePicture QueryGamePicture(std::string_view) override
    {
        return {};
    }
    void ReleaseGamePicture(std::string_view) override
    {
    }
} owner;

class Service final : public GEOM_SERVICE
{
  public:
    std::filesystem::path file;
    std::filesystem::path colours; // the light set's vertex colour file (.col), served for any name ending in .col
    std::vector<std::vector<uint8_t>> indices, vertices;
    size_t creates = 0, progress_creates = 0, readbacks = 0, draws = 0, releases = 0;
    int32_t drawn_triangles = 0;
    bool throw_readback = false;
    size_t fail_create = 0, fail_lock = 0;
    size_t read_end = 0; // where the last read of the model ended, and whether every read was whole
    bool short_read = false;
    GEOM_FILE OpenFile(const char *name) override
    {
        const std::string_view requested(name);
        const bool col = requested.size() > 4 && requested.substr(requested.size() - 4) == ".col";
        if (col && colours.empty())
            return {};
        std::ifstream in(col ? colours : file, std::ios::binary);
        return {std::make_shared<const std::vector<char>>(std::istreambuf_iterator<char>(in),
                                                          std::istreambuf_iterator<char>())};
    }
    bool ReadFile(GEOM_FILE &f, void *data, int32_t bytes) override
    {
        const bool whole = f.position + size_t(bytes) <= f.size();
        if (bytes && whole)
            std::memcpy(data, f.bytes->data() + f.position, size_t(bytes));
        f.position += size_t(bytes);
        read_end = f.position;
        short_read |= !whole;
        return whole;
    }
    void CloseFile(GEOM_FILE &f) override
    {
        f = {};
    }
    void *malloc(int32_t bytes) override
    {
        return std::calloc(std::max(bytes, 1), 1);
    }
    void free(void *p) override
    {
        std::free(p);
    }
    std::vector<std::string> textures; // every name CreateTexture was asked for
    GEOS::ID CreateTexture(const char *name, const char *) override
    {
        textures.emplace_back(name);
        return -1;
    }
    std::string TextureFile(const char *) const override
    {
        return {};
    }
    GEOS::ID MissingTexture() override
    {
        return -1;
    }
    void ReleaseTexture(GEOS::ID) override
    {
    }
    std::vector<float> materials; // the diffuse of each material set while record_draws
    void SetMaterial(const GEOS::MATERIAL &material) override
    {
        if (record_draws)
            materials.push_back(material.diffuse);
    }
    bool model_materials = false;
    bool ModelMaterials() const override
    {
        return model_materials;
    }
    std::string placeholder; // "object texture" that draws `drawn_as` instead
    const char *PlaceholderDrawnAs(const char *, const char *object, const char *texture) const override
    {
        return !placeholder.empty() && placeholder == std::string(object) + " " + texture ? "drawn/as.dds" : nullptr;
    }
    std::string material_file; // the JSON beside every model
    storm::scene_data::ModelSidecar ReadMaterials(const char *, storm::scene_data::Report &report) override
    {
        return material_file.empty() ? storm::scene_data::ModelSidecar{}
                                     : storm::scene_data::ParseModelSidecar(material_file, report);
    }
    std::optional<storm::scene_data::MeshLodProfile> lod_profile; // the game's only profile
    const storm::scene_data::MeshLodProfile *MeshLodProfile(const std::string &) override
    {
        return lod_profile ? &*lod_profile : nullptr;
    }
    std::vector<std::string> maps; // every name CreateMaterialTexture was asked for
    std::string missing_map;       // the one of them the game does not ship
    GEOS::ID material_texture = -1;
    GEOS::ID CreateMaterialTexture(const char *name, bool, const char *) override
    {
        maps.emplace_back(name);
        return name == missing_map ? -1 : material_texture;
    }
    bool MakeText(const storm::scene_data::TextLocator &, const std::string &, const char *, GEOS::ID &,
                  GEOS::ID &) override
    {
        return false;
    }
    GEOS::ID CreatePaintedDecor(const std::string &, const std::array<uint8_t, 3> &, const char *) override
    {
        return -1;
    }
    glm::vec3 EyeInModel() const override
    {
        return {};
    }
    void DeclareEmissionMap(GEOS::ID) override
    {
    }
    std::optional<std::vector<storm::fx::HaloEmitter>> MeasureHaloEmitters(GEOS::ID,
                                                                           std::span<const storm::fx::HaloTriangle>,
                                                                           float, float) override
    {
        return std::nullopt;
    }
    std::vector<std::array<std::array<std::string, 3>, 3>> layer_sets; // the files of each set asked for
    std::shared_ptr<storm::render::EffectsLayerSet> CreateLayerSet(
        const std::array<std::array<std::string, 3>, 3> &files, const char *) override
    {
        layer_sets.push_back(files);
        return nullptr;
    }
    const storm::geometry::Painting *PaintingOf(const char *) override
    {
        return nullptr;
    }
    bool CreatePaintedMaps(storm::render::EffectsPaintedGround &, const char *) override
    {
        return false;
    }
    std::vector<GEOS::ID> surface_colours; // the colour texture of each surface set in place of its material's
    std::vector<float> surface_tilings;    // the base tiling of each surface set
    void SetSurface(const GEOS::SURFACE *surface) override
    {
        if (surface)
            surface_tilings.push_back(surface->layer_tiling[0]);
        if (surface && surface->albedo >= 0)
            surface_colours.push_back(surface->albedo);
    }
    void SetLodFade(float, bool) override
    {
    }
    void SetSway(const storm::render::EffectsSway *) override
    {
    }
    GEOS::ID CreateVertexBuffer(int32_t, int32_t size) override
    {
        vertices.emplace_back(size_t(size));
        return int32_t(vertices.size() - 1);
    }
    GEOS::ID CreatePaintedVertexBuffer(int32_t size) override
    {
        return CreateVertexBuffer(0, size);
    }
    void *LockVertexBuffer(GEOS::ID id) override
    {
        return vertices.at(size_t(id)).data();
    }
    const void *ReadVertexBuffer(GEOS::ID id) override
    {
        return vertices.at(size_t(id)).data();
    }
    bool serve_indices = false; // ReadIndexBuffer gives the buffer (AppendTriangles); else nothing
    const void *ReadIndexBuffer(GEOS::ID id) override
    {
        ++readbacks;
        if (throw_readback)
            throw std::runtime_error("readback forbidden");
        return serve_indices ? indices.at(size_t(id)).data() : nullptr;
    }
    void UnlockVertexBuffer(GEOS::ID) override
    {
    }
    void ReleaseVertexBuffer(GEOS::ID) override
    {
    }
    GEOS::ID CreateIndexBuffer(int32_t size, bool progress = true) override
    {
        ++creates;
        progress_creates += progress;
        if (creates == fail_create)
            return -1;
        indices.emplace_back(size_t(size));
        return int32_t(indices.size() - 1);
    }
    void *LockIndexBuffer(GEOS::ID id) override
    {
        if (id == -1 || creates == fail_lock)
            return nullptr;
        return indices.at(size_t(id)).data();
    }
    void UnlockIndexBuffer(GEOS::ID) override
    {
    }
    void ReleaseIndexBuffer(GEOS::ID) override
    {
        ++releases;
    }
    void SetIndexBuffer(GEOS::ID) override
    {
    }
    void SetVertexBuffer(int32_t, GEOS::ID) override
    {
    }
    bool record_draws = false; // keep the triangle counts of the draws in `drawn` (allocates)
    std::vector<int32_t> drawn;
    void DrawIndexedPrimitive(int32_t, int32_t, int32_t, int32_t, int32_t triangles) override
    {
        ++draws;
        drawn_triangles = triangles;
        if (record_draws)
            drawn.push_back(triangles);
    }
    GEOS::ID CreateLight(GEOS::LIGHT) override
    {
        return -1;
    }
    void ActivateLight(GEOS::ID) override
    {
    }
    void SetCausticMode(bool) override
    {
    }
};

GeomFarLod::Source source(int n)
{
    GeomFarLod::Source s;
    s.name = "resource\\models\\islands\\host.gm";
    s.strides = {36};
    s.buffers.resize(1);
    for (int z = 0; z <= n; ++z)
        for (int x = 0; x <= n; ++x)
        {
            RDF_VERTEX0 vertex{};
            vertex.pos = {float(x), .1f * float((x + z) % 3), float(z)};
            vertex.norm = {0.f, 1.f, 0.f};
            vertex.tu0 = float(x) / n;
            vertex.tv0 = float(z) / n;
            const auto *p = reinterpret_cast<const uint8_t *>(&vertex);
            s.buffers[0].insert(s.buffers[0].end(), p, p + sizeof(vertex));
        }
    for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x)
        {
            const auto a = uint16_t(z * (n + 1) + x), b = uint16_t(a + 1), c = uint16_t(a + n + 1), d = uint16_t(c + 1);
            s.triangles.insert(s.triangles.end(), {a, c, b, b, c, d});
        }
    s.objects.push_back({0, 0, uint32_t((n + 1) * (n + 1)), 0, uint32_t(n * n * 2)});
    return s;
}
void seed(const GeomFarLod::Source &s)
{
    const storm::geometry::far_lod::MeshBuffer b{s.buffers[0].data(), 36, s.objects[0].vertex_count};
    const auto lods = storm::geometry::far_lod::Build(s.objects, std::span(&b, 1), s.triangles);
    payload = storm::geometry::far_lod::Encode(lods);
}
void clean()
{
    REQUIRE(owner.clients.empty());                // far LOD frame client leaked
    REQUIRE(storm::render::far_lod::pending == 0); // pending far LOD jobs leaked
    REQUIRE(queue.empty());                        // queued work leaked
}
void cacheFailures()
{
    using namespace storm::render::far_lod;
    for (const Read mode : {Read::Missing, Read::Damaged, Read::Throw})
        for (const bool throws : {false, true})
        {
            resetCache(mode);
            write_throw = throws;
            write_false = !throws;
            Service srv;
            {
                GeomFarLod lod(source(4), srv);
                REQUIRE((queue.size() == 1 && owner.clients.size() == 1 &&
                         pending == 1)); // construction did not post/register
                const auto before = posts;
                for (int i = 0; i < 4; ++i)
                    REQUIRE(!lod.Ready());                      // unbaked LOD ready
                REQUIRE((posts == before && srv.creates == 0)); // Ready posted or installed work
                run();
                REQUIRE((reads == 1 && writes == 1 &&
                         parallel_calls > 0));               // cache failure did not build once after one read
                REQUIRE((!lod.Ready() && srv.creates == 0)); // Ready installed completed LODs outside frame begin
                owner.frame();
                REQUIRE(lod.Ready()); // cache write failure discarded successfully built LODs
                REQUIRE(errors->has(throws ? "keeping the in-memory LODs"
                                           : "cannot write the LODs")); // cache write fallback not logged at error
                if (mode == Read::Damaged)
                    REQUIRE(errors->has("does not decode")); // damaged cache fallback not logged at error
                if (mode == Read::Throw)
                    REQUIRE(errors->has("reading the cache entry")); // cache read failure not logged at error
                REQUIRE(srv.progress_creates == 0); // frame installation requested loading-screen progress
            }
            clean();
        }
    std::puts("CL15/18 runtime: damaged/read-throw cache read once; write-false/write-throw retain built LODs and log "
              "errors");
}
void lifecycle()
{
    using namespace storm::render::far_lod;
    resetCache();
    Service srv;
    {
        auto data = source(4);
        watched_source = data.triangles.data();
        source_released = false;
        GeomFarLod lod(std::move(data), srv);
        run();
        REQUIRE(source_released); // completed job retained its triangle source allocation before installation
        watched_source = nullptr;
        owner.frame();
    }
    clean();
    {
        GeomFarLod lod(source(4), srv);
        const auto initial = posts;
        queue.clear();             // the real guard's final release marks the real job dropped
        REQUIRE(!lod.Ready());     // dropped job ready
        REQUIRE(posts == initial); // Ready reposted a dropped job
        owner.frame();
        REQUIRE((posts == initial + 1 && queue.size() == 1 && pending == 1)); // frame did not retry dropped work
        run();
        owner.frame();
        REQUIRE((lod.Ready() && pending == 0)); // retried production job did not install
    }
    clean();
    {
        GeomFarLod lod(source(4), srv);
        const auto state = queue[0].state;
        pixels = 0;
        owner.frame();
        REQUIRE((state->cancelled && !lod.Ready())); // turning LOD off did not cancel queued production work
        queue.clear();
        pixels = 2;
        owner.frame();
        REQUIRE((queue.empty() && pending == 0 &&
                 !lod.Ready())); // disabled source was retained/reposted instead of released
    }
    clean();
    {
        GeomFarLod lod(source(4), srv);
        REQUIRE(queue.size() == 1); // destructor cancellation fixture not posted
    }
    REQUIRE(queue[0].state->cancelled); // destruction did not cancel bake ticket
    queue.clear();
    clean();
    {
        GeomFarLod lod(source(4), srv);
        const auto state = queue[0].state;
        cancel_on_parallel = true;
        bool cancelled = false;
        try
        {
            run();
        }
        catch (const storm::fx::BakeCancelled &)
        {
            cancelled = true;
            running.reset();
        }
        REQUIRE((cancelled && state->cancelled && !lod.Ready() &&
                 pending == 0)); // running production bake did not propagate cancellation after option shutdown
        pixels = 2;
    }
    clean();
    std::puts(
        "CL18 runtime: actual lambda queue drop/retry, queued/running cancellation, source release and destruction");
}
void installFailures()
{
    for (const bool lock : {false, true})
    {
        resetCache();
        Service srv;
        if (lock)
            srv.fail_lock = 1;
        else
            srv.fail_create = 1;
        {
            GeomFarLod lod(source(4), srv);
            run();
            owner.frame();
            REQUIRE(!lod.Ready());                   // failed index upload became ready
            REQUIRE(errors->has("no index buffer")); // index buffer failure fallback not logged at error
        }
        clean();
    }
    std::puts("CL17 runtime: static index buffer creation/lock failure is unready and logged at error");
}
void drawBoundary()
{
    using namespace storm::render::far_lod;
    auto s = source(40);
    seed(s);
    resetCache(Read::Hit);
    Service srv;
    {
        GeomFarLod lod(s, srv);
        run();
        REQUIRE((reads == 1 && writes == 0 && parallel_calls == 0)); // cache hit unexpectedly baked
        owner.frame();
        REQUIRE(lod.Ready()); // cache hit not installed at frame begin
        REQUIRE(
            (srv.creates == 1 + 3 && srv.progress_creates == 0)); // multi-cluster lists not preallocated for every pass
        GEOS::OBJECT object{};
        object.ntriangles = int32_t(s.objects[0].triangle_count);
        object.num_vertices = int32_t(s.objects[0].vertex_count);
        view.valid = true;
        view.forward[2] = 1;
        view.scale = 1;
        view.near_plane = 0;
        view.far_plane = 100000;
        const auto buffers = srv.creates;
        allocations = 0;
        count_allocations = true;
        bool okay = true;
        for (int iteration = 0; iteration < 12; ++iteration)
            for (int p = 0; p < kPasses; ++p)
            {
                pass = Pass(p);
                view.ortho = iteration % 2 == 0;
                view.camera[0] = float(iteration * 10);
                view.camera[2] = -100.f;
                view.pixels_per_unit = iteration % 3 ? .001f : 10000.f;
                view.near_plane = iteration % 4 ? 0.f : 10000.f;
                okay = lod.Ready() && lod.Draw(0, object, 36) && okay;
            }
        count_allocations = false;
        REQUIRE((okay && srv.draws > 0)); // multi-cluster draw route not exercised
        REQUIRE(srv.creates == buffers);  // Draw created an index buffer
        REQUIRE(allocations == 0);        // Ready/Draw allocated CPU memory across changed views and passes
    }
    clean();
    std::puts("CL17 runtime: all 3 passes, changing levels/cameras/depth slices: no Draw buffers or CPU allocations");
}

template <class T> void append(std::ofstream &out, const T &value)
{
    out.write(reinterpret_cast<const char *>(&value), sizeof(value));
}
// `texture`: one texture name in the file, its material's (none when empty).
void writeModel(const std::filesystem::path &path, const GeomFarLod::Source &s, int32_t version = RDF_VERSION,
                const std::string &texture = {})
{
    std::ofstream out(path, std::ios::binary);
    RDF_HEAD h{};
    h.version = version;
    h.flags = FLAGS_VISIBLE_PRESENT;
    h.name_size = int32_t(texture.empty() ? 1 : texture.size() + 2);
    h.ntextures = texture.empty() ? 0 : 1;
    h.nmaterials = h.nobjects = h.nvrtbuffs = 1;
    h.ntriangles = int32_t(s.triangles.size() / 3);
    h.radius = 100;
    append(out, h);
    out.put('\0');
    if (!texture.empty())
    {
        out.write(texture.c_str(), std::streamsize(texture.size() + 1));
        append(out, int32_t(1)); // its name's offset
    }
    RDF_MATERIAL material{};
    if (!texture.empty())
        material.texture_type[0] = TEXTURE_BASE; // the material draws it
    append(out, material);
    RDF_OBJECT object{};
    object.flags = VISIBLE;
    object.radius = 100;
    object.ntriangles = int32_t(s.objects[0].triangle_count);
    object.nvertices = int32_t(s.objects[0].vertex_count);
    append(out, object);
    out.write(reinterpret_cast<const char *>(s.triangles.data()), std::streamsize(s.triangles.size() * 2));
    RDF_VERTEXBUFF buffer{};
    buffer.type = int32_t(s.strides[0] - sizeof(RDF_VERTEX0)) / 8; // extra uv sets
    buffer.size = int32_t(s.buffers[0].size());
    append(out, buffer);
    out.write(reinterpret_cast<const char *>(s.buffers[0].data()), buffer.size);
}
// `colour` and `extra_uv`: what a model may hold besides the far LOD's source (vertex colour, a second uv set).
GeomFarLod::Source withExtras(GeomFarLod::Source s, int32_t colour, bool extra_uv)
{
    const size_t stride = sizeof(RDF_VERTEX0) + (extra_uv ? 8 : 0);
    std::vector<uint8_t> buffer;
    for (size_t at = 0; at < s.buffers[0].size(); at += sizeof(RDF_VERTEX0))
    {
        RDF_VERTEX0 vertex;
        std::memcpy(&vertex, s.buffers[0].data() + at, sizeof(vertex));
        vertex.color = colour;
        const auto *p = reinterpret_cast<const uint8_t *>(&vertex);
        buffer.insert(buffer.end(), p, p + sizeof(vertex));
        const float uv1[2] = {7.f, -3.f};
        if (extra_uv)
            buffer.insert(buffer.end(), reinterpret_cast<const uint8_t *>(uv1),
                          reinterpret_cast<const uint8_t *>(uv1) + 8);
    }
    s.buffers[0] = std::move(buffer);
    s.strides[0] = uint32_t(stride);
    return s;
}
// GEOM gives its loaded data to the far LOD without a copy: a model with another vertex layout and colours makes
// the same far LOD source (cache key) and LODs.
void loader(const std::filesystem::path &directory)
{
    using namespace storm::render::far_lod;
    const auto s = source(4);
    const auto file = directory / "runtime-fixture.gm";
    std::optional<std::pair<uint64_t, std::vector<uint8_t>>> made;
    for (int mode = 0; mode < 4; ++mode)
    {
        writeModel(file, mode == 2 ? withExtras(s, 0x7f102030, true) : withExtras(s, 0x40404040, false));
        resetCache();
        pixels = mode == 3 ? 0.f : 2.f;
        Service srv;
        srv.file = file;
        srv.throw_readback = mode == 1;
        {
            GEOM geom(s.name.c_str(), nullptr, srv, LOAD_VISIBLE);
            const bool expected = mode < 3;
            REQUIRE(geom.HasFarLods() == expected); // far LODs not made for a loaded model, or made when off
            REQUIRE(srv.readbacks == 0);            // GEOM read back the index buffer for far LODs
            REQUIRE(errors->messages.empty());
            geom.Draw(nullptr, 0, nullptr);
            REQUIRE((srv.draws == 1 &&
                     srv.drawn_triangles >=
                         int32_t(s.objects[0].triangle_count))); // original model not drawable after LOD setup
            if (expected)
            {
                run();
                REQUIRE(writes == 1);
                if (!made)
                    made.emplace(written_key, written);
                REQUIRE(made->first == written_key); // the far LOD source depends on the vertex layout or colour
                REQUIRE(made->second == written);    // the LODs depend on the vertex layout or colour
                owner.frame();
                geom.Draw(nullptr, 0, nullptr);
            }
        }
        queue.clear();
        clean();
    }
    std::filesystem::remove(file);
    pixels = 2;
    std::puts("CL14 runtime: real GEOM load without readback or copy, same far LOD for any vertex layout, off skips");
}
// A model loaded for its labels only (LOAD_LABELS_ONLY, an island's locators): no device buffers, no far LOD, no
// edge repair, and a Draw of it is refused at error.
void labelsOnly(const std::filesystem::path &directory)
{
    const auto s = source(4);
    const auto file = directory / "runtime-labels.gm";
    writeModel(file, s);
    resetCache();
    Service srv;
    srv.file = file;
    {
        GEOM geom(s.name.c_str(), nullptr, srv, LOAD_LABELS_ONLY);
        REQUIRE(srv.creates == 0); // device buffers made for a labels-only model
        REQUIRE(!geom.HasFarLods());
        REQUIRE(queue.empty()); // a far LOD bake posted for a labels-only model
        REQUIRE(errors->messages.empty());
        geom.Draw(nullptr, 0, nullptr);
        REQUIRE(srv.draws == 0);
        REQUIRE(errors->has("labels only"));
    }
    clean();
    std::filesystem::remove(file);
}
// A file whose triangles belong to no object (every object counts none) draws nothing: no far LOD is asked for.
void undrawnTriangles(const std::filesystem::path &directory)
{
    auto s = source(4);
    for (auto &object : s.objects)
        object.triangle_count = 0;
    const auto file = directory / "runtime-undrawn.gm";
    writeModel(file, s);
    resetCache();
    Service srv;
    srv.file = file;
    {
        GEOM geom(s.name.c_str(), nullptr, srv, LOAD_VISIBLE);
        REQUIRE(!geom.HasFarLods());
        REQUIRE(queue.empty()); // a far LOD bake posted for a model that draws nothing
        REQUIRE(errors->messages.empty());
    }
    queue.clear();
    clean();
    std::filesystem::remove(file);
}
// The model format versions: 1.05 and 1.06 (the same records) are read to the file's end, others refused.
void versions(const std::filesystem::path &directory)
{
    const auto s = source(2);
    const auto file = directory / "version-fixture.gm";
    for (const int32_t version : {int32_t('1.05'), int32_t('1.06'), int32_t('1.04')})
    {
        writeModel(file, s, version, "Location\\Wall.dds");
        std::ifstream in(file, std::ios::binary);
        const std::vector<char> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const std::vector<std::string> names = storm::geometry::TextureNames(bytes);
        resetCache();
        Service srv;
        srv.file = file;
        if (version == '1.04')
        {
            REQUIRE_THROWS_AS(GEOM(s.name.c_str(), nullptr, srv, LOAD_VISIBLE), std::runtime_error);
            REQUIRE(names.empty()); // the background read takes no textures from an unread model
            continue;
        }
        {
            GEOM geom(s.name.c_str(), nullptr, srv, LOAD_VISIBLE);
            GEOS::INFO info{};
            geom.GetInfo(info);
            REQUIRE((info.ntextures == 1 && info.nobjects == 1));
            REQUIRE(std::string(geom.GetTextureName(0)) == "Location\\Wall.dds");
            REQUIRE((srv.read_end == bytes.size() && !srv.short_read));
            REQUIRE(names == std::vector<std::string>{"Location\\Wall.dds"});
        }
        queue.clear();
        clean();
    }
    std::filesystem::remove(file);
}
// A model of one animated triangle of `version` with the file's vertices `bytes`: the vertices the geometry holds
// (GEOS::AVERTEX0); the file must be read to its end.
std::vector<GEOS::AVERTEX0> animatedVertices(const std::filesystem::path &directory, int32_t version,
                                             const std::vector<char> &bytes)
{
    const auto file = directory / "animated-fixture.gm";
    {
        std::ofstream out(file, std::ios::binary);
        RDF_HEAD h{};
        h.version = version;
        h.name_size = 1;
        h.nmaterials = h.nobjects = h.nvrtbuffs = h.ntriangles = 1;
        h.radius = 10;
        append(out, h);
        out.put('\0');
        append(out, RDF_MATERIAL{});
        RDF_OBJECT object{};
        object.flags = VISIBLE | VERTEX_WEIGHT;
        object.radius = 10;
        object.ntriangles = 1;
        object.nvertices = 3;
        append(out, object);
        const uint16_t triangle[3] = {0, 1, 2};
        out.write(reinterpret_cast<const char *>(triangle), sizeof(triangle));
        RDF_VERTEXBUFF buffer{};
        buffer.type = 4;
        buffer.size = int32_t(bytes.size());
        append(out, buffer);
        out.write(bytes.data(), buffer.size);
    }
    resetCache();
    Service srv;
    srv.file = file;
    std::vector<GEOS::AVERTEX0> vertices(3);
    {
        GEOM geom("animated", nullptr, srv, LOAD_VISIBLE);
        REQUIRE((srv.read_end == std::filesystem::file_size(file) && !srv.short_read));
        REQUIRE(srv.vertices.size() == 1);
        REQUIRE(srv.vertices[0].size() == 3 * sizeof(GEOS::AVERTEX0));
        std::memcpy(vertices.data(), srv.vertices[0].data(), srv.vertices[0].size());
    }
    queue.clear();
    clean();
    std::filesystem::remove(file);
    return vertices;
}

template <typename FileVertex> std::vector<char> bytesOf(const std::vector<FileVertex> &vertices)
{
    const auto *at = reinterpret_cast<const char *>(vertices.data());
    return {at, at + vertices.size() * sizeof(FileVertex)};
}

template <typename FileVertex>
void requireSameAttributes(const std::vector<GEOS::AVERTEX0> &v, const std::vector<FileVertex> &file)
{
    for (size_t i = 0; i < file.size(); ++i)
        REQUIRE((v[i].pos.x == file[i].pos.x && v[i].pos.y == file[i].pos.y && v[i].pos.z == file[i].pos.z &&
                 v[i].nrm.x == file[i].norm.x && v[i].nrm.y == file[i].norm.y && v[i].nrm.z == file[i].norm.z &&
                 v[i].color == file[i].color && v[i].tu0 == file[i].tu0 && v[i].tv0 == file[i].tv0 &&
                 v[i].skin == 0.0f));
}

// A 1.06 model's animated vertices keep their four bones and three weights; a 1.05 model's two bones are the first
// two, the second weighing 1 - the first, the others weigh 0 and repeat the first bone.
void fourBones(const std::filesystem::path &directory)
{
    std::vector<RDF_AVERTEX4> wide(3);
    const auto set = [&wide](size_t i, float w0, float w1, float w2, uint32_t bones) {
        wide[i].pos = glm::vec3(float(i), 1.0f, 2.0f);
        wide[i].weight[0] = w0;
        wide[i].weight[1] = w1;
        wide[i].weight[2] = w2;
        wide[i].bones = bones;
        wide[i].norm = glm::vec3(0.0f, 1.0f, 0.0f);
        wide[i].color = 0x40404040;
        wide[i].tu0 = 0.25f * float(i);
        wide[i].tv0 = 0.5f;
    };
    set(0, 0.6f, 0.3f, 0.1f, 5u | 7u << 8 | 9u << 16 | 11u << 24); // the fourth bone has nothing
    set(1, 0.1f, 0.2f, 0.3f, 1u | 2u << 8 | 3u << 16 | 4u << 24);  // the fourth bone is the strongest
    set(2, 1.0f, 0.0f, 0.0f, 8u);                                  // one bone
    const auto v = animatedVertices(directory, RDF_VERSION_1_06, bytesOf(wide));
    for (size_t i = 0; i < wide.size(); ++i)
        REQUIRE((v[i].boneid == wide[i].bones && v[i].weight[0] == wide[i].weight[0] &&
                 v[i].weight[1] == wide[i].weight[1] && v[i].weight[2] == wide[i].weight[2]));
    requireSameAttributes(v, wide);

    std::vector<RDF_AVERTEX0> narrow(3);
    for (size_t i = 0; i < narrow.size(); ++i)
    {
        narrow[i].pos = glm::vec3(float(i), 3.0f, 4.0f);
        narrow[i].weight = 0.3f * float(i);
        narrow[i].boneid = uint32_t(2 + i) | uint32_t(6 + i) << 8 | 0xAB0000u; // the upper bytes mean nothing
        narrow[i].norm = glm::vec3(1.0f, 0.0f, 0.0f);
        narrow[i].color = int32_t(0x10203040 + i);
        narrow[i].tu0 = 0.125f * float(i);
        narrow[i].tv0 = 0.75f;
    }
    const auto n = animatedVertices(directory, RDF_VERSION, bytesOf(narrow));
    for (size_t i = 0; i < narrow.size(); ++i)
    {
        const uint32_t first = narrow[i].boneid & 0xFFu;
        REQUIRE((n[i].boneid == (first | (narrow[i].boneid & 0xFF00u) | first << 16 | first << 24) &&
                 n[i].weight[0] == narrow[i].weight && n[i].weight[1] == 1.0f - narrow[i].weight &&
                 n[i].weight[2] == 0.0f));
    }
    requireSameAttributes(n, narrow);
}
// A place's models: one line once the last of them is installed; a model's own line only with detailed diagnostics.
void logVolume()
{
    resetCache();
    spdlog::set_level(spdlog::level::debug);
    for (const bool on : {false, true})
    {
        detailed = on;
        Service srv;
        {
            GeomFarLod first(source(4), srv), second(source(4), srv);
            REQUIRE(queue.size() == 2);
            for (Posted &job : std::exchange(queue, {}))
                if (!job.step(storm::fx::BakeStage::Load))
                    REQUIRE(job.step(storm::fx::BakeStage::Bake));
            errors->lines.clear();
            owner.frame();
            REQUIRE((first.Ready() && second.Ready()));
            const auto named = std::ranges::count_if(
                errors->lines, [](const std::string &line) { return line.find("host.gm") != std::string::npos; });
            REQUIRE(named == (on ? 2 : 0));
            REQUIRE(errors->lines.size() == size_t(named) + 1);
            REQUIRE(errors->lines.back().find(" 2 models") != std::string::npos); // the place's models, no earlier
        }
        clean();
        errors->lines.clear();
        {
            GeomFarLod dropped(source(4), srv); // the place unloaded before its LODs were made
            queue.clear();
        }
        REQUIRE(errors->lines.empty());
        clean();
    }
    detailed = false;
    spdlog::set_level(spdlog::level::err);
    std::puts("far LOD log: one line per place, a model's own line only with detailed diagnostics");
}
} // namespace fixture

void *operator new(size_t size)
{
    return fixture::allocate(size);
}
void *operator new[](size_t size)
{
    return fixture::allocate(size);
}
void operator delete(void *p) noexcept
{
    fixture::release(p);
}
void operator delete[](void *p) noexcept
{
    fixture::release(p);
}
void operator delete(void *p, size_t) noexcept
{
    fixture::release(p);
}
void operator delete[](void *p, size_t) noexcept
{
    fixture::release(p);
}

namespace storm::fx
{
void BakeTicket::reset()
{
    if (state_)
    {
        state_->cancelled = true;
        state_.reset();
    }
}
BakeTicket PostBake(std::string, BakeStep step, BakePriority)
{
    auto state = std::make_shared<detail::BakeState>();
    fixture::queue.push_back({state, std::move(step)});
    ++fixture::posts;
    return BakeTicket(state);
}
unsigned BakeThreads()
{
    return 1;
}
void ParallelRanges(size_t count, unsigned, const std::function<void(size_t, size_t)> &work, size_t)
{
    ++fixture::parallel_calls;
    if (fixture::cancel_on_parallel)
    {
        fixture::cancel_on_parallel = false;
        storm::render::far_lod::pixels = 0;
        fixture::owner.frame();
    }
    if (fixture::running && fixture::running->cancelled)
        throw BakeCancelled{};
    work(0, count);
}
} // namespace storm::fx
namespace storm::render
{
FrameOwner *FrameOwner::Get()
{
    return &fixture::owner;
}
uint64_t DerivedDataHash(const void *data, size_t size, uint64_t seed)
{
    const auto *p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < size; ++i)
        seed = (seed ^ p[i]) * 1099511628211ull;
    return seed;
}
bool DerivedDataCacheEnabled()
{
    return true;
}
bool DetailedDiagnostics()
{
    return fixture::detailed;
}
// No light publishes shadow volumes here: nothing the camera rejects is drawn for them.
bool ShadowCasterReachLocal(const glm::vec3 &, float)
{
    return false;
}
ShadowCasterOnly::ShadowCasterOnly() : previous_(false)
{
}
ShadowCasterOnly::~ShadowCasterOnly()
{
}
std::optional<std::vector<uint8_t>> ReadDerivedData(uint64_t, const DerivedDataShape &, size_t)
{
    ++fixture::reads;
    switch (fixture::read)
    {
    case fixture::Read::Missing:
        return std::nullopt;
    case fixture::Read::Damaged:
        return std::vector<uint8_t>{0, 1, 2};
    case fixture::Read::Throw:
        throw std::runtime_error("injected cache read failure");
    case fixture::Read::Hit:
        return fixture::payload;
    }
    return std::nullopt;
}
bool WriteDerivedData(uint64_t key, const DerivedDataShape &, std::span<const uint8_t> data)
{
    ++fixture::writes;
    fixture::written_key = key;
    fixture::written.assign(data.begin(), data.end());
    if (fixture::write_throw)
        throw std::runtime_error("injected cache write failure");
    return !fixture::write_false;
}
} // namespace storm::render
TEST_CASE("far_lod.runtime")
{
    // A failure unwinds through here: no allocation is counted or failed while it is reported.
    struct EndFaults
    {
        ~EndFaults()
        {
            fixture::count_allocations = false;
            fixture::fail_size = 0;
        }
    } endFaults;
    fixture::errors = std::make_shared<fixture::Errors>();
    spdlog::set_default_logger(std::make_shared<spdlog::logger>("runtime-check", fixture::errors));
    spdlog::set_level(spdlog::level::err);
    storm::render::far_lod::pixels = 2;
    fixture::cacheFailures();
    fixture::lifecycle();
    fixture::installFailures();
    fixture::drawBoundary();
    fixture::loader(std::filesystem::temp_directory_path());
    fixture::labelsOnly(std::filesystem::temp_directory_path());
    fixture::undrawnTriangles(std::filesystem::temp_directory_path());
    fixture::versions(std::filesystem::temp_directory_path());
    fixture::fourBones(std::filesystem::temp_directory_path());
    fixture::logVolume();
}

// Every .gm of the installed game in $STORM_GAME_DIR (not run without one): a model of a version the loader reads must
// load without reading past its end; models with bytes after their records and other versions are listed.
TEST_CASE("models of an installed game", "[.corpus]")
{
    const char *root = std::getenv("STORM_GAME_DIR");
    if (!root || !*root)
    {
        std::puts("NOT_RUN: set STORM_GAME_DIR to an installed game");
        std::exit(77);
    }
    fixture::errors = std::make_shared<fixture::Errors>();
    spdlog::set_default_logger(std::make_shared<spdlog::logger>("runtime-check", fixture::errors));
    spdlog::set_level(spdlog::level::err);
    std::map<std::string, int> read, refused;
    int damaged = 0;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(root))
    {
        std::string extension = entry.path().extension().string();
        std::ranges::transform(extension, extension.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!entry.is_regular_file() || extension != ".gm")
            continue;
        char tag[4] = {};
        std::ifstream(entry.path(), std::ios::binary).read(tag, sizeof(tag));
        const std::string version{tag[3], tag[2], tag[1], tag[0]};
        int32_t head = 0;
        std::memcpy(&head, tag, sizeof(head));
        if (!RdfVersionSupported(head))
        {
            ++refused[version];
            continue;
        }
        fixture::resetCache();
        fixture::Service srv;
        srv.file = entry.path();
        try
        {
            GEOM geom(entry.path().c_str(), nullptr, srv, LOAD_VISIBLE);
            if (srv.short_read)
            {
                ++damaged;
                std::printf("DAMAGED %s: reads past its %ju bytes\n", entry.path().c_str(),
                            std::uintmax_t(entry.file_size()));
            }
            else if (srv.read_end != entry.file_size())
            {
                ++read[version + " with bytes after its records"];
                std::printf("TAIL %s: read to %zu of %ju bytes\n", entry.path().c_str(), srv.read_end,
                            std::uintmax_t(entry.file_size()));
            }
            else
                ++read[version];
        }
        catch (const std::exception &error)
        {
            ++damaged;
            std::printf("DAMAGED %s: %s\n", entry.path().c_str(), error.what());
        }
        fixture::queue.clear();
    }
    for (const auto &[version, count] : read)
        std::printf("  read      %6d  %s\n", count, version.c_str());
    for (const auto &[version, count] : refused)
        std::printf("  not read  %6d  version %s\n", count, version.c_str());
    std::printf("%s: %d models of a read version damaged\n", root, damaged);
    REQUIRE(damaged == 0);
}

namespace
{
// A model of four objects over one triangle: "Crate" (4 triangles), "Crate_LOD1" (3), "Crate_lod3" (2) and
// "Other_lod1" (1, no object "Other"). Texture slots: a name no material uses, the bare name material 0 uses, the same
// texture with its folder, which no material uses, and a texture the game lacks that material 1 (diffuse 2) of
// "Crate_lod3" uses.
void writeChainModel(const std::filesystem::path &path)
{
    std::ofstream out(path, std::ios::binary);
    const std::vector<std::string> strings{"stale.tga", "crate.tga",  "Props\\crate.dds", "authored.jpg",
                                           "Crate",     "Crate_LOD1", "Crate_lod3",       "Other_lod1"};
    std::string names(1, '\0');
    std::vector<int32_t> offsets;
    for (const std::string &name : strings)
    {
        offsets.push_back(int32_t(names.size()));
        names += name + '\0';
    }
    const int32_t triangles[] = {4, 3, 2, 1};
    RDF_HEAD h{};
    h.version = RDF_VERSION;
    h.flags = FLAGS_VISIBLE_PRESENT;
    h.name_size = int32_t(names.size());
    h.ntextures = 4;
    h.nmaterials = 2;
    h.nvrtbuffs = 1;
    h.nobjects = 4;
    h.ntriangles = 10;
    h.radius = 1;
    fixture::append(out, h);
    out.write(names.data(), std::streamsize(names.size()));
    for (int t = 0; t < h.ntextures; ++t)
        fixture::append(out, offsets[size_t(t)]);
    for (int m = 0; m < 2; ++m)
    {
        RDF_MATERIAL material{};
        material.diffuse = float(m + 1);
        material.texture_type[0] = TEXTURE_BASE;
        material.texture[0] = m == 0 ? 1 : 3;
        material.texture[1] = material.texture[2] = material.texture[3] = -1;
        fixture::append(out, material);
    }
    int32_t first = 0;
    for (int o = 0; o < 4; ++o)
    {
        RDF_OBJECT object{};
        object.name = offsets[size_t(4 + o)];
        object.material = o == 2 ? 1 : 0;
        object.flags = VISIBLE;
        object.radius = 1;
        object.ntriangles = triangles[o];
        object.striangle = first;
        object.nvertices = 3;
        fixture::append(out, object);
        first += triangles[o];
    }
    for (int t = 0; t < h.ntriangles; ++t)
        for (const uint16_t index : {uint16_t(0), uint16_t(1), uint16_t(2)})
            fixture::append(out, index);
    RDF_VERTEXBUFF buffer{};
    buffer.size = int32_t(3 * sizeof(RDF_VERTEX0));
    fixture::append(out, buffer);
    for (int v = 0; v < 3; ++v)
        fixture::append(out, RDF_VERTEX0{});
}

// The triangle counts drawn by one Draw seen from `distance` in front of the objects (one screen height per unit of
// tangent: an object of radius 1 there takes 1 / distance of the screen).
std::vector<int32_t> drawnFrom(const GEOM &geom, fixture::Service &srv, float distance)
{
    auto &view = storm::render::far_lod::view;
    view.valid = distance > 0.f;
    view.camera = {0.f, 0.f, -distance};
    view.forward = {0.f, 0.f, 1.f};
    view.scale = 1.f;
    view.screen_scale = 1.f;
    view.ortho = false;
    srv.drawn.clear();
    srv.materials.clear();
    geom.Draw(nullptr, 0, nullptr);
    view.valid = false;
    std::vector<int32_t> drawn = srv.drawn;
    std::ranges::sort(drawn);
    return drawn;
}
} // namespace

// A model loads the textures its materials use; a bare name loads the model's slot of that texture with a folder. The
// background read-ahead reads the same names.
TEST_CASE("model textures")
{
    const auto file = std::filesystem::temp_directory_path() / "model-texture-fixture.gm";
    writeChainModel(file);
    fixture::Service srv;
    srv.file = file;
    {
        GEOM geom("resource\\models\\object\\crate.gm", nullptr, srv, LOAD_VISIBLE);
        CHECK(srv.textures == std::vector<std::string>{"Props\\crate.dds", "authored.jpg"});
    }
    std::ifstream in(file, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    CHECK(storm::geometry::TextureNames(bytes) == std::vector<std::string>{"Props\\crate.dds", "authored.jpg"});
    std::filesystem::remove(file);
}

// An object whose colour is a placeholder draws the texture the game's list names; every other object, and one whose
// replacement the game lacks, draws what the model names. The object's vertex colours, the numbers of a painting that
// is not there (none of its alpha here), do not hide it.
TEST_CASE("a placeholder left on a model")
{
    const auto file = std::filesystem::temp_directory_path() / "placeholder-fixture.gm";
    writeChainModel(file);
    const auto colours = [&](const std::string &placeholder, GEOS::ID made) {
        fixture::Service srv;
        srv.file = file;
        srv.model_materials = true;
        srv.placeholder = placeholder;
        srv.material_texture = made;
        const GEOM geom("resource\\models\\object\\crate.gm", nullptr, srv, LOAD_VISIBLE);
        CHECK(srv.maps == (placeholder == "Other_lod1 crate.tga" ? std::vector<std::string>{"drawn\\as.dds"}
                                                                 : std::vector<std::string>{}));
        RDF_VERTEX0 vertex;
        std::memcpy(&vertex, srv.vertices.at(0).data(), sizeof(vertex));
        CHECK(vertex.color == (placeholder == "Other_lod1 crate.tga" ? 0xFFFFFFFFu : 0u));
        geom.Draw(nullptr, 0, nullptr);
        return srv.surface_colours;
    };
    CHECK(colours("Other_lod1 crate.tga", 7) == std::vector<GEOS::ID>{7});
    CHECK(colours("Other_lod1 crate.tga", -1).empty());
    CHECK(colours("Other_lod1 put_right.dds", 7).empty());
    CHECK(colours("", 7).empty());
    std::filesystem::remove(file);
}

// A layered material whose mask the game does not ship, or that names none, has no weight for its layers: its base
// alone, tiled as named.
TEST_CASE("a layered material without its mask")
{
    const auto file = std::filesystem::temp_directory_path() / "mask-fixture.gm";
    writeChainModel(file);
    const std::string layers = R"("mask_texture": "Resource\\Textures\\ground_mask.dds",
        "r_albedo_texture": "Resource\\Textures\\stones.dds",)";
    const auto load = [&](const std::string &missing, const std::string &named) {
        fixture::Service srv;
        srv.file = file;
        srv.model_materials = true;
        srv.material_texture = 7;
        srv.missing_map = missing;
        srv.material_file =
            R"({"models": {"Other_lod1": {"layer_material": 1, )" + named + R"( "base_tiling": 0.25}}})";
        const GEOM geom("resource\\models\\object\\crate.gm", nullptr, srv, LOAD_VISIBLE);
        geom.Draw(nullptr, 0, nullptr);
        REQUIRE(srv.layer_sets.size() == 1);
        CHECK(std::ranges::count(srv.surface_tilings, 0.25f) == 1);
        return srv.layer_sets[0][0][0];
    };
    CHECK(load("", layers) == "stones.dds");
    CHECK(load("ground_mask.dds", layers).empty());
    CHECK(load("", "").empty());
    std::filesystem::remove(file);
}

// A lantern's glass (a material with self illumination) baked dark by the light set shows at least its self
// illumination; the frame beside it keeps its bake, and a model without a light set keeps its own colours.
TEST_CASE("self-lit materials over the bake")
{
    const auto dir = std::filesystem::temp_directory_path();
    const auto file = dir / "self-lit-fixture.gm";
    const auto colours = dir / "self-lit-fixture.col";
    {
        std::ofstream out(file, std::ios::binary);
        const std::string names = std::string(1, '\0') + "frame" + '\0' + "glass" + '\0';
        RDF_HEAD h{};
        h.version = RDF_VERSION;
        h.flags = FLAGS_VISIBLE_PRESENT;
        h.name_size = int32_t(names.size());
        h.nmaterials = 2;
        h.nvrtbuffs = 1;
        h.nobjects = 2;
        h.ntriangles = 2;
        h.radius = 1;
        fixture::append(out, h);
        out.write(names.data(), std::streamsize(names.size()));
        for (const float self : {0.f, 1.f})
        {
            RDF_MATERIAL material{};
            material.diffuse = 1.f;
            material.selfIllum = self;
            material.texture[0] = material.texture[1] = material.texture[2] = material.texture[3] = -1;
            fixture::append(out, material);
        }
        for (int32_t o = 0; o < 2; ++o)
        {
            RDF_OBJECT object{};
            object.name = o == 0 ? 1 : 7;
            object.material = o;
            object.flags = VISIBLE;
            object.radius = 1;
            object.ntriangles = 1;
            object.striangle = o;
            object.nvertices = 3;
            object.svertex = 3 * o;
            fixture::append(out, object);
        }
        for (const uint16_t index : {uint16_t(0), uint16_t(1), uint16_t(2), uint16_t(3), uint16_t(4), uint16_t(5)})
            fixture::append(out, index);
        RDF_VERTEXBUFF buffer{};
        buffer.size = int32_t(6 * sizeof(RDF_VERTEX0));
        fixture::append(out, buffer);
        for (int v = 0; v < 6; ++v)
        {
            RDF_VERTEX0 vertex{};
            vertex.color = int32_t(0xFF404040u);
            fixture::append(out, vertex);
        }
        std::ofstream col(colours, std::ios::binary);
        for (int v = 0; v < 6; ++v)
            fixture::append(col, v < 3 ? 0xFF151010u : 0xFF15A010u);
    }
    const auto colourOf = [](const fixture::Service &srv, int v) {
        return uint32_t(reinterpret_cast<const RDF_VERTEX0 *>(srv.vertices.at(0).data())[v].color);
    };
    {
        fixture::Service srv;
        srv.file = file;
        srv.colours = colours;
        GEOM geom("resource\\models\\lantern.gm", "resource\\models\\lantern_night2.col", srv, LOAD_VISIBLE);
        CHECK(colourOf(srv, 0) == 0xFF151010u);
        CHECK(colourOf(srv, 3) == 0xFF80A080u);
    }
    {
        fixture::Service srv;
        srv.file = file;
        GEOM geom("resource\\models\\lantern.gm", nullptr, srv, LOAD_VISIBLE);
        CHECK(colourOf(srv, 3) == 0xFF404040u);
    }
    std::filesystem::remove(file);
    std::filesystem::remove(colours);
}

// A model's objects <name>_lodN draw one at a time by the size of <name> on screen; the still geometry is level 0.
TEST_CASE("mesh LOD chains")
{
    using Drawn = std::vector<int32_t>;
    const auto file = std::filesystem::temp_directory_path() / "mesh-lod-fixture.gm";
    writeChainModel(file);
    storm::render::far_lod::pixels = 0;
    fixture::Service srv;
    srv.file = file;
    srv.record_draws = true;
    srv.lod_profile = storm::scene_data::MeshLodProfile{.screen_size = {0.12f, 0.06f, 0.03f}, .hysteresis = 0.1f};
    {
        GEOM geom("resource\\models\\object\\crate.gm", nullptr, srv, LOAD_VISIBLE);

        REQUIRE(geom.HasMeshLods());
        // Without a view the finest level; "Other_lod1" has no "Other" and is an ordinary object.
        CHECK(drawnFrom(geom, srv, 0.f) == Drawn{1, 4});
        CHECK(drawnFrom(geom, srv, 1.f / 0.2f) == Drawn{1, 4});
        CHECK(drawnFrom(geom, srv, 1.f / 0.09f) == Drawn{1, 3});
        // Level 2 is missing: the finer level 1 stands in; level 3 below the last threshold.
        CHECK(drawnFrom(geom, srv, 1.f / 0.04f) == Drawn{1, 3});
        CHECK(drawnFrom(geom, srv, 1.f / 0.01f) == Drawn{1, 2});
        // Level 3's own texture is missing (the fixture creates none): it draws with level 0's material.
        CHECK(std::ranges::none_of(srv.materials, [](float diffuse) { return diffuse != 1.f; }));
        // Hysteresis: back above a threshold by less than a tenth keeps the level, past it changes it.
        CHECK(drawnFrom(geom, srv, 1.f / 0.031f) == Drawn{1, 2});
        CHECK(drawnFrom(geom, srv, 1.f / 0.034f) == Drawn{1, 3});
        CHECK(drawnFrom(geom, srv, 1.f / 0.125f) == Drawn{1, 3});
        CHECK(drawnFrom(geom, srv, 1.f / 0.14f) == Drawn{1, 4});
        CHECK(drawnFrom(geom, srv, 1.f / 0.115f) == Drawn{1, 4});
        // The still geometry the lights and the occlusion take: level 0 and the ordinary object, 5 triangles.
        srv.serve_indices = true;
        std::vector<glm::vec3> positions;
        std::vector<uint32_t> indices;
        REQUIRE(geom.AppendTriangles(positions, indices, nullptr));
        CHECK(indices.size() == 3 * 5);
    }
    srv.lod_profile.reset();
    {
        GEOM geom("resource\\models\\object\\crate.gm", nullptr, srv, LOAD_VISIBLE);
        CHECK(drawnFrom(geom, srv, 1.f / 0.01f) == Drawn{1, 4}); // no profile: the finest level
    }
    std::filesystem::remove(file);
    storm::render::far_lod::pixels = 2;
}
