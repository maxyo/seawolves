// Effekseer effects through the shim (storm/render/effekseer.hpp) with the samples of the pinned efkbgfx sources
// ($STORM_EFFEKSEER_SAMPLES): drawn over the scene against its depth, textures through the texture cache, a missing
// effect refused. "[corpus]": every effect of the installed game in $STORM_GAME_DIR loads, plays and draws.
#include "device.hpp"

#include "check_backend.hpp"
#include "storm/render/effekseer.hpp"
#include "istring.hpp"
#include "storm/render/texture_cache.hpp"

#include <SDL2/SDL.h>
#include <bx/math.h>
#include <catch2/catch.hpp>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <thread>

using namespace storm;
namespace efk = storm::render::effekseer;

namespace
{
constexpr uint32_t kSize = 96;

std::filesystem::path samples()
{
    const char *dir = std::getenv("STORM_EFFEKSEER_SAMPLES");
    REQUIRE(dir);
    return dir;
}

struct Scene
{
    SDL_Window *window = nullptr;
    shim::Device *device = nullptr;
    shim::Surface *target = nullptr, *depth = nullptr, *readback = nullptr, *back = nullptr;
    float view[16], projection[16];
    std::map<std::string, int> reads; // file reads by path
    // Files served instead of the samples' (nothing: served as missing), and pixels of the last frame that are green.
    std::map<std::string, std::optional<std::vector<uint8_t>>> served;
    uint32_t green = 0;

    Scene()
    {
        render::TextureCacheConfig cache;
        cache.cache_directory = std::filesystem::path(std::getenv("TMPDIR")) / "texture-cache";
        render::ConfigureTextureCache(cache);
        REQUIRE(SDL_Init(SDL_INIT_VIDEO) == 0);
        host_check::UseBackendFromEnvironment();
        window = SDL_CreateWindow("effekseer_check", 0, 0, kSize, kSize, 0);
        REQUIRE(window);
        REQUIRE(shim::Context::instance().init(window, kSize, kSize, false));
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = params.BackBufferHeight = kSize;
        device = new shim::Device(window, params);
        REQUIRE(SUCCEEDED(device->CreateRenderTarget(kSize, kSize, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                     &target, nullptr)));
        REQUIRE(SUCCEEDED(device->CreateDepthStencilSurface(kSize, kSize, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                            &depth, nullptr)));
        REQUIRE(SUCCEEDED(
            device->CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback, nullptr)));
        REQUIRE(SUCCEEDED(device->GetRenderTarget(0, &back)));
        // The samples' camera: 20 m back and 5 m up, looking at the origin (D3D depth 0..1, left-handed).
        const bx::Vec3 eye = {0.0f, 5.0f, -20.0f}, at = {0.0f, 0.0f, 0.0f};
        bx::mtxLookAt(view, eye, at);
        bx::mtxProj(projection, 60.0f, 1.0f, 0.5f, 200.0f, false);
        efk::SetFileReader([this, root = samples()](const std::string &path) -> std::optional<std::vector<uint8_t>> {
            ++reads[path];
            if (const auto it = served.find(path); it != served.end())
                return it->second;
            std::ifstream file(root / path, std::ios::binary);
            if (!file)
                return std::nullopt;
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
        });
    }

    ~Scene()
    {
        efk::UnloadAllEffects();
        target->Release();
        depth->Release();
        readback->Release();
        back->Release();
        device->Release();
        SDL_DestroyWindow(window);
        SDL_Quit();
    }

