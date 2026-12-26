// The touch interface on the desktop, a development build only (engine/README.md, "Linux"): the mouse is one finger,
// Escape is Back, the pack and the scripts come from the layer installed beside the engine (layers/mobile-ui).
#ifndef __ANDROID__
#include "../engine_ui.hpp"
#include "app_ui_names.hpp"
#include "platform/android_mailbox.hpp"
#include "platform/android_ui.hpp"
#include "platform/host_hooks.hpp"
#include "platform/storage.hpp"

#include <SDL2/SDL.h>
#include <algorithm>
#include <cstdio>
#include <optional>

namespace storm::android::ui
{
namespace
{
using storm::ui::TouchPhase;

// Window points to the surface's pixels (a window on a high-density screen has more pixels than points).
std::pair<float, float> SurfacePixels(uint32_t window_id, float x, float y)
{
    const auto *owner = storm::render::FrameOwner::Get();
    SDL_Window *window = SDL_GetWindowFromID(window_id);
    int width = 0, height = 0;
    if (window)
        SDL_GetWindowSize(window, &width, &height);
    if (!owner || width <= 0 || height <= 0)
        return {x, y};
    const auto surface = owner->Surface();
    return {x * float(surface.width_px) / float(width), y * float(surface.height_px) / float(height)};
}

// The text field being typed into (ShowTextEditor): the keyboard is its editor until Enter or Escape. The host asks
// for it in the engine frame and SDL filters events in the same thread's pump, so it needs no lock.
struct Editing
{
    std::string token, text, original;
    bool numeric = false;
    bool typed = false;     // the first key replaces the field's text, as a phone's editor opens with it selected
    bool textInput = false; // SDL's text input as it was before (SDL starts with it on)
};
std::optional<Editing> editing;

void FinishEditing(bool accepted)
{
    if (!editing->textInput)
        SDL_StopTextInput();
    Log().info("text field {}: {}", accepted ? "submitted" : "cancelled", accepted ? editing->text : editing->original);
    EngineUi::Get().Post([token = editing->token, text = accepted ? editing->text : editing->original,
                          accepted](storm::ui::Host &host) { host.SubmitText(token, text, accepted); });
    editing.reset();
}

// Keys while a field is edited: the typed text goes to the field, never to the game.
int EditText(const SDL_Event &event)
{
    const auto start = [] {
        if (!editing->typed)
            editing->text.clear();
        editing->typed = true;
    };
    if (event.type == SDL_TEXTINPUT)
    {
        start();
        for (const char *c = event.text.text; *c; ++c)
            if (!editing->numeric || (*c >= '0' && *c <= '9'))
                editing->text += *c;
        return 0;
    }
    if (event.type != SDL_KEYDOWN)
        return event.type == SDL_KEYUP || event.type == SDL_TEXTEDITING ? 0 : 1;
    switch (event.key.keysym.sym)
    {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        FinishEditing(true);
        break;
    case SDLK_ESCAPE:
        FinishEditing(false);
        break;
    case SDLK_BACKSPACE:
        start();
        // One UTF-8 character: drop its continuation bytes, then its lead byte.
        while (!editing->text.empty() && (static_cast<unsigned char>(editing->text.back()) & 0xC0) == 0x80)
            editing->text.pop_back();
        if (!editing->text.empty())
            editing->text.pop_back();
        break;
    default:
        break;
    }
    return 0;
}

// Runs where SDL takes the event in (the game thread's pump): the mouse and Escape go to the touch interface only, as
// a phone's touches and its Back button never reach the game's own controls.
int Filter(void *, SDL_Event *event)
{
    if (!editing && storm::platform::keyboardTaken && event->type == SDL_KEYUP)
    {
        int count = 0;
        const Uint8 *keys = SDL_GetKeyboardState(&count);
        if (std::none_of(keys, keys + count, [](Uint8 down) { return down != 0; }))
            storm::platform::keyboardTaken = false;
    }
    if (editing && (event->type == SDL_TEXTINPUT || event->type == SDL_TEXTEDITING || event->type == SDL_KEYDOWN ||
                    event->type == SDL_KEYUP))
        return EditText(*event);
    EngineUi &ui = EngineUi::Get();
    const double now = MonotonicMs();
    switch (event->type)
    {
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (event->button.button == SDL_BUTTON_LEFT)
        {
            const auto [x, y] = SurfacePixels(event->button.windowID, float(event->button.x), float(event->button.y));
            ui.Touch(int(event->type == SDL_MOUSEBUTTONDOWN ? TouchPhase::Down : TouchPhase::Up), 0, x, y, now);
        }
        return 0;
    case SDL_MOUSEMOTION:
        if (event->motion.state & SDL_BUTTON_LMASK)
        {
            const auto [x, y] = SurfacePixels(event->motion.windowID, float(event->motion.x), float(event->motion.y));
            ui.Touch(int(TouchPhase::Move), 0, x, y, now);
        }
        return 0;
    case SDL_MOUSEWHEEL: {
        // A wheel step is a short drag of a second finger where the pointer is (lists scroll, nothing is tapped).
        int px = 0, py = 0;
        SDL_GetMouseState(&px, &py);
        const auto [x, y] = SurfacePixels(event->wheel.windowID, float(px), float(py));
        constexpr float kStepPx = 120.0f;
        const float dy = float(event->wheel.y) * kStepPx;
        ui.Touch(int(TouchPhase::Down), 1, x, y, now - 32.0);
        ui.Touch(int(TouchPhase::Move), 1, x, y + dy * 0.5f, now - 16.0);
        ui.Touch(int(TouchPhase::Move), 1, x, y + dy, now - 1.0);
        ui.Touch(int(TouchPhase::Up), 1, x, y + dy, now);
        return 0;
    }
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        if (event->key.keysym.sym != SDLK_ESCAPE)
            return 1;
        if (event->type == SDL_KEYDOWN && !event->key.repeat)
        {
            // The game polls the held keys past this filter: without this, one press went back twice.
            storm::platform::keyboardTaken = true;
            // Where the phone's Back goes (GameActivity.onBackPressed): a modal or screen of the touch interface, the
            // open game interface's own back, else in gameplay the game's main menu.
            if (ui.WantsBack())
                ui.Post([](storm::ui::Host &host) { host.Back(); });
            else if (!storm::android::mobileScreen.empty())
                mailbox::pending.push_back(mailbox::Back{});
            else
                mailbox::pending.push_back(mailbox::Shortcut{std::string(app::shortcut::mainmenu)});
        }
        return 0;
    default:
        return 1;
    }
}
} // namespace

namespace ui_platform
{
bool Ready()
{
    // Once, before the first host: the game is in front and live (the desktop has no lifecycle of its own here), and
    // the mouse becomes the finger.
    static const bool ready = [] {
        storm::android::inputEpoch.set(true);
        EngineUi::Get().PlatformState("presentation", R"({"live":true})");
        SDL_SetEventFilter(&Filter, nullptr);
        Log().warn("touch interface on the desktop (development build): the mouse is one finger, Escape is Back");
        return true;
    }();
    return ready;
}

std::unique_ptr<storm::ui::FileSource> OpenPack()
{
    const auto root = storm::storage::folders().uiPack;
    if (!std::filesystem::is_regular_file(root / "pack.json"))
        throw std::runtime_error("the UI pack is missing: " + root.string() +
                                 " has no pack.json (the engine's build "
                                 "installs it with STORM_TOUCH_UI)");
    return storm::ui::DirectoryFiles(root.string());
}

void ShowTextEditor(const storm::ui::TextRequest &request)
{
    // No editor is drawn: the field shows its text once submitted. A request over an open one cancels the open one.
    if (editing)
        FinishEditing(false);
    editing =
        Editing{request.token, request.text, request.text, request.numeric, false, SDL_IsTextInputActive() == SDL_TRUE};
    SDL_StartTextInput();
    storm::platform::keyboardTaken = true;
    Log().info("text field «{}» ({}): type on the keyboard, Enter submits, Escape cancels; starts with «{}»",
               request.title, request.numeric ? "numbers" : "text", request.text);
}

void UiFailed(const std::string &reason)
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Touch interface", reason.c_str(), nullptr);
}

void HudInput(const std::string &verb, const std::string &value)
{
    if (verb == app::hud_input::shortcut)
        mailbox::pending.push_back(mailbox::Shortcut{value});
    // A presence change moves the Android activity's own controls; the desktop has none.
}

void Perform(const storm::ui::Action &action)
{
    Log().error("not available on the desktop: the application's action {} {}", action.node, action.verb);
}

// fontconfig's own command: a development build needs no library for it.
storm::ui::SystemFace SystemFont(const std::string &tag)
{
    storm::ui::SystemFace face;
#ifdef __linux__
    const std::string command = "fc-match -f '%{file}\n%{index}' ':lang=" + (tag == "zh-Hans" ? "zh-cn" : tag) + "'";
    if (std::FILE *match = popen(command.c_str(), "r"))
    {
        char path[1024] = {};
        if (std::fscanf(match, "%1023[^\n]\n%d", path, &face.index) == 2)
            face.path = path;
        face.index &= 0xFFFF; // above it: the named instance of a variable font
        pclose(match);
    }
#endif
    return face;
}

std::filesystem::path ModelsFolder()
{
    return storm::storage::folders().cache / "ui-models";
}

spdlog::sink_ptr LogSink(const char *)
{
    return nullptr;
}
} // namespace ui_platform
} // namespace storm::android::ui
#endif
