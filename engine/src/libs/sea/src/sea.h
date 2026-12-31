// *  Author : Vano, 1861; Description : Sea/Ocean/Water/Lake/River/pool  *
#pragma once

#include "sea_base.h"
#include "sea_patterns.hpp"
#include <array>
#include <chrono>
#include <optional>
#include "renderer.h"
#include "vma.hpp"
#include "cube_schedule.hpp"
#include "ocean_driver.hpp"
#include "parallel_for.hpp"
#include "sea_surface_gpu.hpp"
#include "sea_tree.hpp"
#include "ship_foam_patches.hpp"
#include "ship_wake.hpp"
#include "storm/render/effects.hpp"
#include "storm/scene_data/scene_data.hpp"
#include "wave_focus.hpp"


class SEA : public SEA_BASE, private SeaBlockTree
{
  private:
    uint32_t dwIslandCode = MakeHashValue("island");
    uint32_t dwShipCode = MakeHashValue("ship");
    uint32_t dwSailCode = MakeHashValue("sail");

    storm::render::VertexDeclarationId vertexDecl_;

    // A vertex of the sea's mesh. GPU surface: a point of the still water (vPos, metres from MeshOrigin; the rest 0),
    // displaced by the vertex shader (sea_surface_gpu.hpp). CPU surface: displaced here, every frame, the point of
    // the still water in (tu, tv).
    struct SeaVertex
    {
        glm::vec3 vPos;
        glm::vec3 vNormal;
        float tu, tv;
    };

    struct SeaTrash
    {
        glm::vec3 vPos;
        glm::vec3 vSpeed;
        uint32_t dwSubTexture;
        float fTime;
        float fSize;
    };

    struct SeaLight
    {
        glm::vec3 vPos;
        glm::vec3 vSpeed;
        uint32_t dwSubTexture;
        float fTime;
    };

    VRenderer *rs;
    static SEA *pSea;

    float fMaxSeaDistance;

    glm::vec3 vWorldOffset;

    bool bStarted;
    bool bUnderSea;
    bool bUnderSeaEnable;
    float bUnderSeaStarted;

    int32_t iVSeaBuffer, iISeaBuffer;

    // Renderer texture id: the environment cube.
    int32_t envMap = -1;
    storm::render::DepthSurfaceId zStencil;

    void CreateTargets();
    void ReleaseTargets();

    SeaVertex *pVSea;

    uint32_t dwNumFrustumPlanes;

    int32_t iSeaTrashTexture;
    float fLastTrashTime;
    std::vector<SeaTrash> aSeaTrash;
    std::vector<RS_RECT> aTrashRects;

    int32_t iSeaLightTexture;
    std::vector<SeaLight> aSeaLights;
    float fLastLightTime;
    std::vector<RS_RECT> aLightsRects;

