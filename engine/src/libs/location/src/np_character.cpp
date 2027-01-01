//    Spirenkov Maxim aka Sp-Max Shaman, 2001
//
//    NPCaracter

#include "np_character.h"
#include "land_protocol.hpp"
#include "characters_groups.h"
#include "math_inlines.h"
#include "npc_navigation.hpp"
#include "shared/messages.h"

#include <algorithm>
#include <cmath>
#include <numbers>

// The fight's switch from running to walking toward its target, m; the tuning file has no name for it.
constexpr float kFightWalkDistance = 2.5f;

const storm::location::NpcTuning &NPCharacter::Tuning()
{
    return GetLocation()->GetNpcTuning();
}

float NPCharacter::RunStopDistance()
{
    const auto &movement = Tuning().movement;
    return movement.stopGotoDist * movement.runStopDistanceScale;
}

NPCharacter::NPCharacter() : task{}, taskstack{}
{
    charactersGroups = {};
    fMusketerTime = {};
    stackPointer = 0;
    task.task = npct_stay;
    lastSetTask = npct_unknow;
    CmdStay();
    // Fight system
    fightLevel = 0.0f;
    // Attacks
    attackCur = 0.5f; // k3 fix 0.05f;
    attackPrbFast = 0.2f;
    attackPrbForce = 0.5f;
    attackPrbRound = 0.1f;
    attackPrbBreak = 0.1f;
    attackPrbFeint = 0.1f;
    // Defence
    defenceCur = 0.05f;
    blockTime = 0.0f;
    defencePrbBlock = 0.9f;
    defencePrbParry = 0.1f;
    isRecoilEnable = true;
    // Shooting
    fireCur = 0.0f;
    isFireEnable = true;
    // The current state of the enemy
    enemyFgtType = fgt_none;
    isFgtChanged = false;
    fightTick = 0.0f;
    wantToFire = false;
    wantToAttack = false;
    wantToDefence = false;

    bMusketer = false;
    fMusketerDistance = 20.0f;
    bMusketerNoMove = false;
    fMusketerFireTime = 0.0f;
    fMusketerCheckFireTime = 5.0f;
}

NPCharacter::~NPCharacter()
{
}

bool NPCharacter::PostInit()
{
    charactersGroups = core.GetEntityId("CharactersGroups");
    ReadFightParams();
    return true;
}

void NPCharacter::ReadFightParams()
{
    const auto askFloat = [this](const char *event) -> std::optional<float> {
        float value;
        if (VDATA *vd = core.Event(event, "i", GetId()); vd && vd->Get(value))
            return value;
        return std::nullopt;
    };
    const auto askInt = [this](const char *event) -> std::optional<int32_t> {
        int32_t value;
        if (VDATA *vd = core.Event(event, "i", GetId()); vd && vd->Get(value))
            return value;
        return std::nullopt;
    };
    const auto p = storm::location::fightRules().ReadNpcParams(askFloat, askInt, GetLocation()->GetNpcTuning(),
                                                                   storm::location::landFacts().npcActivityMax);
    attackCur = p.attackActive;
    attackPrbFast = p.weightFast;
    attackPrbForce = p.weightForce;
    attackPrbRound = p.weightRound;
    attackPrbBreak = p.weightBreak;
    attackPrbFeint = p.weightFeint;
    defenceCur = p.defenceActive;
    defencePrbBlock = p.weightBlock;
    defencePrbParry = p.weightParry;
    isRecoilEnable = p.recoilEnabled;
    fireCur = p.fireActive;
    isFireEnable = p.fireEnabled;
    if (p.stunChance)
        stunChance = p.stunChance;
    cancelParams = p.cancel;
    sprintEnergyCost = p.sprintEnergyCost;
    canSprint = AttributesPointer && AttributesPointer->FindAClass(AttributesPointer, "chr_ai.type.can_sprint");
}

void NPCharacter::UpdateSprint(float distanceSquared)
{
    if (!canSprint)
        return;
    storm::location::SprintSituation s;
    s.sprinting = sprinting;
    s.able = !isSwim && !isRunDisable;
    s.free = fgtCurType == fgt_none && !IsInInteractionSession();
    s.distanceSquared = distanceSquared;
    s.fightMode = IsFight();
    s.energyCost = sprintEnergyCost;
    if (s.fightMode && AttributesPointer)
        s.energy = AttributesPointer->GetAttributeAsFloat("chr_ai.energy", 0.0f);
    SetSprint(storm::location::DecideSprint(s, Tuning().sprint));
}

uint64_t NPCharacter::ChlProcessMessage(int32_t messageID, MESSAGE &message)
{
    char buf[128];
    switch (messageID)
    {
    case MSG_NPCHARACTER_SETTASK: {
        const std::string &buf = message.String();
        const NPCTask tsk = GetTaskID(buf.c_str());
        if (tsk == npct_unknow)
            storm::location::ReportUnknownCommand("MSG_NPCHARACTER_SETTASK", buf);
        return SetNewTask(tsk, message);
    }
    case MSG_NPCHARACTER_PUSHTASK:
        return PushTask();
    case MSG_NPCHARACTER_POPTASK:
        return PopTask();
    case MSG_NPCHARACTER_FIGHTPROBABILITIES_UPDATE:
        ReadFightParams();
        return 1;
    case MSG_CHARACTER_SETFTGLEVEL:
        fightLevel = message.Float();
        if (fightLevel < 0.0f)
            fightLevel = 0.0f;
        if (fightLevel > 1.0f)
            fightLevel = 1.0f;
        return 1;
    case MSG_NPCHARACTER_GETTASK:
        auto *v = message.ScriptVariablePointer();
        if (!v)
            return 0;
        v->Set((char *)GetTaskName(task.task));
        return 1;
    }
    return 0;
}

// Move the character to the desired position
void NPCharacter::Move(float dltTime)
{
    AICharacter::Move(dltTime);
}

// Update character position
// A block held on its timer stays the current action, so Block() each frame keeps its clip going
void NPCharacter::Reset()
{
    if (blockTime <= 0.0f)
        Character::Reset();
}

void NPCharacter::Update(float dltTime)
{
    bMusketer = musketerByCommand || AttributesPointer->GetAttributeAsDword("isMusketer", 0) != 0;
    fMusketerDistance = AttributesPointer->GetAttributeAsFloat("MusketerDistance", 20.0f);
    bMusketerNoMove = fMusketerDistance <= 0.0f;

    AICharacter::bMusketer = bMusketer;
    AICharacter::bMusketerNoMove = bMusketerNoMove;

    fMusketerFireTime -= dltTime;
    fMusketerCheckFireTime -= dltTime;
    if (fMusketerFireTime <= 0.0f)
        fMusketerFireTime = 0.0f;

    if (!UpdateOfficerOrder(dltTime))
    {
        switch (task.task)
        {
        case npct_none:
            break;
        case npct_stay:
            SetFightMode(false);
            break;
        case npct_gotopoint:
            break;
        case npct_runtopoint:
            UpdateSprint(storm::math::lengthSquared(task.to - curPos));
            break;
        case npct_followcharacter:
            UpdateFollowCharacter(dltTime);
            break;
        case npct_fight:
            UpdateFightCharacter(dltTime);
            break;
        case npct_escape:
            UpdateEscapeCharacter(dltTime);
            break;
        case npct_runtoarea:
        case npct_gotoarea:
            UpdateAreaTask();
            if (task.task == npct_runtoarea && !task.isAreaPending)
                UpdateSprint(storm::math::lengthSquared(task.to - curPos));
            break;
        case npct_dead:
            break;
        }
    }
    AICharacter::Update(dltTime);
    auto *const location = GetLocation();
    // write debug information
    if (location->IsDebugView())
    {
        const auto isDebugEx = location->IsExDebugView();
        const auto rad = 25.0f;
        const char *id = nullptr;
        if (AttributesPointer)
            id = AttributesPointer->GetAttribute("id");
        if (!id)
            id = "<none>";
        const char *fid = nullptr;
        auto *chr = static_cast<Character *>(core.GetEntityPointer(task.target));
        if (chr)
        {
            if (chr->AttributesPointer)
                fid = chr->AttributesPointer->GetAttribute("id");
        }
        if (!fid)
            fid = "<none>";
        location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, 3, 1.0f, 0xffffff, 0.5f, "id(%s)", id);
        location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, 2, 1.0f, 0xffffff, 0.5f, "task(%s<-%s)",
                        GetTaskName(task.task), GetTaskName(lastSetTask));
        if (isDebugEx)
            location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, 1, 1.0f, 0xffffff, 0.5f, "target(%s)", fid);
        if (isDebugEx)
            location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, 0, 1.0f, 0xffffff, 0.5f, "cmd(%s)",
                            GetCommandName(command.cmd));
        if (isDebugEx)
            location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, -1, 1.0f, 0xffffff, 0.5f,
                            "pos(%.2f, %.2f, %.2f)", curPos.x, curPos.y, curPos.z);
        if (isDebugEx)
            location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, -2, 1.0f, 0xffffff, 0.5f, "isJump = %s",
                            isJump ? "true" : "false");
        int32_t line = 4;
        if (!orderLabel.empty())
            location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f, "order(%.*s)",
                            static_cast<int>(orderLabel.size()), orderLabel.data());
        if (isDebugEx && command.cmd == aicmd_gotopoint)
            location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f,
                            "goto(%.2f, %.2f, %.2f)", command.pnt.x, command.pnt.y, command.pnt.z);
        if (isDebugEx && AttributesPointer)
        {
            auto *atr = AttributesPointer->FindAClass(AttributesPointer, "chr_ai.tmpl");
            if (atr)
            {
                for (int32_t i = atr->GetAttributesNum() - 1; i >= 0; i--)
                {
                    fid = atr->GetAttributeName(i);
                    id = atr->GetAttribute(i);
                    if (fid && id)
                        location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f,
                                        "tmpl.%s(%s)", fid, id);
                }
                if (atr->HasValue())
                {
                    location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f, "tmpl(%s)",
                                    static_cast<const char *>(atr->GetThisAttr()));
                }
            }
            atr = AttributesPointer->FindAClass(AttributesPointer, "chr_ai.type");
            if (atr)
            {
                for (int32_t i = atr->GetAttributesNum() - 1; i >= 0; i--)
                {
                    fid = atr->GetAttributeName(i);
                    id = atr->GetAttribute(i);
                    if (fid && id)
                        location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f,
                                        "type.%s(%s)", fid, id);
                }
                if (atr->HasValue())
                    location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f, "type(%s)",
                                    static_cast<const char *>(atr->GetThisAttr()));
            }
            atr = AttributesPointer->FindAClass(AttributesPointer, "chr_ai.group");
            if (atr)
            {
                id = "";
                if (atr->HasValue())
                    id = atr->GetThisAttr();
                location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f,
                                "group(\"%s\")", id);
            }
        }
        location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f, "wantToAttack = %s",
                        wantToAttack ? "true" : "false");
        location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f, "wantToDefence = %s",
                        wantToDefence ? "true" : "false");
        location->Print(curPos + glm::vec3(0.0f, height, 0.0f), rad, line++, 1.0f, 0xffffff, 0.5f, "wantToFire = %s)",
                        wantToFire ? "true" : "false");
    }
}

