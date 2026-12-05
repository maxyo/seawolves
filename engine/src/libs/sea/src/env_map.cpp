#include "loading_transaction.hpp"
#include "core.h"
#include <storm/render/effects.hpp>
#include <storm/render/far_lod.hpp>

#include "entity.h"
#include "math_inlines.h"
#include "sea.h"
#include "shared/messages.h"

#include "shared/layers.h"
#include "storm/render/d3d_interop.hpp"
#include "storm/render/mirror_camera.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>

void SEA::EnvMap_GetSideMatrix(D3DCUBEMAP_FACES Face, glm::mat4 &mView)
{
    glm::vec3 vLookTo, vUp;

    switch (Face)
    {
    case D3DCUBEMAP_FACE_POSITIVE_X:
        vLookTo = glm::vec3(1.0f, 0.0f, 0.0f);
        vUp = glm::vec3(0.0f, 1.0f, 0.0f);
        break;
    case D3DCUBEMAP_FACE_NEGATIVE_X:
        vLookTo = glm::vec3(-1.0f, 0.0f, 0.0f);
        vUp = glm::vec3(0.0f, 1.0f, 0.0f);
        break;
    case D3DCUBEMAP_FACE_POSITIVE_Y:
        vLookTo = glm::vec3(0.0f, 1.0f, 0.0f);
        vUp = glm::vec3(0.0f, 0.0f, -1.0f);
        break;
    case D3DCUBEMAP_FACE_NEGATIVE_Y:
        vLookTo = glm::vec3(0.0f, -1.0f, 0.0f);
        vUp = glm::vec3(0.0f, 0.0f, 1.0f);
        break;
    case D3DCUBEMAP_FACE_POSITIVE_Z:
        vLookTo = glm::vec3(0.0f, 0.0f, 1.0f);
        vUp = glm::vec3(0.0f, 1.0f, 0.0f);
        break;
    case D3DCUBEMAP_FACE_NEGATIVE_Z:
        vLookTo = glm::vec3(0.0f, 0.0f, -1.0f);
        vUp = glm::vec3(0.0f, 1.0f, 0.0f);
        break;
    }

    storm::math::viewMatrix(mView, glm::vec3(0.0f), vLookTo, vUp);
}

bool SEA::SunRoad_Render()
{
    namespace far_lod = storm::render::far_lod;
    struct PassScope // the far LODs choose for this target (storm/render/far_lod.hpp)
    {
        PassScope() { far_lod::pass = far_lod::CubeFace; }
        ~PassScope() { far_lod::pass = far_lod::Main; }
    } pass_scope;
    glm::mat4 mOldView = rs->GetView();
    glm::mat4 mOldProjection = rs->GetProjection();

    rs->EndScene();
    rs->PushRenderTarget();

    rs->SetProjection(storm::math::projectionMatrix(PI / 2.0f, 256.0f, 256.0f, 1.0f, 4000.0f));

    uint32_t Colors[6] = {0xd934c8, 0x2FFF1F, 0x0000FF, 0xFF00, 0xb28e11, 0x0};
    for (uint32_t i = 0; i < 6; i++)
    {
        if ((!bUnderSea && i == D3DCUBEMAP_FACE_NEGATIVE_Y) || !(cubeFaces_ & (1u << i)))
            continue;

        rs->BeginScene();
        bool bCool = rs->SetRenderTarget(sunRoadMap, 0, i, zStencil);
        bCool = D3D_OK != rs->Clear(0, nullptr, D3DCLEAR_ZBUFFER | D3DCLEAR_TARGET, 0x0, 1.0f, 0);

        glm::mat4 mView;
        EnvMap_GetSideMatrix(static_cast<D3DCUBEMAP_FACES>(i), mView);

        mView[3][0] = -(mView[0][0] * vCamPos.x - mView[1][0] * vCamPos.y + mView[2][0] * vCamPos.z);
        mView[3][1] = -(mView[0][1] * vCamPos.x - mView[1][1] * vCamPos.y + mView[2][1] * vCamPos.z);
        mView[3][2] = -(mView[0][2] * vCamPos.x - mView[1][2] * vCamPos.y + mView[2][2] * vCamPos.z);

        rs->SetView(mView);

        // Render scene here.
        if (!core.IsLayerFrozen(SEA_REFLECTION2))
        {
            auto &&entities = core.GetEntityIds(SEA_SUNROAD);
            for (auto ent_id : entities)
            {
                const auto hash = core.GetClassCode(ent_id);
                if (hash != dwShipCode && hash != dwSailCode && hash != dwIslandCode)
                {
                    core.Send_Message(ent_id, "l", MSG_SEA_SUNROAD_DRAW);
                }
            }
        }

        rs->EndScene();
    }

    rs->PopRenderTarget();
    rs->SetView(mOldView);
    rs->SetProjection(mOldProjection);

    rs->BeginScene();
    mOldView = rs->GetView();

    return true;
}

