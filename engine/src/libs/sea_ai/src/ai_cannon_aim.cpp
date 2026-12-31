#include "ai_cannon_aim.h"

#include "ai_fort.h"
#include "ai_ship.h"
#include "aim_rangefinder.hpp"
#include "cannons_range_overlay.h"
#include "controls.h"
#include "math_inlines.h"
#include "sea_base.h"
#include "shared/messages.h"
#include "shared/sea_ai/script_defines.h"
#include "string_compare.hpp"

#include <spdlog/spdlog.h>

#include <limits>
#include <stdexcept>

namespace aim = storm::sea_ai::aim;

namespace
{
constexpr float kLockHold = 0.5f;  // seconds a lock outlives its target
constexpr float kLockGrace = 0.2f; // seconds the distance control rests after a new lock

float ControlValue(const char *name)
{
    CONTROL_STATE cs;
    core.Controls->GetControlState(name, cs);
    return cs.fValue;
}

float StepTowards(float x, float target, float step)
{
    return x + std::clamp(target - x, -step, step);
}
} // namespace

AICannonAim::AICannonAim(AIShip *ship, ATTRIBUTES *crosshair) : ship_(ship), crosshair_(crosshair)
{
    if (const auto eid = core.GetEntityId("sea"))
        sea_ = static_cast<SEA_BASE *>(core.GetEntityPointer(eid));
}

AICannonAim::~AICannonAim()
{
    if (texture_ >= 0)
        AIHelper::pRS->TextureRelease(texture_);
}

void AICannonAim::ReadAttributes()
{
    ATTRIBUTES *a = crosshair_;
    density_ = a->GetAttributeAsFloat("Density", 0.25f);
    distSpeed_ = a->GetAttributeAsFloat("DistSpeed", 36.0f);
    aySpeed_ = a->GetAttributeAsFloat("AySpeed", 0.064f);
    heightSpeed_ = a->GetAttributeAsFloat("HeightSpeed", 2.8f);
    sizeMax_ = a->GetAttributeAsFloat("CrosshairSizeMax", 2.05f);
    targetSize_ = a->GetAttributeAsFloat("TargetSize", 1.0f);
    rangefinder_ = a->GetAttributeAsDword("ShowRangefinder", 1) != 0;
}

entid_t AICannonAim::FireCamera()
{
    if (!core.GetEntityPointer(fireCamera_))
        fireCamera_ = core.GetEntityId("FIRE_CAMERA");
    return fireCamera_;
}

AICannonAim::Aimed AICannonAim::CurrentBoard()
{
    VDATA *answer = core.Event("GetCurBort");
    const char *board = nullptr, *locator = nullptr;
    if (!answer || !answer->IsArray() || !answer->Get(board, 0) || !board || !answer->Get(locator, 1) || !locator)
        throw std::runtime_error("sea AI: GetCurBort gave no board and camera place for the aiming camera");
    return {board, locator};
}

bool AICannonAim::Resume()
{
    const auto [board, locator] = CurrentBoard();
    const auto *bort = ship_->GetCannonController()->FindBort(board);
    if (!bort)
    {
        spdlog::error("sea AI: a save made in the aiming camera aims board '{}', which the ship has not", board);
        return false;
    }
    core.Send_Message(core.GetEntityId("SEA_CAMERAS"), "liasf", AI_CAMERAS_SET_CAMERA, FireCamera(),
                      ship_->GetACharacter(), locator.c_str(), bort->fFireDir);
    Enter();
    return true;
}