// Tasks

void NPCharacter::SetEscapeTask(Character *c)
{
    if (bMusketerNoMove)
        return;
    if (task.task == npct_runtopoint)
        return;

    task.task = npct_runtopoint;
    lastSetTask = npct_runtopoint;
    task.isCheckBusy = 1;
    memset(&task.target, 0, sizeof(task.target));

    glm::vec3 vOurPos, vPos;
    c->GetPosition(vPos);
    GetPosition(vOurPos);

    auto fCurDist = sqrtf(storm::math::lengthSquared(vOurPos - vPos));
    const glm::vec3 vDir = storm::math::normalizeOrZero(vOurPos - vPos);

    SetFightMode(false);
    SetRunMode(true);
    for (int32_t i = 0; i < 32; i++)
    {
        glm::mat4 mRot;
        mRot = storm::math::rotationY(static_cast<float>(i / 32.0f) * PIm2);
        glm::vec3 vDir1 = storm::math::transformPoint(mRot, vDir);

        task.to = vPos + vDir1 * (fMusketerDistance * 0.8f);
        if (CmdGotoPoint(task.to.x, task.to.y, task.to.z, RunStopDistance()))
            break;
    }
}

// Caribbean Legend puts a flag before the point of a move task: whether to wait while the point is taken.
// To Each His Own's moves always wait.
bool NPCharacter::ReadBusyPositionCheck(MESSAGE &message)
{
    if (message.GetCurrentFormatType() != 'l')
        return true;
    return message.Long() != 0;
}

// "Runto area" / "Goto area": a busy check flag, the centre and the radius; the move starts in UpdateAreaTask.
bool NPCharacter::SetAreaTask(NPCTask tsk, MESSAGE &message)
{
    ReadBusyPositionCheck(message);
    task.to.x = message.Float();
    task.to.y = message.Float();
    task.to.z = message.Float();
    task.areaRadius = message.Float();
    task.isAreaPending = 1;
    CmdStay();
    return storm::location::PositiveFinite(task.areaRadius);
}

// Set a new task
bool NPCharacter::SetNewTask(NPCTask tsk, MESSAGE &message)
{
    if (bMusketerNoMove)
    {
        if (tsk == npct_gotopoint)
            return true;
        if (tsk == npct_runtopoint)
            return true;
        if (tsk == npct_followcharacter)
            return true;
        if (tsk == npct_runtoarea || tsk == npct_gotoarea)
            return true;
    }

    task.task = tsk;
    lastSetTask = tsk;
    memset(&task.target, 0, sizeof(task.target));
    switch (tsk)
    {
    case npct_none:
        CmdStay();
        return CmdNone();
    case npct_stay:
        SetFightMode(false);
        return CmdStay();
    case npct_gotopoint: {
        SetFightMode(false);
        SetRunMode(false);
        const bool checkBusy = ReadBusyPositionCheck(message);
        task.to.x = message.Float();
        task.to.y = message.Float();
        task.to.z = message.Float();
        task.stopRadius = Tuning().movement.stopGotoDist;
        if (message.ParamValid())
            task.stopRadius = storm::location::GotoStopRadius(message.Float(), Tuning().movement.stopGotoDist);
        task.isCheckBusy = checkBusy;
        return CmdGotoPoint(task.to.x, task.to.y, task.to.z, task.stopRadius, -1, checkBusy);
    }
    case npct_runtopoint: {
        SetFightMode(false);
        SetRunMode(true);
        const bool checkBusy = ReadBusyPositionCheck(message);
        task.to.x = message.Float();
        task.to.y = message.Float();
        task.to.z = message.Float();
        task.stopRadius = RunStopDistance();
        task.isCheckBusy = checkBusy;
        return CmdGotoPoint(task.to.x, task.to.y, task.to.z, task.stopRadius, -1, checkBusy);
    }
    case npct_runtoarea:
    case npct_gotoarea:
        return SetAreaTask(tsk, message);
    case npct_followcharacter:
        SetFightMode(false);
        task.target = message.EntityID();
        return InitFollowChartacter(task.target);
    case npct_fight:
        task.target = message.EntityID();
        return InitFightChartacter(task.target);
    case npct_escape:
        if (bMusketerNoMove)
            return true;
        SetFightMode(false);
        SetRunMode(true);
        task.target = message.EntityID();
        return (core.GetEntityPointer(task.target) != nullptr);
    case npct_dead:
        CmdStay();
        Dead();
        return true;
    }
    return false;
}

bool NPCharacter::InitFollowChartacter(entid_t eid)
{
    task.target = eid;
    auto c = static_cast<Character *>(core.GetEntityPointer(eid));
    if (c)
    {
        const char *id = c->AttributesPointer->GetAttribute("id");
    }
    task.isFollowInit = 0;
    return true;
}

bool NPCharacter::InitFightChartacter(entid_t eid)
{
    enemyFgtType = fgt_none;
    isFgtChanged = false;
    task.target = eid;
    task.isFollowInit = 0;
    return true;
}

// Executing tasks

// Completing the task of following a character
void NPCharacter::UpdateFollowCharacter(float dltTime)
{
    // goal
    auto *c = static_cast<NPCharacter *>(core.GetEntityPointer(task.target));
    if (!c || c->deadName != nullptr || c->liveValue < 0)
    {
        const NPCTask tsk = task.task;
        task.task = npct_none;
        CmdStay();
        FailureCommand(tsk);
        return;
    }
    // check the distance to the target
    const float dst = storm::math::lengthSquared(c->curPos - curPos);
    if (task.isFollowInit == 0)
    {
        task.isFollowInit = 1;
        if (dst <= Tuning().movement.startDistNpc * Tuning().movement.startDistNpc)
            EndGotoCommand();
    }
    if (command.cmd != aicmd_gotopoint)
    {
        SetRunMode(false);
        if (dst > Tuning().movement.startDistNpc * Tuning().movement.startDistNpc)
        {
            CmdGotoPoint(c->curPos.x, c->curPos.y, c->curPos.z, Tuning().movement.stopDistNpc, c->currentNode, false);
            core.Event("Location_CharacterFollowGo", "si", GetTaskName(npct_followcharacter), GetId());
        }
    }
    else
    {
        if (dst > Tuning().movement.runDistNpc * Tuning().movement.runDistNpc)
            SetRunMode(true);
        if (dst < Tuning().movement.walkDistNpc * Tuning().movement.walkDistNpc)
            SetRunMode(false);
        CmdGotoPoint(c->curPos.x, c->curPos.y, c->curPos.z, Tuning().movement.stopDistNpc, c->currentNode, false);
    }
    UpdateSprint(dst);
    SetExCharacter(c);
}

// Execution of the escape task
void NPCharacter::UpdateEscapeCharacter(float dltTime)
{
    // The character we are running from
    auto *c = static_cast<NPCharacter *>(core.GetEntityPointer(task.target));
    if (!c || c->deadName != nullptr || c->liveValue < 0)
    {
        const NPCTask tsk = task.task;
        task.task = npct_none;
        CmdStay();
        FailureCommand(tsk);
        return;
    }
    // leave along the radial line
    const float fDist = (bMusketer) ? fMusketerDistance * 0.7f : Tuning().movement.stopEscape;
    CmdEscape(c->curPos.x, c->curPos.y, c->curPos.z, fDist);
    const float left = std::max(0.0f, fDist - glm::length(c->curPos - curPos));
    UpdateSprint(left * left);
    if (isSlide)
    {
        NPCTask tsk = task.task;
        task.task = npct_none;
        CmdStay();
        SetRunMode(false);
        core.Event("Location_CharacterEscapeSlide", "si", GetTaskName(npct_escape), GetId());
    }
}

void NPCharacter::UpdateAreaTask()
{
    // A character held by an interaction session (seated, using an object) keeps the area move for after it.
    if (!task.isAreaPending || IsInInteractionSession())
        return;
    SetFightMode(false);
    if (IsFight())
        return;
    task.isAreaPending = 0;
    SetRunMode(task.task == npct_runtoarea);
    if (!storm::location::PositiveFinite(task.areaRadius) ||
        !CmdGotoPoint(task.to.x, task.to.y, task.to.z, RunStopDistance(), -1, true, task.areaRadius))
    {
        const NPCTask tsk = task.task;
        task.task = npct_none;
        FailureCommand(tsk);
    }
}

bool NPCharacter::FightsAt(const Character *chr) const
{
    if (!chr)
        return false;
    if (task.task == npct_fight && task.target == chr->GetId())
        return true;
    return fgtCurType >= fgt_attack_fast && fgtCurType <= fgt_attack_feintc && enemyAttack == chr->GetId();
}