    // The flat grid in the buffers (GPU surface): the blocks it was built from (iTX, iTY, iSize, iLOD each), its tree's
    // place and step. Rebuilt only when one of them changes (BuildMesh); the CPU surface rewrites the buffers.
    std::vector<int32_t> aMeshBlocks;
    glm::vec3 vMeshTree{};
    float fMeshGridStep = 0.0f;
    bool bMeshBuilt = false;
    // The wave field (ocean_driver.hpp: made on the worker) and what the GPU reads of it this frame: the samples for
    // the vertex shader (sea_surface_gpu.hpp, D3DVERTEXTEXTURESAMPLER0) and the slope moments for the pixel shader
    // (one mipmapped texture per cascade, stages kSlopeStage..), made for `textureCascades_` x `textureSize_`.
    storm::sea::ocean::Driver driver_;
    storm::sea::ocean::SeaInput keys_{};
    // The scripts' first wave came without its scale (reported once).
    bool scaleMissing_ = false;
    // The settings' shallows where the place has them (a location with a surf map, as that engine asks), or null.
    const storm::scene_data::FftShallowWater *Shallows() const;
    // The field's main cascade is sampled as the FFT settings' (ocean_driver: the settings give its warp's cell).
    bool MainSampled() const
    {
        return keys_.fft.main_warp_cell > 0.0f &&
               driver_.Current().Layout().size() > storm::sea::ocean::kFftMainCascade;
    }
    int32_t fieldTexture_ = -1;
    std::array<int32_t, sea_gpu::kMaxCascades> slopeTextures_{-1, -1, -1};
    int textureCascades_ = 0, textureSize_ = 0;
    // The field a frame uses is chosen after the previous frame's draw (AdvanceField), so the ships and cameras of the
    // frame's execute stage and its draw read the same field; it is uploaded for the first of the frame's readers
    // on the GPU (UploadField: HeightField, the sea's draw).
    bool uploadPending_ = false;
    void AdvanceField(float dt);
    void UploadField();
    float WindDirection() const;
    float WindSpeed() const;
    static storm::scene_data::FftSeaSettings LoadSettings();
    // The sea's settings (a game's own FFT settings or the engine's default, LoadSettings) and its patterns, the game's
    // or made at load (PatternTexture): the whitecaps' (and the surf foam's front), the foam lace (the surf's and the
    // ships' crests), the caustics.
    storm::scene_data::FftSeaSettings settings_;
    int32_t foamPattern_ = -1;
    int32_t foamLace_ = -1;
    int32_t causticsPattern_ = -1;
    // The ships' foam patches' atlas and breakup noise (the game's, with its fft_ship_foam; -1: none)
    int32_t shipFoamAtlas_ = -1;
    int32_t shipFoamBreakup_ = -1;
    int32_t PatternTexture(const char *name, storm::sea::SeaPattern kind);
    // The place's surf foam: the FFT settings' with its surf map's shoreFoam over them (UpdateShore); none without a
    // surf map.
    std::optional<storm::scene_data::FftShoreFoam> shoreFoam_;
    // The place's shore (ocean_shore.hpp) for a game whose FFT settings calm the waves there, rebuilt when the place
    // changes it (scene_shore.hpp revision), and its texels for the vertex shader (D3DVERTEXTEXTURESAMPLER1; a texel of
    // zeros without a shore).
    std::shared_ptr<const storm::sea::ocean::Shore> shore_;
    uint64_t shoreRevision_ = ~0ull;
    int32_t shoreTexture_ = -1;
    void UpdateShore();

    // Where the sea's vertices are displaced. Checking: on the CPU until the GPU surface self-check (sea_surface_check.hpp)
    // has compared the shader's surface with Field::Point on this device; Gpu after it passed; Cpu when it failed or
    // could not run (logged as an error: the fallback costs game-thread time).
    enum class Surface
    {
        Checking,
        Gpu,
        Cpu,
    };
    Surface surface_ = Surface::Checking;
    uint32_t surfaceCheck_ = 0;        // the check in flight (its ticket), 0 none
    uint32_t surfaceCheckFrames_ = 0;  // frames it has been in flight
    uint32_t surfaceCheckLosses_ = 0;  // checks lost with the device and started again
    static constexpr uint32_t kSurfaceCheckFrames = 600;
    static constexpr uint32_t kSurfaceCheckLosses = 3;
    void UpdateSurfaceCheck();
    void SurfaceCheckFailed(const std::string &why);
    // The check's own field (a fixed sea of the layout in use, uploaded once per check) and its texture.
    std::unique_ptr<storm::sea::ocean::Field> checkField_;
    int32_t checkTexture_ = -1;
    storm::ParallelFor meshWorkers_; // the CPU surface's blocks (BuildCpuMesh)