    // One frame: the target cleared to black with the scene depth at `scene_depth`, the effects drawn; the pixels
    // the effects lit.
    uint32_t frame(float scene_depth)
    {
        REQUIRE(SUCCEEDED(device->BeginScene()));
        REQUIRE(SUCCEEDED(device->SetRenderTarget(0, target)));
        REQUIRE(SUCCEEDED(device->SetDepthStencilSurface(depth)));
        REQUIRE(SUCCEEDED(device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, scene_depth, 0)));
        efk::Draw(view, projection);
        REQUIRE(SUCCEEDED(device->EndScene()));
        REQUIRE(SUCCEEDED(device->GetRenderTargetData(target, readback)));
        D3DLOCKED_RECT locked{};
        REQUIRE(SUCCEEDED(readback->LockRect(&locked, nullptr, D3DLOCK_READONLY)));
        uint32_t lit = 0;
        green = 0;
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x)
            {
                const auto *p = static_cast<const uint8_t *>(locked.pBits) + y * locked.Pitch + 4 * x; // B, G, R
                lit += p[0] > 24 || p[1] > 24 || p[2] > 24;
                green += p[1] > 64 && p[1] > p[0] + 48 && p[1] > p[2] + 48;
            }
        REQUIRE(SUCCEEDED(readback->UnlockRect()));
        REQUIRE(SUCCEEDED(device->SetRenderTarget(0, back)));
        REQUIRE(SUCCEEDED(device->Present()));
        return lit;
    }

    void advance(int frames)
    {
        for (int i = 0; i < frames; ++i)
            efk::Update(1.0f, 1.0f / 60.0f);
    }

    // Unloaded effects let go of their textures once the manager has removed their instances.
    void unload_all()
    {
        efk::UnloadAllEffects();
        for (int i = 0; i < 60 && efk::GetStats().textures > 0; ++i)
            advance(1);
        REQUIRE(efk::GetStats().textures == 0);
        REQUIRE(efk::GetStats().texture_bytes == 0);
    }
};

Scene &scene()
{
    static Scene s;
    return s;
}

// A material file of our own in Effekseer's .efkmat layout (version 1703: Effekseer::MaterialFile::Load), unlit, with
// `textures` textures and `uniforms` parameters (counts an effect's node must match) and generic code whose emissive
// colour is `emissive` at full opacity, then `tail`; the first parameter is called `first_param`, the first texture
// `first_texture`.
std::vector<uint8_t> invented_material(int textures, int uniforms, const std::string &emissive,
                                       const std::string &tail = "", const std::string &first_param = "inv_param0",
                                       const std::string &first_texture = "inv_tex0")
{
    std::vector<uint8_t> out;
    const auto i32 = [](std::vector<uint8_t> &to, int32_t v) {
        to.insert(to.end(), reinterpret_cast<uint8_t *>(&v), reinterpret_cast<uint8_t *>(&v) + 4);
    };
    const auto str = [&](std::vector<uint8_t> &to, const std::string &text) {
        i32(to, int32_t(text.size() + 1));
        to.insert(to.end(), text.begin(), text.end());
        to.push_back(0);
    };
    const auto chunk = [&](const char *name, const std::vector<uint8_t> &body) {
        out.insert(out.end(), name, name + 4);
        i32(out, int32_t(body.size()));
        out.insert(out.end(), body.begin(), body.end());
    };
    out.insert(out.end(), {'E', 'F', 'K', 'M'});
    i32(out, 1703);
    const uint64_t guid = 0x5eaf00d5eaf00dull;
    out.insert(out.end(), reinterpret_cast<const uint8_t *>(&guid), reinterpret_cast<const uint8_t *>(&guid) + 8);
    std::vector<uint8_t> prm;
    for (int32_t v : {1, 0, 0, 0, 0, 0}) // unlit, no normal, no refraction, no custom data, no required methods
        i32(prm, v);
    i32(prm, textures);
    for (int t = 0; t < textures; ++t)
    {
        const std::string name = t == 0 ? first_texture : "inv_tex" + std::to_string(t);
        str(prm, name);
        str(prm, name);
        str(prm, "");
        for (int32_t v : {t, 0, 0, 1, 0}) // index, priority, parameter, colour type "value", wrap repeat
            i32(prm, v);
    }
    i32(prm, uniforms);
    for (int u = 0; u < uniforms; ++u)
    {
        const std::string name = u == 0 ? first_param : "inv_param" + std::to_string(u);
        str(prm, name);
        str(prm, name);
        for (int32_t v : {0, 0, 0, 0, 0, 0, 0}) // offset, priority, type, defaults
            i32(prm, v);
    }
    i32(prm, 0); // gradients
    i32(prm, 0); // fixed gradients
    chunk("PRM_", prm);
    std::vector<uint8_t> gene;
    str(gene, "$F3$ normalDir = $F3$(0.5,0.5,1.0);\n"
              "$F3$ tempNormalDir = ((normalDir -$F3$ (0.5, 0.5, 0.5)) * 2.0);\n"
              "pixelNormalDir = tempNormalDir.x * worldTangent + tempNormalDir.y * worldBinormal + tempNormalDir.z * "
              "worldNormal;\n"
              "$F3$ worldPositionOffset = $F3$(0.0,0.0,0.0);\n"
              "$F3$ baseColor = $F3$(0.0,0.0,0.0);\n"
              "$F3$ emissive = " +
                  emissive +
                  ";\n"
                  "$F1$ metallic = $F1$(0.5);\n$F1$ roughness = $F1$(0.5);\n$F1$ ambientOcclusion = $F1$(1.0);\n"
                  "$F1$ opacity = $F1$(1.0);\n$F1$ opacityMask = $F1$(1.0);\n$F1$ refraction = $F1$(0.0);\n" +
                  tail);
    chunk("GENE", gene);
    return out;
}