// The template of an ordered officer sets task None and names the attribute holding the order (its value guard /
// attack / hold; .target, .combat, .radius, .height, .x/.y/.z); from then the engine alone moves the officer. A fight
// target is fought by the fight task as any other, so that frame is not the order's.
bool NPCharacter::UpdateOfficerOrder(float dltTime)
{
    using namespace storm::location;
    orderLabel = {};
    ATTRIBUTES *order = nullptr;
    if (AttributesPointer && !deadName && liveValue >= 0.0f)
    {
        ATTRIBUTES *name = AttributesPointer->FindAClass(AttributesPointer, "chr_ai.tmpl.tacticalOrder");
        const char *value = name && name->HasValue() ? static_cast<const char *>(name->GetThisAttr()) : nullptr;
        if (value && *value)
            order = AttributesPointer->FindAClass(AttributesPointer, value);
    }
    if (!order)
    {
        orderState = {};
        orderTarget = {};
        return false;
    }
    auto *const location = GetLocation();
    const TacticalTuning &tuning = location->GetNpcTuning().tactical;

    // The guarded character; the player when the order names no one alive here.
    const auto anchorIndex = static_cast<int32_t>(order->GetAttributeAsDword("target", static_cast<uint32_t>(-1)));
    NPCharacter *anchor = nullptr;
    for (const auto &ex : location->supervisor.character)
    {
        auto *c = static_cast<NPCharacter *>(ex.c);
        if (c != this && !c->deadName && c->liveValue >= 0.0f && c->AttributesPointer &&
            static_cast<int32_t>(c->AttributesPointer->GetAttributeAsDword("index", static_cast<uint32_t>(-1))) ==
                anchorIndex)
            anchor = c;
    }
    if (!anchor)
        anchor = static_cast<NPCharacter *>(location->supervisor.player);

    OrderSituation situation;
    situation.order = ParseOfficerOrder(order->HasValue() ? static_cast<const char *>(order->GetThisAttr()) : "");
    situation.combat = order->GetAttributeAsDword("combat", 0) != 0;
    situation.self = curPos;
    if (anchor)
        situation.anchor = anchor->curPos;
    situation.holdPoint = glm::vec3(order->GetAttributeAsFloat("x", 0.0f), order->GetAttributeAsFloat("y", 0.0f),
                                    order->GetAttributeAsFloat("z", 0.0f));
    situation.radius = order->GetAttributeAsFloat("radius", tuning.defaultZoneRadius);
    situation.height = order->GetAttributeAsFloat("height", tuning.defaultZoneHeight);

    // Enemies: living characters of a hostile group in fight mode, or allowed to fight unarmed (SetFightWOWeapon).
    NPCharacter *target = nullptr;
    std::vector<NPCharacter *> enemies;
    if (situation.combat)
    {
        auto *groups = static_cast<CharactersGroups *>(core.GetEntityPointer(charactersGroups));
        const int32_t own = groups ? groups->FindGroupIndex(group) : -1;
        std::vector<TargetCandidate> candidates;
        for (const auto &ex : location->supervisor.character)
        {
            auto *c = static_cast<NPCharacter *>(ex.c);
            if (own < 0 || c == this || c->deadName || c->liveValue < 0.0f || (!c->IsFight() && !c->isFightWOWps))
                continue;
            const int32_t other = groups->FindGroupIndex(c->group);
            bool sameGroup = false;
            if (other < 0 || groups->FindRelation(own, other, &sameGroup).curState != CharactersGroups::rs_enemy ||
                sameGroup)
                continue;
            candidates.push_back({static_cast<int64_t>(c->GetId()), c->curPos, c->FightsAt(this),
                                  anchor && c->FightsAt(anchor), anchor && anchor->FightsAt(c)});
            enemies.push_back(c);
        }
        const bool guard = situation.order == OfficerOrder::guard;
        const auto chosen =
            musketerByCommand
                ? ChooseMusketTarget(
                      candidates, curPos, [&](size_t i) { return MusketReaches(enemies[i]); }, guard, orderTarget,
                      dltTime, tuning)
                : ChooseOrderTarget(candidates, curPos, ZoneOf(situation), guard, orderTarget, dltTime, tuning);
        if (chosen)
            target = enemies[*chosen];
        situation.hasTarget = target != nullptr;
    }
    else
        orderTarget = {};

    const OrderDecision decision = DecideOrder(situation, orderState, tuning);
    orderLabel = decision.label;
    orderMoveRetry = std::max(0.0f, orderMoveRetry - dltTime);
    SetFightMode(decision.fightMode);
    // Caribbean Legend's order decision gives a musketeer (its scripts' SetMusketer) its own fight in a combat.
    if (situation.combat && musketerByCommand)
        return UpdateMusketeerOrder(dltTime, situation, target, enemies);
    if (const auto handled = UpdateBreakAway(dltTime, situation, enemies))
        return *handled;
    switch (decision.action)
    {
    case OrderAction::fight:
        if (task.task != npct_fight || task.target != target->GetId())
        {
            CmdStay();
            task.task = lastSetTask = npct_fight;
            InitFightChartacter(target->GetId());
        }
        return false;
    case OrderAction::follow:
        if (task.task != npct_followcharacter || task.target != anchor->GetId())
        {
            task.task = lastSetTask = npct_followcharacter;
            InitFollowChartacter(anchor->GetId());
        }
        UpdateFollowCharacter(dltTime);
        return true;
    case OrderAction::moveToCentre: {
        const glm::vec3 centre = ZoneOf(situation).centre;
        task.task = lastSetTask = npct_runtopoint;
        task.target = {};
        task.to = centre;
        task.stopRadius = tuning.returnStopDistance;
        task.isCheckBusy = 1;
        SetRunMode(true);
        if (NeedOrderMove(command.cmd == aicmd_gotopoint, command.pnt, centre, orderMoveRetry, tuning) &&
            !CmdGotoPoint(centre.x, centre.y, centre.z, tuning.returnStopDistance, -1, true))
            orderMoveRetry = tuning.moveRetryTime;
        UpdateSprint(storm::math::lengthSquared(centre - curPos));
        return true;
    }
    case OrderAction::stay:
        task.task = lastSetTask = npct_stay;
        task.target = {};
        CmdStay();
        return true;
    }
    return true;
}

bool NPCharacter::MusketReaches(NPCharacter *c)
{
    const glm::vec3 d = c->curPos - curPos;
    const float range = Tuning().fight.fireDist;
    if (storm::math::lengthSquared(d) > range * range || d.x * d.x + d.z * d.z < 1e-8f)
        return false;
    const float facing = ay;
    ay = std::atan2(d.x, d.z);
    float kdst;
    const bool first = FindGunTarget(kdst, CheckShotOnlyEnemyTest(), true) == c;
    ay = facing;
    return first;
}

// A musketeer's way passes nearer by a threat than another officer's.
float NPCharacter::ThreatClearance()
{
    return musketerByCommand ? Tuning().musketeer.threatPassDistance : Tuning().escape.threatClearance;
}

// Caribbean Legend's musketeer under an order: it fires at its target from where it stands, backs off an enemy that
// comes within the engage distance, keeps a firing position in a guarded zone, closes in when attacking with no target
// in range, and otherwise holds, facing the nearest enemy, blocking, parrying a break attack it reads and striking a
// lone weakened enemy with the musket.
bool NPCharacter::UpdateMusketeerOrder(float dltTime, const storm::location::OrderSituation &situation,
                                       NPCharacter *target, std::span<NPCharacter *const> enemies)
{
    using namespace storm::location;
    const MusketeerTuning &mt = Tuning().musketeer;
    const EscapeTuning &et = Tuning().escape;
    const OrderZone zone = ZoneOf(situation);
    const float distance =
        AttributesPointer ? AttributesPointer->GetAttributeAsFloat("MusketerDistance", mt.defaultDistance)
                          : mt.defaultDistance;
    musketRetreatWait = std::max(0.0f, musketRetreatWait - dltTime);
    musketPositionWait -= dltTime;
    const bool returning = zone.active && !InOrderZone(zone, curPos, 0.0f);
    orderLabel = returning                                   ? "musketeer: return to zone"
                 : situation.order == OfficerOrder::hold     ? "musketeer: hold zone"
                 : situation.order == OfficerOrder::guard    ? "musketeer: guard zone"
                                                             : "musketeer: attack";
    const bool moving = returning || command.cmd == aicmd_gotopoint;
    const bool ownFree = fgtCurType == fgt_none || fgtCurType == fgt_block;

    // On its way somewhere (back to the zone, away from an enemy, to a firing position) it stops to fire only when
    // the target is already first on its line of fire. Aiming takes the whole frame.
    float kdst;
    const bool underWay = moving || (firingPosition && !atFiringPosition);
    if (target && isFireEnable && IsGunLoad() && ownFree && fMusketerFireTime <= 0.0f && MusketReaches(target) &&
        (!underWay || FindGunTarget(kdst, CheckShotOnlyEnemyTest(), true) == target))
    {
        const float dx = target->curPos.x - curPos.x;
        const float dz = target->curPos.z - curPos.z;
        CmdStay();
        Turn(dx, dz);
        orderLabel = "musketeer: aim at reachable priority target";
        if (std::sin(ay) * dx + std::cos(ay) * dz > std::hypot(dx, dz) * Tuning().fight.fireForwardAlignment &&
            FindGunTarget(kdst, CheckShotOnlyEnemyTest(), true) == target)
        {
            Fire();
            fMusketerFireTime = Tuning().fight.fireCooldown;
            orderLabel = "musketeer: fire";
        }
        return true;
    }

    // The enemies aimed at it within the retreat start share of its distance.
    std::vector<NPCharacter *> who;
    std::vector<glm::vec3> threats;
    for (const Threat &t : GatherThreats(enemies, who))
        threats.push_back(t.position);
    const float scan = std::max(mt.retreatStartRatio * distance, et.engageDistance);
    std::vector<glm::vec3> near;
    float nearest = scan * scan;
    for (const glm::vec3 &p : threats)
    {
        const float d = (p.x - curPos.x) * (p.x - curPos.x) + (p.z - curPos.z) * (p.z - curPos.z);
        if (std::fabs(p.y - curPos.y) <= zone.height && d <= scan * scan)
        {
            near.push_back(p);
            nearest = std::min(nearest, d);
        }
    }
    const bool pressed = !near.empty() && nearest < et.engageDistance * et.engageDistance;
    if (returning)
        return MusketeerMoveTo(zone.centre, zone, threats);
    // A move it started (a retreat, a firing position, an approach) runs on until it arrives or a new retreat is due.
    if (musketGoal && command.cmd == aicmd_gotopoint && glm::length(*musketGoal - curPos) > et.routeStopDistance &&
        !(pressed && musketRetreatWait <= 0.0f))
        return MusketeerMoveTo(*musketGoal, zone, threats);
    musketGoal.reset();

    const auto world = GetLocation()->RouteWorldFor(RouteRadius(radius * 0.5f), RouteHeight(height));
    const StandAt stand = [&](const glm::vec3 &p) -> std::optional<glm::vec3> {
        glm::vec3 to = p;
        if (Walk(world, currentNode, curPos, to) < 0 || std::fabs(to.y - curPos.y) > et.levelTolerance ||
            !world.free(to) || (zone.active && !InOrderZone(zone, to, 0.0f)) ||
            !WaySafe(curPos, to, threats, zone.height))
            return std::nullopt;
        return to;
    };
    if (pressed && musketRetreatWait <= 0.0f)
    {
        musketRetreatWait = mt.moveRetryInterval;
        if (const auto at = RetreatPosition(curPos, near, distance, et, mt, stand))
        {
            orderLabel = "musketeer: increase nearest enemy distance";
            musketPositionWait = mt.positionCheckInterval;
            return MusketeerMoveTo(*at, zone, threats);
        }
    }
    if (zone.active && !pressed)
    {
        if (musketPositionWait <= 0.0f && (!firingPosition || (!moving && IsGunLoad())))
        {
            musketPositionWait = mt.positionCheckInterval;
            const auto sees = [&](const glm::vec3 &from) {
                const glm::vec3 eye(0.0f, height * 0.9f, 0.0f);
                for (NPCharacter *e : enemies)
                    if (storm::math::lengthSquared(e->curPos - from) <=
                            Tuning().fight.fireDist * Tuning().fight.fireDist &&
                        world.sight(from + eye, e->curPos + eye))
                        return true;
                return false;
            };
            if (const auto at = FiringPosition(curPos, zone, mt, stand, sees))
            {
                firingPosition = at;
                atFiringPosition = false;
            }
        }
        if (firingPosition)
        {
            const float d = glm::length(*firingPosition - curPos);
            if (d <= et.routeStopDistance)
                atFiringPosition = true;
            if (d > mt.positionResumeDistance)
                atFiringPosition = false;
            if (!atFiringPosition)
            {
                orderLabel = "musketeer: move to firing position";
                return MusketeerMoveTo(*firingPosition, zone, threats);
            }
        }
    }
    if (!zone.active && !target)
    {
        NPCharacter *closest = nullptr;
        float best = 0.0f;
        for (NPCharacter *e : enemies)
        {
            const float d = storm::math::lengthSquared(e->curPos - curPos);
            if (!closest || d < best)
            {
                closest = e;
                best = d;
            }
        }
        if (closest && best > Tuning().fight.fireDist * Tuning().fight.fireDist)
        {
            orderLabel = "musketeer: approach";
            return MusketeerMoveTo(ApproachPoint(curPos, closest->curPos, distance, et, mt), zone, threats);
        }
    }
    MusketeerHold(dltTime, zone, enemies, false);
    return true;
}

