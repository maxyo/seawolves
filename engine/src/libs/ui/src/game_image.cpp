// <ui-game-image texture="INTERFACES/items6" cell="8">: a picture of the player's own game
// files (RESOURCE/Textures/<texture>.tga.tx), supplied by the renderer's texture module through
// the render backend (RenderBackend::AcquireGamePicture). Nothing is drawn until the renderer
// has it, so the placeholder under the element stays visible; the parent then gets the class
// "has-image". A picture that cannot be had (file missing, bad atlas cell) is logged once with
// texture, cell and reason and the parent gets "image-missing", drawn unlike the neutral loading
// placeholder. A backend without a picture source (a capture without game files) keeps the
// neutral placeholder; one line is logged.
// texture="atlas:GOODS/Balls" names a picture the way interface models do: a group and a
// picture of the game's own picture lists (picture_lists.hpp), read at run time from
// the game root (picture_atlas.h). It resolves to a texture and a rectangle; `cell` is
// then ignored. uv="left,top,right,bottom" (0…1) shows that rectangle of a texture file
// instead of a cell (pictures the engine names by file: maps, interlude pictures).
// texture="portrait:7" is the game's portrait of face 7 in the largest size its files have: the lists name the
// 128-pixel one (FACE128_7), the larger ones lie beside it in folders named by their size.
// fit="contain|cover" keeps the picture's proportions (see OnRender).
// Its `border-radius` rounds the picture itself and `picture-grey` (0...1, inherited) takes its colours away, both in the
// one draw of the picture: a rounded clip (overflow) costs a stencil pass and a filter an offscreen layer, each for
// every picture of a list in every frame that moves it.
#include "elements.h"
#include "../../core/include/game_profile.hpp"
#include "picture_atlas.h"
#include "picture_lists.hpp"
#include "string_compare.hpp"
#include "shadow_element.h"
#include "file_read.hpp"

