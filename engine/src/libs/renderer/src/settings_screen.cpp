#ifndef __ANDROID__
#include "settings_screen.hpp"

#include "graphics_options.hpp"
#include "settings_texts.hpp"

#include "core.h"
#include "platform/host_hooks.hpp"
#include "storm/render/frame_owner.hpp"
#include "string_service.h"

#include <SDL2/SDL.h>
#include <bgfx/bgfx.h>
#include <bgfx/embedded_shader.h>
#include <bx/math.h>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include "fs_ocornut_imgui.bin.h"
#include "vs_ocornut_imgui.bin.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace storm::render::settings_screen
{
namespace
{
namespace texts = settings_texts;

const bgfx::EmbeddedShader kShaders[] = {BGFX_EMBEDDED_SHADER(vs_ocornut_imgui), BGFX_EMBEDDED_SHADER(fs_ocornut_imgui),
                                         BGFX_EMBEDDED_SHADER_END()};

ImVec4 Colour(uint32_t rgb, float alpha = 1.0f)
{
    return {((rgb >> 16) & 0xff) / 255.0f, ((rgb >> 8) & 0xff) / 255.0f, (rgb & 0xff) / 255.0f, alpha};
}

// The interface pack's palette (app/mobile-ui/design/tokens.json): text, textMuted, textReason, lapis, its shades,
// gold.
void Style()
{
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.WindowBorderSize = 2.0f;
    style.ItemSpacing = {12.0f, 10.0f};
    style.FramePadding = {10.0f, 6.0f};
    style.WindowPadding = {22.0f, 18.0f};
    style.CellPadding = {8.0f, 6.0f};
    ImVec4 *c = style.Colors;
    c[ImGuiCol_Text] = Colour(0xf4ead2);
    c[ImGuiCol_TextDisabled] = Colour(0xb9a983, 0.8f);
    c[ImGuiCol_WindowBg] = Colour(0x0a1428, 0.95f);
    c[ImGuiCol_ChildBg] = Colour(0x060c1a, 0.0f);
    c[ImGuiCol_PopupBg] = Colour(0x0a1428, 0.98f);
    c[ImGuiCol_Border] = Colour(0xe8c771, 0.55f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = Colour(0x1d3566);
    c[ImGuiCol_FrameBg] = Colour(0x1d3566, 0.85f);
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_HeaderHovered] = c[ImGuiCol_ButtonHovered] = Colour(0x2b4a86);
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_HeaderActive] = c[ImGuiCol_ButtonActive] = Colour(0x35589c);
    c[ImGuiCol_Header] = c[ImGuiCol_Button] = Colour(0x1d3566);
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = Colour(0xe8c771);
    c[ImGuiCol_Separator] = Colour(0xe8c771, 0.45f);
    c[ImGuiCol_ScrollbarGrab] = Colour(0xe8c771, 0.45f);
    c[ImGuiCol_NavCursor] = Colour(0xffe696);
}

std::string ReadFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    return file ? std::string(std::istreambuf_iterator<char>(file), {}) : std::string();
}

ImGuiKey KeyOf(SDL_Keycode key)
{
    switch (key)
    {
    case SDLK_UP:
        return ImGuiKey_UpArrow;
    case SDLK_DOWN:
        return ImGuiKey_DownArrow;
    case SDLK_LEFT:
        return ImGuiKey_LeftArrow;
    case SDLK_RIGHT:
        return ImGuiKey_RightArrow;
    case SDLK_TAB:
        return ImGuiKey_Tab;
    case SDLK_RETURN:
        return ImGuiKey_Enter;
    case SDLK_KP_ENTER:
        return ImGuiKey_KeypadEnter;
    case SDLK_SPACE:
        return ImGuiKey_Space;
    case SDLK_PAGEUP:
        return ImGuiKey_PageUp;
    case SDLK_PAGEDOWN:
        return ImGuiKey_PageDown;
    case SDLK_HOME:
        return ImGuiKey_Home;
    case SDLK_END:
        return ImGuiKey_End;
    case SDLK_LSHIFT:
        return ImGuiKey_LeftShift;
    case SDLK_RSHIFT:
        return ImGuiKey_RightShift;
    default:
        return ImGuiKey_None;
    }
}

