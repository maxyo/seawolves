// Character: firing a gun as Caribbean Legend's engine does it: the item's ignition delay, then a ball (a narrow beam
// of nine rays) or a grapeshot (shot_pattern.hpp). A game without those script events fires at once, one ball.
#include "character.h"

#include "characters_groups.h"
#include "collide.h"
#include "fight_rules.hpp"
#include "land_protocol.hpp"
#include "location.h"
#include "location_camera.h"
#include "shot_pattern.hpp"

#include "core.h"
#include "shared/messages.h"
#include "math_inlines.h"
#include "v_data.h"

#include <cmath>
#include <cstdlib>
#include <map>

using namespace storm::location;

namespace
{
constexpr float kAimRange = 100.0f;     // m: the aimed ball's reach
constexpr float kBeamSpread = 0.2f;     // m: the beam's outer rays at the far end
constexpr float kHeadShotRadius2 = 0.15f; // m²: a hit this close to the eyes is a head shot

float Uniform()
{
    return static_cast<float>(std::rand()) / (static_cast<float>(RAND_MAX) + 1.0f);
}
} // namespace

std::string Character::FirearmItem() const
{
    const char *item = AttributesPointer ? AttributesPointer->GetAttribute(
                                               fightMode == FightMode::musket ? "equip.musket" : "equip.gun")
                                         : nullptr;
    return item ? item : "";
}

// The event's answer, or `fallback` when the game's scripts do not handle it.
static int32_t EventLong(const char *event, entid_t chr, int32_t fallback)
{
    int32_t value = fallback;
    if (VDATA *vd = core.Event(event, "i", chr))
        vd->Get(value);
    return value;
}

void Character::StartShot(bool aimed, float aimTimeOfShot)
{
    if (pendingShot)
        return;
    float delay = 0.0f;
    if (VDATA *vd = core.Event("GetGunIgnitionDelay", "s", FirearmItem().c_str()))
        vd->Get(delay);
    if (!std::isfinite(delay) || delay < 0.0f)
        delay = 0.0f;
    if (delay <= 0.0f)
        return FireShot(aimed, aimTimeOfShot);
    PlaySound("gun_pan");
    pendingShot = PendingShot{aimed, delay, aimTimeOfShot};
    // The shot's clip waits for the powder
    if (!aimed)
        if (MODEL *m = Model(); m && m->GetAnimation())
            m->GetAnimation()->Player(0).Pause();
}

void Character::UpdatePendingShot(float dltTime)
{
    if (!pendingShot || (pendingShot->timer -= dltTime) > 0.0f)
        return;
    const PendingShot shot = *pendingShot;
    pendingShot.reset();
    if (!shot.aimed)
        if (MODEL *m = Model(); m && m->GetAnimation())
            m->GetAnimation()->Player(0).Play();
    FireShot(shot.aimed, shot.aimTime);
}

void Character::AimedShot()
{
    StartShot(true, aimTime);
}

// The aim's ray: the player's camera, else from the eyes to the aim point (or straight ahead).
void Character::AimRay(glm::vec3 &src, glm::vec3 &dir)
{
    glm::mat4 eye;
    const bool hasEye = LocationCamera::EyeLocator(*this, eye);
    src = hasEye ? glm::vec3(storm::math::pos(eye)) : curPos + glm::vec3(0.0f, height * 0.9f, 0.0f);
    dir = glm::vec3(sinf(ay), 0.0f, cosf(ay));
    if (IsPlayer())
    {
        glm::mat4 view;
        GetLocation()->GetRS()->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
        storm::math::invertRigid(view);
        const glm::vec3 cam = storm::math::pos(view);
        dir = storm::math::normalizeOrZero(glm::vec3(storm::math::vz(view)));
        // From the camera, starting level with the shooter so the ray does not hit him
        src = cam + dir * std::fmax(0.0f, glm::dot(src - cam, dir));
    }
    else if (aimPoint)
        dir = storm::math::normalizeOrZero(*aimPoint - src);
}

Character *Character::TraceCharacter(const glm::vec3 &src, const glm::vec3 &dst, glm::vec3 &hit)
{
    auto *collide = static_cast<COLLIDE *>(core.GetService("COLL"));
    if (!collide)
        return nullptr;
    const auto ids = core.GetEntityIds(SUN_TRACE);
    const float k = collide->Trace(ids, src, dst, nullptr, 0);
    if (k > 1.0f)
        return nullptr;
    auto *const e = core.GetEntityPointer(collide->GetObjectID());
    for (auto &found : GetLocation()->supervisor.character)
        if (found.c != this && found.c->Model() == e)
        {
            hit = src + (dst - src) * k;
            return found.c;
        }
    return nullptr;
}

bool Character::IsHeadShot(Character &target, const glm::vec3 &hit)
{
    glm::mat4 eye;
    if (!LocationCamera::EyeLocator(target, eye))
        return false;
    const glm::vec3 d = hit - glm::vec3(storm::math::pos(eye));
    return glm::dot(d, d) <= kHeadShotRadius2;
}

