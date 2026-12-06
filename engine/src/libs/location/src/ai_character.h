//    Spirenkov Maxim aka Sp-Max Shaman, 2001
//
//    AICharacter

#pragma once

#include "character.h"
#include "npc_navigation.hpp"

#include <optional>

class AICharacter : public Character
{
  protected:
    enum AICommand
    {
        aicmd_unknow = 0,
        aicmd_none,
        // No command, the character is controlled from the outside
        aicmd_stay,
        // Stand still
        aicmd_gotopoint,
        // Go to the point
        aicmd_escape,
        // Move away from the point
        aicmd_direct,
        // Walk straight to the point (GoToDirect)
        aicmd_max
    };

    struct PathNode
    {
        glm::vec3 pos; // Point of arrival
        glm::vec3 nrm; // Path direction
        float dst;   // Distance to the plane
        int32_t node;   // Node to be reached
    };

    struct Command
    {
        AICommand cmd;     // Command
        glm::vec3 pnt;       // Point for the command
        int32_t node;         // Node to go to
        glm::vec3 tpnt;      // The point we are going at the moment
        int32_t tnode;        // The node we're on
        float radius;      // Radius to complete the task
        float areaRadius;  // > 0: the move ends anywhere inside this radius of pnt
        float waitTime;    // Waiting time (stand)
        AICharacter *exch; // don't collide with this character
        // Flags
        struct
        {
            uint32_t cnt : 8;    // Repetition counter
            uint32_t isWait : 1; // waiting
            uint32_t isBusy : 1; // Check if a point is busy
        };
    };

  public:
    AICharacter();
    virtual ~AICharacter();

  public:
    // Move the character to the desired position
    void Move(float dltTime) override;
    // Carry out additional calculations
    void Calculate(float dltTime) override;
    // Update character position
    void Update(float dltTime) override;
    // Mark the movement of the character
    void CharacterTeleport() override;

    // AICharacter
  public:
    // Nothing to do
    bool CmdNone();
    // To stand
    bool CmdStay();
    // Go to the point
    bool CmdGotoPoint(float x, float y, float z, float rad, int32_t node = -1, bool isCheckBusyPos = true,
                      float areaRadius = 0.0f);
    // Move away from the point
    bool CmdEscape(float x, float y, float z, float rad);
    bool GoToDirect(uint32_t token, const glm::vec3 &to, float radius) override;
    DirectStep DirectStepState(uint32_t token) const override;
    // Set the character we don't collide with
    void SetExCharacter(AICharacter *chr);

    // Cannot further execute the command
    virtual void FailureCommand(){};
    // The character arrived at the point
    virtual void EndGotoCommand(){};
    // The character moved away from the point to the required radius
    virtual void EndEscapeCommand(){};
    // if colliding with a character too often
    virtual void CollisionThreshold(){};

    static const char *GetCommandName(AICommand cmd);

    // private:
  protected:
    // Go to the point
    void CmdProcessGotoPoint(float dltTime);
    void CmdUpdateGotoPoint(float dltTime);
    // Move away from the point
    void CmdProcessEscape(float dltTime);
    void CmdUpdateEscape(float dltTime);

    // Find the node index for a given coordinate
    int32_t FindNodeIndex(const glm::vec3 &pos, float *hy = nullptr);
    // Find direction where to go (orientation on the terrain)
    bool FindDirectional();
    // An area move stands inside its area on a place the patch connects to the area's centre
    bool ReachedArea();
    // FindDirectional among the location's props: the route, else a free spot within the stop distance of the goal.
    bool FindRoute();
    // Find the pushing forces
    void CalcRepulsionForces();
    // A run-away cut short by a prop: the way to a free place beyond the escape radius; false when there is none.
    bool EscapeAroundProps(const glm::vec3 &away);
  protected:
    // Current command
    Command command;
    PathNode path[2];
    // Preferred speed factor
    float likeKSpd;
    float collisionValue;

    // Control forces
    glm::vec3 force;      // The power of pushing
    glm::vec3 goForce;    // Force determining the direction of movement
    glm::vec3 separation; // Pushback force
    glm::vec3 alignment;  // Force of directions alignment
    glm::vec3 around;     // Character Traversal Strength

    bool bMusketer;
    bool bMusketerNoMove;
    storm::location::Route route;
    struct
    {
        uint32_t token = 0; // the interaction session that asked it (0: never asked)
        DirectStep state = DirectStep::none;
        glm::vec3 to{};
        float radius = 0.0f;
    } direct_;
    void UpdateDirectStep();
    bool routePending = false; // the route is still being searched: stand
    // The goal itself has no room: the route leads to one of these spots near it, as close as the stop distance.
    bool toActionSpot = false;
    glm::vec3 actionGoal{};
    std::vector<storm::location::RoutePoint> actionSpots;
    size_t actionSpot = 0;
    // The run-away's place to go round the props, and how many places it has tried for it.
    std::optional<glm::vec3> escapePoint;
    int32_t escapeTries = 0;
};