class Screen final : public FrameClient
{
  public:
    void Frame()
    {
        if (!registered_)
            if (FrameOwner *owner = FrameOwner::Get())
            {
                owner->AddClient(this, 1000); // over the touch interface of a desktop development build
                SDL_GetEventFilter(&next_filter_, &next_data_);
                SDL_SetEventFilter(&Filter, this);
                registered_ = true;
                spdlog::info("settings screen: F8 opens it");
            }
        if (wanted_ != open_)
            wanted_ ? Open() : Close();
    }

    void OnUiRender(const FrameContext &frame) override
    {
        if (!open_ || !frame.surface.valid || !Ready())
            return;
        if (SDL_Window *window = SDL_GetKeyboardFocus())
        {
            int w = 0, h = 0;
            SDL_GetWindowSize(window, &w, &h);
            scale_ = w > 0 ? float(frame.surface.width_px) / float(w) : 1.0f; // mouse points to surface pixels
        }
        ImGuiIO &io = ImGui::GetIO();
        io.DisplaySize = {float(frame.surface.width_px), float(frame.surface.height_px)};
        io.DeltaTime = frame.delta_seconds > 0.0 ? float(frame.delta_seconds) : 1.0f / 60.0f;
        ImGui::NewFrame();
        Build(io.DisplaySize);
        ImGui::Render();
        Submit(ImGui::GetDrawData(), uint16_t(frame.ui_view_begin + frame.ui_view_count - 1));
    }

    void OnDeviceLost() override
    {
        program_ = BGFX_INVALID_HANDLE;
        sampler_ = output_ = BGFX_INVALID_HANDLE;
        if (context_)
            for (ImTextureData *texture : ImGui::GetPlatformIO().Textures)
            {
                texture->SetTexID(ImTextureID_Invalid);
                texture->SetStatus(ImTextureStatus_WantCreate);
            }
    }

  private:
    // The game thread's event pump: F8 toggles the screen; while it is open the keyboard, the mouse and the gamepad
    // are its own and reach neither the game's controls nor its interfaces.
    static int Filter(void *data, SDL_Event *event)
    {
        auto &self = *static_cast<Screen *>(data);
        if (self.Take(*event))
            return 0;
        return self.next_filter_ ? self.next_filter_(self.next_data_, event) : 1;
    }

