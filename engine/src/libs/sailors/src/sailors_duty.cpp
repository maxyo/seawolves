// The crew's posts: the lookout in the crow's nest, the gunners at the guns, the hands that come up for a battle.
#include "sailors.h"

#include "animation.h"
#include "core.h"
#include "gun_crew.hpp"
#include "shared/messages.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <string_view>

namespace
{

// The clips a gunner in battle plays are named by the animation itself; "GunCrew" in its data says it has them.
constexpr const char *kSitDown = "gun_sit";
constexpr const char *kRise = "gun_rise";
constexpr const char *kIdle = "gun_idle_";
constexpr const char *kCover = "gun_cover_";
constexpr const char *kLoad = "gun_load_";
constexpr int kIdleClips = 3;
constexpr int kLoadClips = 3;

constexpr float kPoseFade = 0.18f; // seconds
constexpr float kIdleFade = 0.16f;
constexpr float kLoadFade = 0.11f;

constexpr float kManningPeriod = 0.5f; // seconds between two men sent to the guns

int CountIn(Animation &animation, const char *name)
{
    int count = 0;
    if (const char *text = animation.GetData(name))
    {
        const std::string_view value = text;
        std::from_chars(value.data(), value.data() + value.size(), count);
    }
    return count;
}

// "<kind>Animations" clips named "<kind>Prefix" plus a number from 1, those the animation really has.
std::vector<std::string> ClipsOf(Animation &animation, const std::string &kind)
{
    std::vector<std::string> clips;
    const char *prefix = animation.GetData((kind + "Prefix").c_str());
    if (!prefix)
        return clips;
    const int count = CountIn(animation, (kind + "Animations").c_str());
    for (int i = 1; i <= count; ++i)
    {
        auto name = prefix + std::to_string(i);
        if (animation.Player(1).SetAction(name.c_str()))
            clips.push_back(std::move(name));
    }
    animation.Player(1).SetAction(nullptr);
    if (static_cast<int>(clips.size()) < count)
        spdlog::warn("Sailors: the crew's animation promises {} clips '{}' and has {}", count, prefix, clips.size());
    return clips;
}

// Seconds the clip of a player lasts, or has left, at its own rate.
float ClipSeconds(Animation &animation, const ActionPlayer &player)
{
    return static_cast<float>(player.GetFrames()) / (animation.GetFPS() * std::max(player.GetDefSpeed(), 0.01f));
}

float SecondsLeft(Animation &animation, const ActionPlayer &player)
{
    if (!player.IsPlaying())
        return 0.0f;
    return (1.0f - player.GetPosition()) * static_cast<float>(player.GetFrames()) /
           (animation.GetFPS() * std::max(player.GetSpeed(), 0.01f));
}

// Goes over to a clip from whatever the man does now. The clip's rate is for the caller to change afterwards.
void Blend(Animation &animation, const char *clip, float fade)
{
    auto &player = animation.Player(0);
    if (player.IsPlaying())
        animation.CopyPlayerState(0, 1);
    player.SetAction(nullptr);
    if (!player.SetAction(clip))
        spdlog::error("Sailors: the crew's animation has no clip '{}'", clip);
    player.Play();
    auto &timer = animation.Timer(0);
    timer.ResetTimer();
    timer.Start(fade);
    player.SetAutoStop(false);
    animation.Player(1).SetAutoStop(true);
    timer.SetPlayer(0, false);
    timer.SetPlayer(1, true);
}

} // namespace

CrewClips::CrewClips(Animation &animation)
    : rope{ClipsOf(animation, "Rope")}, nest{ClipsOf(animation, "Nest")}, cannon{ClipsOf(animation, "Cannon")},
      deck{ClipsOf(animation, "Deck")}, gunCrew{CountIn(animation, "GunCrew") != 0}
{
}

void ShipMan::PutAt(SailorsPoints &sailorsPoints, int point)
{
    if (moveTo != MOVE_TO_POINT)
        sailorsPoints.points.point[targetWayPoint].buisy = false;
    moveTo = MOVE_TO_POINT;
    path = {};
    newWayPoint = lastWayPoint = targetWayPoint = point;
    pos = ptTo = sailorsPoints.points.point[point].Position();
}

