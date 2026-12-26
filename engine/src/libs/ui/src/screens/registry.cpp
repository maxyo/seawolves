// The C++ screens by id (the application's own: every game interface is a script screen) and the state consumers.
#include "screen.h"

#include "../hud/hud.h"

namespace storm::ui::screens
{

std::unique_ptr<StateConsumer> CreateDialogueConsumer();
std::unique_ptr<StateConsumer> CreateAppSettingsConsumer();
std::unique_ptr<StateConsumer> CreateRenderCapsConsumer();
std::unique_ptr<StateConsumer> CreateGameSettingsConsumer();
std::unique_ptr<StateConsumer> CreateGameOverConsumer();
std::unique_ptr<StateConsumer> CreateLoadFailureConsumer();
std::unique_ptr<StateConsumer> CreateSaveFailureConsumer();
std::unique_ptr<StateConsumer> CreateTitleIntentConsumer();
std::unique_ptr<Screen> CreateLauncherScreen();
std::unique_ptr<Screen> CreateDownloadsScreen();
std::unique_ptr<Screen> CreateAboutScreen();
std::unique_ptr<StateConsumer> CreateLauncherConsumer();

namespace
{

const ScreenEntry kAppScreens[] = {
    // Routed from the platform host's "launcher" channel; the "app:" prefix keeps them apart from game interfaces
    // (ids are ini stems, e.g. "about").
    {"app:launcher", CreateLauncherScreen},
    {"app:downloads", CreateDownloadsScreen},
    {"app:about", CreateAboutScreen},
};

// TEHO interfaces with no screen of their own, on purpose (the generic layout draws them if
// they ever open): passengers and selectnation are commented out of BaseInterface.c and have
// no files; disease_alert has no disease_alert.c / .ini in the game, so it never loads;
// ransack_main loads transfer_main.ini (id "transfer_main", a script screen); pshero opens only from
// the beta-test debug key (Debuger.c, MOD_BETTATESTMODE).

} // namespace

std::span<const ScreenEntry> AppScreens()
{
    return kAppScreens;
}

std::vector<std::unique_ptr<StateConsumer>> CreateStateConsumers()
{
    std::vector<std::unique_ptr<StateConsumer>> consumers;
    consumers.push_back(CreateDialogueConsumer());
    consumers.push_back(CreateAppSettingsConsumer());
    consumers.push_back(CreateRenderCapsConsumer());
    consumers.push_back(CreateGameSettingsConsumer());
    consumers.push_back(CreateGameOverConsumer());
    consumers.push_back(CreateLoadFailureConsumer());
    consumers.push_back(CreateSaveFailureConsumer());
    consumers.push_back(CreateTitleIntentConsumer());
    consumers.push_back(CreateLauncherConsumer());
    // gameplay, combat, vitals, worldInfo, contextAction, reloadPlace, landCommands, ship, seaOrders, seaQuickAction,
    // presentation, spyglass, gameNotes, gameTask
    hud::AddStateConsumers(consumers);
    return consumers;
}

} // namespace storm::ui::screens