void AICannonAim::Enter()
{
    const std::string board = CurrentBoard().board;
    auto *bort = ship_->GetCannonController()->FindBort(board);
    if (!bort)
        throw std::runtime_error("sea AI: the aiming camera aims board '" + board + "', which the ship has not");
    board_ = board;

    ATTRIBUTES *a = crosshair_;
    boxWidth_ = a->GetAttributeAsFloat("TargetBoxIncreaseWidth", 1.0f);
    boxLength_ = a->GetAttributeAsFloat("TargetBoxIncreaseLength", 1.0f);
    swellTime_ = a->GetAttributeAsFloat("SizeEasingTimerMax", 0.3f);
    swellMax_ = a->GetAttributeAsFloat("SizeEasingMax", 0.2f);
    sizeMin_ = a->GetAttributeAsFloat("CrosshairSizeMin", 0.85f);
    if (ATTRIBUTES *colors = a->GetAttributeClass("Colors"))
    {
        colorNormal_ = colors->GetAttributeAsDword("Normal", 0xFFFFFFFF);
        colorUncharged_ = colors->GetAttributeAsDword("Uncharged", 0xFFFF0000);
        colorDamaged_ = colors->GetAttributeAsDword("Damaged", 0xFF404040);
        colorCenter_ = colors->GetAttributeAsDword("Center", 0xFFFF0000);
        targetNeutral_ = colors->GetAttributeAsDword("TargetNeutral", 0xFF808080);
        targetFriend_ = colors->GetAttributeAsDword("TargetFriend", 0xFF00FF00);
        targetEnemy_ = colors->GetAttributeAsDword("TargetEnemy", 0xFFFF0000);
    }
    else
        spdlog::error("sea AI: the crosshair has no Colors; the aim is drawn in the engine's own");
    if (texture_ < 0 && a->GetAttribute("Texture"))
        texture_ = AIHelper::pRS->TextureCreate(a->GetAttribute("Texture"));
    subTexX_ = std::max(a->GetAttributeAsDword("SubTexX", 1), 1u);
    subTexY_ = std::max(a->GetAttributeAsDword("SubTexY", 1), 1u);

    range_ = aim::AimRange(bort->fMaxFireDistance);
    distance_ = std::clamp(range_ * 0.5f, aim::kMinDistance, range_);
    slider_ = aim::DistanceToSlider(distance_, range_);
    ay_ = 0.0f;
    heightSlider_ = 0.0f;
    firstFrame_ = true;
    moved_ = false;
    locked_ = false;
    lockHold_ = lockGrace_ = 0.0f;
    target_ = passedOver_ = nullptr;
    targetShip_ = nullptr;
    fort_ = -1;
    fortLost_ = fortLift_ = 0.0f;
    aimValid_ = false;
    balls_.assign(bort->aCannons.size(), Ball{});
    for (size_t i = 0; i < balls_.size(); i++)
    {
        balls_[i].alive = !bort->aCannons[i].isDamaged();
        balls_[i].charged = !bort->aCannons[i].isRecharged();
    }

    // The camera turns within the board's zone, as angles from the ship's bow over 0..2 pi.
    const auto wrap2Pi = [](float x) {
        const float turn = 2.0f * std::numbers::pi_v<float>;
        return x - std::floor(x / turn) * turn;
    };
    core.Send_Message(FireCamera(), "lff", MSG_FIRE_CAMERA_SET_CAMERA_AY_LIMITS,
                      wrap2Pi(bort->fFireDir - bort->fFireZone / 2.0f),
                      wrap2Pi(bort->fFireDir + bort->fFireZone / 2.0f));
    core.Send_Message(FireCamera(), "llffffff", MSG_FIRE_CAMERA_SET_RETICLE, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
}

void AICannonAim::Leave()
{
    board_.clear();
    locked_ = false;
    lockGrace_ = 0.0f;
    target_ = passedOver_ = nullptr;
    targetShip_ = nullptr;
    fort_ = -1;
    core.Send_Message(FireCamera(), "llffffff", MSG_FIRE_CAMERA_SET_RETICLE, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
}

float AICannonAim::ShipAy() const
{
    const glm::vec3 forward = storm::math::vz(*ship_->GetMatrix());
    return atan2f(forward.x, forward.z);
}

float AICannonAim::AxisAy() const
{
    return ShipAy() + ship_->GetCannonController()->FindBort(board_)->fFireDir;
}

// The board's fire zone: a wedge of the zone's angle from a base as wide as the board's cannons, out to its range.
glm::vec3 AICannonAim::ClampToBoard(const glm::vec3 &p) const
{
    const auto *bort = ship_->GetCannonController()->FindBort(board_);
    const float axis = AxisAy();
    const glm::vec2 u(sinf(axis), cosf(axis)), perp(u.y, -u.x);
    const glm::vec2 d(p.x - origin_.x, p.z - origin_.z);
    const float f = std::max(glm::dot(d, u), 0.0f);
    const float limit = tanf(bort->fFireZone * 0.5f) * f + halfWidth_;
    const float side = std::clamp(glm::dot(d, perp), -limit, limit);
    glm::vec2 q = u * f + perp * side;
    const float range = bort->fMaxFireDistance;
    if (range > 0.0f && glm::length(q) > range)
        q *= range / glm::length(q);
    return {origin_.x + q.x, p.y, origin_.z + q.y};
}

bool AICannonAim::InBoardZone(const glm::vec3 &p) const
{
    const auto *bort = ship_->GetCannonController()->FindBort(board_);
    if (bort->aCannons.empty() || bort->isBortDamaged())
        return false;
    const float axis = AxisAy();
    const glm::vec2 u(sinf(axis), cosf(axis)), perp(u.y, -u.x);
    const glm::vec2 d(p.x - origin_.x, p.z - origin_.z);
    const float f = glm::dot(d, u);
    return glm::length(d) <= bort->fMaxFireDistance && f >= 0.0f &&
           std::abs(glm::dot(d, perp)) <= tanf(bort->fFireZone * 0.5f) * f + halfWidth_;
}

bool AICannonAim::ProjectToScreen(const glm::vec3 &p, glm::vec2 &screen, float &w) const
{
    glm::mat4 view, proj;
    AIHelper::pRS->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    AIHelper::pRS->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(proj));
    const glm::vec4 c = proj * view * glm::vec4(p, 1.0f);
    w = c.w;
    if (w <= 0.01f)
        return false;
    screen = glm::vec2(c.x, c.y) / w;
    return true;
}

// Whether `p` falls within the screen rectangle of the ship's box.
bool AICannonAim::OnShipScreen(const AIShip &ship, const glm::vec3 &p) const
{
    glm::vec2 sp;
    float w;
    if (!ProjectToScreen(p, sp, w))
        return false;
    const glm::vec3 half = ship.GetBoxsize() * 0.5f;
    glm::vec2 lo(1e9f), hi(-1e9f);
    bool any = false;
    for (int i = 0; i < 8; i++)
    {
        const glm::vec3 corner((i & 1 ? 1 : -1) * half.x, (i & 2 ? 1 : -1) * half.y, (i & 4 ? 1 : -1) * half.z);
        glm::vec2 s;
        float cw;
        if (!ProjectToScreen(storm::math::transformPoint(*ship.GetMatrix(), corner), s, cw))
            continue;
        lo = glm::min(lo, s);
        hi = glm::max(hi, s);
        any = true;
    }
    return any && sp.x >= lo.x && sp.x <= hi.x && sp.y >= lo.y && sp.y <= hi.y;
}

// The nearest ship whose box (an enemy's widened by TargetBoxIncrease*) the line of the aim crosses within 25 m of
// the aim's distance; one passed over by CannonTargetSwitch is kept passed over while the aim stays on it.
AIShip *AICannonAim::FindTargetShip(float azimuth, float aimHeight, const glm::vec3 &camera, float &nearSide)
{
    AIShip *best = nullptr;
    const glm::vec3 dir(sinf(azimuth), 0.0f, cosf(azimuth));
    for (auto *other : AIShip::AIShips)
    {
        if (other == ship_ || other->isDead() || !InBoardZone(other->GetPos()))
            continue;
        const bool passed = other->GetACharacter() == passedOver_;
        const float reach = distance_ + (passed ? 50.0f : 25.0f);
        const glm::vec3 end =
            camera + glm::vec3(dir.x * reach, (aimHeight - camera.y) / distance_ * reach, dir.z * reach);
        glm::vec3 size = other->GetBoxsize();
        const uint32_t relation = Helper.GetRelation(ship_->GetACharacter(), other->GetACharacter());
        if (relation == RELATION_ENEMY)
        {
            size.x *= boxWidth_;
            size.z *= boxLength_;
        }
        // the segment against the ship's box, in the ship's space
        glm::mat4 inv = *other->GetMatrix();
        storm::math::invertRigid(inv);
        const glm::vec3 a = storm::math::transformPoint(inv, camera), b = storm::math::transformPoint(inv, end);
        float t0 = 0.0f, t1 = 1.0f;
        bool hit = true;
        for (int k = 0; k < 3 && hit; k++)
        {
            const float lo = -size[k] * 0.5f, hi = size[k] * 0.5f, d = b[k] - a[k];
            if (std::abs(d) < 1e-6f)
                hit = a[k] >= lo && a[k] <= hi;
            else
            {
                float ta = (lo - a[k]) / d, tb = (hi - a[k]) / d;
                if (ta > tb)
                    std::swap(ta, tb);
                t0 = std::max(t0, ta);
                t1 = std::min(t1, tb);
                hit = t0 <= t1;
            }
        }
        if (!hit)
            continue;
        const glm::vec3 s = other->GetBoxsize();
        const glm::mat4 &m = *other->GetMatrix();
        const glm::vec3 mx = storm::math::vx(m), my = storm::math::vy(m), mz = storm::math::vz(m);
        const float extent = 0.5f * (std::abs(glm::dot(dir, my)) * s.y + std::abs(glm::dot(dir, mx)) * s.x +
                                     std::abs(glm::dot(dir, mz)) * s.z);
        const float along = glm::dot(other->GetPos() - camera, dir);
        const float nearS = std::max(along - extent, 0.0f), farS = along + extent;
        if (nearS > reach)
            continue;
        if (passed)
        {
            keepPassedOver_ = true;
            continue;
        }
        if (distance_ >= nearS - 25.0f && distance_ <= farS + 25.0f && moved_ && nearS < nearSide)
        {
            best = other;
            nearSide = nearS;
        }
    }
    return best;
}

// The live cannon of a fort in normal mode nearest the aim's line within 15 m across and 25 m of the aim's distance,
// in the board's zone, seen from the camera (nothing between); a fort passed over by CannonTargetSwitch stays passed
// over while one of its cannons is within 30 m of the line and 50 m of the distance.
bool AICannonAim::FindTargetFort(float azimuth, const glm::vec3 &camera, int32_t &fortIndex, uint32_t &cannonIndex)
{
    if (!AIFort::pAIFort)
        return false;
    const glm::vec2 dir(sinf(azimuth), cosf(azimuth));
    float best = std::numeric_limits<float>::infinity();
    for (uint32_t f = 0; f < AIFort::pAIFort->GetNumForts(); f++)
    {
        auto *fort = AIFort::pAIFort->GetFort(f);
        if (!fort->isNormalMode())
            continue;
        const bool passed = fort->GetACharacter() == passedOver_;
        for (uint32_t i = 0; i < fort->GetAllCannonsNum(); i++)
        {
            const AICannon *cannon = fort->GetCannon(i);
            if (cannon->isDamaged())
                continue;
            const glm::vec3 p = cannon->GetPos();
            const glm::vec2 d(p.x - camera.x, p.z - camera.z);
            const float along = glm::dot(d, dir), across = std::abs(dir.y * d.x - dir.x * d.y);
            if (passed)
            {
                keepPassedOver_ = keepPassedOver_ || aim::FortStaysPassedOver(along, across, distance_);
                continue;
            }
            const auto score = aim::FortCannonScore(along, across, distance_);
            if (!moved_ || !score || glm::length(d) > range_ || !InBoardZone(p))
                continue;
            if (*score < best)
            {
                best = *score;
                fortIndex = static_cast<int32_t>(f);
                cannonIndex = i;
            }
        }
    }
    if (fortIndex < 0)
        return false;
    // seen from the camera: nothing between
    auto *fort = AIFort::pAIFort->GetFort(fortIndex);
    const glm::vec3 p = fort->GetCannon(cannonIndex)->GetPos();
    const float distance = glm::length(p - camera);
    const entid_t exclude[] = {ship_->GetShipEID(), fort->GetModelEID()};
    const float reached = AIHelper::pCollide->Trace(core.GetEntityIds(SUN_TRACE), camera, p, exclude, 2);
    if (aim::TraceSees(reached, distance))
        return true;
    fortIndex = -1;
    return false;
}

// Whether `p` falls within the screen rectangle of the fort's model.
bool AICannonAim::OnFortScreen(int32_t fortIndex, const glm::vec3 &p) const
{
    MODEL *model = AIFort::pAIFort->GetFort(fortIndex)->GetModel();
    NODE *node = model ? model->GetNode(0) : nullptr;
    if (!node || !node->geo)
        return false;
    glm::vec2 sp;
    float w;
    if (!ProjectToScreen(p, sp, w))
        return false;
    GEOS::INFO info;
    node->geo->GetInfo(info);
    const glm::vec3 centre(info.boxcenter.x, info.boxcenter.y, info.boxcenter.z);
    const glm::vec3 half(info.boxsize.x * 0.5f, info.boxsize.y * 0.5f, info.boxsize.z * 0.5f);
    glm::vec2 lo(1e9f), hi(-1e9f);
    bool any = false;
    for (int i = 0; i < 8; i++)
    {
        const glm::vec3 corner =
            centre + glm::vec3((i & 1 ? 1 : -1) * half.x, (i & 2 ? 1 : -1) * half.y, (i & 4 ? 1 : -1) * half.z);
        glm::vec2 s;
        float cw;
        if (!ProjectToScreen(storm::math::transformPoint(node->glob_mtx, corner), s, cw))
            continue;
        lo = glm::min(lo, s);
        hi = glm::max(hi, s);
        any = true;
    }
    return any && sp.x >= lo.x && sp.x <= hi.x && sp.y >= lo.y && sp.y <= hi.y;
}

// The held fort cannon stays while its fort lives and the aim's line, at the cannon's distance, stays on the fort's
// screen rectangle; off it for 0.2 s the fort is let go and passed over.
bool AICannonAim::HeldFort(float azimuth, float aimHeight, const glm::vec3 &camera, float dt, bool &release)
{
    if (release)
        return false;
    auto *fort = AIFort::pAIFort && static_cast<uint32_t>(fort_) < AIFort::pAIFort->GetNumForts()
                     ? AIFort::pAIFort->GetFort(fort_)
                     : nullptr;
    if (!fort || !fort->isNormalMode())
    {
        passedOver_ = target_;
        release = true;
        return false;
    }
    const float d =
        std::max(glm::length(glm::vec2(fortCannonPos_.x - camera.x, fortCannonPos_.z - camera.z)), aim::kMinDistance);
    const glm::vec3 p = ClampToBoard(glm::vec3(camera.x + sinf(azimuth) * d, aimHeight, camera.z + cosf(azimuth) * d));
    if (OnFortScreen(fort_, p))
    {
        fortLost_ = 0.0f;
        return true;
    }
    fortLost_ += std::max(dt, 0.0f);
    if (fortLost_ < 0.2f)
        return true;
    passedOver_ = target_;
    release = true;
    return false;
}

AICannonAim::BoardChase &AICannonAim::Chase(const std::string &board)
{
    auto *bort = ship_->GetCannonController()->FindBort(board);
    auto &chase = chases_[board];
    if (chase.shown.size() != bort->aCannons.size())
    {
        // the rest pattern: StartMouseDist on the board's axis, at the board's height
        const float range = aim::AimRange(bort->fMaxFireDistance);
        const float rest = aim::SliderToDistance(
            std::clamp(crosshair_->GetAttributeAsFloat("StartMouseDist", 0.0f), -aim::kSliderHalf, aim::kSliderHalf),
            range);
        const float axis = ShipAy() + bort->fFireDir;
        const glm::vec3 ship = ship_->GetPos();
        const glm::vec3 restPoint = aim::FromPolar({rest, 0.0f, bort->fOurBortFireHeight}, ship, axis);
        std::vector<glm::vec3> locals;
        for (const auto &cannon : bort->aCannons)
            locals.push_back(cannon.GetLocalPos());
        const auto pattern = aim::Pattern(locals, restPoint, ship, bort->fFireDir, density_, false);
        chase.shown.clear();
        for (const auto &p : pattern)
            chase.shown.push_back(aim::ToPolar(p, ship, axis));
        chase.staged = chase.shown;
        chase.reachable.assign(pattern.size(), true);
    }
    return chase;
}

// Whether the cannon reaches `target`; a reachable target is turned into the board's zone and its range.
bool AICannonAim::Reach(size_t cannon, glm::vec3 &target) const
{
    const auto *bort = ship_->GetCannonController()->FindBort(board_);
    const auto &c = bort->aCannons[cannon];
    if (c.isDamaged())
        return false;
    const glm::vec3 from = c.GetPos();
    const glm::vec3 axis = bort->vDirection;
    const float axisAy = atan2f(axis.x, axis.z);
    const glm::vec2 d(target.x - from.x, target.z - from.z);
    float r = glm::length(d);
    if (!(r > 0.01f))
        return false;
    const float a = std::clamp(aim::WrapPi(atan2f(d.x, d.y) - axisAy), -bort->fFireZone * 0.5f, bort->fFireZone * 0.5f);
    r = std::clamp(r, 0.01f, bort->fMaxFireDistance);
    target = glm::vec3(from.x + sinf(axisAy + a) * r, target.y, from.z + cosf(axisAy + a) * r);
    return true;
}

// One frame of a board's chase: each ball's first stage chases its place in the pattern around `aim`, the shown
// ball chases the first stage, both at DistSpeed / AySpeed / HeightSpeed.
void AICannonAim::ChaseBoard(const std::string &board, const glm::vec3 &aimPoint, bool locked, float dt)
{
    auto *bort = ship_->GetCannonController()->FindBort(board);
    auto &chase = Chase(board);
    const glm::vec3 ship = ship_->GetPos();
    const float axis = ShipAy() + bort->fFireDir;
    std::vector<glm::vec3> locals;
    for (const auto &cannon : bort->aCannons)
        locals.push_back(cannon.GetLocalPos());
    auto targets = aim::Pattern(locals, aimPoint, ship, bort->fFireDir, density_, locked);
    const float t = std::max(dt, 0.0f);
    const float vD = distSpeed_ * t, vA = aySpeed_ * t, vH = heightSpeed_ * t;
    const bool active = board == board_;
    for (size_t i = 0; i < targets.size(); i++)
    {
        if (active)
        {
            const bool ok = Reach(i, targets[i]);
            if (!ok && !bort->aCannons[i].isDamaged())
            {
                glm::vec3 shown = aim::FromPolar(chase.shown[i], ship, axis);
                chase.reachable[i] = Reach(i, shown);
                if (chase.reachable[i])
                    targets[i] = shown;
            }
            else
                chase.reachable[i] = ok;
        }
        aim::Polar goal = aim::ToPolar(targets[i], ship, axis);
        goal.ay = aim::NearestTurn(goal.ay, chase.staged[i].ay);
        chase.staged[i] = aim::Chase(chase.staged[i], goal, vD, vA, vH);
        chase.shown[i].ay = aim::NearestTurn(chase.shown[i].ay, chase.staged[i].ay);
        chase.shown[i] = aim::Chase(chase.shown[i], chase.staged[i], vD, vA, vH);
    }
}

void AICannonAim::Execute(float dt)
{
    if (board_.empty())
        return;
    auto *controller = ship_->GetCannonController();
    auto *bort = controller->FindBort(board_);
    if (!bort)
        throw std::runtime_error("sea AI: the aimed board '" + board_ + "' is gone");
    core.Event("FireCamera_UpdateAttributes");
    ReadAttributes();

    const float rangeNow = aim::AimRange(bort->fMaxFireDistance);
    if (std::isfinite(rangeNow) && rangeNow != range_)
    {
        range_ = rangeNow;
        distance_ = std::clamp(distance_, aim::kMinDistance, range_);
        slider_ = aim::DistanceToSlider(distance_, range_);
    }

    controller->BoardBase(*bort, origin_, halfWidth_);

    glm::vec3 camera, cameraAng;
    float fov;
    AIHelper::pRS->GetCamera(camera, cameraAng, fov);
    const glm::vec3 ship = ship_->GetPos();
    const float shipAy = ShipAy();
    const float base = shipAy + bort->fFireDir;

    if (firstFrame_)
    {
        distance_ = aim::FirstDistance(camera, cameraAng.y, ship, range_);
        slider_ = aim::DistanceToSlider(distance_, range_);
        firstFrame_ = false;
    }

    const bool wasLocked = locked_;
    ATTRIBUTES *prevTarget = target_;
    bool release = false;
    if (switchTarget_ && wasLocked)
    {
        release = true;
        passedOver_ = prevTarget;
        locked_ = false;
        lockHold_ = 0.0f;
    }
    switchTarget_ = false;

    float v = ControlValue("FireCamera_Turn_V");
    if (std::abs(v) > 1e-5f)
        moved_ = true;
    if (locked_ && lockGrace_ > 0.0f)
    {
        v = 0.0f;
        lockGrace_ = std::max(lockGrace_ - std::max(dt, 0.0f), 0.0f);
    }
    // the aim follows the camera's heading
    ay_ = aim::WrapPi(cameraAng.y - base);

    AIShip *lockedShip = nullptr;
    if (!release && target_)
        for (auto *other : AIShip::AIShips)
            if (other != ship_ && !other->isDead() && other->GetACharacter() == target_)
                lockedShip = other;
    const bool lockedFort = locked_ && fort_ >= 0;

    // distance and height
    const auto unlocked = [&] {
        heightSlider_ = StepTowards(heightSlider_, 0.0f, 400.0f * dt);
        slider_ = std::clamp(slider_ + v, -aim::kSliderHalf, aim::kSliderHalf);
    };
    if (!locked_)
        unlocked();
    else
    {
        heightSlider_ = std::min(heightSlider_ + v, 300.0f);
        if (!lockedShip && !lockedFort && heightSlider_ < -100.0f)
        {
            locked_ = false;
            lockHold_ = 0.0f;
            release = true;
            unlocked();
        }
        else
            heightSlider_ = std::max(heightSlider_, -100.0f);
    }
    if (!locked_)
        distance_ = aim::SliderToDistance(slider_, range_);
    distance_ = std::clamp(distance_, aim::kMinDistance, range_);

    // the aim turned into the board's zone
    {
        const glm::vec3 p0(camera.x + sinf(base + ay_) * distance_, camera.y, camera.z + cosf(base + ay_) * distance_);
        const glm::vec3 p1 = ClampToBoard(p0);
        distance_ = std::clamp(glm::length(glm::vec2(p1.x - camera.x, p1.z - camera.z)), aim::kMinDistance, range_);
        ay_ = aim::WrapPi(atan2f(p1.x - camera.x, p1.z - camera.z) - base);
    }
    float azimuth = base + ay_;

    const float hy = aim::SliderHeight(heightSlider_, distance_, camera.y);
    if (!locked_ && sea_)
    {
        const float h = sea_->WaveXZ(camera.x + sinf(azimuth) * distance_, camera.z + cosf(azimuth) * distance_);
        seaHeight_ = StepTowards(seaHeight_, h, 4.0f * std::max(dt, 0.0f));
    }
    const float height = hy + seaHeight_ + fortLift_;

    // the locked ship must stay on the aim's line
    float nearSide = range_;
    AIShip *shipTarget = nullptr;
    if (lockedShip)
    {
        const glm::vec3 at = lockedShip->GetPos();
        const float dist =
            std::clamp(glm::length(glm::vec2(at.x - camera.x, at.z - camera.z)), aim::kMinDistance, range_);
        const glm::vec3 p = ClampToBoard(
            glm::vec3(camera.x + sinf(azimuth) * dist, height + aim::kAimLift, camera.z + cosf(azimuth) * dist));
        if (!OnShipScreen(*lockedShip, p))
        {
            passedOver_ = target_;
            release = true;
            locked_ = false;
            lockHold_ = 0.0f;
        }
        else
        {
            shipTarget = lockedShip;
            nearSide = dist;
        }
    }

    // forts, before ships: a held fort cannon stays while the aim stays on its fort, else the best cannon on the line
    keepPassedOver_ = false;
    int32_t fortTarget = -1;
    uint32_t fortCannon = 0;
    bool fortHeld = false;
    if (!lockedShip)
    {
        if (lockedFort)
        {
            fortHeld = HeldFort(azimuth, height + aim::kAimLift, camera, dt, release);
            if (fortHeld)
            {
                fortTarget = fort_;
                fortCannon = fortCannon_;
            }
            else
            {
                locked_ = false;
                lockHold_ = 0.0f;
            }
        }
        else if (!release)
            FindTargetFort(azimuth, camera, fortTarget, fortCannon);
    }

    if (!shipTarget && !release && fortTarget < 0)
        shipTarget = FindTargetShip(azimuth, height + aim::kAimLift, camera, nearSide);
    else
        FindTargetShip(azimuth, height + aim::kAimLift, camera, nearSide); // keeps the passed-over target's mark
    if (!keepPassedOver_ && !release)
        passedOver_ = nullptr;

    if (shipTarget)
    {
        distance_ = std::max(nearSide, aim::kMinDistance);
        slider_ = aim::DistanceToSlider(distance_, range_);
        target_ = shipTarget->GetACharacter();
        targetRelation_ = Helper.GetRelation(ship_->GetACharacter(), target_);
        fort_ = -1;
    }
    else if (fortTarget >= 0)
    {
        auto *fort = AIFort::pAIFort->GetFort(fortTarget);
        if (!fortHeld)
        {
            fortCannonPos_ = fort->GetCannon(fortCannon)->GetPos();
            fortLost_ = 0.0f;
        }
        fort_ = fortTarget;
        fortCannon_ = fortCannon;
        target_ = fort->GetACharacter();
        targetRelation_ = Helper.GetRelation(ship_->GetACharacter(), target_);
        distance_ = std::clamp(glm::length(glm::vec2(fortCannonPos_.x - camera.x, fortCannonPos_.z - camera.z)),
                               aim::kMinDistance, range_);
        slider_ = aim::DistanceToSlider(distance_, range_);
        if (!fortHeld)
        {
            // a new cannon: the aim turns onto it, its height kept as the lift
            fortLift_ += hy;
            heightSlider_ = 0.0f;
            ay_ = aim::WrapPi(atan2f(fortCannonPos_.x - camera.x, fortCannonPos_.z - camera.z) - base);
            azimuth = base + ay_;
        }
    }
    else
    {
        target_ = nullptr;
        targetRelation_ = 0;
        fort_ = -1;
    }
    targetShip_ = shipTarget;
    const bool hasTarget = shipTarget || fortTarget >= 0;

    // the lock
    if (!release)
    {
        lockHold_ = hasTarget ? kLockHold : std::max(lockHold_ - dt, 0.0f);
        if (!hasTarget && lockHold_ <= 0.0f)
        {
            locked_ = false;
            lockGrace_ = 0.0f;
        }
        else
        {
            locked_ = true;
            if (!wasLocked || (hasTarget && target_ != prevTarget))
                lockGrace_ = kLockGrace;
        }
    }
    else
    {
        lockHold_ = 0.0f;
        locked_ = false;
        lockGrace_ = 0.0f;
    }

    // the lift eases towards the held cannon (2 m under its height over the sea) at 40 m/s, else back to none
    const float liftGoal = fort_ >= 0 ? fortCannonPos_.y - aim::kAimLift - seaHeight_ : 0.0f;
    fortLift_ = StepTowards(fortLift_, liftGoal, 40.0f * std::max(dt, 0.0f));
    if (fort_ < 0)
        fortLost_ = 0.0f;

    // the final aim point
    const float aimHeight = aim::SliderHeight(heightSlider_, distance_, camera.y) + seaHeight_ + fortLift_;
    const glm::vec3 a(camera.x + sinf(azimuth) * distance_, aim::kAimLift + aimHeight,
                      camera.z + cosf(azimuth) * distance_);
    aim_ = ClampToBoard(a);
    distance_ = glm::length(glm::vec2(aim_.x - camera.x, aim_.z - camera.z));
    ay_ = aim::WrapPi(atan2f(aim_.x - camera.x, aim_.z - camera.z) - base);
    aimValid_ = true;

    // the balls: the aimed board chases its pattern, the others rest
    ChaseBoard(board_, aim_, hasTarget, dt);
    const auto &chase = chases_[board_];
    for (size_t i = 0; i < balls_.size() && i < chase.shown.size(); i++)
    {
        balls_[i].pos = aim::FromPolar(chase.shown[i], ship, base);
        balls_[i].cameraDistance = glm::length(glm::vec2(balls_[i].pos.x - camera.x, balls_[i].pos.z - camera.z));
    }
    for (auto &other : controller->Borts())
        if (!storm::iEquals(other.sName, board_) && !other.aCannons.empty())
        {
            const float range = aim::AimRange(other.fMaxFireDistance);
            const float rest = aim::SliderToDistance(std::clamp(crosshair_->GetAttributeAsFloat("StartMouseDist", 0.0f),
                                                                -aim::kSliderHalf, aim::kSliderHalf),
                                                     range);
            ChaseBoard(other.sName,
                       aim::FromPolar({rest, 0.0f, other.fOurBortFireHeight}, ship, shipAy + other.fFireDir), false,
                       dt);
        }

    // shots still in their delay follow their balls
    for (size_t i = 0; i < balls_.size() && i < bort->aCannons.size(); i++)
        bort->aCannons[i].FollowAimedShot(balls_[i].pos);

    glm::vec3 gunAim(0.0f);
    int alive = 0;
    for (size_t i = 0; i < balls_.size() && i < bort->aCannons.size(); i++)
    {
        auto &ball = balls_[i];
        const auto &cannon = bort->aCannons[i];
        const bool wasCharged = ball.charged;
        ball.charged = !cannon.isRecharged();
        if (wasCharged && !ball.charged)
            ball.swellTime = 0.0f;
        if (ball.swellTime >= 0.0f)
        {
            ball.swell = aim::FireSwell(ball.swellTime, swellTime_, swellMax_);
            ball.swellTime += dt;
            if (ball.swellTime >= swellTime_)
            {
                ball.swell = 1.0f;
                ball.swellTime = -1.0f;
            }
        }
        ball.alive = !cannon.isDamaged();
        ball.color = ball.alive && chase.reachable[i] ? (ball.charged ? colorNormal_ : colorUncharged_) : colorDamaged_;
        if (ball.alive)
        {
            gunAim += ball.pos;
            alive++;
        }
    }
    gunAim = alive ? gunAim / static_cast<float>(alive) : aim_;

    fireOrder_ = 0;
    if (VDATA *order = core.Event("CannonAim_GetFireOrder", "s", board_.c_str()))
        fireOrder_ = storm::iEquals(board_, "cannonl") ? -order->GetInt() : order->GetInt();

    core.Send_Message(FireCamera(), "llffffff", MSG_FIRE_CAMERA_SET_RETICLE, 1, aim_.x, aim_.y, aim_.z, gunAim.x,
                      gunAim.y, gunAim.z);
    core.Send_Message(FireCamera(), "llfff", MSG_FIRE_CAMERA_SET_TARGET, 0, 0.0f, 0.0f, 0.0f);
    core.Send_Message(FireCamera(), "llf", MSG_FIRE_CAMERA_SET_AIM_PITCH, 0, 0.0f);
}

void AICannonAim::Realize()
{
    if (board_.empty() || !aimValid_)
        return;
    if (texture_ >= 0)
        DrawCrosshair();
    if (rangefinder_)
        DrawRangefinder();
}

void AICannonAim::DrawCrosshair()
{
    glm::vec3 camera, cameraAng;
    float fov;
    AIHelper::pRS->GetCamera(camera, cameraAng, fov);

    std::vector<RS_RECT> rects;
    rects.reserve(balls_.size() + 2);
    for (const auto &ball : balls_)
        rects.push_back(
            {ball.pos, aim::BallSize(ball.cameraDistance, range_, ball.swell), 0.0f, ball.color, ball.alive ? 0u : 1u});

    // the centre: fainter while locked, and as the balls gather over it
    const float centreDistance = glm::length(glm::vec2(aim_.x - camera.x, aim_.z - camera.z));
    const float centreSize = aim::CentreSize(centreDistance, range_, sizeMin_, sizeMax_);
    uint32_t alpha = colorCenter_ >> 24;
    if (locked_)
        alpha = (alpha + 1) >> 1;
    glm::vec2 cs;
    float cw;
    if (ProjectToScreen(aim_, cs, cw))
    {
        glm::mat4 proj;
        AIHelper::pRS->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(proj));
        const float rx = std::abs(proj[0][0]) * centreSize / cw, ry = std::abs(proj[1][1]) * centreSize / cw;
        int overlaps = 0;
        for (const auto &r : rects)
        {
            glm::vec2 bs;
            float bw;
            if (r.dwSubTexture != 0 || (r.dwColor >> 24) == 0 || !ProjectToScreen(r.vPos, bs, bw))
                continue;
            const float bx = std::abs(proj[0][0]) * r.fSize / bw * 0.75f,
                        by = std::abs(proj[1][1]) * r.fSize / bw * 0.75f;
            const float dx = std::max(0.0f, std::abs(bs.x - cs.x) - 0.65f * rx) / bx;
            const float dy = std::max(0.0f, std::abs(bs.y - cs.y) - 0.5f * ry) / by;
            if (dx * dx + dy * dy <= 1.0f)
                overlaps++;
        }
        alpha = static_cast<uint32_t>(alpha * std::max(0.0f, 1.0f - 0.5f * overlaps));
    }
    rects.push_back({aim_, centreSize, 0.0f, (colorCenter_ & 0xFFFFFF) | (alpha << 24), 2u});

    if (targetShip_)
    {
        const glm::vec3 box = targetShip_->GetBoxsize();
        const float h = box.y > 0.0f ? box.y : 10.0f;
        const glm::vec3 p = targetShip_->GetPos();
        rects.push_back({glm::vec3(p.x, aim::kAimLift + h, p.z), targetSize_ * box.x, 0.0f, 0xFFFFFFFF, 3u});
    }

    storm::sea_ai::DrawAimWalls(*ship_->GetCannonController(), *ship_->GetCannonController()->FindBort(board_));

    AIHelper::pRS->TextureSet(0, texture_);
    AIHelper::pRS->DrawRects(rects.data(), static_cast<uint32_t>(rects.size()), crosshair_->GetAttribute("Technique"),
                             subTexX_, subTexY_);

    // the fire order: an arrow beside the ball that fires first
    if (fireOrder_ != 0)
    {
        int best = -1;
        float bestX = 0.0f;
        glm::vec2 bestScreen{};
        float bestW = 1.0f;
        for (size_t i = 0; i < balls_.size(); i++)
        {
            glm::vec2 s;
            float w;
            if (!ProjectToScreen(balls_[i].pos, s, w))
                continue;
            if (best < 0 || (fireOrder_ > 0 ? s.x > bestX : s.x < bestX))
                best = static_cast<int>(i), bestX = s.x, bestScreen = s, bestW = w;
        }
        if (best >= 0)
        {
            glm::mat4 proj;
            AIHelper::pRS->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(proj));
            const POINT screen = AIHelper::pRS->GetScreenSize();
            const float r = std::abs(proj[0][0]) * rects[best].fSize / bestW * screen.x * 0.375f;
            const float x = (bestScreen.x * 0.5f + 0.5f) * screen.x +
                            (fireOrder_ > 0 ? 1.0f : -1.0f) * (r + std::max(3.0f, r / 4.0f));
            const float y = (0.5f - bestScreen.y * 0.5f) * screen.y - r;
            const float fontHeight = static_cast<float>(std::max(AIHelper::pRS->CharHeight(FONT_DEFAULT), 1));
            AIHelper::pRS->ExtPrint(FONT_DEFAULT, rects[best].dwColor | 0xFF000000, 0, PR_ALIGN_CENTER, true,
                                    2.0f * r / fontHeight, 0, 0, static_cast<int32_t>(x), static_cast<int32_t>(y),
                                    fireOrder_ > 0 ? ">" : "<");
        }
    }
}