void ShipMan::BeLookout(SailorsPoints &sailorsPoints, int nest)
{
    PutAt(sailorsPoints, nest);
    sailorsPoints.points.point[nest].buisy = true;
    role = CrewRole::Lookout;
    mode = MAN_ACTION;
}

bool ShipMan::CanTakeGun(const SailorsPoints &sailorsPoints) const
{
    const auto &points = sailorsPoints.points.point;
    return role == CrewRole::Deckhand && (mode == MAN_WALK || mode == MAN_RUN || mode == MAN_STAY) &&
           !points[newWayPoint].IsMast() && !points[lastWayPoint].IsMast();
}

bool ShipMan::SendTo(SailorsPoints &sailorsPoints, const ShipState &shipState, int point, CrewRole newRole)
{
    auto way = sailorsPoints.FindPath(newWayPoint, point);
    if (!way.Length())
        return false;
    auto &points = sailorsPoints.points.point;
    if (moveTo != MOVE_TO_POINT)
        points[targetWayPoint].buisy = false;
    // He first gets to the point he is walking to, or stands on already.
    path = std::move(way);
    path.currentPointPosition = 0;
    if (mode == MAN_STAY || mode == MAN_AT_GUN)
        ptTo = pos;
    lastTargetPoint = targetWayPoint;
    targetWayPoint = point;
    role = newRole;
    moveTo = newRole == CrewRole::Gunner ? MOVE_TO_CANNON : MOVE_TO_POINT;
    if (newRole == CrewRole::Gunner)
        points[point].buisy = true;
    mode = shipState.mode == SHIP_WAR ? MAN_RUN : MAN_WALK;
    return true;
}

bool ShipMan::CanLeaveGun() const
{
    return role == CrewRole::Gunner && mode == MAN_AT_GUN && gunStage == GunStage::Standing;
}

void ShipMan::LeaveGun(SailorsPoints &sailorsPoints, const ShipState &shipState)
{
    auto &points = sailorsPoints.points.point;
    points[targetWayPoint].buisy = false;
    gunStage = GunStage::Standing;
    gunTask = GunTask::None;
    if (fromHatch && !shipState.dead)
    {
        for (int i = 0; i < sailorsPoints.points.count; ++i)
        {
            if (points[i].pointType == PT_TYPE_HATCH && SendTo(sailorsPoints, shipState, i, CrewRole::Leaving))
                return;
        }
    }
    role = CrewRole::Deckhand;
    moveTo = MOVE_TO_POINT;
    path = {};
    ptTo = pos;
    mode = shipState.mode == SHIP_WAR ? MAN_RUN : MAN_WALK; // the next step finds him a new way
}

void ShipMan::WorkAtGun(SailorsPoints &sailorsPoints, const ShipState &shipState)
{
    auto *model = Model();
    if (!model)
        return;
    auto &animation = *model->GetAnimation();
    auto &player = animation.Player(0);
    auto &place = sailorsPoints.points.point[targetWayPoint];
    const ShipGun *gun =
        place.gun >= 0 && place.gun < static_cast<int>(shipState.guns.size()) ? &shipState.guns[place.gun] : nullptr;
    const bool broken = gun && gun->state == ShipGun::State::Broken;
    const bool battle = gun && shipState.mode == SHIP_WAR;
    const bool stays = !shipState.dead && !broken;

    switch (gunStage)
    {
    case GunStage::Standing: {
        if (!stays || (fromHatch && !battle))
        {
            LeaveGun(sailorsPoints, shipState);
            return;
        }
        if (battle)
        {
            Blend(animation, kSitDown, kPoseFade);
            gunStage = GunStage::SittingDown;
            return;
        }
        const bool toLoad = !place.cannonReloaded;
        if (toLoad && gunTask != GunTask::Load)
        {
            Blend(animation, "reload", kPoseFade);
            gunTask = GunTask::Load;
        }
        else if (gunTask == GunTask::None || SecondsLeft(animation, player) <= kIdleFade)
        {
            place.cannonReloaded = true;
            const auto &clips = shipState.clips.cannon;
            Blend(animation, clips.empty() ? "stand" : clips[rand() % clips.size()].c_str(), kIdleFade);
            gunTask = GunTask::Idle;
        }
        return;
    }
    case GunStage::SittingDown:
        if (SecondsLeft(animation, player) > kIdleFade)
            return;
        gunStage = GunStage::Seated;
        gunTask = GunTask::None;
        [[fallthrough]];
    case GunStage::Seated:
        if (stays && battle)
        {
            place.cannonReloaded = true; // the gun itself says when it is loaded
            ServeGun(*gun, place.gun);
            return;
        }
        Blend(animation, kRise, kPoseFade);
        gunStage = GunStage::Rising;
        return;
    case GunStage::Rising:
        if (SecondsLeft(animation, player) > kIdleFade)
            return;
        gunStage = GunStage::Standing;
        gunTask = GunTask::None;
        return;
    }
}

