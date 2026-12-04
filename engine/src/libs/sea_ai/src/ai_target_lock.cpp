#include "ai_target_lock.h"

#include "ai_fort.h"
#include "ai_helper.h"
#include "ai_ship.h"
#include "math_inlines.h"
#include "shared/sea_ai/script_defines.h"
#include "v_data.h"

#include <limits>

namespace
{
constexpr float kLockRange = 1200.0f; // metres from the player's ship, as Caribbean Legend

// The squared distance in pixels from the screen centre, or infinity when `p` is behind the camera or off screen.
float ScreenCentreDistance(const glm::vec3 &p)
{
    glm::mat4 view, proj;
    AIHelper::pRS->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    AIHelper::pRS->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(proj));
    const glm::vec4 c = proj * view * glm::vec4(p, 1.0f);
    if (!(c.w > 0.01f))
        return std::numeric_limits<float>::infinity();
    const glm::vec2 ndc = glm::vec2(c.x, c.y) / c.w;
    if (!(ndc.x >= -1.0f && ndc.x <= 1.0f && ndc.y >= -1.0f && ndc.y <= 1.0f))
        return std::numeric_limits<float>::infinity();
    D3DVIEWPORT9 vp;
    AIHelper::pRS->GetViewport(&vp);
    const glm::vec2 px = ndc * glm::vec2(vp.Width, vp.Height) * 0.5f;
    return glm::dot(px, px);
}

bool WithinRange(const AIShip *own, const glm::vec3 &p)
{
    const glm::vec3 d = p - own->GetPos();
    return d.x * d.x + d.z * d.z <= kLockRange * kLockRange;
}

// Forts count while in normal mode; while the sea is alarmed only an enemy fort does (the game's rule).
bool FortCounts(const AIShip *own, AIFort::AI_FORT *fort)
{
    if (!fort->isNormalMode())
        return false;
    auto *alarmed = static_cast<VDATA *>(core.GetScriptVariable("seaAlarmed"));
    if (!alarmed || alarmed->GetInt() == 0)
        return true;
    return Helper.GetRelation(own->GetACharacter(), fort->GetACharacter()) == RELATION_ENEMY;
}
} // namespace

void AITargetLock::Clear()
{
    ship_ = nullptr;
    fort_ = -1;
    cannon_ = 0;
}

bool AITargetLock::Resolve(const AIShip *own, AIShip *&ship, glm::vec3 &cannon) const
{
    ship = nullptr;
    if (ship_)
    {
        for (auto *other : AIShip::AIShips)
            if (other != own && other->GetACharacter() == ship_ && !other->isDead())
            {
                ship = other;
                return true;
            }
        return false;
    }
    if (fort_ < 0 || !AIFort::pAIFort || static_cast<uint32_t>(fort_) >= AIFort::pAIFort->GetNumForts())
        return false;
    auto *fort = AIFort::pAIFort->GetFort(fort_);
    if (!FortCounts(own, fort))
        return false;
    if (cannon_ < fort->GetAllCannonsNum() && !fort->GetCannon(cannon_)->isDamaged())
    {
        cannon = fort->GetCannon(cannon_)->GetPos();
        return true;
    }
    // The locked cannon is lost: the fort's live cannon nearest the player's ship stands for it.
    float best = std::numeric_limits<float>::infinity();
    for (uint32_t i = 0; i < fort->GetAllCannonsNum(); i++)
    {
        auto *c = fort->GetCannon(i);
        if (c->isDamaged())
            continue;
        const float d = storm::math::lengthXZ(c->GetPos() - own->GetPos());
        if (d < best)
        {
            best = d;
            cannon = c->GetPos();
        }
    }
    return best < std::numeric_limits<float>::infinity();
}

void AITargetLock::TakeNearestToScreenCentre(AIShip *own)
{
    float best = std::numeric_limits<float>::infinity();
    for (auto *other : AIShip::AIShips)
    {
        if (other == own || other->isDead())
            continue;
        const glm::vec3 p = other->GetPos() + glm::vec3(0.0f, other->GetBoxsize().y * 0.25f, 0.0f);
        if (!WithinRange(own, p))
            continue;
        if (const float d = ScreenCentreDistance(p); d < best)
        {
            best = d;
            ship_ = other->GetACharacter();
            fort_ = -1;
        }
    }
    if (!AIFort::pAIFort)
        return;
    for (uint32_t f = 0; f < AIFort::pAIFort->GetNumForts(); f++)
    {
        auto *fort = AIFort::pAIFort->GetFort(f);
        if (!FortCounts(own, fort))
            continue;
        for (uint32_t i = 0; i < fort->GetAllCannonsNum(); i++)
        {
            auto *c = fort->GetCannon(i);
            if (c->isDamaged() || !WithinRange(own, c->GetPos()))
                continue;
            if (const float d = ScreenCentreDistance(c->GetPos()); d < best)
            {
                best = d;
                ship_ = nullptr;
                fort_ = static_cast<int32_t>(f);
                cannon_ = i;
            }
        }
    }
}

void AITargetLock::Update(AIShip *own, bool toggle)
{
    AIShip *ship;
    glm::vec3 cannon;
    if (!Resolve(own, ship, cannon))
        Clear();
    if (!toggle)
        return;
    if (ship_ || fort_ >= 0)
        Clear();
    else
        TakeNearestToScreenCentre(own);
}

ATTRIBUTES *AITargetLock::Character() const
{
    if (ship_)
        return ship_;
    if (fort_ >= 0 && AIFort::pAIFort && static_cast<uint32_t>(fort_) < AIFort::pAIFort->GetNumForts())
        return AIFort::pAIFort->GetFort(fort_)->GetACharacter();
    return nullptr;
}

AIShip *AITargetLock::Ship(const AIShip *own) const
{
    AIShip *ship;
    glm::vec3 cannon;
    return Resolve(own, ship, cannon) ? ship : nullptr;
}

bool AITargetLock::Fire(AIShip *own) const
{
    AIShip *ship;
    glm::vec3 cannon;
    if (!Resolve(own, ship, cannon))
        return false;
    auto *cc = own->GetCannonController();
    if (ship ? !cc->isCanFire(ship) : !cc->isCanFirePos(cannon))
        return false;
    const bool fired = ship ? cc->Fire(ship) : cc->Fire(cannon);
    if (fired)
    {
        ATTRIBUTES *target = Character();
        core.Event(SHIP_FIRE_ACTION, "aal", target, Helper.GetMainCharacter(target),
                   Helper.GetScriptRelationSafe(own->GetACharacter(), target));
    }
    return fired;
}
