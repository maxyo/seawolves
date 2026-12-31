#include "platform/android_runtime.hpp"
#include <cassert>
int main()
{
    using storm::android::Lifecycle;
    Lifecycle state;
    assert(state.canRun());
    state.consume(SDL_APP_WILLENTERBACKGROUND);
    assert(!state.canRun());
    state.consume(SDL_APP_DIDENTERBACKGROUND);
    state.consume(SDL_WINDOWEVENT);
    state.consume(SDL_APP_WILLENTERFOREGROUND);
    assert(!state.canRun());
    state.consume(SDL_APP_DIDENTERFOREGROUND);
    assert(state.canRun());
    // Will + did enter the background count once.
    assert(storm::android::backgroundEntries.load() == 1);
    state.consume(SDL_APP_DIDENTERBACKGROUND);
    state.consume(SDL_APP_DIDENTERFOREGROUND);
    assert(storm::android::backgroundEntries.load() == 2);
    state.consume(SDL_APP_TERMINATING);
    state.consume(SDL_APP_DIDENTERFOREGROUND);
    assert(state.terminating() && !state.canRun());
    Lifecycle quit;
    quit.consume(SDL_QUIT);
    assert(quit.terminating());
    assert(storm::android::userDirectory("/private") == "/private/storm"); // the logs' root, without a game folder
    assert(storm::android::activityFolder("/storage/games/game", "The game") == "/storage/games/game");
    const auto refused = [](auto call) {
        try
        {
            call();
        }
        catch (const std::runtime_error &)
        {
            return true;
        }
        return false;
    };
    for (const char *invalid : {"", "relative/game"})
        assert(refused([&] { storm::android::activityFolder(invalid, "The game"); }));
    for (const char *invalid : {static_cast<const char *>(nullptr), "", "relative"})
        assert(refused([&] { storm::android::userDirectory(invalid); }));
    return 0;
}