bool SEA::EnvMap_Render()
{
    namespace far_lod = storm::render::far_lod;
    struct PassScope // the far LODs choose for this target (storm/render/far_lod.hpp)
    {
        PassScope() { far_lod::pass = far_lod::CubeFace; }
        ~PassScope() { far_lod::pass = far_lod::Main; }
    } pass_scope;
    glm::mat4 mOldView = rs->GetView();
    glm::mat4 mOldProjection = rs->GetProjection();
    rs->EndScene();
    rs->PushRenderTarget();

    constexpr float kNear = 1.0f, kFar = 4000.0f;
    rs->SetProjection(storm::math::projectionMatrix(PI / 2.0f, 256.0f, 256.0f, kNear, kFar));

    // The cube is the planar reflection: drawn from the camera mirrored in the still water (the pixel shader looks it
    // up along the ray reflected at the water), so only what stands above the water may be in it. Geometry under the
    // surface (a harbour's floor, the piles and quay walls below the waterline, hulls below their waterline) would lie
    // between the mirrored camera and the water and hide what the water reflects (a pier's post under the water shows
    // as a dark post standing in the open water): clipped at the still level.
    const float level = driver_.Ready() ? driver_.Current().MeanLevel() : 0.0f;
    const glm::vec3 eye(vCamPos.x, 2.0f * level - vCamPos.y, vCamPos.z);
    uint32_t clipping = 0;
    rs->GetRenderState(D3DRS_CLIPPLANEENABLE, &clipping);
    const float above[4] = {0.0f, bUnderSea ? -1.0f : 1.0f, 0.0f, bUnderSea ? level : -level};
    rs->SetClipPlane(0, above);
    rs->SetRenderState(D3DRS_CLIPPLANEENABLE, 1);

    uint32_t Colors[6] = {0xd934c8, 0x2FFF1F, 0x0000FF, 0xFF00, 0xb28e11, 0x0};
    for (uint32_t i = 0; i < 6; i++)
    {
        if ((!bUnderSea && i == D3DCUBEMAP_FACE_NEGATIVE_Y) || !(cubeFaces_ & (1u << i)))
            continue;

        rs->BeginScene();
        bool bCool = rs->SetRenderTarget(envMap, 0, i, zStencil);
        bCool = D3D_OK != rs->Clear(0, nullptr, D3DCLEAR_ZBUFFER | D3DCLEAR_TARGET, Colors[i] /*0x0*/, 1.0f, 0);

        glm::mat4 mView;
        EnvMap_GetSideMatrix(static_cast<D3DCUBEMAP_FACES>(i), mView);

        mView[3][0] = -(mView[0][0] * eye.x + mView[1][0] * eye.y + mView[2][0] * eye.z);
        mView[3][1] = -(mView[0][1] * eye.x + mView[1][1] * eye.y + mView[2][1] * eye.z);
        mView[3][2] = -(mView[0][2] * eye.x + mView[1][2] * eye.y + mView[2][2] * eye.z);

        rs->SetView(mView);

        // Render scene here.
        {
            auto &&entities = core.GetEntityIds(SEA_REFLECTION);
            for (auto ent_id : entities)
            {
                core.Send_Message(ent_id, "l", MSG_SEA_REFLECTION_DRAW);
            }
        }
        {
            auto &&entities = core.GetEntityIds(SEA_REFLECTION2);
            for (auto ent_id : entities)
            {
                core.Send_Message(ent_id, "l", MSG_SEA_REFLECTION_DRAW);
            }
        }
        storm::render::SeaReflectionFaceDrawn(static_cast<int>(i), kNear, kFar);

        rs->EndScene();
    }
    rs->SetRenderState(D3DRS_CLIPPLANEENABLE, clipping);

    rs->PopRenderTarget();
    rs->SetView(mOldView);
    rs->SetProjection(mOldProjection);

    rs->BeginScene();

    return true;
}

void SEA::Mirror_Release()
{
    TEXTURE_RELEASE(rs, mirror_);
    rs->DepthSurfaceRelease(mirrorDepth_);
    mirrorDepth_ = {};
    mirrorSize_ = {};
}