// Runs to `point`, round the threats when the patch's way passes by one; with no safe way it defends where it stands.
bool NPCharacter::MusketeerMoveTo(const glm::vec3 &point, const storm::location::OrderZone &zone,
                                  std::span<const glm::vec3> threats)
{
    musketGoal = point;
    glm::vec3 waypoint = point;
    bool direct = escape.route.empty() && WaySafe(curPos, point, threats, zone.height);
    if (!direct && !NextGuardedWaypoint(point, threats, waypoint))
    {
        MusketeerHold(0.0f, zone, {}, true);
        return true;
    }
    direct = direct || escape.route.empty();
    SetRunMode(true);
    const float repath = direct ? Tuning().tactical.repathDistanceSquared : 1e-6f;
    if (command.cmd == aicmd_gotopoint && storm::math::lengthSquared(command.pnt - waypoint) <= repath)
        return true;
    if (!CmdGotoPoint(waypoint.x, waypoint.y, waypoint.z,
                      direct ? Tuning().escape.routeStopDistance : Tuning().escape.stepStopDistance, -1, false))
        MusketeerHold(0.0f, zone, {}, true);
    return true;
}

// Holds its place facing the nearest enemy on its level; an enemy aimed at it within the engage distance is met in
// defence.
void NPCharacter::MusketeerHold(float dltTime, const storm::location::OrderZone &zone,
                                std::span<NPCharacter *const> enemies, bool unsafe)
{
    using namespace storm::location;
    const EscapeTuning &et = Tuning().escape;
    musketGoal.reset();
    if (command.cmd != aicmd_stay)
        CmdStay();
    SetSprint(false);
    NPCharacter *closest = nullptr;
    float best = 0.0f;
    for (NPCharacter *e : enemies)
    {
        const float d = storm::math::lengthSquared(e->curPos - curPos);
        if (std::fabs(e->curPos.y - curPos.y) <= zone.height && (!closest || d < best))
        {
            closest = e;
            best = d;
        }
    }
    if (closest && !IsInInteractionSession() && fgtCurType != fgt_parry && fgtSetType != fgt_parry)
        Turn(closest->curPos.x - curPos.x, closest->curPos.z - curPos.z);
    if (!unsafe)
        orderLabel = "musketeer: reload at firing position";
    else
        orderLabel = "musketeer: unsafe route, defend in place";
    if (!closest || best > et.engageDistance * et.engageDistance)
        return;
    escape.untilIntent -= dltTime;
    if (escape.untilIntent <= 0.0f)
    {
        escape.untilIntent = Tuning().fight.decisionInterval;
        escape.defenceIntent = PrTest(defenceCur);
        const bool breaking = closest->fgtCurType == fgt_attack_break && closest->FightsAt(this);
        if ((fgtCurType == fgt_none || fgtCurType == fgt_block) && escape.defenceIntent && breaking &&
            PrTest(BreakRecognitionChance(fightLevel, Tuning().defence)))
        {
            Parry();
            return;
        }
    }
    if (MusketMeleeStrike(closest, enemies))
        return;
    if (!IsInInteractionSession() && (fgtCurType == fgt_none || fgtCurType == fgt_block))
    {
        blockTime = std::max(blockTime, et.blockHoldTime);
        Block();
    }
}

bool NPCharacter::MusketMeleeStrike(NPCharacter *enemy, std::span<NPCharacter *const> enemies)
{
    using namespace storm::location;
    if (!wantToAttack || IsInInteractionSession() || (fgtCurType != fgt_none && fgtCurType != fgt_block))
        return false;
    const float dx = enemy->curPos.x - curPos.x;
    const float dz = enemy->curPos.z - curPos.z;
    const float d = std::hypot(dx, dz);
    if (d > Tuning().fight.goDist || std::sin(ay) * dx + std::cos(ay) * dz < d * 0.8f)
        return false;
    int32_t pressing = 0;
    for (NPCharacter *e : enemies)
        pressing += e->FightsAt(this) && std::fabs(e->curPos.y - curPos.y) <= Tuning().tactical.defaultZoneHeight &&
                    std::hypot(e->curPos.x - curPos.x, e->curPos.z - curPos.z) <= Tuning().escape.engageDistance;
    const bool attacking = enemy->fgtCurType >= fgt_attack_fast && enemy->fgtCurType <= fgt_attack_feintc;
    if (pressing != 1 || attacking)
        return false;
    float hp = 0.0f;
    float energy = -1.0f;
    if (VDATA *v = core.Event("NpcEvtHP", "i", enemy->GetId()))
        v->Get(hp);
    if (VDATA *v = core.Event("NpcEvtEny", "i", enemy->GetId()))
        v->Get(energy);
    switch (ChooseMusketMelee(hp, energy, Tuning().musketeer))
    {
    case MusketMelee::attack:
        Attack(enemy, fgt_attack_fast);
        return true;
    case MusketMelee::breakAttack:
        Attack(enemy, fgt_attack_break);
        return true;
    case MusketMelee::none:
        break;
    }
    return false;
}

bool NPCharacter::Dodging() const
{
    const auto dodge = [](FightAction a) { return a == fgt_recoil || a == fgt_strafe_l || a == fgt_strafe_r; };
    return dodge(fgtCurType) || dodge(fgtSetType);
}

// Caribbean Legend: an officer whose zone holds it (out of it, or far from its centre with no target) first
// fights where it stands when no step round it is open, else breaks away from the enemies aimed at it.
std::optional<bool> NPCharacter::UpdateBreakAway(float dltTime, const storm::location::OrderSituation &situation,
                                                 std::span<NPCharacter *const> enemies)
{
    using namespace storm::location;
    const TacticalTuning &tuning = Tuning().tactical;
    if (!situation.combat)
    {
        ResetEscape();
        escape.route.clear();
        exitCheck = {};
        return std::nullopt;
    }
    const OrderZone zone = ZoneOf(situation);
    if (ExitCheckEligible(situation, orderState, exitCheck.noExit, tuning))
    {
        if (const auto handled = CheckNoExit(dltTime, zone, enemies))
            return handled;
    }
    if (EscapeEligible(situation, orderState, tuning))
    {
        if (const auto handled = UpdateEscape(dltTime, zone, enemies))
            return handled;
    }
    else
        ResetEscape();
    // No threat to break away from: a way round the enemies already planned is still followed back.
    if (orderState.returning && !escape.route.empty())
    {
        std::vector<NPCharacter *> who;
        std::vector<glm::vec3> threats;
        for (const Threat &t : GatherThreats(enemies, who))
            threats.push_back(t.position);
        FollowEscapeRoute(zone, threats);
        if (escape.mode == EscapeMode::run)
            UpdateSprint(storm::math::lengthSquared(zone.centre - curPos));
        return true;
    }
    escape.route.clear();
    return std::nullopt;
}

std::vector<storm::location::Threat> NPCharacter::GatherThreats(std::span<NPCharacter *const> enemies,
                                                                std::vector<NPCharacter *> &who) const
{
    using storm::location::Threat;
    std::vector<Threat> threats;
    who.clear();
    for (NPCharacter *c : enemies)
    {
        if (!c->FightsAt(this))
            continue;
        Threat t{c->curPos, Threat::Strike::none};
        if (c->fgtCurType >= fgt_attack_fast && c->fgtCurType <= fgt_attack_feintc && c->enemyAttack == GetId())
            t.strike = c->fgtCurType == fgt_attack_break ? Threat::Strike::breakAttack : Threat::Strike::attack;
        threats.push_back(t);
        who.push_back(c);
    }
    return threats;
}

std::optional<bool> NPCharacter::CheckNoExit(float dltTime, const storm::location::OrderZone &zone,
                                             std::span<NPCharacter *const> enemies)
{
    using namespace storm::location;
    const TacticalTuning &tuning = Tuning().tactical;
    // The enemies aimed at it close round it; the nearest within striking reach is fought.
    std::vector<glm::vec3> close;
    NPCharacter *nearest = nullptr;
    float nearestDistance = Tuning().fight.goDist * Tuning().fight.goDist;
    for (NPCharacter *c : enemies)
    {
        const float d = storm::math::lengthSquared(glm::vec3(c->curPos.x - curPos.x, 0.0f, c->curPos.z - curPos.z));
        if (c->IsInInteractionSession() || std::fabs(c->curPos.y - curPos.y) > zone.height ||
            d > tuning.exitEnemyDistance * tuning.exitEnemyDistance || !c->FightsAt(this))
            continue;
        close.push_back(c->curPos);
        if (d < nearestDistance)
        {
            nearestDistance = d;
            nearest = c;
        }
    }
    const bool held = exitCheck.noExit;
    const auto world = GetLocation()->RouteWorldFor(storm::location::RouteRadius(radius * 0.5f),
                                                    storm::location::RouteHeight(height));
    const bool noExit = UpdateExitCheck(
        exitCheck, dltTime,
        [&] {
            return HasLocalExit(curPos, close, tuning, Tuning().escape.threatClearance, [&](const glm::vec3 &p) {
                glm::vec3 to = p;
                return world.trace(currentNode, curPos, to) >= 0;
            });
        },
        tuning);
    if (held && !noExit)
        orderMoveRetry = 0.0f;
    if (!noExit)
        return std::nullopt;
    if (!held)
    {
        ResetEscape();
        CmdStay();
    }
    orderLabel = exitCheck.clearChecks > 0 ? "fight in place: waiting consecutive clear probes"
                                           : "no local exit: fight in place";
    return HoldGround(nearest);
}