void ShipMan::ServeGun(const ShipGun &gun, int gunIndex)
{
    auto &animation = *Model()->GetAnimation();
    auto &player = animation.Player(0);
    const bool ended = SecondsLeft(animation, player) <= kIdleFade;

    if (gun.state == ShipGun::State::Firing && gunTask != GunTask::Cover)
    {
        const int cover = (gunClips + gunIndex) % kCoverClips;
        if (TimeToTakeCover(cover, gun.seconds))
        {
            const auto clip = CoverClip(cover, gun.seconds);
            Blend(animation, (kCover + std::to_string(cover + 1)).c_str(), clip.fade);
            player.SetPosition(clip.start / ClipSeconds(animation, player));
            player.SetSpeed(player.GetDefSpeed() * clip.speed);
            gunTask = GunTask::Cover;
            ++gunClips;
            return;
        }
    }
    if (gunTask == GunTask::Cover && !ended)
        return; // he rises from cover only after the shot

    const bool loading = gun.state == ShipGun::State::Loading;
    const auto task = loading ? GunTask::Load : GunTask::Idle;
    if (gunTask == task && !ended)
        return;
    if (gunTask == GunTask::Load && !loading && !ended)
        return; // the clip of the loading ends with it, give or take a moment
    const int number = (gunClips++ + gunIndex) % (loading ? kLoadClips : kIdleClips) + 1;
    if (loading)
    {
        Blend(animation, (kLoad + std::to_string(number)).c_str(), kLoadFade);
        player.SetSpeed(player.GetDefSpeed() * LoadClipSpeed(ClipSeconds(animation, player), gun.seconds));
    }
    else
    {
        Blend(animation, (kIdle + std::to_string(number)).c_str(), kIdleFade);
        player.SetSpeed(player.GetDefSpeed() * (0.92f + static_cast<float>(gunIndex % 5) * 0.04f));
    }
    gunTask = task;
}

void ShipWalk::PostCrew()
{
    if (shipMan.empty())
        return;
    if (!shipState.clips.nest.empty())
    {
        const auto &points = sailorsPoints.points.point;
        const auto nest =
            std::ranges::find_if(points, [](const Point &point) { return point.IsNest() && !point.disabled; });
        if (nest != points.end())
            shipMan.front().BeLookout(sailorsPoints, static_cast<int>(nest - points.begin()));
    }
    if (shipState.clips.gunCrew)
    {
        for (size_t gunners = 0; gunners < shipMan.size() / 2 && ManGun(); ++gunners)
            ;
    }
}

bool ShipWalk::WantsGunner(int point) const
{
    const auto &place = sailorsPoints.points.point[point];
    if (!place.IsCannon() || place.buisy)
        return false;
    return place.gun < 0 || place.gun >= static_cast<int>(shipState.guns.size()) ||
           shipState.guns[place.gun].state != ShipGun::State::Broken;
}