std::optional<storm::render::EffectsSeaMirror> SEA::Mirror_Render()
{
    // Only over a sea seen from above (under the surface the cube alone), and while the setting asks for it.
    using storm::fx::SeaReflections;
    const SeaReflections reflections = storm::render::CurrentEffectsSea().reflections;
    if (reflections == SeaReflections::Cube)
    {
        if (mirror_ >= 0)
            Mirror_Release();
        return std::nullopt;
    }
    if (bUnderSea || !cubeSeaInView_ || !driver_.Ready())
        return std::nullopt;
    const float level = driver_.Current().MeanLevel();
    if (reflections == SeaReflections::Full)
    {
        // Where the renderer cannot make it (it says so once), the reflection layers' mirror at «High» stands in.
        if (std::optional<storm::render::EffectsSeaMirror> scene =
                storm::render::SceneMirror(level, storm::sea::CubeSchedule::kMargin))
        {
            if (mirror_ >= 0)
                Mirror_Release();
            return scene;
        }
    }
    if (mirrorFailed_)
        return std::nullopt;
    const int divisor = reflections == SeaReflections::Medium ? 4 : 2;
    const POINT scene = rs->GetRenderTargetSize();
    const POINT size{std::max<LONG>(scene.x / divisor, 1), std::max<LONG>(scene.y / divisor, 1)};
    if (mirror_ < 0 || size.x != mirrorSize_.x || size.y != mirrorSize_.y)
    {
        Mirror_Release();
        mirror_ = rs->TextureCreate(static_cast<UINT>(size.x), static_cast<UINT>(size.y), 1, D3DUSAGE_RENDERTARGET,
                                    D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT);
        mirrorDepth_ = rs->DepthSurfaceCreate(static_cast<UINT>(size.x), static_cast<UINT>(size.y), D3DFMT_D24S8);
        if (mirror_ < 0 || !mirrorDepth_)
        {
            spdlog::error("sea: the mirror's {}x{} target cannot be made: the water reflects the cube alone", size.x,
                          size.y);
            Mirror_Release();
            mirrorFailed_ = true;
            return std::nullopt;
        }
        mirrorSize_ = size;
    }

    namespace far_lod = storm::render::far_lod;
    struct PassScope // the far LODs choose for this target (storm/render/far_lod.hpp)
    {
        PassScope() { far_lod::pass = far_lod::Reflection; }
        ~PassScope() { far_lod::pass = far_lod::Main; }
    } pass_scope;
    const glm::mat4 oldView = rs->GetView();
    const glm::mat4 oldProjection = rs->GetProjection();
    glm::mat4 inverseView = oldView;
    storm::math::invertRigid(inverseView);
    // Widened by the angle the cube schedule widens the rays it reads by, for the waves' tilt.
    const storm::render::MirrorCamera camera =
        storm::render::MirrorOf(vCamPos, glm::vec3(inverseView[2]), glm::vec3(inverseView[1]), level, oldProjection,
                             storm::sea::CubeSchedule::kMargin);

    rs->EndScene();
    rs->PushRenderTarget();
    rs->BeginScene();
    rs->SetRenderTarget(mirror_, 0, 0, mirrorDepth_);
    rs->Clear(0, nullptr, D3DCLEAR_ZBUFFER | D3DCLEAR_TARGET, 0x0, 1.0f, 0);
    rs->SetProjection(camera.projection);
    rs->SetView(camera.view);
    uint32_t clipping = 0;
    rs->GetRenderState(D3DRS_CLIPPLANEENABLE, &clipping);
    const float above[4] = {0.0f, 1.0f, 0.0f, -level}; // as the cube's (EnvMap_Render)
    rs->SetClipPlane(0, above);
    rs->SetRenderState(D3DRS_CLIPPLANEENABLE, 1);
    for (const auto layer : {SEA_REFLECTION, SEA_REFLECTION2})
        for (auto ent_id : core.GetEntityIds(layer))
            core.Send_Message(ent_id, "l", MSG_SEA_REFLECTION_DRAW);
    rs->SetRenderState(D3DRS_CLIPPLANEENABLE, clipping);
    rs->EndScene();
    rs->PopRenderTarget();
    rs->SetView(oldView);
    rs->SetProjection(oldProjection);
    rs->BeginScene();

    storm::render::EffectsSeaMirror mirror;
    mirror.texture = storm::render::BgfxTextureOf(rs->GetTextureFromID(mirror_), nullptr, nullptr);
    mirror.rows = camera.rows;
    mirror.margin = camera.margin;
    return mirror;
}
