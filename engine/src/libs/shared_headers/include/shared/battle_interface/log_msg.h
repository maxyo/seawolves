#define LOG_ADD_STRING 45020         // "s" (,adding string)
#define LOG_SET_ACTIVE_ACTION 45021  // "s" (,action name)
#define LOG_AND_ACTIONS_INIT 45022   // "l" (show active actions, show log strings)
#define LOG_LAUNCH_ACTIONS 45023     // ""
#define LOG_SET_CHARCTER_HP 45024    // "ff"
#define LOG_INIT_CHARCTER_HP 45025   // ""
#define LOG_AND_ACTIONS_CHANGE 45026 // "l"
#define LI_SET_VISIBLE 45027         // "l"
#define LI_CLEAR_STRINGS 45028       // ""
// "s..." for different messages "SetTimeScale", float fScale
#define LI_OTHER_MSG 45029
// The log's pictures (a game's ILogAndActions.PicInfo*, timespeed*, levelup* attributes); the numbers are the
// interface's own for other entities.
#define LOG_ADD_PIC 45030     // "sl" text, icon index
#define LOG_TIME_SPEED 45031  // "sl" text, shown
#define LOG_LEVEL_UP 45032    // "ss" text, rank
#define LOG_REFRESH_PIC 45033 // ""