bool NPCharacter::HoldGround(NPCharacter *threat)
{
    escape.mode = storm::location::EscapeMode::holdGround;
    SetSprint(false);
    if (!threat)
    {
        task.task = lastSetTask = npct_stay;
        task.target = {};
        CmdStay();
        return true;
    }
    if (task.task != npct_fight || task.target != threat->GetId())
    {
        CmdStay();
        task.task = lastSetTask = npct_fight;
        InitFightChartacter(threat->GetId());
    }
    return false;
}

void NPCharacter::ResetEscape()
{
    using storm::location::EscapeMode;
    if (escape.mode != EscapeMode::none && escape.mode != EscapeMode::holdGround)
    {
        SetSprint(false);
        escape.untilScan = 0.0f;
        escapeThreat = {};
    }
    escape.mode = EscapeMode::none;
    escape.following = false;
    escape.stall = 0.0f;
}

// Caribbean Legend's escape: scan the threats, plan a step away or the way back round them, run it, dodge a strike
// about to land, parry a break attack it reads, or fight where it stands.
std::optional<bool> NPCharacter::UpdateEscape(float dltTime, const storm::location::OrderZone &zone,
                                              std::span<NPCharacter *const> enemies)
{
    using namespace storm::location;
    const EscapeTuning &t = Tuning().escape;
    EscapeState &e = escape;
    if (e.mode == EscapeMode::turn)
        e.mode = EscapeMode::run;
    if (e.mode != EscapeMode::none && e.mode != EscapeMode::holdGround)
    {
        if (glm::length(curPos - e.progressFrom) <= t.progressDistance)
        {
            if (!IsInInteractionSession() && !Dodging() && fgtCurType != fgt_parry)
                e.stall += dltTime;
        }
        else
        {
            e.stall = 0.0f;
            e.progressFrom = curPos;
        }
    }
    else
        e.progressFrom = curPos;
    e.untilScan -= dltTime;
    e.untilPlan -= dltTime;
    e.dodgeCooldown = std::max(0.0f, e.dodgeCooldown - dltTime);

    std::vector<NPCharacter *> who;
    const std::vector<Threat> threats = GatherThreats(enemies, who);
    NPCharacter *threat = nullptr;
    for (NPCharacter *c : who)
        if (c->GetId() == escapeThreat)
            threat = c;
    std::vector<glm::vec3> near;
    if (e.untilScan <= 0.0f || !threat)
    {
        e.untilScan = t.threatScanInterval;
        const ThreatScan scan = ScanThreats(threats, curPos, zone.height, t);
        if (!scan.chosen)
        {
            ResetEscape();
            return std::nullopt;
        }
        threat = who[*scan.chosen];
        if (e.mode == EscapeMode::none || e.mode == EscapeMode::holdGround)
        {
            if (scan.nearestSquared > t.engageDistance * t.engageDistance)
                return std::nullopt;
            if (e.mode == EscapeMode::none)
                e.mode = EscapeMode::run;
        }
        else if (scan.nearestSquared > t.releaseDistance * t.releaseDistance && !Dodging())
        {
            ResetEscape();
            return std::nullopt;
        }
        escapeThreat = threat->GetId();
        escapeNearest = std::sqrt(scan.nearestSquared);
        for (const size_t i : scan.near)
            near.push_back(threats[i].position);
        if (e.untilPlan <= 0.0f && !Dodging())
            PlanEscape(zone, near);
    }
    if (e.mode == EscapeMode::holdGround)
    {
        orderLabel = "no safe route: fight in place until next plan";
        return HoldGround(threat);
    }
    if (e.mode == EscapeMode::none)
        return std::nullopt;
    if (Dodging())
    {
        orderLabel = "dodge animation in progress";
        return true;
    }
    if (fgtCurType == fgt_parry || fgtSetType == fgt_parry)
    {
        orderLabel = "parry in progress/pending";
        return true;
    }
    if (command.cmd != aicmd_gotopoint)
    {
        orderLabel = "no active waypoint: fight until next plan";
        return HoldGround(threat);
    }
    const float d2 = storm::math::lengthSquared(glm::vec3(threat->curPos.x - curPos.x, 0.0f, threat->curPos.z - curPos.z));
    const bool striking = threat->fgtCurType >= fgt_attack_fast && threat->fgtCurType <= fgt_attack_feintc &&
                          threat->enemyAttack == GetId();
    const bool urgent = striking && d2 < t.strikeDistance * t.strikeDistance;
    const glm::vec3 toWaypoint = command.pnt - curPos;
    const bool hasWaypoint = glm::length(toWaypoint) > t.minExitDistance;
    const bool ownFree = fgtCurType == fgt_none || fgtCurType == fgt_block;

    // A break attack read in time is dodged or parried (the defence intent is rolled every decision interval).
    bool recognized = false;
    e.untilIntent -= dltTime;
    if (e.untilIntent <= 0.0f)
    {
        e.untilIntent = Tuning().fight.decisionInterval;
        e.defenceIntent = PrTest(defenceCur);
        recognized = urgent && threat->fgtCurType == fgt_attack_break && ownFree && e.defenceIntent &&
                     PrTest(BreakRecognitionChance(fightLevel, Tuning().defence));
    }
    bool dodgeNow = false;
    if (recognized)
    {
        // Caribbean Legend counts the enemies within 2.4 m for the dodge chance.
        constexpr float kDodgeCrowd = 2.4f;
        size_t crowd = 0;
        for (NPCharacter *c : enemies)
            crowd += glm::length(c->curPos - curPos) <= kDodgeCrowd;
        dodgeNow = isRecoilEnable && PrTest(BreakRecoilChance(crowd, fightLevel, Tuning().defence));
    }
    else
        dodgeNow = e.dodgeCooldown <= 0.0f;
    std::vector<glm::vec3> aimed;
    for (const Threat &a : threats)
        aimed.push_back(a.position);
    if (dodgeNow && d2 < t.strikeDistance * t.strikeDistance && ownFree && EscapeDodge(zone, aimed))
    {
        orderLabel = "dodge accepted: wait animation";
        e.mode = EscapeMode::dodge;
        e.untilPlan = 0.0f;
        CmdStay();
        return true;
    }
    if (recognized)
    {
        orderLabel = "recognized break: parry selected";
        SetSprint(false);
        CmdStay();
        e.mode = EscapeMode::holdGround;
        Parry();
        return true;
    }
    // This engine has no block held while walking: where Caribbean Legend would walk in block, it fights
    // where it stands.
    if (!urgent && hasWaypoint && escapeNearest > t.runReleaseDistance && !IsInInteractionSession())
    {
        if (fgtCurType == fgt_none || fgtCurType == fgt_block)
        {
            const float ahead = std::sin(ay) * toWaypoint.x + std::cos(ay) * toWaypoint.z;
            if (fgtCurType == fgt_none && ahead > std::hypot(toWaypoint.x, toWaypoint.z) * t.forwardAlignment)
            {
                const bool sprint = canSprint && AttributesPointer &&
                                    AttributesPointer->GetAttributeAsFloat("chr_ai.energy", 0.0f) > 0.0f;
                SetRunMode(true);
                SetSprint(sprint);
                orderLabel = sprint ? "sprint along escape route" : "run along mesh route";
                return true;
            }
            SetSprint(false);
            SetRunMode(false);
            e.mode = EscapeMode::turn;
            orderLabel = "turn towards route before running";
            return true;
        }
    }
    orderLabel = urgent ? "moving block: urgent attack" : "moving block unavailable: fight in place";
    return HoldGround(threat);
}

void NPCharacter::PlanEscape(const storm::location::OrderZone &zone, std::span<const glm::vec3> threats)
{
    using namespace storm::location;
    const EscapeTuning &t = Tuning().escape;
    EscapeState &e = escape;
    e.untilPlan = t.planInterval;
    const bool stuck = e.following || std::fabs(zone.centre.y - curPos.y) > t.levelTolerance ||
                       e.stall >= t.stallTimeout;
    bool nearThreat = false;
    for (const glm::vec3 &p : threats)
        nearThreat = nearThreat || std::hypot(p.x - curPos.x, p.z - curPos.z) < t.releaseDistance;
    const bool local = e.route.empty() && !orderState.returning &&
                       (!stuck || (nearThreat && e.stall < t.stallTimeout));
    if (!local)
    {
        FollowEscapeRoute(zone, threats);
        if (!nearThreat || e.mode != EscapeMode::holdGround)
            return;
    }
    const auto world = GetLocation()->RouteWorldFor(RouteRadius(radius * 0.5f), RouteHeight(height));
    for (const EscapeStep &step : EscapeSteps(curPos, ay, zone.centre, threats, t))
    {
        glm::vec3 to = step.position;
        if (Walk(world, currentNode, curPos, to) < 0 || !world.free(to))
            continue;
        e.following = false;
        e.mode = EscapeMode::run;
        if (CmdGotoPoint(to.x, to.y, to.z, t.stepStopDistance, -1, false))
            return;
        break;
    }
    FollowEscapeRoute(zone, threats);
}

bool NPCharacter::WaySafe(const glm::vec3 &from, const glm::vec3 &to, std::span<const glm::vec3> threats, float level)
{
    using namespace storm::location;
    float y;
    const RoutePoint start{from, FindNodeIndex(from, &y)};
    const RoutePoint goal{to, FindNodeIndex(to, &y)};
    if (start.node < 0 || goal.node < 0)
        return false;
    const auto world = GetLocation()->RouteWorldFor(RouteRadius(radius * 0.5f), RouteHeight(height));
    const std::vector<RoutePoint> path = world.patchPath(start, goal);
    if (path.empty())
        return false;
    std::vector<glm::vec3> points;
    for (const RoutePoint &p : path)
        points.push_back(p.pos);
    return PathAvoidsThreats(from, points, threats, ThreatClearance(), level,
                             Tuning().escape.routeMaxSteps);
}

