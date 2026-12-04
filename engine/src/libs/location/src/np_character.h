//    Spirenkov Maxim, 2001
//
//    NPCaracter

#pragma once

#include "ai_character.h"
#include "entity.h"
#include "core.h"
#include "fight_rules.hpp"
#include "npc_tactics.hpp"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

class NPCharacter : public AICharacter
{
  protected:
    enum NPCTask
    {
        npct_unknow = 0,
        npct_none,
        // No task, the character is controlled from the outside
        npct_stay,
        // Stand still
        npct_gotopoint,
        // Go to the point
        npct_runtopoint,
        // Run to the point
        npct_followcharacter,
        // Follow the character
        npct_fight,
        // Fight another character
        npct_escape,
        // Leave the character
        npct_dead,
        // Death of a character
        npct_runtoarea,
        // Run to anywhere inside an area
        npct_gotoarea,
        // Walk to anywhere inside an area
        npct_max
    };

    struct Task
    {
        NPCTask task;
        glm::vec3 to;
        entid_t target;
        float stopRadius; // goto and run-to point
        float areaRadius; // area tasks

        union {
            uint32_t flags;

            struct
            {
                uint32_t isRun : 1;
                uint32_t isFight : 1;
                uint32_t isFollowInit : 1;
                uint32_t isAreaPending : 1; // the area move starts once out of fight mode and of any interaction session
                uint32_t isCheckBusy : 1;   // a goto waits while its point is taken
            };
        };
    };

    struct EnemyState
    {
        NPCharacter *chr; // Pointer to the enemy
        float look;       // Enemy direction towards us (cos)
        float dir;        // The location of the enemy relative to us (cos)
        float state;      // Enemy Condition Coefficient
    };

  public:
    NPCharacter();
    ~NPCharacter() override;

    bool PostInit() override;

    uint64_t ChlProcessMessage(int32_t messageID, MESSAGE &message) override;
    void Move(float dltTime) override;
    void Update(float dltTime) override;
    void Reset() override;

  public:
    // Get attacking character
    Character *GetAttackedCharacter() const;

    // Tasks

    // Set a new task
    bool SetNewTask(NPCTask tsk, MESSAGE &message);
    static bool ReadBusyPositionCheck(MESSAGE &message);
    bool SetAreaTask(NPCTask tsk, MESSAGE &message);
    // The fight parameters asked of the scripts
    void ReadFightParams();
    // The cancel of an attack that will not land, when the scripts enable it
    void UpdateAttackCancel(float dltTime, NPCharacter *enemy);

    bool InitFollowChartacter(entid_t eid);
    bool InitFightChartacter(entid_t eid);

    // Executing tasks
  protected:
    // The NPC AI values of the location's game
    const storm::location::NpcTuning &Tuning();
    // Where a run to a point stops
    float RunStopDistance();
    // Completing the task of following a character
    void UpdateFollowCharacter(float dltTime);
    // Execution of the escape task
    void UpdateEscapeCharacter(float dltTime);
    // Sprint or run toward a goal this far away (squared)
    void UpdateSprint(float distanceSquared);
    // Starting the move of an area task
    void UpdateAreaTask();
    // Completing the task of fighting a character
    void UpdateFightCharacter(float dltTime);
    // The officer order the scripts name in chr_ai.tmpl.tacticalOrder; false when no order drove this frame's task
    bool UpdateOfficerOrder(float dltTime);
    // Whether this character's fight is aimed at `chr`
    bool FightsAt(const Character *chr) const;

    // The fight
    // Combat behavior
    void DoFightAction(float dltTime, NPCharacter *enemy);
    // Combat behavior - idle
    void DoFightActionAnalysisNone(float dltTime, NPCharacter *enemy);
    // Combat behavior - attack
    void DoFightAttack(Character *enemy, int32_t enemyCounter, bool wishDefence);
    // Combat behavior - block, parry
    void DoFightBlock(bool needParry = false);

    // Get energy
    float GetEnergy() const;
    // Get energy for action
    float GetActEnergy(const char *act) const;

    // Cannot further execute the command
    void FailureCommand() override;
    // The character arrived at the point
    void EndGotoCommand() override;
    // The character moved away from the point to the required radius
    void EndEscapeCommand() override;
    // colliding with a character too often
    void CollisionThreshold() override;

    void HitChild(bool isInBlock) override;

    // Save task on stack
    bool PushTask();
    // Retrieve a task from the stack
    bool PopTask();

  private:
    // Cannot further execute the command
    void FailureCommand(NPCTask task) const;
    // Making decisions
    void FightTick();
    // Get task type by name
    static NPCTask GetTaskID(const char *taskName);
    // Get task name by type
    static const char *GetTaskName(NPCTask t);
    // Check event
    static bool PrTest(float probability, float &testTime);
    static bool PrTest(float probability);

  protected:
    Task task;           // The task to be performed
    NPCTask lastSetTask; // Last task set

  private:
    Task taskstack[16]; // Task stack
    int32_t stackPointer;  // Stack pointer

    // Groups object
    entid_t charactersGroups;

    // Fight system
    float fightLevel; // Behavior level in combat 0..1