    bool bStop;
    // The hulls the Execute stage put on the water, handed to the renderer's wakes when the sea draws.
    std::vector<storm::render::EffectsWaveSource> waveSources_;
    storm::sea::WaveFocus waveFocus_;
    // A game's FFT ship wake (ship_wake.hpp): this frame's hulls and the emitters handed to the renderer.
    std::vector<storm::sea::ShipWakeHull> shipWakeHulls_;
    std::vector<storm::render::EffectsShipWakeEmitter> shipWakeEmitters_;
    // The ships' foam patches (ship_foam_patches.hpp), this frame's hulls for them and the patches drawn.
    storm::sea::ShipFoamPatches shipFoam_;
    std::vector<storm::sea::ShipFoamHull> shipFoamHulls_;
    std::vector<storm::render::EffectsShipFoamPatch> shipFoamDrawn_;
    bool shipWakeOverflowLogged_ = false;
    void ShipWake(storm::render::EffectsSeaFrame &frame);

    float fFogSeaDensity, fFogStartDistance;
    glm::vec3 vFogColor;
    bool bFogEnable;

    bool bTempFullMode;
    float fTempGridStep, fTempLodScale;

    int32_t iFoamTexture; // the game's foam texture (the hulls' wakes)

    bool HeightField(SeaHeightField &field) override;
    float WaveXZ(float x, float z, glm::vec3 *pNormal = nullptr) override;
    void AddWaveSource(const storm::render::EffectsWaveSource &source) override;
    bool DrawsShoreFoam() const override
    {
        return settings_.shore_foam.has_value();
    }

    void SetBlock(uint32_t dwBlockIndex);

    void DisplaceBlock(const SeaBlock &block);
    void WriteBlockVertices(const SeaBlock &block, SeaVertex *pVertices) const;
    bool BuildMesh();
    void BuildCpuMesh();
    glm::dvec2 MeshOrigin() const;

    bool EnvMap_Render();
    // The sea's mirror (README "Reflection"), drawn when the preset asks for it; none: the cube alone.
    std::optional<storm::render::EffectsSeaMirror> Mirror_Render();
    // The reflection layers into the cube face or mirror being drawn (env_map.cpp).
    void DrawReflections();
    size_t reflectionStandIns_ = 0; // the layers' models left out for the island, last logged
    void Mirror_Release();
    int32_t mirror_ = -1;
    storm::render::DepthSurfaceId mirrorDepth_;
    POINT mirrorSize_{};
    bool mirrorFailed_ = false; // its target could not be made (logged): not tried again

    // Environment cube faces drawn this frame (bit per D3DCUBEMAP_FACES; cube_schedule.hpp).
    storm::sea::CubeSchedule cubeSchedule_;
    std::vector<storm::sea::CubeSchedule::Object> cubeObjects_;
    uint32_t cubeFaces_ = 0;
    std::chrono::steady_clock::time_point cubeTime_{};
    bool cubeSeaInView_ = true; // the last frame drew sea blocks
    void EnvMap_GetSideMatrix(D3DCUBEMAP_FACES Face, glm::mat4 &mView);

    void SFLB_CreateBuffers();
    void CreateVertexDeclaration();

  public:
    SEA();
    ~SEA() override;

    bool Init() override;
    void Realize(uint32_t dwDeltaTime);

    float Trace(const glm::vec3 &vSrc, const glm::vec3 &vDst) override;
    float Cannon_Trace(int32_t iBallOwner, int32_t iCannonType, const glm::vec3 &src, const glm::vec3 &dst) override;

    bool Clip(const PLANE *planes, int32_t nplanes, const glm::vec3 &center, float radius, ADD_POLYGON_FUNC addpoly) override
    {
        return false;
    }

    const char *GetCollideMaterialName() override
    {
        return nullptr;
    };

    bool GetCollideTriangle(TRIANGLE &triangle) override
    {
        return false;
    }

    bool EditMode_Update();

    uint32_t AttributeChanged(ATTRIBUTES *pAttribute) override;

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::loading_realize:
            Realize(0);
            AdvanceField(0.0f);
            break;
        case Stage::realize:
            Realize(delta);
            AdvanceField(static_cast<float>(delta) * 0.001f);
            break;
        case Stage::lost_render:
            LostRender();
            break;
        case Stage::restore_render:
            RestoreRender();
            break;
        }
    }

    void LostRender();
    void RestoreRender();
};
