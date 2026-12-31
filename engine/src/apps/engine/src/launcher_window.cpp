#ifndef __ANDROID__
#include "launcher_window.hpp"

#include "app_ui_names.hpp"
#include "storm/render/standalone_device.hpp"
#include "storm_ui/backend_bgfx.h"
#include "storm_ui/sdl_mouse.h"
#include "storm_ui/ui.h"

#include <SDL2/SDL.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace storm::launcher
{
namespace
{
struct WindowDeleter
{
    void operator()(SDL_Window *window) const
    {
        SDL_DestroyWindow(window);
    }
};

[[noreturn]] void Fail(const std::string &what)
{
    throw std::runtime_error(what + ": " + SDL_GetError());
}

// The first of the player's languages the interface is in, as the games name them.
std::string SystemLanguage()
{
    static constexpr std::string_view kLanguages[][2] = {{"ru", "russian"}, {"en", "english"}, {"de", "german"},
                                                         {"fr", "french"},  {"es", "spanish"}, {"it", "italian"}};
    const std::unique_ptr<SDL_Locale, decltype(&SDL_free)> locales(SDL_GetPreferredLocales(), &SDL_free);
    for (const SDL_Locale *locale = locales.get(); locale && locale->language; ++locale)
        for (const auto &[code, name] : kLanguages)
            if (code == locale->language)
                return std::string(name);
    return "english";
}

// A pack's dp is a point of a 96 dpi monitor here.
float Density(int display)
{
    float dpi = 0.0f;
    return SDL_GetDisplayDPI(display, &dpi, nullptr, nullptr) == 0 ? std::clamp(dpi / 96.0f, 1.0f, 3.0f) : 1.0f;
}

std::optional<storm::ui::Key> KeyOf(const SDL_Keysym &key)
{
    using storm::ui::Key;
    switch (key.sym)
    {
    case SDLK_TAB:
        return key.mod & KMOD_SHIFT ? Key::Previous : Key::Next;
    case SDLK_LEFT:
        return Key::Left;
    case SDLK_RIGHT:
        return Key::Right;
    case SDLK_UP:
        return Key::Up;
    case SDLK_DOWN:
        return Key::Down;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SPACE:
        return Key::Enter;
    default:
        return std::nullopt;
    }
}

class Window
{
  public:
    Window(Launcher &launcher, const std::filesystem::path &pack) : launcher_(launcher)
    {
        density_ = Density(0);
        SDL_Rect usable{0, 0, 1280, 720};
        SDL_GetDisplayUsableBounds(0, &usable);
        SDL_SetHint(SDL_HINT_VIDEO_EXTERNAL_CONTEXT, "1"); // bgfx makes its own surface on the window
        window_.reset(SDL_CreateWindow("Seawolves", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       std::min(int(1100 * density_), usable.w * 9 / 10),
                                       std::min(int(620 * density_), usable.h * 9 / 10), SDL_WINDOW_RESIZABLE));
        if (!window_)
            Fail("The launcher's window does not open");
        SDL_SetWindowMinimumSize(window_.get(), int(640 * density_), int(360 * density_));
        SDL_GetWindowSize(window_.get(), &width_, &height_);
        device_ = std::make_unique<storm::render::StandaloneDevice>(window_.get(), width_, height_);
        files_ = storm::ui::DirectoryFiles(library::utf8Text(pack));
        std::string error;
        backend_ = storm::ui::BgfxBackend::Create({}, &error);
        if (!backend_)
            throw std::runtime_error("The launcher is not drawn: " + error);
        backend_->SetViewport(width_, height_);
        storm::ui::Config config;
        config.files = files_.get();
        config.backend = backend_.get();
        config.width = width_;
        config.height = height_;
        config.density = density_;
        config.min_layout_dp = storm::app::ui_min_layout_dp;
        config.game_hud = false;
        config.theme = storm::ui::GameTheme(library::utf8Text(launcher.Leading()));
        // Applied after the host has returned: what a tap changes is a new state for it.
        config.on_action = [this](const storm::ui::Action &action) {
            if (action.node == "APP")
                actions_.push_back(action);
        };
        config.on_log = [](storm::ui::LogLevel level, const std::string &line) {
            spdlog::log(level == storm::ui::LogLevel::Error     ? spdlog::level::err
                        : level == storm::ui::LogLevel::Warning ? spdlog::level::warn
                                                                : spdlog::level::info,
                        "{}", line);
        };
        host_ = storm::ui::Host::Create(config, &error);
        if (!host_)
            throw std::runtime_error("The launcher's interface does not start: " + error);
        backend_->AttachHost(host_.get());
        Publish();
    }

    void Run()
    {
        while (!closed_ && launcher_.Started().empty())
        {
            double delay = 0.0;
            if (exposed_ || host_->Prepare(delay))
            {
                exposed_ = false;
                delay = storm::ui::DrawAlone(*backend_, uint16_t(width_), uint16_t(height_));
            }
            // Between frames the threads' results are looked for a few times a second.
            SDL_Event event;
            if (SDL_WaitEventTimeout(&event, int(std::clamp(delay, 0.001, 0.1) * 1000.0)))
                do
                    Handle(event);
                while (SDL_PollEvent(&event));
            // The actions are of the state shown: they come before what the threads change in it.
            bool changed = false;
            for (const auto &action : std::exchange(actions_, {}))
            {
                launcher_.Act(action.verb, action.value);
                changed = true;
            }
            changed |= launcher_.Update();
            if (changed || std::exchange(dropped_, false))
                Publish();
        }
    }

  private:
    void Publish()
    {
        host_->SetState(storm::app::channel::launcher, launcher_.State(language_));
    }

    void Handle(const SDL_Event &event)
    {
        if (storm::ui::MouseAsFingers(event, 1.0f, storm::ui::DoubleClick::Once,
                                      [this](storm::ui::TouchPhase phase, int pointer, float x, float y, double ago) {
                                          host_->Touch(phase, pointer, x, y, host_->Now() - ago / 1000.0);
                                      }))
            return;
        switch (event.type)
        {
        case SDL_QUIT:
            closed_ = true;
            break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
            {
                SDL_GetWindowSize(window_.get(), &width_, &height_);
                device_->Resize(uint32_t(width_), uint32_t(height_));
                host_->Resize(width_, height_, density_);
            }
            else if (event.window.event == SDL_WINDOWEVENT_EXPOSED)
                exposed_ = true;
            break;
        case SDL_KEYDOWN:
            if (event.key.keysym.sym == SDLK_ESCAPE && !event.key.repeat)
                host_->Back();
            else if (const auto key = KeyOf(event.key.keysym);
                     key && !(event.key.repeat && *key == storm::ui::Key::Enter))
                host_->Press(*key);
            break;
        case SDL_DROPFILE:
            launcher_.Drop(storage::utf8Path(event.drop.file));
            SDL_free(event.drop.file);
            dropped_ = true;
            break;
        default:
            break;
        }
    }

    Launcher &launcher_;
    const std::string language_ = SystemLanguage();
    std::unique_ptr<SDL_Window, WindowDeleter> window_;
    std::unique_ptr<storm::render::StandaloneDevice> device_;
    std::unique_ptr<storm::ui::FileSource> files_;
    std::unique_ptr<storm::ui::BgfxBackend> backend_;
    std::unique_ptr<storm::ui::Host> host_;
    std::vector<storm::ui::Action> actions_;
    int width_ = 0, height_ = 0; // pixels: the window does not ask for more of them than points
    float density_ = 1.0f;
    bool closed_ = false, exposed_ = false, dropped_ = false;
};
} // namespace

void Show(Launcher &launcher, const std::filesystem::path &pack)
{
    if (SDL_InitSubSystem(SDL_INIT_EVENTS | SDL_INIT_VIDEO) != 0)
        Fail("The screen is not available");
    {
        Window window(launcher, pack);
        window.Run();
    }
    SDL_QuitSubSystem(SDL_INIT_EVENTS | SDL_INIT_VIDEO);
}
} // namespace storm::launcher
#endif
