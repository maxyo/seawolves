#include "wdm_gulls.h"

#include "storm/render/effects.hpp"
#include "wdm_objects.h"
#include "wdm_ship.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int kPoses = 4, kPose = 32; // the texture: poses side by side, texels across one
constexpr float kArea = 70.0f;        // the flocks' places lie in a square of this half side round the ship
constexpr float kFlight = 22.0f;      // their height over the map
constexpr float kSize = 1.5f;         // half a gull's span

// How much of a texel the line from `a` to `b` of half width `w` covers.
float Stroke(glm::vec2 p, glm::vec2 a, glm::vec2 b, float w)
{
    const glm::vec2 along = b - a;
    const float t = std::clamp(glm::dot(p - a, along) / glm::dot(along, along), 0.0f, 1.0f);
    return std::clamp(w * (1.0f - 0.6f * t) - glm::distance(p, a + t * along) + 0.5f, 0.0f, 1.0f);
}

// A gull from above, flying up the picture, its wings from stretched to folded.
storm::render::TextureImage GullPoses()
{
    storm::render::TextureImage image;
    image.width = kPoses * kPose;
    image.height = kPose;
    image.rgba.reserve(image.width * image.height * 4);
    for (int y = 0; y < kPose; ++y)
        for (int x = 0; x < kPoses * kPose; ++x)
        {
            const float fold = static_cast<float>(x / kPose) / (kPoses - 1);
            const glm::vec2 p(std::fabs(x % kPose - 15.5f), y - 15.5f);
            const glm::vec2 elbow(6.5f - 1.5f * fold, -3.0f), tip(14.5f - 6.0f * fold, 1.5f + 3.0f * fold);
            const float wings = std::max(Stroke(p, {0.0f, -0.5f}, elbow, 2.2f), Stroke(p, elbow, tip, 1.8f));
            const float a = std::max(wings, Stroke(p, {0.0f, -4.0f}, {0.0f, 6.0f}, 2.0f));
            const float end = std::clamp(p.x - 11.0f + 5.0f * fold, 0.0f, 1.0f); // the dark ends of the wings
            const auto c = static_cast<uint8_t>(250.0f - 150.0f * end);
            image.rgba.insert(image.rgba.end(), {c, c, c, static_cast<uint8_t>(255.0f * a)});
        }
    return image;
}
} // namespace

WdmGulls::WdmGulls()
{
    texture_ = wdmObjects->rs->TextureCreate(GullPoses(), false);
}

WdmGulls::~WdmGulls()
{
    if (texture_ >= 0)
        wdmObjects->rs->TextureRelease(texture_);
}

void WdmGulls::Update(float dltTime)
{
    if (!wdmObjects->playerShip)
        return;
    time_ = std::fmod(time_ + dltTime, 3600.0f);
    float shipX, shipZ, shipAy;
    wdmObjects->playerShip->GetPosition(shipX, shipZ, shipAy);
    for (int flock = 0; flock < kFlocks; ++flock)
    {
        // A flock keeps to its place on the map until the ship has left it behind, and then is ahead.
        const float placeX = shipX + std::remainder(61.0f * flock + 13.0f - shipX, 2.0f * kArea);
        const float placeZ = shipZ + std::remainder(37.0f * flock - 21.0f - shipZ, 2.0f * kArea);
        const float away = std::max(std::fabs(placeX - shipX), std::fabs(placeZ - shipZ)) / kArea;
        const float turn = flock % 2 ? 1.0f : -1.0f;
        for (int i = 0; i < kFlock; ++i)
        {
            Gull &gull = gulls_[flock * kFlock + i];
            const float own = 0.37f * i + 0.21f * flock;
            const float rate = 0.34f + 0.05f * std::sin(7.0f * own), radius = 9.0f + 3.5f * std::sin(11.0f * own);
            const float at = turn * time_ * rate + 2.1f * own;
            gull.pos = {placeX + radius * std::sin(at) + 3.0f * std::sin(0.5f * at + own),
                        kFlight + 2.0f * std::sin(time_ * 0.3f + 5.0f * own), placeZ + radius * std::cos(at)};
            gull.way = turn * glm::vec3(std::cos(at), 0.0f, -std::sin(at));
            gull.shown = 1.0f - glm::smoothstep(0.75f, 0.95f, away);
            // A few beats of the wings, then a glide.
            const float beat = std::fmod(time_ * 0.22f + own, 1.0f);
            gull.pose =
                beat < 0.45f
                    ? static_cast<uint32_t>((0.5f - 0.5f * std::cos(time_ * 11.0f + 9.0f * own)) * (kPoses - 0.01f))
                    : 0;
        }
    }
}

void WdmGulls::LRender(VRenderer *rs)
{
    if (texture_ < 0 || !wdmObjects->playerShip || storm::render::CurrentEffectsPreset() < 1)
        return;
    glm::mat4 view;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    std::array<RS_RECT, 2 * kFlocks * kFlock> rects;
    int32_t count = 0;
    for (const bool shadow : {true, false})
        for (const Gull &gull : gulls_)
        {
            const auto a = static_cast<uint32_t>(255.0f * gull.shown * (shadow ? 0.3f : 1.0f));
            if (!a)
                continue;
            const glm::vec3 way = glm::mat3(view) * gull.way;
            RS_RECT &r = rects[count++];
            r.vPos = shadow ? glm::vec3(gull.pos.x + 4.0f, 1.0f, gull.pos.z - 5.0f) : gull.pos;
            r.fSize = kSize;
            r.fAngle = std::atan2(way.x, way.y);
            r.dwColor = (a << 24) | (shadow ? 0x0a1420 : 0xffffff);
            r.dwSubTexture = gull.pose;
        }
    if (count == 0)
        return;
    DWORD depth = D3DZB_TRUE;
    rs->GetRenderState(D3DRS_ZENABLE, &depth);
    rs->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    rs->TextureSet(0, texture_);
    rs->DrawRects(rects.data(), count, "WdmWarringShipClouds", kPoses, 1);
    rs->SetRenderState(D3DRS_ZENABLE, depth);
}