    bool Take(const SDL_Event &event)
    {
        if (taken_ && !wanted_ && event.type == SDL_KEYUP)
        {
            int count = 0;
            const Uint8 *keys = SDL_GetKeyboardState(&count);
            if (std::none_of(keys, keys + count, [](Uint8 down) { return down != 0; }))
            {
                platform::keyboardTaken = false; // the key that closed the screen is up: the game's keys again
                taken_ = false;
            }
        }
        if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_F8 && !event.key.repeat)
        {
            wanted_ = !wanted_;
            return true;
        }
        if (!wanted_)
            return false;
        if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE && !event.key.repeat)
        {
            wanted_ = false;
            return true;
        }
        const bool input = (event.type >= SDL_KEYDOWN && event.type <= SDL_MOUSEWHEEL) ||
                           (event.type >= SDL_JOYAXISMOTION && event.type <= SDL_CONTROLLERBUTTONUP);
        if (!context_ || !input)
            return input;
        ImGuiIO &io = ImGui::GetIO();
        switch (event.type)
        {
        case SDL_MOUSEMOTION:
            io.AddMousePosEvent(float(event.motion.x) * scale_, float(event.motion.y) * scale_);
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (event.button.button >= 1 && event.button.button <= 3)
                io.AddMouseButtonEvent(event.button.button == 1   ? 0
                                       : event.button.button == 3 ? 1
                                                                  : 2,
                                       event.type == SDL_MOUSEBUTTONDOWN);
            break;
        case SDL_MOUSEWHEEL:
            io.AddMouseWheelEvent(float(event.wheel.x), float(event.wheel.y));
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (const ImGuiKey key = KeyOf(event.key.keysym.sym); key != ImGuiKey_None)
                io.AddKeyEvent(key, event.type == SDL_KEYDOWN);
            break;
        default:
            break;
        }
        return true;
    }

    void Open()
    {
        open_ = true;
        platform::keyboardTaken = true;
        taken_ = true;
        time_scale_ = core.GetTimeScale();
        core.SetTimeScale(0.0f);
        relative_mouse_ = SDL_GetRelativeMouseMode() == SDL_TRUE;
        SDL_SetRelativeMouseMode(SDL_FALSE);
        SDL_ShowCursor(SDL_ENABLE);
        language_ = Language();
        spdlog::info("settings screen: opened (game time stopped)");
    }

    void Close()
    {
        open_ = false;
        // An interface that opened meanwhile stopped the time itself and sets it going when it closes.
        if (core.GetTimeScale() == 0.0f)
            core.SetTimeScale(time_scale_);
        SDL_ShowCursor(SDL_DISABLE);
        SDL_SetRelativeMouseMode(relative_mouse_ ? SDL_TRUE : SDL_FALSE);
        spdlog::info("settings screen: closed");
    }

    static texts::Language Language()
    {
        auto *strings = static_cast<VSTRSERVICE *>(core.GetService("STRSERVICE"));
        const char *name = strings ? strings->GetLanguage() : nullptr;
        const texts::Language language = texts::FromGameLanguage(name ? name : "");
        if (language != texts::kLanguages)
            return language;
        spdlog::warn("settings screen: no words in the game's language '{}'; English", name ? name : "");
        return texts::English;
    }

    bool Ready()
    {
        if (!context_)
        {
            char *base = SDL_GetBasePath();
            const std::string path = std::string(base ? base : "") + "fonts/SeawolvesText-Regular.ttf";
            SDL_free(base);
            font_data_ = ReadFile(path);
            if (font_data_.empty())
            {
                spdlog::error("settings screen: cannot read {} (an incomplete installation); the screen is not shown",
                              path);
                wanted_ = false;
                return false;
            }
            ImGui::SetAllocatorFunctions([](size_t size, void *) { return malloc(size); },
                                         [](void *pointer, void *) { free(pointer); });
            context_ = ImGui::CreateContext();
            ImGuiIO &io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            io.Fonts->AddFontFromMemoryTTF(font_data_.data(), int(font_data_.size()), 20.0f, &config);
            Style();
        }
        if (!bgfx::isValid(program_))
        {
            const bgfx::RendererType::Enum type = bgfx::getRendererType();
            program_ = bgfx::createProgram(bgfx::createEmbeddedShader(kShaders, type, "vs_ocornut_imgui"),
                                           bgfx::createEmbeddedShader(kShaders, type, "fs_ocornut_imgui"), true);
            sampler_ = bgfx::createUniform("s_tex", bgfx::UniformType::Sampler);
            output_ = bgfx::createUniform("u_imguiOutput", bgfx::UniformType::Vec4);
            layout_.begin()
                .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
                .end();
        }
        return true;
    }

    // One row of an option: its words, its control, and why it is disabled where it is.
    void Row(const GraphicsOption &option, const texts::OptionText &text)
    {
        const texts::ScreenWords &words = texts::Screen();
        const int l = language_;
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::BeginDisabled(!GraphicsOptionOffered(option));
        ImGui::TextUnformatted(text.label[l]);
        ImGui::EndDisabled();
        if (option.takes == OptionTakes::NextStart)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", words.restart[l]);
        }
        ImGui::TableSetColumnIndex(1);
        ImGui::PushID(option.name);
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool offered = GraphicsOptionOffered(option);
        const int kept = KeptGraphicsOption(option);
        const auto words_of = [&](int value) -> const char * {
            if (option.kind == OptionKind::Toggle)
                return value ? words.on[l] : words.off[l];
            for (const texts::ValueText &shown : text.values)
                if (shown.value == value)
                    return shown.words[l];
            return "?";
        };
        bool unsupported = false;
        ImGui::BeginDisabled(!offered);
        if (option.kind == OptionKind::Number)
        {
            int value = kept;
            const std::string format = std::string("%d") + (*text.unit == '%' ? "%%" : text.unit);
            if (ImGui::SliderInt("##v", &value, option.min, option.max, format.c_str(), ImGuiSliderFlags_AlwaysClamp) &&
                value != kept)
                SetGraphicsOption(option, value);
            unsupported = !GraphicsOptionAllowed(option, kept);
        }
        else if (option.kind == OptionKind::Toggle && text.values.empty())
        {
            bool on = kept != 0;
            const bool can_on = GraphicsOptionAllowed(option, 1);
            ImGui::BeginDisabled(!can_on && !on);
            if (ImGui::Checkbox(words_of(on), &on))
                SetGraphicsOption(option, on ? 1 : 0);
            ImGui::EndDisabled();
            unsupported = !can_on;
        }
        else if (ImGui::BeginCombo("##v", words_of(kept)))
        {
            for (const int value : option.choices)
            {
                const bool runs = GraphicsOptionAllowed(option, value);
                const std::string item =
                    runs ? words_of(value) : std::string(words_of(value)) + " (" + words.unsupported[l] + ")";
                if (ImGui::Selectable(item.c_str(), value == kept, runs ? 0 : ImGuiSelectableFlags_Disabled))
                    SetGraphicsOption(option, value);
            }
            ImGui::EndCombo();
        }
        if (option.kind == OptionKind::Choice)
            unsupported = !GraphicsOptionAllowed(option, kept);
        ImGui::EndDisabled();
        if (!offered || unsupported)
            ImGui::TextColored(Colour(0xe8d3a4, 0.85f), "%s", !offered ? words.old_games[l] : words.unsupported[l]);
        ImGui::PopID();
    }

    void Build(ImVec2 display)
    {
        const texts::ScreenWords &words = texts::Screen();
        const int l = language_;
        const float size = std::clamp(display.y / 1080.0f * 22.0f, 15.0f, 40.0f);
        ImGui::PushFont(nullptr, size);
        ImGui::GetStyle().FontScaleMain = 1.0f;
        ImGui::SetNextWindowPos({display.x * 0.5f, display.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({std::min(display.x * 0.94f, size * 46.0f), display.y * 0.88f}, ImGuiCond_Always);
        ImGui::Begin(words.title[l], nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings);
        const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
        ImGui::BeginChild("rows", {0.0f, -footer}, ImGuiChildFlags_NavFlattened);
        const texts::Words *group = nullptr;
        bool table = false;
        for (const GraphicsOption &option : GraphicsOptions())
        {
            const texts::OptionText *text = texts::Find(option.name);
            if (!text)
                continue; // the host check settings_texts keeps every option worded
            if (text->group != group)
            {
                if (table)
                    ImGui::EndTable();
                group = text->group;
                ImGui::PushStyleColor(ImGuiCol_Text, Colour(0xe8c771));
                ImGui::SeparatorText((*group)[l]);
                ImGui::PopStyleColor();
                table = ImGui::BeginTable(option.name, 2, ImGuiTableFlags_SizingStretchProp);
                if (table)
                {
                    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 1.1f);
                    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                }
            }
            if (table)
                Row(option, *text);
        }
        if (table)
            ImGui::EndTable();
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", words.keys[l]);
        const float button = ImGui::CalcTextSize(words.done[l]).x + size * 3.0f;
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - button));
        if (ImGui::Button(words.done[l], {button, 0.0f}))
            wanted_ = false;
        ImGui::End();
        ImGui::PopFont();
    }

    void Textures(ImDrawData &data)
    {
        if (!data.Textures)
            return;
        for (ImTextureData *texture : *data.Textures)
        {
            if (texture->Status == ImTextureStatus_WantCreate)
            {
                const bgfx::TextureHandle handle =
                    bgfx::createTexture2D(uint16_t(texture->Width), uint16_t(texture->Height), false, 1,
                                          bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_UVW_CLAMP);
                bgfx::updateTexture2D(handle, 0, 0, 0, 0, uint16_t(texture->Width), uint16_t(texture->Height),
                                      bgfx::copy(texture->GetPixels(), uint32_t(texture->GetSizeInBytes())));
                texture->SetTexID(ImTextureID(handle.idx) + 1);
                texture->SetStatus(ImTextureStatus_OK);
            }
            else if (texture->Status == ImTextureStatus_WantUpdates)
            {
                const bgfx::TextureHandle handle{uint16_t(texture->GetTexID() - 1)};
                for (const ImTextureRect &rect : texture->Updates)
                {
                    const uint32_t row = rect.w * texture->BytesPerPixel;
                    const bgfx::Memory *pixels = bgfx::alloc(row * rect.h);
                    for (int y = 0; y < rect.h; ++y)
                        std::memcpy(pixels->data + y * row, texture->GetPixelsAt(rect.x, rect.y + y), row);
                    bgfx::updateTexture2D(handle, 0, 0, rect.x, rect.y, rect.w, rect.h, pixels);
                }
                texture->SetStatus(ImTextureStatus_OK);
            }
            else if (texture->Status == ImTextureStatus_WantDestroy && texture->UnusedFrames > 0)
            {
                bgfx::destroy(bgfx::TextureHandle{uint16_t(texture->GetTexID() - 1)});
                texture->SetTexID(ImTextureID_Invalid);
                texture->SetStatus(ImTextureStatus_Destroyed);
            }
        }
    }

    void Submit(ImDrawData *data, uint16_t view)
    {
        Textures(*data);
        const float width = data->DisplaySize.x, height = data->DisplaySize.y;
        float ortho[16];
        bx::mtxOrtho(ortho, 0.0f, width, height, 0.0f, 0.0f, 1000.0f, 0.0f, bgfx::getCaps()->homogeneousDepth);
        bgfx::setViewName(view, "settings screen");
        bgfx::setViewMode(view, bgfx::ViewMode::Sequential);
        bgfx::setViewTransform(view, nullptr, ortho);
        bgfx::setViewRect(view, 0, 0, uint16_t(width), uint16_t(height));
        const float passthrough[4] = {0.0f, 1.0f, 0.0f, 0.0f}; // the shader's output as drawn (no sRGB decode)
        constexpr uint64_t kState =
            BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
            BGFX_STATE_BLEND_FUNC_SEPARATE(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA,
                                           BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);
        for (const ImDrawList *list : data->CmdLists)
        {
            const uint32_t vertices = uint32_t(list->VtxBuffer.size()), indices = uint32_t(list->IdxBuffer.size());
            if (bgfx::getAvailTransientVertexBuffer(vertices, layout_) < vertices ||
                bgfx::getAvailTransientIndexBuffer(indices, sizeof(ImDrawIdx) == 4) < indices)
            {
                spdlog::error("settings screen: no transient buffer room for {} vertices; a part is not drawn",
                              vertices);
                break;
            }
            bgfx::TransientVertexBuffer vb;
            bgfx::TransientIndexBuffer ib;
            bgfx::allocTransientVertexBuffer(&vb, vertices, layout_);
            bgfx::allocTransientIndexBuffer(&ib, indices, sizeof(ImDrawIdx) == 4);
            std::memcpy(vb.data, list->VtxBuffer.Data, vertices * sizeof(ImDrawVert));
            std::memcpy(ib.data, list->IdxBuffer.Data, indices * sizeof(ImDrawIdx));
            for (const ImDrawCmd &command : list->CmdBuffer)
            {
                if (command.ElemCount == 0 || command.UserCallback)
                    continue;
                const ImVec4 clip = command.ClipRect;
                if (clip.x >= width || clip.y >= height || clip.z <= 0.0f || clip.w <= 0.0f)
                    continue;
                const uint16_t x = uint16_t(std::max(clip.x, 0.0f)), y = uint16_t(std::max(clip.y, 0.0f));
                bgfx::setScissor(x, y, uint16_t(std::min(clip.z, width) - x), uint16_t(std::min(clip.w, height) - y));
                bgfx::setState(kState);
                bgfx::setTexture(0, sampler_, bgfx::TextureHandle{uint16_t(command.GetTexID() - 1)});
                bgfx::setUniform(output_, passthrough);
                bgfx::setVertexBuffer(0, &vb, command.VtxOffset, vertices);
                bgfx::setIndexBuffer(&ib, command.IdxOffset, command.ElemCount);
                bgfx::submit(view, program_);
            }
        }
    }

    bool registered_ = false;
    bool wanted_ = false; // the event filter's wish, taken by Frame()
    bool open_ = false;
    bool taken_ = false; // the keyboard is ours until every key is up after closing
    float time_scale_ = 1.0f;
    bool relative_mouse_ = false;
    float scale_ = 1.0f; // window pixels per window point
    texts::Language language_ = texts::English;
    SDL_EventFilter next_filter_ = nullptr;
    void *next_data_ = nullptr;
    ImGuiContext *context_ = nullptr;
    std::string font_data_;
    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle sampler_ = BGFX_INVALID_HANDLE, output_ = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout layout_;
};

Screen screen;
} // namespace

void Frame()
{
    screen.Frame();
}
} // namespace storm::render::settings_screen
#endif