void NPCharacter::FollowEscapeRoute(const storm::location::OrderZone &zone, std::span<const glm::vec3> threats)
{
    using namespace storm::location;
    const EscapeTuning &t = Tuning().escape;
    EscapeState &e = escape;
    glm::vec3 waypoint = zone.centre;
    bool direct = e.route.empty() && WaySafe(curPos, zone.centre, threats, zone.height);
    if (!direct && !NextGuardedWaypoint(zone.centre, threats, waypoint))
    {
        orderLabel = "no safe route: defend and retry";
        e.mode = EscapeMode::holdGround;
        CmdStay();
        return;
    }
    direct = direct || e.route.empty();
    e.following = true;
    e.mode = EscapeMode::run;
    const float repath = direct ? Tuning().tactical.repathDistanceSquared : 1e-6f;
    if (command.cmd == aicmd_gotopoint && e.stall < t.stallTimeout &&
        storm::math::lengthSquared(command.pnt - waypoint) <= repath)
        return;
    if (!CmdGotoPoint(waypoint.x, waypoint.y, waypoint.z, direct ? t.routeStopDistance : t.stepStopDistance, -1,
                      direct))
    {
        orderLabel = "pathfinding: command failed, defend";
        e.mode = EscapeMode::holdGround;
        CmdStay();
    }
    e.stall = 0.0f;
}

bool NPCharacter::NextGuardedWaypoint(const glm::vec3 &goal, std::span<const glm::vec3> threats, glm::vec3 &waypoint)
{
    using namespace storm::location;
    const EscapeTuning &t = Tuning().escape;
    EscapeState &e = escape;
    const float clearance = ThreatClearance();
    const auto legSafe = [&](const glm::vec3 &a, const glm::vec3 &b) {
        const std::array<glm::vec3, 1> leg = {b};
        return PathAvoidsThreats(a, leg, threats, clearance, height, 1);
    };
    if (storm::math::lengthSquared(goal - e.routeGoal) > Tuning().tactical.repathDistanceSquared)
    {
        e.route.clear();
        e.untilRoute = 0.0f;
    }
    while (e.routeNext < e.route.size() && glm::length(e.route[e.routeNext] - curPos) <= t.stepStopDistance)
        ++e.routeNext;
    if (!e.route.empty() && e.routeNext == e.route.size())
    {
        e.route.clear();
        waypoint = goal;
        return true;
    }
    if (e.untilRoute > 0.0f)
    {
        if (e.route.empty())
            return false;
        waypoint = e.route[e.routeNext];
        return true;
    }
    e.untilRoute = t.planInterval;
    if (!e.route.empty() && !legSafe(curPos, e.route[e.routeNext]))
        e.route.clear();
    if (e.route.empty())
    {
        float y;
        const auto world = GetLocation()->RouteWorldFor(RouteRadius(radius * 0.5f), RouteHeight(height));
        const std::vector<RoutePoint> path =
            GuardedRoute(world, {curPos, currentNode}, {goal, FindNodeIndex(goal, &y)}, t.stepDistance,
                         Tuning().tactical.routeSearchNodes, legSafe);
        if (path.empty())
            return false;
        for (const RoutePoint &p : path)
            e.route.push_back(p.pos);
        e.routeNext = 0;
        e.routeGoal = goal;
    }
    waypoint = e.route[e.routeNext];
    return true;
}

// Caribbean Legend's dodge prober: of the dodges the character may play now, the one landing nearest the way back,
// on the patch with room to its sides, no one on its line, and from where the way back passes no threat.
bool NPCharacter::EscapeDodge(const storm::location::OrderZone &zone, std::span<const glm::vec3> threats)
{
    using namespace storm::location;
    const EscapeTuning &t = Tuning().escape;
    escape.dodgeCooldown = t.dodgeCooldown;
    const std::array<bool, 3> available = {isRecoilEnable && recoil.name && recoilWait <= 0.0f,
                                           strafe_l.name && strafeWait <= 0.0f, strafe_r.name && strafeWait <= 0.0f};
    const glm::vec3 towards = escape.routeNext < escape.route.size() ? escape.route[escape.routeNext] : zone.centre;
    auto *const location = GetLocation();
    const auto world = location->RouteWorldFor(RouteRadius(radius * 0.5f), RouteHeight(height));
    const auto onPatch = [&](const glm::vec3 &p) {
        glm::vec3 to = p;
        return world.trace(currentNode, curPos, to) >= 0;
    };
    const auto passes = [&](const glm::vec3 &landing) {
        for (const auto &ex : location->supervisor.character)
        {
            const Character *c = ex.c;
            glm::vec3 at;
            c->GetPosition(at);
            if (c == this || c->IsDead() || c->IsInInteractionSession() || std::fabs(at.y - curPos.y) > zone.height)
                continue;
            if (SegmentDistanceSquared(at, curPos, landing) < t.dodgeClearance * t.dodgeClearance)
                return false;
        }
        const glm::vec3 dir = landing - curPos;
        const glm::vec3 side = glm::vec3(dir.z, 0.0f, -dir.x) * (t.dodgePatchWidth * 0.5f / t.dodgeProbeDistance);
        if (!onPatch(landing) || !(onPatch(landing + side) || onPatch(landing - side)))
            return false;
        return WaySafe(landing, towards, threats, zone.height);
    };
    const DodgeChoice choice = ChooseDodge(curPos, ay, available, towards, t.dodgeProbeDistance, passes);
    if (choice.dodge == storm::location::Dodge::none)
        return false;
    Dodge(choice.dodge);
    return Dodging();
}

// Combat mission execution
void NPCharacter::UpdateFightCharacter(float dltTime)
{

    SetFightMode(true);
    // goal
    auto *c = static_cast<NPCharacter *>(core.GetEntityPointer(task.target));
    if (!c || c->deadName != nullptr || c->liveValue < 0 || c == this)
    {
        const NPCTask tsk = task.task;
        task.task = npct_none;
        CmdStay();
        FailureCommand(tsk);
        return;
    }
    // Deciding what to do
    fightTick -= dltTime;
    if (fightTick <= 0.0f)
    {
        fightTick = Tuning().fight.decisionInterval;
        FightTick();
    }
    // check the distance to the target
    const float dst = storm::math::lengthSquared(c->curPos - curPos);
    // Switching to combat mode
    if (dst > Tuning().fight.runDist * Tuning().fight.runDist)
    {
        SetRunMode(true);
    }
    else if (dst < kFightWalkDistance * kFightWalkDistance)
    {
        SetRunMode(false);
    }
    UpdateSprint(dst);
    if (task.isFollowInit == 0)
    {
        task.isFollowInit = 1;
        if (dst < Tuning().movement.stopDistNpc * Tuning().movement.stopDistNpc)
            EndGotoCommand();
    }
    // Navigation
    bool isProcessWait = false;

    bool bCurrentActionIsFire = false;
    if (fgtCurType == fgt_none && priorityAction.name && shot.name)
    {
        if (storm::iEquals(priorityAction.name, shot.name))
        {
            bCurrentActionIsFire = true;
        }
    }

    const bool bGunLoaded = IsGunLoad();

    if (fgtSetType == fgt_fire || fMusketerFireTime > 0.0f)
        bCurrentActionIsFire = true;

    bool bTryFire = true;
    if (bMusketer && /*fMusketerTime <= 0.0f &&*/ fMusketerDistance > 0.0f && !bCurrentActionIsFire && !bGunLoaded)
    {
        if (sqrt(dst) < fMusketerDistance * 0.6f)
        {
            bTryFire = false;
            SetEscapeTask(c);
        }
        // else
    }

    // Once every 6 seconds, check if we can shoot, if not, then move in a circle from the target
    if (bMusketer && bTryFire && fMusketerCheckFireTime <= 0.0f)
    {
        float kdst;
        const bool bVisTarget = VisibleTest(c);
        Character *target = FindGunTarget(kdst, true);
        fMusketerCheckFireTime = 6.0f;

        // if the main target is not visible and there are no other visible targets, then try to bypass
        if (!bVisTarget && !target)
        {
            bTryFire = false;

            task.task = npct_runtopoint;
            lastSetTask = npct_runtopoint;
            task.isCheckBusy = 1;
            memset(&task.target, 0, sizeof(task.target));

            glm::vec3 vOurPos, vPos;
            c->GetPosition(vPos);
            GetPosition(vOurPos);

            const float fCurDist = sqrtf(storm::math::lengthSquared(vOurPos - vPos));
            const glm::vec3 vDir = storm::math::normalizeOrZero(vOurPos - vPos);

            SetFightMode(false);
            SetRunMode(true);
            for (int32_t i = 1; i < 9; i++)
            {
                glm::mat4 mRot;
                mRot = storm::math::rotationY(static_cast<float>(i / 9.0f) * PIm2);
                glm::vec3 vDir1 = storm::math::transformPoint(mRot, vDir);

                task.to = vPos + vDir1 * fCurDist;
                if (CmdGotoPoint(task.to.x, task.to.y, task.to.z, RunStopDistance()))
                    break;
            }
        }
    }

    {
        if (command.cmd != aicmd_gotopoint && !bCurrentActionIsFire)
        {
            const float fDist = (bMusketer && !bMusketerNoMove) ? fMusketerDistance * 0.9f : Tuning().fight.goDist;
            const float fDistTo = (bMusketer && !bMusketerNoMove) ? fMusketerDistance * 0.7f : Tuning().fight.goDist;
            if (dst > fDist * fDist)
            {
                // must come closer
                CmdGotoPoint(c->curPos.x, c->curPos.y, c->curPos.z, fDistTo, c->currentNode, false);
                core.Event("Location_CharacterFightGo", "si", GetTaskName(npct_followcharacter), GetId());
            } // else{
            // at war
        } // else
        // specify the location of the target
        // check the possibility of a shot

        double dx = c->curPos.x - curPos.x;
        double dz = c->curPos.z - curPos.z;
        double l = dx * dx + dz * dz;

        // trying to run away
        bool bFired = false;
        if (bTryFire && wantToFire && isFireEnable)
        {
            if (dst < Tuning().fight.fireDist * Tuning().fight.fireDist &&
                (dst > Tuning().fight.goDist * Tuning().fight.goDist || fightLevel > Tuning().fight.closeFireSkill ||
                 musketerByCommand))
            {
                if (IsGunLoad())
                {
                    if (l > 0.3)
                    {
                        l = 1.0 / sqrt(l);
                        dx *= l;
                        dz *= l;
                        auto ang = static_cast<float>(acos(dz));
                        if (dx < 0)
                            ang = -ang;
                        if (dx * sinf(ay) + dz * cosf(ay) > Tuning().fight.fireForwardAlignment)
                        {
                            // Determine the current goal
                            const float _ay = ay;
                            ay = ang;
                            float kdst;
                            Character *target = FindGunTarget(kdst, CheckShotOnlyEnemyTest(), true);
                            ay = _ay;
                            if (target)
                            {
                                Turn(ang);
                                Fire();
                                bFired = true;
                                fMusketerFireTime = Tuning().fight.fireCooldown;
                            }
                        }
                    }
                }
            }
        }

        if (!bFired && dst <= Tuning().fight.goDist * Tuning().fight.goDist)
        {
            if (fgtCurType == fgt_none && priorityAction.name && shot.name)
                ;
            else
                DoFightAction(dltTime, c);
        }

        if (bMusketer && command.cmd == aicmd_stay)
        {
            Turn(c->curPos.x - curPos.x, c->curPos.z - curPos.z);
        }
    }
    SetExCharacter(c);
    if (fgtCurType == fgt_none && priorityAction.name && shot.name)
    {
        if (storm::iEquals(priorityAction.name, shot.name))
        {
            float kdst;
            auto target = static_cast<NPCharacter *>(FindGunTarget(kdst, true));
            if (target)
            {
                if (target != c)
                {
                    const float tdx = curPos.x - target->curPos.x;
                    const float tdz = curPos.z - target->curPos.z;
                    const float edx = curPos.x - c->curPos.x;
                    const float edz = curPos.z - c->curPos.z;
                    if (edz * tdx + edx * tdz < 0.0f)
                    {
                        Turn(ay - 0.1f);
                    }
                    else
                    {
                        Turn(ay + 0.1f);
                    }
                }
                else
                {
                    Turn(c->curPos.x - curPos.x, c->curPos.z - curPos.z);
                }
            }
            else
            {
                Turn(c->curPos.x - curPos.x, c->curPos.z - curPos.z);
            }
        }
    }
}