// The rangefinder chart over the cannon dial, while the scripts show the cannon range (AI_MESSAGE_CANNONS_RANGE) and
// the sea HUD.
void AICannonAim::DrawRangefinder()
{
    namespace rf = storm::sea_ai::rangefinder;
    auto *controller = ship_->GetCannonController();
    const auto *bort = controller->FindBort(board_);
    if (!AIShipCannonController::cannonsRange.enabled || ship_->isDead() || bort->aCannons.empty() ||
        bort->isBortDamaged())
        return;
    ATTRIBUTES *hud = core.Entity_GetAttributePointer(core.GetEntityId("BATTLE_INTERFACE"));
    if (!hud || !hud->GetAttributeAsDword("SeaHudVisible", 1))
        return;
    D3DVIEWPORT9 viewport;
    AIHelper::pRS->GetViewport(&viewport);
    const auto width = static_cast<float>(viewport.Width), height = static_cast<float>(viewport.Height);

    // Render.screen_y over iHudScale, 1 when the scripts have neither (as Caribbean Legend takes it)
    float hudScale = 1.0f;
    auto *base = static_cast<VDATA *>(core.GetScriptVariable("iHudScale"));
    auto *render = static_cast<VDATA *>(core.GetScriptVariable("Render"));
    int32_t baseHeight = 0;
    if (base && base->Get(baseHeight) && baseHeight > 0 && render && render->GetAClass())
    {
        const float screenY = render->GetAClass()->GetAttributeAsFloat("screen_y", height);
        if (screenY > 0.0f)
            hudScale = screenY / static_cast<float>(baseHeight);
    }
    std::optional<rf::Rect> dial;
    if (const char *pos = hud->GetAttribute("imageslist.CannonsReloadBack.pos"))
    {
        rf::Rect r;
        if (sscanf(pos, "%f,%f,%f,%f", &r.left, &r.top, &r.right, &r.bottom) == 4)
            dial = r;
    }
    std::optional<glm::vec2> chargePos, chargeSize;
    if (ATTRIBUTES *ammo = hud->GetAttributeClass("ammo"))
    {
        glm::vec2 v;
        if (const char *pos = ammo->GetAttribute("CannonsChargePos"); pos && sscanf(pos, "%f,%f", &v.x, &v.y) == 2)
            chargePos = v;
        if (const char *size = ammo->GetAttribute("CannonsChargePictureSize");
            size && sscanf(size, "%f,%f", &v.x, &v.y) == 2)
            chargeSize = v;
    }

    rf::Input in;
    in.layout = rf::MakeLayout(width, height, hudScale, dial, chargePos, chargeSize);
    in.screenW = width;
    in.screenH = height;
    in.halfZone = bort->fFireZone * 0.5f;
    in.halfWidth = halfWidth_;
    in.centre = {origin_.x, origin_.z};
    in.axis = {sinf(AxisAy()), cosf(AxisAy())};
    const float speed = controller->GetSpeedV0(*bort);
    const float shipY = ship_->GetPos().y;
    in.rangeMax = bort->fMaxFireDistance;
    in.rangeMin = AICannon::CalcMaxFireDistance(bort->fOurBortFireHeight + shipY, speed, bort->fFireAngMin);
    in.rangeChart = AICannon::CalcMaxFireDistance(bort->fOurBortFireHeight, speed, bort->fFireAngMax);
    in.aim = {aim_.x, aim_.z};
    in.ownAy = ship_->GetAng().y;
    const auto relationColor = [this](ATTRIBUTES *other) {
        switch (Helper.GetRelation(ship_->GetACharacter(), other))
        {
        case RELATION_ENEMY:
            return targetEnemy_;
        case RELATION_FRIEND:
            return targetFriend_;
        default:
            return targetNeutral_;
        }
    };
    for (auto *other : AIShip::AIShips)
        if (other != ship_ && !other->isDead())
            in.ships.push_back(
                {{other->GetPos().x, other->GetPos().z}, other->GetAng().y, relationColor(other->GetACharacter())});
    if (AIFort::pAIFort)
        for (uint32_t f = 0; f < AIFort::pAIFort->GetNumForts(); f++)
        {
            auto *fort = AIFort::pAIFort->GetFort(f);
            if (!fort->isNormalMode())
                continue;
            rf::Fort chart;
            for (uint32_t i = 0; i < fort->GetAllCannonsNum(); i++)
            {
                const glm::vec3 p = fort->GetCannon(i)->GetPos();
                chart.cannons.push_back({p.x, p.z});
            }
            chart.color = relationColor(fort->GetACharacter());
            if (locked_ && static_cast<int32_t>(f) == fort_ && !fort->GetCannon(fortCannon_)->isDamaged())
                chart.lockedCannon = static_cast<int32_t>(fortCannon_);
            in.forts.push_back(std::move(chart));
        }
    in.fontHeight = AIHelper::pRS->CharHeight(FONT_DEFAULT);
    in.textWidth = [](const std::string &text, float scale) {
        return static_cast<float>(AIHelper::pRS->StringWidth(std::string_view(text), FONT_DEFAULT, scale));
    };

    const rf::Output chart = rf::Build(in);
    if (chart.full)
    {
        static bool reported = false;
        if (!reported)
            spdlog::warn("sea AI: the rangefinder ran out of its {} vertices; the rest of the chart is left out",
                         chart.triangles.size());
        reported = true;
    }
    if (!chart.triangles.empty())
    {
        struct Vertex
        {
            float x, y, z, rhw;
            uint32_t color;
        };
        std::vector<Vertex> vertices;
        vertices.reserve(chart.triangles.size());
        for (const auto &v : chart.triangles)
            vertices.push_back({v.x, v.y, 0.0f, 1.0f, v.color});
        AIHelper::pRS->DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZRHW | D3DFVF_DIFFUSE,
                                       static_cast<uint32_t>(vertices.size() / 3), vertices.data(), sizeof(Vertex),
                                       "battle_only_color");
    }
    for (const auto &label : chart.labels)
        AIHelper::pRS->ExtPrint(FONT_DEFAULT, label.color, 0, PR_ALIGN_CENTER, false, chart.textScale, 0, 0,
                                static_cast<int32_t>(label.x), static_cast<int32_t>(label.y), "%s", label.text.c_str());
}

bool AICannonAim::Fire()
{
    if (board_.empty())
        return false;
    auto *bort = ship_->GetCannonController()->FindBort(board_);
    if (!bort || balls_.size() != bort->aCannons.size())
        return false;
    std::vector<glm::vec3> targets;
    for (const auto &ball : balls_)
        targets.push_back(ball.pos);
    if (!ship_->GetCannonController()->FireVolley(*bort, targets))
        return false;
    if (target_)
        core.Event(SHIP_FIRE_ACTION, "aal", target_, Helper.GetMainCharacter(target_),
                   Helper.GetScriptRelationSafe(ship_->GetACharacter(), target_));
    return true;
}