bool ShipWalk::ManGun()
{
    ShipMan *nearest = nullptr;
    int gun = -1;
    float distance = 0.0f;
    for (int i = 0; i < sailorsPoints.points.count; ++i)
    {
        if (!WantsGunner(i))
            continue;
        for (auto &man : shipMan)
        {
            if (!man.CanTakeGun(sailorsPoints))
                continue;
            const float d = Dest(man.pos, sailorsPoints.points.point[i].Position());
            if (nearest && d >= distance)
                continue;
            nearest = &man;
            gun = i;
            distance = d;
        }
    }
    return nearest && nearest->SendTo(sailorsPoints, shipState, gun, CrewRole::Gunner);
}

void ShipWalk::ComeUpFromHatch()
{
    const auto &points = sailorsPoints.points.point;
    const auto hatch = std::ranges::find(points, PT_TYPE_HATCH, &Point::pointType);
    if (hatch == points.end() || shipMan.size() >= kMaxCrew)
        return;
    int gun = -1;
    for (int i = 0; i < sailorsPoints.points.count && gun < 0; ++i)
    {
        if (WantsGunner(i))
            gun = i;
    }
    if (gun < 0)
        return;
    const auto crew = shipMan.size();
    CreateNewMan(sailorsPoints);
    if (shipMan.size() == crew)
        return;
    auto &man = shipMan.back();
    man.PutAt(sailorsPoints, static_cast<int>(hatch - points.begin()));
    man.fromHatch = true;
    if (!man.SendTo(sailorsPoints, shipState, gun, CrewRole::Gunner))
    {
        spdlog::error("Sailors: there is no way from the hatch to the gun at point {}; it stays without a gunner", gun);
        sailorsPoints.points.point[gun].buisy = true;
        man.gone = true;
    }
}

void ShipWalk::UpdateGuns(uint32_t dltTime)
{
    if (!ship || !shipState.clips.gunCrew || shipState.dead)
        return;
    if (seaActive_ && ship->GetACharacter()->GetAttribute("MainCharacter"))
    {
        const auto known = shipState.guns.size();
        if (!core.Send_Message(core.GetEntityId("SEA_AI"), "lap", MSG_PEOPLES_ON_SHIP_GUNS, ship->GetACharacter(),
                               &shipState.guns))
            shipState.guns.clear(); // the ship is not in the battle's list yet
        if (shipState.guns.size() != known)
        {
            std::vector<GunPlace> places;
            std::vector<Point *> points;
            for (auto &point : sailorsPoints.points.point)
            {
                point.gun = -1;
                if (!point.IsCannon())
                    continue;
                places.push_back({static_cast<ShipGun::Side>(point.pointType - PT_TYPE_CANNON_L), point.Position()});
                points.push_back(&point);
            }
            const auto guns = MatchGunPlaces(places, shipState.guns);
            for (size_t i = 0; i < points.size(); ++i)
                points[i]->gun = guns[i];
        }
    }

    gunManningTime_ += static_cast<float>(dltTime) * 0.001f;
    if (gunManningTime_ < kManningPeriod)
        return;
    gunManningTime_ = 0.0f;
    if (shipState.mode == SHIP_WAR)
    {
        if (!ManGun() && !shipState.guns.empty())
            ComeUpFromHatch();
        return;
    }
    // In peace half of the crew keeps to the guns; the hands of a battle go back one by one.
    const auto gunners = static_cast<size_t>(std::ranges::count(shipMan, CrewRole::Gunner, &ShipMan::role));
    if (gunners < shipMan.size() / 2)
        ManGun();
    else if (gunners > shipMan.size() / 2)
    {
        const auto spare = std::ranges::find_if(shipMan, &ShipMan::CanLeaveGun);
        if (spare != shipMan.end())
            spare->LeaveGun(sailorsPoints, shipState);
    }
}

bool ShipWalk::IsAtCamera(const ShipMan &man, const glm::vec3 &camera) const
{
    constexpr float kRadius = 1.0f;
    constexpr float kBelowFeet = 0.25f;
    constexpr float kAboveFeet = 2.1f;
    const auto *model = man.Model();
    if (!model || !ship || !ship->GetACharacter()->GetAttribute("MainCharacter"))
        return false;
    const auto from = camera - storm::math::pos(model->mtx);
    return from.x * from.x + from.z * from.z < kRadius * kRadius && from.y > -kBelowFeet && from.y < kAboveFeet;
}