// toonwater.efk's two materials (Parts/ToonImpact.efkmat: 3 textures, 7 parameters; ToonWaterTube.efkmat: 4 and 7)
// served as invented ones of the same counts with the emissive `emissive`.
void serve_materials(Scene &s, const std::string &emissive)
{
    s.served["Parts/ToonImpact.efkmat"] = invented_material(3, 7, emissive);
    s.served["Parts/ToonWaterTube.efkmat"] = invented_material(4, 7, emissive);
}

// Until no material is pending, or two minutes (a texture worker on a loaded machine; a material takes milliseconds).
void wait_for_materials(Scene &s)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(2);
    while (efk::GetStats().materials_pending > 0 && std::chrono::steady_clock::now() < deadline)
    {
        s.advance(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

// Plays toonwater.efk once its materials are ready; the most green pixels of a few frames.
uint32_t green_of(Scene &s, efk::EffectId effect)
{
    wait_for_materials(s);
    REQUIRE(efk::GetStats().materials_pending == 0);
    efk::Play(effect, {});
    uint32_t green = 0;
    for (int frame = 0; frame < 4; ++frame)
    {
        s.advance(15);
        s.frame(1.0f);
        green = std::max(green, s.green);
    }
    efk::StopAll();
    s.advance(2);
    return green;
}
} // namespace

TEST_CASE("an effect is drawn over the scene and hidden behind nearer scene depth")
{
    Scene &s = scene();
    const efk::EffectId sword = efk::LoadEffect("sword_lightning.efkefc");
    REQUIRE(sword != 0);
    const efk::InstanceId instance = efk::Play(sword, {});
    REQUIRE(efk::Exists(instance));
    s.advance(30);
    REQUIRE(efk::GetStats().instances > 0);
    const uint32_t open = s.frame(1.0f);
    CHECK(efk::GetStats().draw_calls > 0);
    CHECK(open > 100);
    // Scene depth nearer than every particle: the depth test hides all of them.
    CHECK(s.frame(0.0f) == 0);
    efk::Stop(instance);
    s.advance(1);
    CHECK_FALSE(efk::Exists(instance));
    CHECK(s.frame(1.0f) == 0);
}

TEST_CASE("effect textures are compressed in the background and read from the cache on the next load")
{
    // An effect whose texture no other case loads: its first load decodes it.
    Scene &s = scene();
    s.unload_all();
    const efk::Stats before = efk::GetStats();
    const efk::EffectId arrow = efk::LoadEffect("Simple_Model_UV.efkefc");
    REQUIRE(arrow != 0);
    const efk::Stats loaded = efk::GetStats();
    CHECK(loaded.textures_decoded > before.textures_decoded);
    CHECK(loaded.textures_encoding > 0);
    // Paused, the arrow keeps its pose while its texture is swapped; the compressed copy has mips, the interim one
    // none, so their pixels differ a little.
    const efk::InstanceId instance = efk::Play(arrow, {});
    s.advance(30);
    efk::SetPaused(instance, true);
    const uint32_t interim = s.frame(1.0f);
    CHECK(interim > 0);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (efk::GetStats().textures_encoding > 0 && std::chrono::steady_clock::now() < deadline)
    {
        s.advance(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(efk::GetStats().textures_encoding == 0);
    const uint32_t compressed = s.frame(1.0f);
    CHECK(compressed * 2 >= interim);
    CHECK(compressed <= interim * 2);
    CHECK(efk::GetStats().texture_bytes < loaded.texture_bytes);
    s.unload_all();
    const efk::Stats unloaded = efk::GetStats();
    REQUIRE(efk::LoadEffect("Simple_Model_UV.efkefc") != 0);
    const efk::Stats reloaded = efk::GetStats();
    CHECK(reloaded.textures_from_cache > unloaded.textures_from_cache);
    CHECK(reloaded.textures_decoded == unloaded.textures_decoded);
    CHECK(reloaded.textures_encoding == 0);
}

TEST_CASE("material nodes whose material is not drawn are skipped, model nodes included")
{
    // The samples' material nodes (sprites and models; Parts/*.efkmat) with no material loaded: Effekseer would draw
    // them as plain unlit nodes without textures (a model node crashed in SetTextures). The other nodes still draw.
    Scene &s = scene();
    s.unload_all();
    for (const char *material :
         {"Parts/AuraTube.efkmat", "Parts/RadiarNoise.efkmat", "Parts/ToonImpact.efkmat", "Parts/ToonWaterTube.efkmat"})
        s.served[material] = std::nullopt;
    for (const char *name : {"Light.efk", "toonwater.efk"})
    {
        INFO(name);
        const efk::EffectId effect = efk::LoadEffect(name);
        REQUIRE(effect != 0);
        CHECK(efk::GetEffectInfo(effect)->material_nodes > 0);
        efk::Play(effect, {});
    }
    uint32_t lit = 0;
    for (int frame = 0; frame < 4; ++frame)
    {
        s.advance(15);
        lit = std::max(lit, s.frame(1.0f));
    }
    CHECK(lit > 0);
    efk::StopAll();
    s.advance(2);
    s.served.clear();
    s.unload_all();
}

TEST_CASE("a material is compiled when its effect loads and its nodes draw its colour")
{
    Scene &s = scene();
    s.unload_all();
    // The same effect with its materials missing: no green from them.
    s.served["Parts/ToonImpact.efkmat"] = std::nullopt;
    s.served["Parts/ToonWaterTube.efkmat"] = std::nullopt;
    const uint32_t without = green_of(s, efk::LoadEffect("toonwater.efk"));
    s.unload_all();
    const efk::Stats before = efk::GetStats();
    serve_materials(s, "$F3$(0.0,1.0,0.0)");
    const efk::EffectId effect = efk::LoadEffect("toonwater.efk");
    REQUIRE(effect != 0);
    CHECK(efk::GetEffectInfo(effect)->material_nodes == 0);
    const uint32_t with = green_of(s, effect);
    const efk::Stats after = efk::GetStats();
    CHECK(after.materials_compiled + after.materials_from_cache ==
          before.materials_compiled + before.materials_from_cache + 2);
    CHECK(after.materials_refused == before.materials_refused);
    CHECK(without < 10);
    CHECK(with > without + 100);
    s.served.clear();
    s.unload_all();
}

TEST_CASE("a material's fragment-only code under #ifdef FRAGCOLOR is drawn")
{
    // As four of Caribbean Legend's six-way smoke materials keep their discard and near fade: FRAGCOLOR is the
    // generator's macro in the fragment stage only.
    Scene &s = scene();
    s.unload_all();
    const std::string tail = "#ifdef FRAGCOLOR\nemissive = $F3$(0.0,1.0,0.0);\n#endif\n";
    s.served["Parts/ToonImpact.efkmat"] = invented_material(3, 7, "$F3$(1.0,0.0,0.0)", tail);
    s.served["Parts/ToonWaterTube.efkmat"] = invented_material(4, 7, "$F3$(1.0,0.0,0.0)", tail);
    CHECK(green_of(s, efk::LoadEffect("toonwater.efk")) > 100);
    s.served.clear();
    s.unload_all();
}

TEST_CASE("a material whose code does not compile is refused by name and its nodes are not drawn")
{
    Scene &s = scene();
    s.unload_all();
    const efk::Stats before = efk::GetStats();
    serve_materials(s, "no_such_variable.xyz");
    const efk::EffectId effect = efk::LoadEffect("toonwater.efk");
    REQUIRE(effect != 0);
    CHECK(green_of(s, effect) < 10);
    CHECK(efk::GetStats().materials_refused == before.materials_refused + 2);
    CHECK(efk::GetStats().materials_compiled == before.materials_compiled);
    s.served.clear();
    s.unload_all();
}

TEST_CASE("a material out of the bounds of the game's own is refused by name and its nodes are not drawn")
{
    std::string long_code;
    while (long_code.size() <= 8 * 1024)
        long_code += "$F1$ pad" + std::to_string(long_code.size()) + " = 0.0;\n";
    // Code that closes the generated main and declares after other text on a line; the function it opens declares
    // the locals the generator's end of main uses.
    const std::string reopen =
        " void efk_f(){ vec3 worldPos = vec3(0.0); vec3 worldPositionOffset = vec3(0.0); vec4 vcolor = vec4(1.0); "
        "vec2 uv1 = vec2(0.0); vec2 uv2 = vec2(0.0); float opacityMask = 1.0; float opacity = 1.0; "
        "vec3 emissive = vec3(0.0, 1.0, 0.0); vec3 worldNormal = vec3(0.0); vec3 worldBinormal = vec3(0.0); "
        "vec3 worldTangent = vec3(0.0); vec3 pixelNormalDir = vec3(0.0); vec2 particleTime = vec2(0.0);\n";
    const struct
    {
        const char *what;
        std::string tail, first_param, first_texture;
    } cases[] = {
        {"a uniform declared after other text", "} uniform vec4 zz[300]; void efk_g(){ zz[3]; }" + reopen, "inv_param0",
         "inv_tex0"},
        {"a sampler at a binding of its own",
         "} layout(binding = 40) uniform sampler2D zq; void efk_g(){ textureLod(zq, vec2(0.0), 0.0); }" + reopen,
         "inv_param0", "inv_tex0"},
        {"a uniform block at a binding of its own",
         "} layout(std140, binding = 9) uniform ZB { vec4 q[1000]; } zb; void efk_g(){ zb.q[3]; }" + reopen,
         "inv_param0", "inv_tex0"},
        {"a sampler in a set of its own",
         "} layout(set = 3, binding = 0) uniform sampler2D zq; void efk_g(){ textureLod(zq, vec2(0.0), 0.0); }" +
             reopen,
         "inv_param0", "inv_tex0"},
        {"push constants", "} layout(push_constant) uniform PC { vec4 q; } pc; void efk_g(){ pc.q; }" + reopen,
         "inv_param0", "inv_tex0"},
        {"a loop without a bound", "for(;;){}\n", "inv_param0", "inv_tex0"},
        {"a while loop", "while (opacity > 0.0) { opacity += 1.0; }\n", "inv_param0", "inv_tex0"},
        {"a parameter name of 300 characters", "", std::string(300, 'p'), "inv_tex0"},
        {"a parameter name that is not an identifier", "", "inv param", "inv_tex0"},
        {"a texture name of 300 characters", "", "inv_param0", std::string(300, 't')},
        {"code over 8 KiB", long_code, "inv_param0", "inv_tex0"},
        {"code that asks for an extension", "#extension GL_EXT_YUV_target : require\n", "inv_param0", "inv_tex0"},
    };
    for (const auto &c : cases)
    {
        INFO(c.what);
        Scene &s = scene();
        s.unload_all();
        const efk::Stats before = efk::GetStats();
        s.served["Parts/ToonImpact.efkmat"] =
            invented_material(3, 7, "$F3$(0.0,1.0,0.0)", c.tail, c.first_param, c.first_texture);
        s.served["Parts/ToonWaterTube.efkmat"] =
            invented_material(4, 7, "$F3$(0.0,1.0,0.0)", c.tail, c.first_param, c.first_texture);
        const efk::EffectId effect = efk::LoadEffect("toonwater.efk");
        REQUIRE(effect != 0);
        CHECK(green_of(s, effect) < 10);
        CHECK(efk::GetStats().materials_refused == before.materials_refused + 2);
        s.served.clear();
        s.unload_all();
    }
}

TEST_CASE("a compiled material is read from the cache next time, and a damaged entry is compiled again")
{
    namespace fs = std::filesystem;
    Scene &s = scene();
    s.unload_all();
    const fs::path cache = fs::path(std::getenv("TMPDIR")) / "texture-cache";
    std::map<fs::path, fs::file_time_type> old_files;
    for (const auto &entry : fs::directory_iterator(cache))
        old_files[entry.path()] = entry.last_write_time();
    // Emissive values no other case uses: entries of their own.
    serve_materials(s, "$F3$(0.0,0.9,0.0)");
    const efk::Stats first = efk::GetStats();
    CHECK(green_of(s, efk::LoadEffect("toonwater.efk")) > 100);
    CHECK(efk::GetStats().materials_compiled == first.materials_compiled + 2);
    // The materials' entries (their header names the kind); texture transcodes write beside them meanwhile.
    std::vector<fs::path> entries;
    for (const auto &entry : fs::directory_iterator(cache))
    {
        char magic[8] = {};
        std::ifstream(entry.path(), std::ios::binary).read(magic, sizeof(magic));
        if (!old_files.contains(entry.path()) && std::memcmp(magic, "EFKMAT", 6) == 0)
            entries.push_back(entry.path());
    }
    REQUIRE(entries.size() == 2);
    s.unload_all();

    const efk::Stats second = efk::GetStats();
    CHECK(green_of(s, efk::LoadEffect("toonwater.efk")) > 100);
    CHECK(efk::GetStats().materials_from_cache == second.materials_from_cache + 2);
    CHECK(efk::GetStats().materials_compiled == second.materials_compiled);
    s.unload_all();

    // One entry's payload damaged: that material is compiled again, the other read.
    {
        std::fstream file(entries[0], std::ios::in | std::ios::out | std::ios::binary);
        file.seekp(-8, std::ios::end);
        file.write("damaged!", 8);
    }
    const efk::Stats third = efk::GetStats();
    CHECK(green_of(s, efk::LoadEffect("toonwater.efk")) > 100);
    CHECK(efk::GetStats().materials_compiled == third.materials_compiled + 1);
    CHECK(efk::GetStats().materials_from_cache == third.materials_from_cache + 1);
    s.served.clear();
    s.unload_all();
}

TEST_CASE("an effect texture whose header claims more than the GPU can hold is refused before it is decoded")
{
    // 212 bytes: a BC7 DDS header of 65536 x 65536 and one block. Decoded, its top level alone would be 17 GB.
    std::vector<uint8_t> dds(148 + 64, 0);
    const auto u32 = [&](size_t at, uint32_t v) { std::memcpy(dds.data() + at, &v, 4); };
    std::memcpy(dds.data(), "DDS ", 4);
    u32(4, 124);
    u32(8, 0x1007 | 0x80000); // caps, height, width, pixel format, linear size
    u32(12, 65536);
    u32(16, 65536);
    u32(28, 1);
    u32(76, 32);
    u32(80, 4); // four-cc
    std::memcpy(dds.data() + 84, "DX10", 4);
    u32(108, 0x1000);
    u32(128, 98); // DXGI_FORMAT_BC7_UNORM
    u32(132, 3);  // 2D
    u32(140, 1);
    Scene &s = scene();
    s.unload_all();
    s.served["Texture/Arrow.png"] = dds;
    const efk::EffectId arrow = efk::LoadEffect("Simple_Model_UV.efkefc");
    REQUIRE(arrow != 0);
    CHECK(efk::GetEffectInfo(arrow)->missing_textures == 1);
    s.served.clear();
    s.unload_all();
}

TEST_CASE("a material whose compile the texture service drops is reported, not left pending")
{
    Scene &s = scene();
    s.unload_all();
    const efk::Stats before = efk::GetStats();
    serve_materials(s, "$F3$(0.0,0.7,0.1)");
    // Stopped, the service drops what is posted to it.
    render::ShutdownTextureCache();
    const efk::EffectId effect = efk::LoadEffect("toonwater.efk");
    REQUIRE(effect != 0);
    s.advance(1);
    CHECK(efk::GetStats().materials_pending == 0);
    CHECK(efk::GetStats().materials_refused == before.materials_refused + 2);
    render::TextureCacheConfig cache;
    cache.cache_directory = std::filesystem::path(std::getenv("TMPDIR")) / "texture-cache";
    render::ConfigureTextureCache(cache);
    s.served.clear();
    s.unload_all();
}

TEST_CASE("an effect file that cannot be read is refused once and nothing plays")
{
    Scene &s = scene();
    const uint32_t loaded = efk::GetStats().effects;
    CHECK(efk::LoadEffect("missing.efkefc") == 0);
    CHECK(efk::LoadEffect("missing.efkefc") == 0);
    CHECK(s.reads["missing.efkefc"] == 1);
    CHECK(efk::GetStats().effects == loaded);
    CHECK(efk::Play(0, {}) == efk::kNoInstance);
}

TEST_CASE("every effect of an installed game loads, plays and draws", "[.corpus]")
{
    namespace fs = std::filesystem;
    const char *root = std::getenv("STORM_GAME_DIR");
    if (!root || !*root)
    {
        std::puts("NOT_RUN: set STORM_GAME_DIR to an installed game");
        std::exit(77);
    }
    // The game's files by their path in lower case, as the file service finds them.
    std::map<std::string, fs::path> files;
    std::vector<std::string> effects;
    for (const auto &entry : fs::recursive_directory_iterator(fs::path(root) / ""))
    {
        const std::string key = storm::AsciiLower(fs::relative(entry.path(), root).generic_string());
        files[key] = entry.path();
        if (key.starts_with("resource/effects/") && key.ends_with(".efkefc"))
            effects.push_back(key);
    }
    if (effects.empty())
    {
        std::puts("NOT_RUN: this game has no effects in resource/effects");
        std::exit(77);
    }
    Scene &s = scene();
    s.unload_all();
    efk::SetFileReader([&files](const std::string &path) -> std::optional<std::vector<uint8_t>> {
        // Effects name files relative to their own folder ("../SixWaySmoke/x.efkmat"), as the game's file service
        // resolves them.
        const auto found = files.find(storm::ResourceKey(fs::path(path).lexically_normal().generic_string()));
        if (found == files.end())
            return std::nullopt;
        std::ifstream file(found->second, std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
    });
    std::printf("%-40s %5s %5s %5s %5s %5s %5s %8s %6s\n", "effect", "nodes", "sound", "dist", "soft", "mat", "gpu",
                "peak", "lit");
    int32_t peak_all = 0;
    for (const std::string &path : effects)
    {
        INFO(path);
        const efk::EffectId effect = efk::LoadEffect(path);
        REQUIRE(effect != 0);
        const efk::EffectInfo info = *efk::GetEffectInfo(effect);
        CHECK(info.missing_textures == 0);
        CHECK(info.missing_models == 0);
        CHECK(info.material_nodes == 0);
        CHECK(info.gpu_particle_nodes == 0);
        efk::Play(effect, {});
        int32_t peak = 0;
        uint32_t lit = 0;
        for (int frame = 0; frame < 120; ++frame)
        {
            s.advance(1);
            peak = std::max(peak, efk::GetStats().instances);
            if (frame % 30 == 29)
                lit = std::max(lit, s.frame(1.0f));
        }
        peak_all += peak;
        std::printf("%-40s %5d %5d %5d %5d %5d %5d %8d %6u\n", path.c_str() + 17, info.nodes, info.sounds,
                    info.distortion_nodes, info.soft_particle_nodes, info.material_nodes, info.gpu_particle_nodes, peak,
                    lit);
        efk::StopAll();
        s.advance(2);
    }
    std::printf("instances of all effects at their peaks: %d\n", peak_all);
    // Every material the effects name is compiled (a refused one is logged with its name and the reason).
    for (int i = 0; i < 6000 && efk::GetStats().materials_pending > 0; ++i)
    {
        s.advance(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const efk::Stats stats = efk::GetStats();
    std::printf("materials: %u loaded, %u compiled, %u from the cache, %u refused, %u pending\n", stats.materials,
                stats.materials_compiled, stats.materials_from_cache, stats.materials_refused, stats.materials_pending);
    CHECK(stats.materials_pending == 0);
    CHECK(stats.materials_refused == 0);
}