// Fight AI

// Combat behavior
void NPCharacter::DoFightAction(float dltTime, NPCharacter *enemy)
{
    // Analyzing the change in enemy actions
    if (enemy->fgtCurType != enemyFgtType)
    {
        enemyFgtType = enemy->fgtCurType;
        isFgtChanged = true;
    }
    UpdateAttackCancel(dltTime, enemy);
    // look at the current action
    if (blockTime > 0.0f)
    {
        Block();
        blockTime -= dltTime;
        return;
    }
    switch (fgtCurType)
    {
    case fgt_none:
        // free
        DoFightActionAnalysisNone(dltTime, enemy);
        break;
    }
    // Simulating slow turns
    Turn(enemy->curPos.x - curPos.x, enemy->curPos.z - curPos.z);
    isFgtChanged = false;
}

void NPCharacter::UpdateAttackCancel(float dltTime, NPCharacter *enemy)
{
    const auto isAttack = [](FightAction a) { return a >= fgt_attack_fast && a <= fgt_attack_feintc; };
    const bool hasTarget = enemy && !enemy->deadName && enemy->liveValue >= 0;
    const FightAction targetState = hasTarget ? enemy->fgtCurType : fgt_none;
    const storm::location::CancelInput input{
        isAttack(fgtCurType),
        attackHitDone,
        hasTarget,
        hasTarget ? sqrtf(storm::math::lengthSquared(enemy->curPos - curPos)) : 0.0f,
        targetState == fgt_parry,
        (targetState >= fgt_hit_attack && targetState <= fgt_hit_fire) || targetState == fgt_blockbreak};
    const auto action = attackCancel.Update(
        dltTime, input, cancelParams, GetLocation()->GetNpcTuning(), [] { return rand() * (1.0f / (RAND_MAX + 1.0f)); },
        [this](int32_t count) {
            int32_t answer = 0;
            if (VDATA *vd = core.Event("NPC_Event_GetCancelFast", "il", GetId(), count))
                vd->Get(answer);
            return answer;
        });
    if (action == storm::location::CancelAction::None)
        return;
    const bool fast = action == storm::location::CancelAction::CancelFast;
    core.Event("NPC_Event_DoCancelAttack", "is", GetId(), fast ? "fast" : "");
    StopFightAnimation();
    if (fast)
        Attack(enemy, fgt_attack_fast);
    else
        blockTime = GetLocation()->GetNpcTuning().cancel.blockDuration;
}

// Combat behavior - idle
void NPCharacter::DoFightActionAnalysisNone(float dltTime, NPCharacter *enemy)
{
    if (!enemy)
        return;
    // look at our desires
    const bool wishAttact = wantToAttack;
    const bool wishDefence = wantToDefence;
    // If we don't want anything, save resources and do nothing else
    if (!(wishAttact | wishDefence))
        return;
    // get the target selection mode for the attack
    int32_t isAdaptive = true;
    VDATA *vd = core.Event("NPC_Event_AdaptiveTargetSelect", "i", GetId());
    if (vd)
        vd->Get(isAdaptive);
    // Correcting taking into account the presence of groups
    auto chrGroup = static_cast<CharactersGroups *>(core.GetEntityPointer(charactersGroups));
    if (!chrGroup)
        isAdaptive = false;
    // If we want to hit and the mode is not adaptive, then just hit
    if (wishAttact && !isAdaptive)
    {
        DoFightAttack(enemy, 1, false);
        return;
    }
    // collect everyone around
    auto *const location = GetLocation();
    const int32_t grpIndex = chrGroup->FindGroupIndex(group);
    int32_t isDodgeEnabled = 0;
    vd = core.Event("NPC_IsDodgeEnabled");
    if (vd)
    {
        vd->Get(isDodgeEnabled);
    }
    if (isDodgeEnabled)
    {
        bool isEnemyFire = false;
        auto fndChr = location->supervisor.FindCharacters(this, 25.0f, 60.0f, 0.4f, 30.0f, false);
        if (!fndChr.empty())
        {
            for (size_t i = 0; i < fndChr.size(); i++)
            {
                Supervisor::FindCharacter &fc = fndChr[i];
                auto chr = static_cast<NPCharacter *>(fc.c);
                if (chr->liveValue < 0 || chr->deadName || fc.d2 <= 0.0f || chr == this)
                    continue;
                const int32_t grp = chrGroup->FindGroupIndex(chr->group);
                if (grpIndex < 0 || grp < 0 ||
                    chrGroup->FindRelation(grpIndex, grp).curState != CharactersGroups::rs_enemy)
                    continue;
                if (chr->isFireState)
                {
                    auto checkChr = location->supervisor.FindCharacters(chr, 25.0f, 15.0f, 0.4f, 30.0f, false);
                    for (size_t j = 0; j < checkChr.size(); j++)
                    {
                        Supervisor::FindCharacter &fch = checkChr[j];
                        auto chrAim = static_cast<NPCharacter *>(fch.c);
                        if (chrAim == this)
                        {
                            isEnemyFire = true;
                            break;
                        }
                    }
                }
            }
        }
        if (isEnemyFire)
        {
            int32_t isDodge = 0;
            vd = core.Event("NPC_IsDodge", "i", GetId());
            if (vd)
                vd->Get(isDodge);
            if (isDodge)
            {
                switch (rand() % 3)
                {
                case 0:
                    Recoil();
                    break;
                case 1:
                    StrafeLeft();
                    break;
                case 2:
                    StrafeRight();
                    break;
                }
                return;
            }
        }
    }
    auto fndCharacter = location->supervisor.FindCharacters(this, CHARACTER_ATTACK_DIST, 0.0f, 0.01f, 0.0f, false);
    if (fndCharacter.empty())
        return;
    // Enemy table
    auto enemies = std::vector<EnemyState>();
    // Our direction
    const glm::vec3 dir(sinf(ay), 0.0f, cosf(ay));
    // Calculating enemies
    bool isFreeBack = isRecoilEnable;
    const storm::location::NpcTuning &tuning = Tuning();
    const float backAng = -std::cos(tuning.defence.recoilRearHalfAngle * (std::numbers::pi_v<float> / 180.0f));
    for (size_t i = 0; i < fndCharacter.size(); i++)
    {
        Supervisor::FindCharacter &fc = fndCharacter[i];
        auto chr = static_cast<NPCharacter *>(fc.c);
        if (chr->liveValue < 0 || chr->deadName || fc.d2 <= 0.0f || chr == this)
            continue;
        fc.d2 = sqrtf(fc.d2);
        if (isFreeBack)
        {
            const float cs = dir.x * fc.dx + dir.z * fc.dz;
            if (cs < 0.0f)
            {
                if (-cs >= backAng * fc.d2)
                {
                    isFreeBack = false;
                }
            }
        }
        // Belligerent group
        const int32_t grp = chrGroup->FindGroupIndex(chr->group);
        if (grp < 0 || grpIndex < 0)
            return;
        // The attitude of his group to our
        if (chrGroup->FindRelation(grpIndex, grp).curState != CharactersGroups::rs_enemy)
            continue;
        // This is the enemy
        auto &found_enemy = enemies.emplace_back();
        found_enemy.chr = chr;
        // Where the enemy is looking and location relative to us
        if (fc.d2 > 0.0f)
        {
            found_enemy.look = -(sinf(chr->ay) * fc.dx + cosf(chr->ay) * fc.dz) / fc.d2;
            found_enemy.dir = (dir.x * fc.dx + dir.z * fc.dz) / fc.d2;
        }
        else
        {
            found_enemy.look = 0.0f;
            found_enemy.dir = 0.0f;
        }
        // If necessary, analyze the goal
        if (wishAttact)
        {
            float hp = 1.0f;
            vd = core.Event("NpcEvtHP", "i", chr->GetId());
            if (vd)
                vd->Get(hp);
            if (hp < 0.0f)
                hp = 0.0f;
            if (hp > 1.0f)
                hp = 1.0f;
            float energy = 1.0f;
            if (!tuning.fromGame)
            {
                vd = core.Event("NpcEvtEgy", "i", chr->GetId());
                if (vd)
                    vd->Get(energy);
            }
            found_enemy.state = storm::location::TargetScore(hp, energy, found_enemy.dir, tuning);
        }
    }
    // If there is no one malicious, do nothing
    if (enemies.empty())
        return;
    // If attack, then choose a suitable target for the attack.
    if (wishAttact)
    {
        float kSel;
        int32_t counter = 0;
        const float dangerAng = storm::location::DangerCos(tuning.fight);
        Character *enemy = nullptr;
        for (size_t i = 0; i < enemies.size(); i++)
        {
            EnemyState &es = enemies[i];
            const float k = es.state;
            if (enemy)
            {
                if (kSel < k)
                {
                    kSel = k;
                    enemy = es.chr;
                }
            }
            else
            {
                kSel = k;
                enemy = es.chr;
            }
            if (es.look > dangerAng)
                counter++;
        }
        DoFightAttack(enemy, counter, wishDefence);
        return;
    }
    if (!wishDefence)
        return;
    // decide whether need to defend ourselves
    bool isBreakAttack = false;
    int32_t attacked = 0;
    static const float attackAng = cosf(0.5f * CHARACTER_ATTACK_ANG * (3.1415926535f / 180.0f));
    for (size_t i = 0; i < enemies.size(); i++)
    {
        if (enemies[i].look >= attackAng)
        {
            auto chr = static_cast<NPCharacter *>(enemies[i].chr);
            if (chr->fgtCurType >= fgt_attack_fast && chr->fgtCurType <= fgt_attack_feintc)
            {
                if (chr->fgtCurType == fgt_attack_break)
                    isBreakAttack = true;
                attacked++;
            }
        }
    }
    // Room behind for a step back
    glm::vec3 p = curPos;
    if (location->GetPtcData().Move(currentNode, curPos - dir * tuning.defence.recoilProbeDistance, p) >= 0)
    {
        p -= curPos;
        p.y = 0.0f;
        if (!storm::location::RecoilClear(glm::length(p), tuning.defence))
        {
            isFreeBack = false;
        }
    }
    // If there are no attackers, then bounce or evaluate our stupidity to make a block
    if (!attacked)
    {
        return;
    }
    // estimate the probability that we will miss the hit
    if (!wantToDefence)
    {
        return;
    }
    // If the blow is piercing
    if (isBreakAttack)
    {
        // Probability of recognizing a penetrating attack
        if (PrTest(storm::location::BreakRecognitionChance(fightLevel, tuning.defence)))
        {
            if (!isFreeBack)
            {
                DoFightBlock(true);
            }
            else
            {
                // There is a choice - parry or bounce
                if (PrTest(storm::location::BreakRecoilChance(enemies.size(), fightLevel, tuning.defence)))
                {
                    Recoil();
                }
                else
                {
                    DoFightBlock(true);
                }
            }
            return;
        }
    }
    // Deciding how to protect yourself
    if (isFreeBack)
    {
        if (PrTest(storm::location::RecoilChance(attacked, fightLevel, tuning.defence)))
        {
            Recoil();
            return;
        }
    }
    DoFightBlock();
}