bool Character::IsFriendOf(const Character &other) const
{
    auto *groups = static_cast<CharactersGroups *>(core.GetEntityPointer(core.GetEntityId("CharactersGroups")));
    if (!groups)
        return false;
    const int32_t a = groups->FindGroupIndex(group), b = groups->FindGroupIndex(other.group);
    return a >= 0 && b >= 0 && groups->FindRelation(a, b).curState == CharactersGroups::rs_friend;
}

void Character::FireShot(bool aimed, float aimTimeOfShot)
{
    core.Send_Message(blade, "l", MSG_BLADE_GUNFIRE);
    glm::vec3 src, dir;
    AimRay(src, dir);
    if (!aimed)
    {
        float kDist;
        if (Character *target = FindGunTarget(kDist, CheckShotOnlyEnemyTest()))
            dir = storm::math::normalizeOrZero(target->curPos + glm::vec3(0.0f, target->height * 0.6f, 0.0f) - src);
    }
    if (EventLong("GetShardsQuantity", GetId(), 1) > 1)
        return FireShards(src, dir, aimed ? aimTimeOfShot : -1.0f);
    if (!aimed)
        return QuickShot();

    // A narrow beam: the centre ray and eight around it, the first character hit takes the ball
    const glm::vec3 right = storm::math::normalizeOrZero(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), dir));
    const glm::vec3 up = glm::cross(dir, right);
    constexpr float d = 0.70710677f;
    constexpr float around[9][2] = {{0, 0}, {0, 1}, {0, -1}, {1, 0}, {-1, 0}, {d, d}, {-d, d}, {d, -d}, {-d, -d}};
    Character *target = nullptr;
    glm::vec3 hit;
    for (const auto &o : around)
    {
        const glm::vec3 dst = src + dir * kAimRange + (right * o[0] + up * o[1]) * kBeamSpread;
        if ((target = TraceCharacter(src, dst, hit)) != nullptr)
            break;
    }
    FireReport report{GetId(), {}, 0.0f, false, aimTimeOfShot, false};
    if (target)
    {
        report.enemy = target->GetId();
        report.kDist = std::clamp(1.0f - glm::length(hit - src) / CHARACTER_FIGHT_FIREDIST, 0.0f, 1.0f);
        report.hit = true;
        report.headShot = IsHeadShot(*target, hit);
        target->Hit(fgt_hit_fire);
        PushByShot(target);
    }
    MESSAGE fireEvent;
    fightRules().ResetFireEvent(fireEvent, landFacts().events, report);
    core.Event("Location_CharacterFire", fireEvent);
}

// A shot from the hip: the nearest enemy ahead, if the scripts let the ball reach him.
void Character::QuickShot()
{
    float kDist;
    Character *chr = FindGunTarget(kDist, CheckShotOnlyEnemyTest());
    entid_t enemy{};
    int32_t isEnemyHitByGunfire = 1;
    if (chr)
    {
        enemy = chr->GetId();
        if (VDATA *vd = core.Event("Check_ChrHitFire", "iilf", GetId(), enemy, static_cast<int32_t>(chr->isRecoilState),
                                   kDist))
            vd->Get(isEnemyHitByGunfire);
        if (isEnemyHitByGunfire)
        {
            chr->Hit(fgt_hit_fire);
            PushByShot(chr);
        }
    }
    MESSAGE fireEvent;
    fightRules().ResetFireEvent(fireEvent, landFacts().events,
                                {GetId(), enemy, kDist, chr != nullptr && isEnemyHitByGunfire != 0});
    core.Event("Location_CharacterFire", fireEvent);
}

void Character::FireShards(const glm::vec3 &src, const glm::vec3 &dir, float aimTimeOfShot)
{
    const int32_t count = EventLong("GetShardsQuantity", GetId(), 1);
    float width = kShardsWidth, height = kShardsHeight;
    if (VDATA *vd = core.Event("GetShotParams", "i", GetId()))
        if (ATTRIBUTES *params = vd->GetAClass())
        {
            width = params->GetAttributeAsFloat("width", kShardsWidth);
            height = params->GetAttributeAsFloat("height", kShardsHeight);
        }
    const glm::vec3 right = storm::math::normalizeOrZero(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), dir));
    const glm::vec3 up = glm::cross(dir, right);
    const glm::vec3 centre = src + dir * kShardsDistance;
    struct Tally
    {
        int32_t shots = 0, heads = 0;
    };
    std::map<Character *, Tally> hits;
    for (int32_t i = 1; i <= count; i++)
    {
        const ShardOffset o = shardOffset(i, count, width, height, Uniform(), Uniform());
        glm::vec3 hit;
        Character *target = TraceCharacter(src, centre + right * o.right + up * o.up, hit);
        if (!target || IsFriendOf(*target))
            continue;
        auto &t = hits[target];
        t.shots++;
        t.heads += IsHeadShot(*target, hit);
    }
    for (auto &[target, t] : hits)
    {
        core.Event("Location_CharacterFireShards", "iiflll", GetId(), target->GetId(), aimTimeOfShot, t.shots, t.heads,
                   static_cast<int32_t>(hits.size()));
        target->Hit(fgt_hit_fire);
        PushByShot(target);
    }
    core.Event("Location_CharacterFireShardEnd", "i", GetId());
}