    // Attacks
    float attackCur;      // The rate of increase in the probability of attack, in parrots
    float attackPrbFast;  // fgt_attack_fast probability
    float attackPrbForce; // fgt_attack_force probability
    float attackPrbRound; // fgt_attack_round probability
    float attackPrbBreak; // fgt_attack_break probability
    float attackPrbFeint; // fgt_attack_feint probability

    // Defence
    float defenceCur;      // Rate of rise of block probability, in parrots
    float blockTime;       // Block time
    float defencePrbBlock; // fgt_block probability
    float defencePrbParry; // fgt_parry probability
    bool isRecoilEnable;   // Is a rebound allowed?

    // Shooting
    float fireCur;     // The rate of rise of the probability of a shot, in parrots
    bool isFireEnable; // Is the shot allowed

    storm::location::NpcCancelParams cancelParams;
    storm::location::AttackCancel attackCancel;

    float fightTick;    // Time until the next decision tick
    bool wantToAttack;  // Desire to attack
    bool wantToDefence; // Desire to defend
    bool wantToFire;    // Desire to shoot

    // The current state of the enemy
    bool isFgtChanged;
    FightAction enemyFgtType;

    bool bMusketer; //~!~
    float fMusketerDistance;
    float fMusketerTime, fMusketerFireTime, fMusketerCheckFireTime;
    bool bMusketerNoMove; //~!~

    void SetEscapeTask(Character *c);

    // Officer orders
    storm::location::OrderState orderState;
    storm::location::TargetMemory orderTarget;
    float orderMoveRetry = 0.0f;
    std::string_view orderLabel; // the last decision, for the debug view; empty without an order
    // The escape of an ordered officer from the enemies aimed at it, and its exit probes
    storm::location::EscapeState escape;
    storm::location::ExitCheck exitCheck;
    entid_t escapeThreat{};
    float escapeNearest = 0.0f; // m to the nearest threat at the last scan
    std::vector<storm::location::Threat> GatherThreats(std::span<NPCharacter *const> enemies,
                                                       std::vector<NPCharacter *> &who) const;
    // The exit probes and the escape before the order's own move: what UpdateOfficerOrder answers when they handle
    // the frame.
    std::optional<bool> UpdateBreakAway(float dltTime, const storm::location::OrderSituation &situation,
                                        std::span<NPCharacter *const> enemies);
    std::optional<bool> UpdateEscape(float dltTime, const storm::location::OrderZone &zone,
                                     std::span<NPCharacter *const> enemies);
    void PlanEscape(const storm::location::OrderZone &zone, std::span<const glm::vec3> threats);
    void FollowEscapeRoute(const storm::location::OrderZone &zone, std::span<const glm::vec3> threats);
    bool NextGuardedWaypoint(const glm::vec3 &goal, std::span<const glm::vec3> threats, glm::vec3 &waypoint);
    bool WaySafe(const glm::vec3 &from, const glm::vec3 &to, std::span<const glm::vec3> threats, float level);
    bool EscapeDodge(const storm::location::OrderZone &zone, std::span<const glm::vec3> threats);
    std::optional<bool> CheckNoExit(float dltTime, const storm::location::OrderZone &zone,
                                    std::span<NPCharacter *const> enemies);
    // Fights `threat` where it stands (none: stands); answers whether the order handled the frame.
    bool HoldGround(NPCharacter *threat);
    void ResetEscape();
    bool Dodging() const;
    float ThreatClearance();
    // In fire range and first on the line of fire when turned to it
    bool MusketReaches(NPCharacter *c);
    // A musketeer officer's fight
    float musketRetreatWait = 0.0f;
    float musketPositionWait = 0.0f;
    std::optional<glm::vec3> firingPosition;
    bool atFiringPosition = false;
    std::optional<glm::vec3> musketGoal; // where its running move goes
    bool UpdateMusketeerOrder(float dltTime, const storm::location::OrderSituation &situation, NPCharacter *target,
                              std::span<NPCharacter *const> enemies);
    bool MusketeerMoveTo(const glm::vec3 &point, const storm::location::OrderZone &zone,
                         std::span<const glm::vec3> threats);
    void MusketeerHold(float dltTime, const storm::location::OrderZone &zone, std::span<NPCharacter *const> enemies,
                       bool unsafe);
    bool MusketMeleeStrike(NPCharacter *enemy, std::span<NPCharacter *const> enemies);
    // NPC sprint
    bool canSprint = false;         // its scripts set chr_ai.type.can_sprint
    float sprintEnergyCost = -1.0f; // NPC_Event_GetSprintEnergyCost; negative: none
};

// Get attacking character
inline Character *NPCharacter::GetAttackedCharacter() const
{
    if (task.task != npct_fight)
        return nullptr;
    return static_cast<Character *>(core.GetEntityPointer(task.target));
}

// Check event
inline bool NPCharacter::PrTest(float probability, float &testTime)
{
    if (testTime < 1.0f / 5.0f)
        return false;
    testTime = rand() * (0.02f / RAND_MAX);
    if (probability <= 0.0f)
        return false;
    const auto r = rand() * (1.0f / RAND_MAX);
    return r < probability;
}

// Check event
inline bool NPCharacter::PrTest(float probability)
{
    const auto r = rand() * (1.0f / RAND_MAX);
    return r < probability;
}