#include <RmlUi/Core/PropertyDefinition.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/StyleSheetSpecification.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace storm::ui
{

namespace
{

Rml::PropertyId g_grey = Rml::PropertyId::Invalid; // picture-grey

constexpr std::string_view kAtlas = "atlas:"; // a picture of the game's lists: atlas:<group>/<picture>

enum class State
{
    Loading, // the renderer reports it pending
    Ready,   // draw GamePictureSource(texture)
    Missing,
    Unavailable // the renderer has no picture source (a capture without game files): neutral placeholder, logged once
};

struct Entry
{
    State state = State::Loading;
    std::string reason; // why it is Missing
};

// Game data comes from Windows: resolve each path part without regard to case.
bool ResolvePath(const std::filesystem::path &root, const std::string &relative, std::filesystem::path &out)
{
    std::error_code error;
    std::filesystem::path current = root;
    size_t at = 0;
    while (at < relative.size())
    {
        size_t end = relative.find_first_of("/\\", at);
        if (end == std::string::npos)
            end = relative.size();
        const std::string part = relative.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == ".")
            continue;
        if (part == "..")
            return false;
        std::filesystem::path next = current / part;
        if (!std::filesystem::exists(next, error))
        {
            bool found = false;
            for (std::filesystem::directory_iterator it(current, error), last; !error && it != last;
                 it.increment(error))
                if (Rml::StringUtilities::StringCompareCaseInsensitive(it->path().filename().string(), part))
                {
                    next = it->path();
                    found = true;
                    break;
                }
            if (!found)
                return false;
        }
        current = next;
    }
    out = current;
    return true;
}

// Main thread only: the pictures the renderer was asked for, by texture name. One lives from a host's start to its
// end (StartGameImages, ShutdownGameImages): the next host reads its own game's picture lists, nothing is kept.
class Store
{
  public:
    Store(std::string root, RenderBackend *renderer) : root_(std::move(root)), renderer_(renderer)
    {
    }
    static std::optional<Store> &Instance()
    {
        static std::optional<Store> store;
        return store;
    }
    static Store &Get()
    {
        if (!Instance())
            throw std::logic_error("a game picture is drawn with no UI host running");
        return *Instance();
    }

    // Resolves "portrait:<face>": the largest file beside the listed portrait. False with a reason when the lists have
    // no such face.
    bool Portrait(const std::string &face, AtlasPicture &out, std::string &reason)
    {
        if (!Atlas(storm::PortraitPicture(face).substr(kAtlas.size()), out, reason))
            return false;
        static constexpr std::string_view kListed = "/128/";
        const size_t size = out.texture.find(kListed);
        if (size == std::string::npos)
            return true; // a game that keeps its portraits in one size
        std::string large = out.texture;
        large.replace(size, kListed.size(), "/256/");
        std::filesystem::path file;
        if (ResolvePath(root_, "RESOURCE/Textures/" + large + ".tga.tx", file))
            out.texture = large;
        return true;
    }

    // Resolves "GROUP/Picture" through the game's picture lists. False with a reason when
    // the lists or the picture are not there.
    bool Atlas(const std::string &reference, AtlasPicture &out, std::string &reason)
    {
        if (!atlas_)
        {
            atlas_ = std::make_unique<PictureAtlas>();
            const std::vector<std::filesystem::path> lists = PictureLists();
            for (const std::filesystem::path &path : lists)
            {
                atlas_->Load(io::ReadFile(path).value_or(std::string()));
            }
            if (lists.empty())
                atlas_missing_ = root_.empty() ? "no game root to read the picture lists from"
                                               : std::string("no picture lists (") + storm::kPictureListFile + " or " +
                                                     storm::kPictureListFolder + ") under " + root_;
        }
        const size_t slash = reference.find('/');
        const AtlasPicture *found = slash == std::string::npos
                                        ? nullptr
                                        : atlas_->Find(reference.substr(0, slash), reference.substr(slash + 1));
        if (!found)
        {
            reason = !atlas_missing_.empty() ? atlas_missing_ : "the picture lists have no picture " + reference;
            return false;
        }
        out = *found;
        return true;
    }

    // The game's picture lists under its root (picture_lists.hpp), as files.
    std::vector<std::filesystem::path> PictureLists() const
    {
        std::vector<std::filesystem::path> files;
        if (root_.empty())
            return files;
        const std::filesystem::path root(root_);
        std::vector<std::string> names;
        std::filesystem::path folder, file;
        std::error_code error;
        if (ResolvePath(root, storm::kPictureListFolder, folder) && std::filesystem::is_directory(folder, error))
            for (const auto &entry : std::filesystem::directory_iterator(folder, error))
                if (entry.is_regular_file(error) && storm::iEquals(entry.path().extension().string(), ".ini"))
                    names.push_back(entry.path().filename().string());
        for (const std::string &path :
             storm::PictureListPaths(std::move(names), ResolvePath(root, storm::kPictureListFile, file)))
        {
            std::filesystem::path resolved;
            if (ResolvePath(root, path, resolved))
                files.push_back(resolved);
        }
        return files;
    }

    bool HasRoot() const
    {
        return !root_.empty();
    }

    // Each update while the renderer reports the picture as pending.
    void Poll(const std::string &texture, Entry &entry)
    {
        if (entry.state != State::Loading || !renderer_)
            return;
        const auto started = std::chrono::steady_clock::now();
        const RenderBackend::PictureState state = renderer_->AcquireGamePicture(texture);
        acquire_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        switch (state)
        {
        case RenderBackend::PictureState::Pending:
            changed_ = true; // keep frames coming
            return;
        case RenderBackend::PictureState::Ready:
            entry.state = State::Ready;
            break;
        case RenderBackend::PictureState::Failed:
            entry.reason = "the renderer could not load " + texture;
            entry.state = State::Missing;
            break;
        case RenderBackend::PictureState::Unavailable:
            entry.state = State::Unavailable;
            break;
        }
        ++acquired_;
        changed_ = true;
    }

    // What acquiring pictures cost since the last call (FrameStats::picture_ms, pictures).
    void TakeCost(double &ms, int &count)
    {
        ms += acquire_ms_;
        count += acquired_;
        acquire_ms_ = 0.0;
        acquired_ = 0;
    }

    std::shared_ptr<Entry> Request(const std::string &texture)
    {
        auto &entry = entries_[texture];
        if (!entry)
            entry = std::make_shared<Entry>();
        return entry;
    }

    bool TakeChanged()
    {
        const bool changed = changed_;
        changed_ = false;
        return changed;
    }

    // A picture changed state since the last TakeChanged (it must get a frame of its own).
    bool Pending() const
    {
        return changed_;
    }

    // The host gave no picture source: said once for its life.
    bool FirstUnavailable()
    {
        return !std::exchange(unavailable_logged_, true);
    }

  private:
    std::unique_ptr<PictureAtlas> atlas_; // of the current game root, read on first use
    double acquire_ms_ = 0.0;             // TakeCost
    int acquired_ = 0;
    std::string atlas_missing_;
    std::unordered_map<std::string, std::shared_ptr<Entry>> entries_;
    std::string root_;
    RenderBackend *renderer_ = nullptr;
    bool changed_ = false;
    bool unavailable_logged_ = false;
};

// "left,top,right,bottom" in 0…1 with a non-empty rectangle; false for anything else.
bool ParseUv(const std::string &text, float uv[4])
{
    if (text.empty())
        return false;
    float parsed[4];
    if (std::sscanf(text.c_str(), "%f,%f,%f,%f", &parsed[0], &parsed[1], &parsed[2], &parsed[3]) != 4)
        return false;
    for (const float v : parsed)
        if (!(v >= 0.0f && v <= 1.0f))
            return false;
    if (parsed[0] == parsed[2] || parsed[1] == parsed[3])
        return false;
    std::copy(std::begin(parsed), std::end(parsed), uv);
    return true;
}

class GameImageElement final : public ShadowedElement
{
  public:
    explicit GameImageElement(const Rml::String &tag) : ShadowedElement(tag)
    {
    }

  protected:
    void OnAttributeChange(const Rml::ElementAttributes &changed) override
    {
        Rml::Element::OnAttributeChange(changed);
        if (changed.count("texture"))
        {
            entry_.reset();
            atlas_reason_.clear();
            atlas_ = AtlasPicture();
            renderer_texture_ = {};
        }
        built_size_ = {-1, -1};
    }

    // A picture the renderer already has: its slot is marked before it is first drawn, with no frame of the
    // placeholder.
    void OnChildAdd(Rml::Element *child) override
    {
        Rml::Element::OnChildAdd(child);
        if (child == this)
            Resolve();
    }

    void OnUpdate() override
    {
        Rml::Element::OnUpdate();
        Resolve();
    }

    // The picture's state now, told to its slot by the slot's classes.
    void Resolve()
    {
        std::string texture = GetAttribute<Rml::String>("texture", "");
        const bool portrait = texture.starts_with(storm::kLargePortrait);
        const bool by_atlas = portrait || texture.starts_with(kAtlas);
        if (!entry_ && by_atlas && atlas_reason_.empty() && Store::Get().HasRoot())
        {
            if (portrait
                    ? Store::Get().Portrait(texture.substr(std::strlen(storm::kLargePortrait)), atlas_, atlas_reason_)
                    : Store::Get().Atlas(texture.substr(kAtlas.size()), atlas_, atlas_reason_))
                entry_ = Store::Get().Request(atlas_.texture);
        }
        else if (!entry_ && !by_atlas && !texture.empty())
            entry_ = Store::Get().Request(texture);
        if (entry_)
            Store::Get().Poll(by_atlas ? atlas_.texture : texture, *entry_);
        if (entry_ && entry_->state == State::Loading)
            RequestUpdate(); // polled until the renderer has it or refuses it
        const State state = entry_                                ? entry_->state
                            : by_atlas && !Store::Get().HasRoot() ? State::Unavailable
                                                                  : State::Loading;
        std::string reason;
        float scratch_uv[4];
        if (!atlas_reason_.empty())
            reason = atlas_reason_;
        else if (by_atlas)
            reason = state == State::Missing ? entry_->reason : std::string();
        else if (state == State::Missing)
            reason = entry_->reason;
        else if (state == State::Ready && !GetAttribute<Rml::String>("uv", "").empty() &&
                 !ParseUv(GetAttribute<Rml::String>("uv", ""), scratch_uv))
            reason = "uv \"" + GetAttribute<Rml::String>("uv", "") + "\" is not left,top,right,bottom in 0..1";
        else if (state == State::Ready &&
                 !AtlasCell(GetAttribute<int>("cell", 0), GetAttribute<int>("grid", 4), nullptr))
            reason = "cell outside the " + std::to_string(GetAttribute<int>("grid", 4)) + "x" +
                     std::to_string(GetAttribute<int>("grid", 4)) + " atlas";
        else if (state == State::Unavailable && Store::Get().FirstUnavailable())
        {
            Rml::Log::Message(Rml::Log::LT_INFO,
                              "Game pictures unavailable (no picture source or game root): placeholders stay");
        }
        const bool ready = state == State::Ready && reason.empty();
        const bool missing = !reason.empty();
        if (missing && !logged_)
        {
            logged_ = true;
            Rml::Log::Message(Rml::Log::LT_ERROR, "Game picture %s#%d missing: %s",
                              GetAttribute<Rml::String>("texture", "").c_str(), GetAttribute<int>("cell", 0),
                              reason.c_str());
        }
        shown_ = ready;
        // Checked on the parent itself every update: a template patch of the parent (a new
        // model revision) rewrites its class attribute and drops these classes.
        if (Rml::Element *parent = GetParentNode())
        {
            const bool change =
                parent->IsClassSet("has-image") != ready || parent->IsClassSet("image-missing") != missing;
            parent->SetClass("has-image", ready);
            parent->SetClass("image-missing", missing);
            // The parent was updated before this child in this pass: its new class takes
            // effect in the next update, which an idle host would otherwise never run.
            if (change)
                if (Rml::Context *context = GetContext())
                    context->RequestNextUpdate(0.0);
        }
    }

    void OnRender() override
    {
        ShadowedElement::OnRender();
        Rml::RenderManager *manager = GetRenderManager();
        if (!manager || !entry_ || !shown_)
            return;
        const Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
        if (size.x < 1.0f || size.y < 1.0f)
            return;
        if (!renderer_texture_)
            renderer_texture_ = manager->LoadTexture(
                GamePictureSource(atlas_.texture.empty() ? GetAttribute<Rml::String>("texture", "") : atlas_.texture));
        const float opacity = GetComputedValues().opacity();
        const Rml::CornerSizes radii = GetComputedValues().border_radius();
        const float grey = std::clamp(GetProperty(g_grey)->Get<float>(), 0.0f, 1.0f);
        if (size != built_size_ || opacity != built_opacity_ || radii != built_radii_ || grey != built_grey_)
        {
            float uv[4];
            if (!atlas_.texture.empty())
                std::copy(std::begin(atlas_.uv), std::end(atlas_.uv), uv);
            else if (!ParseUv(GetAttribute<Rml::String>("uv", ""), uv))
                AtlasCell(GetAttribute<int>("cell", 0), GetAttribute<int>("grid", 4), uv);
            Rml::Vector2f uv0 = {uv[0], uv[1]}, uv1 = {uv[2], uv[3]};
            Rml::Vector2f origin = {0, 0}, extent = size;
            // fit="contain" keeps the picture's proportions inside the box, "cover" fills the
            // box and crops the picture's middle; without it the picture is stretched.
            const std::string fit = GetAttribute<Rml::String>("fit", "");
            const Rml::Vector2i pixels = renderer_texture_.GetDimensions();
            const float picture = pixels.y && uv1.y != uv0.y
                                      ? (pixels.x * std::abs(uv1.x - uv0.x)) / (pixels.y * std::abs(uv1.y - uv0.y))
                                      : 0.0f;
            const float box = size.x / size.y;
            if (fit == "contain" && picture > 0.0f)
            {
                extent =
                    picture > box ? Rml::Vector2f{size.x, size.x / picture} : Rml::Vector2f{size.y * picture, size.y};
                origin = (size - extent) * 0.5f;
            }
            else if (fit == "cover" && picture > 0.0f)
            {
                const Rml::Vector2f span = uv1 - uv0;
                const Rml::Vector2f keep =
                    picture > box ? Rml::Vector2f{box / picture, 1.0f} : Rml::Vector2f{1.0f, picture / box};
                uv0 = uv0 + span * (Rml::Vector2f{1.0f, 1.0f} - keep) * 0.5f;
                uv1 = uv0 + span * keep;
            }
            Rml::Mesh mesh = geometry_.Release(Rml::Geometry::ReleaseMode::ClearMesh);
            Rml::MeshUtilities::GenerateQuad(mesh, origin, extent,
                                             Rml::Colourb(255, 255, 255, 255).ToPremultiplied(opacity), uv0, uv1);
            geometry_ = manager->MakeGeometry(std::move(mesh));
            shader_ = {};
            if (grey > 0.0f || std::ranges::any_of(radii, [](float radius) { return radius > 0.0f; }))
            {
                // The element's pixel of a texture coordinate; the corners are those of the picture drawn.
                const Rml::Vector2f scale = extent / (uv1 - uv0), offset = origin - uv0 * scale;
                const Rml::Vector2f half = extent * 0.5f, centre = origin + half;
                const float most = std::min(half.x, half.y);
                shader_ = manager->CompileShader(
                    "ui-picture",
                    Rml::Dictionary{{"map", Rml::Variant(Rml::Vector4f(scale.x, scale.y, offset.x, offset.y))},
                                    {"box", Rml::Variant(Rml::Vector4f(centre.x, centre.y, half.x, half.y))},
                                    {"radii", Rml::Variant(Rml::Vector4f(std::min(radii[0], most), std::min(radii[1], most),
                                                                         std::min(radii[2], most), std::min(radii[3], most)))},
                                    {"grey", Rml::Variant(Rml::Vector4f(grey, 0.0f, 0.0f, 0.0f))}});
            }
            built_size_ = size;
            built_opacity_ = opacity;
            built_radii_ = radii;
            built_grey_ = grey;
        }
        geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content), renderer_texture_, shader_);
    }

  private:
    std::shared_ptr<Entry> entry_;
    AtlasPicture atlas_;       // set when the texture attribute is an atlas reference
    std::string atlas_reason_; // why the reference could not be resolved
    Rml::Texture renderer_texture_;
    Rml::Geometry geometry_;
    Rml::CompiledShader shader_; // none: drawn square and in its colours
    Rml::Vector2f built_size_ = {-1, -1};
    float built_opacity_ = -1.0f;
    Rml::CornerSizes built_radii_{};
    float built_grey_ = 0.0f;
    bool shown_ = false;
    bool logged_ = false;
};

} // namespace