// Combat behavior - attack
void NPCharacter::DoFightAttack(Character *enemy, int32_t enemyCounter, bool wishDefence)
{
    wantToAttack = false;
    // enemy - whom to beat
    // enemyCounter - number of active enemies
    // wishDefence - at the time of the attack there was a desire to defend
    struct AttackAction
    {
        float prb;
        FightAction action;
    };
    AttackAction attack[5];
    int32_t count = 0;
    if (attackPrbFast > 0.0f)
    {
        attack[count].prb = attackPrbFast;
        attack[count].action = fgt_attack_fast;
        count++;
    }
    if (attackPrbForce > 0.0f)
    {
        attack[count].prb = attackPrbForce;
        attack[count].action = fgt_attack_force;
        count++;
    }
    if (attackPrbRound > 0.0f)
    {
        if (storm::location::RoundAttackAllowed(enemyCounter, wishDefence, Tuning().fight))
        {
            attack[count].prb = attackPrbRound;
            attack[count].action = fgt_attack_round;
            count++;
        }
    }
    if (attackPrbBreak > 0.0f)
    {
        attack[count].prb = attackPrbBreak;
        attack[count].action = fgt_attack_break;
        count++;
    }
    if (attackPrbFeint > 0.0f)
    {
        attack[count].prb = attackPrbFeint;
        attack[count].action = fgt_attack_feint;
        count++;
    }
    float max = 0.0f;
    for (int32_t i = 0; i < count; i++)
    {
        max += attack[i].prb;
    }
    if (count == 0 || max <= 0.0f)
        return;
    const float r = rand() * (max / RAND_MAX);
    float p = 0.0f;
    int32_t i;
    for (i = 0; i < count; i++)
    {
        p += attack[i].prb;
        if (r <= p)
            break;
    }
    if (i >= count)
        i = 0;
    Attack(enemy, attack[i].action);
}

// Combat behavior - block, parry
void NPCharacter::DoFightBlock(bool needParry)
{
    wantToDefence = false;
    const float sum = defencePrbBlock + defencePrbParry;
    if (sum <= 0.0f)
        return;
    const float parryEnergy = GetActEnergy("parry");
    const float used = GetEnergy() - parryEnergy;
    const auto [minTime, maxTime] = storm::location::BlockTimeRange(fightLevel, Tuning().defence);
    blockTime = minTime + rand() * (1.0f / RAND_MAX) * (maxTime - minTime);
    if (used < 0.0f)
    {
        Block();
        return;
    }
    if (needParry)
    {
        Parry();
        return;
    }
    const float noParryThreshold = (fightLevel * 0.3f + rand() * (0.3f / RAND_MAX));
    if (used < noParryThreshold)
    {
        Block();
        return;
    }
    if (rand() * sum * (1.0f / RAND_MAX) <= defencePrbBlock)
    {
        Block();
    }
    else
    {
        Parry();
    }
}

// Get energy
float NPCharacter::GetEnergy() const
{
    float energy = 1.0f;
    VDATA *vd = core.Event("NpcEvtEgy", "i", GetId());
    if (vd)
        vd->Get(energy);
    if (energy < 0.0f)
        energy = 0.0f;
    if (energy > 1.0f)
        energy = 1.0f;
    return energy;
}

// Get energy for action
float NPCharacter::GetActEnergy(const char *act) const
{
    return storm::location::fightRules().ActionEnergy([this, act](const char *event) -> std::optional<float> {
        float energy;
        if (VDATA *vd = core.Event(event, "is", GetId(), act); vd && vd->Get(energy))
            return energy;
        return std::nullopt;
    });
}

void NPCharacter::HitChild(bool isInBlock)
{
    if (isInBlock)
    {
        blockTime -= fightLevel * 0.01f;
    }
}

// Cannot further execute the command
void NPCharacter::FailureCommand()
{
    FailureCommand(task.task);
}

// The character arrived at the point
void NPCharacter::EndGotoCommand()
{
    switch (task.task)
    {
    case npct_gotopoint:
        task.task = npct_none;
        CmdStay();
        SetRunMode(false);
        core.Event("Location_CharacterEndTask", "si", GetTaskName(npct_gotopoint), GetId());
        return;
    case npct_runtopoint:
    case npct_runtoarea:
    case npct_gotoarea: {
        const NPCTask tsk = task.task;
        task.task = npct_none;
        CmdStay();
        SetRunMode(false);
        core.Event("Location_CharacterEndTask", "si", GetTaskName(tsk), GetId());
        return;
    }
    case npct_followcharacter:
        CmdStay();
        core.Event("Location_CharacterFollowStay", "si", GetTaskName(npct_followcharacter), GetId());
        return;
    case npct_fight:
        CmdStay();
        core.Event("Location_CharacterFightStay", "si", GetTaskName(npct_followcharacter), GetId());
    }
}

// The character moved away from the point to the required radius
void NPCharacter::EndEscapeCommand()
{
    task.task = npct_stay;
    SetRunMode(false);
    CmdStay();
    core.Event("Location_CharacterEndTask", "si", GetTaskName(npct_escape), GetId());
}

// colliding with a character too often
void NPCharacter::CollisionThreshold()
{
    core.Event("Location_CharacterColThreshold", "si", GetTaskName(task.task), GetId());
}

// Save task on stack
bool NPCharacter::PushTask()
{
    if (stackPointer >= sizeof(taskstack) / sizeof(Task))
        return false;
    task.isRun = IsRun();
    task.isFight = IsFight();
    taskstack[stackPointer++] = task;
    return true;
}

// Retrieve a task from the stack
bool NPCharacter::PopTask()
{
    if (stackPointer <= 0)
        return false;
    task = taskstack[--stackPointer];
    switch (task.task)
    {
    case npct_none:
        return CmdNone();
    case npct_stay:
        return CmdStay();
    case npct_gotopoint:
        SetRunMode(false);
        return CmdGotoPoint(task.to.x, task.to.y, task.to.z, task.stopRadius, -1, task.isCheckBusy);
    case npct_runtopoint:
        SetRunMode(true);
        return CmdGotoPoint(task.to.x, task.to.y, task.to.z, Tuning().movement.stopGotoDist, -1, task.isCheckBusy);
    case npct_runtoarea:
    case npct_gotoarea:
        task.isAreaPending = 1;
        return CmdStay();
    case npct_followcharacter:
        return InitFollowChartacter(task.target);
    case npct_fight:
        return InitFightChartacter(task.target);
        break;
    case npct_escape:
        break;
    case npct_dead:
        CmdStay();
        Dead();
        break;
    }
    SetRunMode(task.isRun != 0);
    SetFightMode(task.isFight != 0);
    return true;
}

// Cannot further execute the command
void NPCharacter::FailureCommand(NPCTask task) const
{
    core.Event("Location_CharacterTaskFailure", "si", GetTaskName(task), GetId());
}

// Get task type by name
NPCharacter::NPCTask NPCharacter::GetTaskID(const char *taskName)
{
    if (!taskName || !taskName[0])
        return npct_unknow;
    for (int32_t i = 0; i < npct_max; i++)
    {
        const char *task = GetTaskName(static_cast<NPCTask>(i));
        if (storm::iEquals(task, taskName))
            return static_cast<NPCTask>(i);
    }
    return npct_unknow;
}

// Get task name by type
const char *NPCharacter::GetTaskName(NPCTask t)
{
    switch (t)
    {
    case npct_none: // No task, the character is controlled from the outside
        return "None";
    case npct_stay: // Stand still
        return "Stay";
    case npct_gotopoint: // Go to the point
        return "Goto point";
    case npct_runtopoint: // Run to the point
        return "Runto point";
    case npct_followcharacter: // Follow the character
        return "Follow character";
    case npct_fight: // Fight another character
        return "Fight";
    case npct_escape: // Leave the character
        return "Escape";
    case npct_dead: // Death of a character
        return "Dead";
    case npct_runtoarea:
        return "Runto area";
    case npct_gotoarea:
        return "Goto area";
    }
    return "Unknow task";
}

// Making decisions
void NPCharacter::FightTick()
{
    wantToFire = PrTest(fireCur);
    wantToAttack = PrTest(attackCur);
    wantToDefence = PrTest(defenceCur);
}