bool AtlasCell(int cell, int grid, float uv[4])
{
    // Cells are numbered 1…grid² by rows; 0 (no cell) means the whole texture.
    if (grid < 1 || cell < 0 || cell > grid * grid)
        return false;
    if (uv)
    {
        uv[0] = uv[1] = 0.0f, uv[2] = uv[3] = 1.0f;
        if (cell > 0)
        {
            const float step = 1.0f / static_cast<float>(grid);
            uv[0] = static_cast<float>((cell - 1) % grid) * step, uv[1] = static_cast<float>((cell - 1) / grid) * step;
            uv[2] = uv[0] + step, uv[3] = uv[1] + step;
        }
    }
    return true;
}

void RegisterGameImageElement()
{
    g_grey = Rml::StyleSheetSpecification::RegisterProperty("picture-grey", "0", true, false)
                 .AddParser("number")
                 .GetId();
    static Rml::ElementInstancerGeneric<GameImageElement> instancer;
    Rml::Factory::RegisterElementInstancer("ui-game-image", &instancer);
}

std::string GameTheme(const std::string &game_root)
{
    const auto exists = [&](const std::string &path) {
        std::filesystem::path found;
        return ResolvePath(game_root, path, found);
    };
    if (game_root.empty() || !exists("resource"))
        return {};
    return std::string(storm::gameProfileFacts(storm::detectGameProfile(exists, [](const std::string &reason) {
                           Rml::Log::Message(Rml::Log::LT_WARNING, "game theme: %s", reason.c_str());
                       })).key);
}

void StartGameImages(const std::string &game_root, RenderBackend *renderer)
{
    Store::Instance().emplace(game_root, renderer);
}

bool GameImagesChanged()
{
    return Store::Get().TakeChanged();
}

void TakeGameImageCost(double &ms, int &count)
{
    Store::Get().TakeCost(ms, count);
}

bool GameImagesPending()
{
    return Store::Get().Pending();
}

void ShutdownGameImages()
{
    Store::Instance().reset();
}

} // namespace storm::ui
