#include "host_impl.h"

#include "storm_ui/host_tools.h"
#include "elements.h"
#include "shadow_element.h"
#include "text_utf8.h"
#include "file_read.hpp"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include <stb/stb_image.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace storm::ui
{

namespace
{

// The design tokens' times (tokens.json "time") the runtime reads through Seconds: a pack without one does not start.
constexpr const char *kTimes[] = {"holdConfirmMs", "holdFlashMs", "tooltipMs",    "refuseMs",
                                  "toastLeave",    "alertMs",     "pickerFoldMs", "hintHoldMs",
                                  "repeatDelayMs", "repeatMs",    "repeatGrowMs", "repeatEachMs"};

class DirectorySource final : public FileSource
{
  public:
    explicit DirectorySource(std::string root) : root_(std::move(root))
    {
    }
    bool Read(const std::string &path, std::vector<uint8_t> &out) override
    {
        if (path.find("..") != std::string::npos)
            return false;
        auto bytes = io::ReadFile<std::vector<uint8_t>>(root_ + "/" + path);
        if (!bytes)
            return false;
        out = std::move(*bytes);
        return true;
    }

  private:
    std::string root_;
};

// The pack with the files of one theme in the place of the base's.
class ThemedSource final : public FileSource
{
  public:
    ThemedSource(FileSource &pack, const std::string &theme, const Json &paths)
        : pack_(pack), folder_("themes/" + theme + "/")
    {
        for (const Json &path : paths)
            own_.insert(path.get<std::string>());
    }
    bool Read(const std::string &path, std::vector<uint8_t> &out) override
    {
        return pack_.Read(own_.contains(path) ? folder_ + path : path, out);
    }

  private:
    FileSource &pack_;
    std::string folder_;
    std::set<std::string> own_;
};

bool ReadJson(FileSource &files, const std::string &path, Json &out, std::string *error)
{
    std::vector<uint8_t> bytes;
    if (!files.Read(path, bytes))
    {
        if (error)
            *error = "UI pack lacks " + path;
        return false;
    }
    out = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
    if (out.is_discarded())
    {
        if (error)
            *error = "UI pack: malformed " + path;
        return false;
    }
    return true;
}

// Every document of the context: counts its layout passes (FrameStats::laid_out), so that a
// re-layout of plain elements (not only of components) makes Prepare draw a frame.
class CountedDocument final : public Rml::ElementDocument
{
  public:
    CountedDocument(const Rml::String &tag, FrameStats &stats) : Rml::ElementDocument(tag), stats_(stats)
    {
    }

    // Lays everything out with nothing kept from the layouts before (patches/rmlui-layout-cache.patch).
    void LayOutAnew()
    {
        const std::function<void(Rml::Element *)> forget = [&](Rml::Element *element) {
            element->ClearLayoutCache();
            for (int i = 0; i < element->GetNumChildren(); ++i)
                forget(element->GetChild(i));
        };
        forget(this);
        Rml::Element::DirtyLayout();
        UpdateDocument();
    }

  protected:
    void OnLayoutStart() override // patches/rmlui-document-layout-start.patch
    {
        layout_started_ = std::chrono::steady_clock::now();
    }
    void OnLayout() override
    {
        Rml::ElementDocument::OnLayout();
        ++stats_.laid_out;
        ++stats_.layout_passes;
        stats_.layout_ms +=
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - layout_started_).count();
    }

  private:
    FrameStats &stats_;
    std::chrono::steady_clock::time_point layout_started_;
};

// The one live host of this process (Host::Create).
std::atomic<bool> g_host_alive{false};

} // namespace

class PackFiles final : public Rml::FileInterface
{
  public:
    explicit PackFiles(FileSource &source) : source_(source)
    {
    }

    Rml::FileHandle Open(const Rml::String &path) override
    {
        const std::optional<std::string> normal = Normalise(path);
        if (!normal)
        {
            Rml::Log::Message(Rml::Log::LT_ERROR, "UI pack path leaves the pack: %s", path.c_str());
            return 0;
        }
        auto file = std::make_unique<Opened>();
        if (!source_.Read(*normal, file->bytes))
            return 0;
        return reinterpret_cast<Rml::FileHandle>(file.release());
    }
    void Close(Rml::FileHandle handle) override
    {
        delete reinterpret_cast<Opened *>(handle);
    }
    size_t Read(void *buffer, size_t size, Rml::FileHandle handle) override
    {
        auto *file = reinterpret_cast<Opened *>(handle);
        const size_t count = std::min(size, file->bytes.size() - file->position);
        std::memcpy(buffer, file->bytes.data() + file->position, count);
        file->position += count;
        return count;
    }
    bool Seek(Rml::FileHandle handle, long offset, int origin) override
    {
        auto *file = reinterpret_cast<Opened *>(handle);
        const long base = origin == SEEK_SET   ? 0
                          : origin == SEEK_CUR ? static_cast<long>(file->position)
                                               : static_cast<long>(file->bytes.size());
        const long target = base + offset;
        if (target < 0 || static_cast<size_t>(target) > file->bytes.size())
            return false;
        file->position = static_cast<size_t>(target);
        return true;
    }
    size_t Tell(Rml::FileHandle handle) override
    {
        return reinterpret_cast<Opened *>(handle)->position;
    }

    // Collapses "a/../b" so that documents can link styles relative to themselves; nothing for a path that
    // leaves the pack.
    static std::optional<std::string> Normalise(const std::string &path);

  private:
    struct Opened
    {
        std::vector<uint8_t> bytes;
        size_t position = 0;
    };
    FileSource &source_;
};

std::optional<std::string> PackFiles::Normalise(const std::string &path)
{
    {
        std::vector<std::string> parts;
        size_t at = 0;
        while (at <= path.size())
        {
            size_t end = path.find('/', at);
            if (end == std::string::npos)
                end = path.size();
            const std::string part = path.substr(at, end - at);
            if (part == "..")
            {
                if (parts.empty())
                    return std::nullopt;
                parts.pop_back();
            }
            else if (!part.empty() && part != ".")
                parts.push_back(part);
            at = end + 1;
        }
        std::string out;
        for (const std::string &part : parts)
            out += (out.empty() ? "" : "/") + part;
        return out;
    }
}

namespace
{

// The pack's pictures by path (one host per process): their format and, from the pack's load until the first draw
// takes it, their decoded pixels (none for imagesOnDraw).
struct PackPicture
{
    PackFormat format = PackFormat::Rgba8;
    std::shared_ptr<const PackImage> decoded;
};
struct PackPictures
{
    FileSource *files = nullptr;
    std::map<std::string, PackPicture> pictures;
} g_pack;
std::atomic<size_t> g_pack_bytes{0};

// A picture of the pack decoded (Rgba8 premultiplied), counted in g_pack_bytes while it lives; null with the reason.
std::shared_ptr<const PackImage> DecodePackImage(FileSource &files, const std::string &path, PackFormat format,
                                                 std::string &error)
{
    const int channels = format == PackFormat::R8 ? 1 : format == PackFormat::Rg8 ? 2 : 4;
    std::vector<uint8_t> bytes;
    if (!files.Read(path, bytes))
    {
        error = "UI pack lacks " + path;
        return nullptr;
    }
    int width = 0, height = 0, stored = 0;
    stbi_uc *data =
        stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &stored, channels);
    if (!data)
    {
        error = "UI pack: " + path + " does not decode (" + stbi_failure_reason() + ")";
        return nullptr;
    }
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::shared_ptr<PackImage> image(new PackImage, [](PackImage *gone) {
        g_pack_bytes -= gone->pixels.size();
        delete gone;
    });
    image->width = width, image->height = height, image->format = format;
    image->pixels.assign(data, data + count * static_cast<size_t>(channels));
    stbi_image_free(data);
    g_pack_bytes += image->pixels.size();
    if (format == PackFormat::Rgba8)
        for (size_t i = 0; i < count; ++i)
        {
            unsigned char *pixel = &image->pixels[i * 4];
            for (int c = 0; c < 3; ++c)
                pixel[c] = static_cast<unsigned char>((pixel[c] * pixel[3] + 127) / 255);
        }
    return image;
}

// Decodes a picture of the pack into g_pack (its first draw takes it), refused when the device cannot sample it.
bool LoadPackImage(FileSource &files, const RenderBackend &backend, const std::string &path, PackFormat format,
                   std::string *error)
{
    std::string why;
    std::shared_ptr<const PackImage> image = DecodePackImage(files, path, format, why);
    if (image)
        why = backend.RefusedTexture(image->width, image->height, format);
    if (!why.empty())
    {
        if (error)
            *error = image ? "UI pack: " + path + " (" + std::to_string(image->width) + "x" +
                                 std::to_string(image->height) + "): " + why
                           : why;
        return false;
    }
    g_pack.pictures[path] = {format, std::move(image)};
    return true;
}

} // namespace

TextSigns ReadTextSigns(FileSource &files)
{
    std::string error;
    Json pack, signs;
    if (!ReadJson(files, "pack.json", pack, &error) ||
        !ReadJson(files, pack.value("signs", std::string()), signs, &error))
        throw std::runtime_error(error);
    const std::shared_ptr<const PackImage> sheet =
        DecodePackImage(files, signs.value("sheet", std::string()), PackFormat::R8, error);
    if (!sheet)
        throw std::runtime_error(error);
    TextSigns read;
    read.first = signs.value("first", 0u);
    read.icons = signs.value("icons", std::vector<std::string>());
    read.width = static_cast<uint32_t>(sheet->width), read.height = static_cast<uint32_t>(sheet->height);
    if (read.width != read.height * read.icons.size())
        throw std::runtime_error("UI pack: the sheet of the signs is not a cell for each of its icons");
    read.alpha = sheet->pixels;
    return read;
}

double System::GetElapsedTime()
{
    if (clock)
        return clock();
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

bool System::LogMessage(Rml::Log::Type type, const Rml::String &message)
{
#if defined(__ANDROID__)
    const int priority = type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT ? ANDROID_LOG_ERROR
                         : type == Rml::Log::LT_WARNING                            ? ANDROID_LOG_WARN
                                                                                   : ANDROID_LOG_INFO;
    __android_log_print(priority, "StormUi", "%s", message.c_str());
#else
    std::fprintf(stderr, "[ui %d] %s\n", static_cast<int>(type), message.c_str());
#endif
    if (sink)
        sink(type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT ? LogLevel::Error
             : type == Rml::Log::LT_WARNING                            ? LogLevel::Warning
                                                                       : LogLevel::Info,
             message);
    return true;
}

class CountedDocumentInstancer final : public Rml::ElementInstancer
{
  public:
    explicit CountedDocumentInstancer(FrameStats &stats) : stats_(stats)
    {
    }
    Rml::ElementPtr InstanceElement(Rml::Element *, const Rml::String &tag, const Rml::XMLAttributes &) override
    {
        return Rml::ElementPtr(new CountedDocument(tag, stats_));
    }
    void ReleaseElement(Rml::Element *element) override
    {
        delete element;
    }

  private:
    FrameStats &stats_;
};

HostImpl::~HostImpl()
{
    captures_.clear();
    taken_off_.clear();
    ticking_.clear();
    router_.reset();
    hud_.reset();
    if (context_)
    {
        context_->UnloadAllDocuments();
        Rml::RemoveContext(context_->GetName());
    }
    ShutdownGameImages();
    ResetDrawElements();
    g_pack = {};
    if (initialised_)
        Rml::Shutdown();
    registry_.reset();
    g_host_alive = false;
}

bool HostImpl::Start(const Config &config, std::string *error)
{
    config_ = config;
    system_.clock = config.clock;
    system_.sink = config.on_log;
    if (!config.files)
    {
        if (error)
            *error = "no UI pack";
        return false;
    }
    backend_ = config.backend;
    if (!backend_)
    {
        if (error)
            *error = "no render backend given";
        return false;
    }
    Rml::SetSystemInterface(&system_);
    Json pack;
    if (!ReadJson(*config.files, "pack.json", pack, error))
        return false;
    if (!config.theme.empty())
    {
        const Json themes = pack.value("themes", Json::object());
        if (const auto theme = themes.find(config.theme); theme != themes.end())
        {
            themed_ = std::make_unique<ThemedSource>(*config.files, config.theme, *theme);
            config_.files = themed_.get();
            if (!ReadJson(*config_.files, "pack.json", pack, error)) // its own fonts, when it has them
                return false;
        }
        else
            Rml::Log::Message(Rml::Log::LT_WARNING, "the UI pack has no theme '%s': the base look is shown",
                              config.theme.c_str());
    }
    files_ = std::make_unique<PackFiles>(*config_.files);
    Rml::SetFileInterface(files_.get());
    renderer_ = std::make_unique<FrameRenderer>(backend_->Interface(), counters_);
    renderer_->Record(config.verify_unchanged);
    Rml::SetRenderInterface(renderer_.get());
    if (!Rml::Initialise())
    {
        if (error)
            *error = "RmlUi failed to start";
        return false;
    }
    initialised_ = true;
    document_instancer_ = std::make_unique<CountedDocumentInstancer>(counters_);
    Rml::Factory::RegisterElementInstancer("body", document_instancer_.get());

    Json components, icons;
    const std::string icons_path = pack.value("icons", std::string("icon-atlas/atlas.json"));
    if (!ReadJson(*config_.files, pack.value("components", std::string("components.json")), components, error) ||
        !ReadJson(*config_.files, icons_path, icons, error))
        return false;
    // The pack's pictures and the icon atlas's pages, decoded now: a first draw only uploads them.
    g_pack = {config_.files, {}};
    for (const Json &image : pack.value("images", Json::array()))
        if (!LoadPackImage(*config_.files, *backend_, image.get<std::string>(), PackFormat::Rgba8, error))
            return false;
    // A picture only an application screen shows (its front page's): decoded by its first draw, never in the game.
    for (const Json &image : pack.value("imagesOnDraw", Json::array()))
        g_pack.pictures[image.get<std::string>()] = {PackFormat::Rgba8, nullptr};
    const std::string icon_dir = icons_path.substr(0, icons_path.rfind('/') + 1);
    for (const Json &page : icons.value("pages", Json::array()))
    {
        const std::string file = icon_dir + page.at("file").get<std::string>();
        const int channels = page.at("channels").get<int>();
        const PackFormat format = channels == 1 ? PackFormat::R8 : channels == 2 ? PackFormat::Rg8 : PackFormat::Rgba8;
        if (!LoadPackImage(*config_.files, *backend_, file, format, error))
            return false;
    }
    settings_ = pack.value("settings", Json::object());
    for (const char *token : kTimes)
        if (!settings_.contains(token) || !settings_[token].is_number())
        {
            if (error)
                *error = std::string("UI pack: the design tokens have no time ") + token;
            return false;
        }
    RegisterBuiltinBehaviors();
    RegisterShadows();
    RegisterDrawElements();
    RegisterIconElement();
    RegisterGameImageElement();
    LoadIconPack(icons, icon_dir);
    registry_ = std::make_unique<ComponentRegistry>(*this);
    if (!registry_->Load(components, error))
        return false;
    StartGameImages(config.game_root, backend_);

    bool fallback = true;
    const Json fonts = pack.value("fonts", Json::array());
    for (const Json &font : fonts)
    {
        if (!Rml::LoadFontFace(font.get<std::string>(), fallback))
            Rml::Log::Message(Rml::Log::LT_ERROR, "Font %s failed to load", font.get<std::string>().c_str());
        fallback = false;
    }
    // The signs of the text: characters no face of the pack has, so every one falls back to theirs.
    if (const std::string path = pack.value("signs", std::string()); !path.empty())
    {
        Json signs;
        if (!ReadJson(*config_.files, path, signs, error))
            return false;
        const std::string face = signs.value("face", std::string());
        if (!Rml::LoadFontFace(face, true))
            Rml::Log::Message(Rml::Log::LT_ERROR, "Font %s failed to load", face.c_str());
    }

    backend_->SetViewport(config.width, config.height);
    context_ = Rml::CreateContext("storm-ui", {config.width, config.height});
    if (!context_)
    {
        if (error)
            *error = "RmlUi context failed";
        return false;
    }
    display_density_ = config.density;
    config_.density = LayoutDensity();
    context_->SetDensityIndependentPixelRatio(config_.density);
    // UI strings: one table per shipped language, chosen by the game language.
    const Json string_files = pack.value("strings", Json::object());
    for (const auto &entry : string_files.items())
    {
        Json table;
        if (!ReadJson(*config_.files, entry.value().get<std::string>(), table, error))
            return false;
        strings_[entry.key()] = std::move(table);
    }
    SetTemplateStrings([this](const std::string &key) { return Text(key); });
    screen_path_ = pack.value("screen", std::string());
    // The HUD: its document and where the elements of every scene sit. A pack that
    // names a layout must hold a readable one; a pack without a HUD (none shipped
    // today) answers every HUD state with an error.
    hud_path_ = pack.value("hud", std::string());
    const std::string layout_path = pack.value("hudLayout", std::string());
    if (!layout_path.empty())
    {
        Json layout;
        if (!ReadJson(*config_.files, layout_path, layout, error) || !hud::ParseLayout(layout, layout_, error))
            return false;
    }
    hud_ = std::make_unique<hud::Hud>(*this);
    router_ = std::make_unique<screens::Router>(*this);
    if (config_.game_hud)
        router_->AttachHud(hud_.get());
    overlay_path_ = pack.value("overlay", std::string());
    if (!overlay_path_.empty())
    {
        overlay_ = LoadPackDocument(overlay_path_);
        if (overlay_)
            overlay_->Show();
    }
    // What Prewarm makes; a pack without the list has nothing made ahead (and says so when asked).
    if (const std::string list_path = pack.value("prewarm", std::string()); !list_path.empty())
    {
        Json list;
        if (!ReadJson(*config_.files, list_path, list, error))
            return false;
        if (!list.is_object() || !list.value("fonts", Json()).is_array() ||
            !list.value("layoutWidth", Json()).is_number() || list["layoutWidth"].get<double>() <= 0.0)
        {
            if (error)
                *error = list_path + ": expected {layoutWidth, fonts: [font uses]}";
            return false;
        }
        prewarm_width_ = list["layoutWidth"].get<double>();
        std::string why;
        for (const Json &entry : list["fonts"])
        {
            FontUse use;
            if (!ParseFontUse(entry, use, why))
            {
                if (error)
                    *error = list_path + ": " + why;
                return false;
            }
            font_uses_.push_back(std::move(use));
        }
    }
    return true;
}

void HostImpl::Prewarm()
{
    if (font_uses_.empty())
    {
        if (!prewarm_reported_)
            Error("UI prewarm: the pack lists nothing to make ahead (pack.json prewarm)");
        prewarm_reported_ = true;
        return;
    }
    const float ratio = context_->GetDensityIndependentPixelRatio();
    if (prewarm_language_ != language_ || prewarm_ratio_ != ratio)
    {
        prewarm_language_ = language_;
        prewarm_ratio_ = ratio;
        std::string strings;
        if (const auto table = strings_.find(language_); table != strings_.end())
            for (const auto &entry : table->second.items())
                if (entry.value().is_string())
                    strings += entry.value().get<std::string>();
        warmer_.Reset(font_uses_, BlockSample(strings), ratio,
                      static_cast<double>(config_.width) / ratio / prewarm_width_);
        // The style sheets of the screens' document are parsed and compiled with the first one loaded, for all of them
        // (patches/rmlui-shared-style-sheets.patch).
        if (Rml::ElementDocument *screens = screen_path_.empty() ? nullptr : LoadPackDocument(screen_path_))
            screens->Close();
    }
    if (warmer_.Done())
        return;
    // Its textures are not the frame's: counted apart, the frame's own counters as they were.
    const int textures = counters_.textures;
    const size_t bytes = counters_.texture_bytes;
    const double texture_ms = counters_.texture_ms;
    double spent = 0.0, slowest = 0.0;
    renderer_->OnTextureMade([this](Rml::TextureHandle texture) { backend_->Upload(texture); });
    while (!warmer_.Done())
    {
        double made_ms = 0.0;
        std::string error;
        warmer_.Step(context_->GetRenderManager(), made_ms, error);
        if (!error.empty())
            Error(error);
        spent += made_ms;
        slowest = std::max(slowest, made_ms);
    }
    renderer_->OnTextureMade({});
    char line[256];
    std::snprintf(line, sizeof line,
                  "UI prewarm: %zu font uses made for '%s' at %.3f px/dp in %.0f ms (slowest %.1f ms); %d "
                  "textures, %zu KB",
                  warmer_.Count(), language_.c_str(), static_cast<double>(ratio), spent, slowest,
                  counters_.textures - textures, (counters_.texture_bytes - bytes) / 1024);
    Log(line);
    counters_.textures = textures;
    counters_.texture_bytes = bytes;
    counters_.texture_ms = texture_ms;
}

bool HostImpl::LoadDocument(const std::string &path)
{
    game_interface_ = false;
    game_screen_.clear();
    router_->CloseInterface();
    const bool opened = OpenDocument(path);
    PublishTouchMap();
    return opened;
}

// Every pack document: debug builds (Config::show_errors) mark its root `ui-debug`, the one switch
// for the inline marks of a broken component (the `.ui-debug .ui-error` stripes of the pack's
// stylesheet, the crossed icon of icons.cpp). Release builds draw nothing in their place; the
// error itself is logged in both.
Rml::ElementDocument *HostImpl::LoadPackDocument(const std::string &path)
{
    Rml::ElementDocument *document = context_->LoadDocument(path);
    if (document && config_.show_errors)
        document->SetClass(kDebugMarksClass, true);
    return document;
}

bool HostImpl::OpenDocument(const std::string &path)
{
    changed_ = true;
    ForgetCaptures();
    screen_root_ = nullptr;
    if (document_)
    {
        document_->Close();
        document_ = nullptr;
    }
    document_ = LoadPackDocument(path);
    if (!document_)
        return false;
    ReportUnknownComponents(document_);
    document_->Show();
    if (overlay_)
        overlay_->PullToFront();
    return true;
}

void HostImpl::Resize(int width, int height, float density)
{
    changed_ = true;
    config_.width = width;
    config_.height = height;
    display_density_ = density;
    config_.density = LayoutDensity(); // every dp of the layout and the touch slop
    backend_->SetViewport(width, height);
    context_->SetDimensions({width, height});
    context_->SetDensityIndependentPixelRatio(config_.density);
    ApplySafeArea(); // the insets came in the display's dp
}

// The display's density by the player's UI size, less where the short side would keep under Config::min_layout_dp.
float HostImpl::LayoutDensity() const
{
    const float density = display_density_ * ui_scale_;
    const int short_side = std::min(config_.width, config_.height);
    if (config_.min_layout_dp <= 0 || short_side <= 0)
        return density;
    return std::min(density, static_cast<float>(short_side) / static_cast<float>(config_.min_layout_dp));
}

float HostImpl::LayoutScale() const
{
    return display_density_ > 0.0f && config_.density > 0.0f ? config_.density / display_density_ : 1.0f;
}

void HostImpl::SetDisplayOptions(float ui_scale, float hud_button_opacity, bool left_handed)
{
    if (left_handed != left_handed_)
    {
        left_handed_ = left_handed;
        // Mounted anew with the other placement and props: restyling the mounted elements in place left the
        // touch regions of their parts at the old place (RmlUi keeps a child's absolute offset until it
        // lays it out itself), so every element is created again. A held control is released first.
        if (hud_document_ && hud_document_->IsVisible())
            HideHud();
        if (hud_)
            hud_->Rebuild();
    }
    if (ui_scale != ui_scale_)
    {
        ui_scale_ = ui_scale;
        Resize(config_.width, config_.height, display_density_);
    }
    if (hud_button_opacity != hud_button_opacity_)
    {
        hud_button_opacity_ = hud_button_opacity;
        ApplyHudButtonOpacity();
    }
}

void HostImpl::SetSafeArea(float left, float top, float right, float bottom)
{
    display_safe_ = {left, top, right, bottom};
    ApplySafeArea();
}

// «Прозрачность кнопок»: a class on the HUD document's body the HUD buttons' style answers,
// hud-buttons-<opacity percent> (none at full opacity; the pack styles each offered step).
void HostImpl::ApplyHudButtonOpacity()
{
    if (!hud_document_)
        return;
    if (!hud_button_class_.empty())
        hud_document_->SetClass(hud_button_class_, false);
    const int percent = static_cast<int>(std::lround(hud_button_opacity_ * 100.0f));
    hud_button_class_ = percent >= 100 ? std::string() : "hud-buttons-" + std::to_string(percent);
    if (!hud_button_class_.empty())
        hud_document_->SetClass(hud_button_class_, true);
    changed_ = true;
}

// The insets in the layout's dp: the display's dp shrink by the player's UI scale.
void HostImpl::ApplySafeArea()
{
    const auto [left, top, right, bottom] = display_safe_;
    const float scale = LayoutScale();
    const Json safe = {
        {"left", left / scale}, {"top", top / scale}, {"right", right / scale}, {"bottom", bottom / scale}};
    if (safe == safe_)
        return;
    safe_ = safe;
    changed_ = true;
    // Rebuild every component: the insets reach the templates through their scope.
    std::vector<Rml::Element *> pending = {document_, overlay_, hud_document_};
    while (!pending.empty())
    {
        Rml::Element *element = pending.back();
        pending.pop_back();
        if (!element)
            continue;
        if (auto *component = dynamic_cast<ComponentElement *>(element))
            component->SetProps(Json::object());
        for (int i = 0; i < element->GetNumChildren(); ++i)
            pending.push_back(element->GetChild(i));
    }
    PlaceToasts();
}

bool HostImpl::Prepare(double &delay)
{
    const auto started = std::chrono::steady_clock::now();
    const double style_before = counters_.style_ms;
    taken_off_.clear();
    const double now = system_.GetElapsedTime();
    // A list in motion after the finger left: placed where it is at this frame's time.
    if (scroll_.Update(now))
        changed_ = true;
    const std::vector<Rml::ObserverPtr<Rml::Element>> ticking = ticking_;
    for (const auto &entry : ticking)
        if (auto *component = static_cast<ComponentElement *>(entry.get()))
            component->Tick(now);
    ExpireToasts(now);
    ReleaseHeldMessages();
    const bool images = GameImagesChanged();
    const double routing = config_.game_hud ? std::min(router_->Tick(), hud_->Tick()) : router_->Tick();

    // An animation or transition running before this update moves what is drawn in it, its last step too (after
    // which the context asks for no further update).
    const bool animated = context_->GetNextUpdateDelay() <= 0.0;
    UpdateContext();
    // A screen or scene its components cannot draw is replaced before this frame shows it half bound; what replaces
    // it failing too closes the interface or turns the scene off (no third pass is needed).
    for (int pass = 0; pass < 2 && TakeComponentFailures(); ++pass)
        UpdateContext();
    // Scroll edges move only with a layout, a touch or a scroll in motion (its last step too): the walk over
    // every element is skipped on frames without any of them.
    const bool moved = changed_ || animated || counters_.laid_out > 0 || context_->GetNextUpdateDelay() <= 0.0;
    const bool edges = moved && ScrollEdgesChanged(context_->GetRootElement());
    const bool clamps = TextClampsChanged() || edges;
    const bool header = moved && ScreenHeaderMoved();
    // Components that measure their layout (columns) set styles from it.
    bool measured = SettleLaidOutComponents();
    if (edges)
        regions_moved_ = true; // a scroll moved what is drawn without a layout
    // clamped text was re-cut for a new width, a scrolling edge changed, the toasts moved under a header
    const bool relaid = clamps || measured || header;
    if (relaid)
        UpdateContext();
    // A fitted text can move the box of another (the dialogue's replies bound its speech, the speech its sheet): the
    // frame shows the last of them.
    for (int pass = 0; clamps && pass < 4 && TextClampsChanged(); ++pass)
        UpdateContext();
    // A measurement is drawn with the layout it makes. Measuring settles in one more pass
    // (a scrollbar it adds: two); one that keeps changing is an error of the component.
    for (int pass = 1; measured && pass <= 2; ++pass)
        if ((measured = SettleLaidOutComponents()))
            UpdateContext();
    if (measured && SettleLaidOutComponents())
        Rml::Log::Message(Rml::Log::LT_ERROR,
                          "UI: a component's measured layout does not settle (it changes on every pass)");
    // A pass above laid out again (re-cut text, a measurement): a list's height can have changed with
    // it, so its scroll edge and fade are placed from that layout, in this frame (else the frame showed the fade
    // where the layout before had it, and the next one moved it).
    if (relaid)
        for (int pass = 0; pass < 2 && ScrollEdgesChanged(context_->GetRootElement()); ++pass)
            UpdateContext();
    if (focus_.on && PlaceFocusRing())
        UpdateContext();
    // Debug and contract hosts: what a game interface's screen draws for a tap is mapped (else the tap would be
    // reported only when the player makes it, and do nothing).
    if (screen_root_ && counters_.touched > 0 && (config_.show_errors || config_.check_taps))
        CheckTaps(screen_root_);
    if (config_.log_taps && (moved || counters_.touched > 0))
        LogTaps();
    delay = context_->GetNextUpdateDelay();
    // What makes the shown frame out of date: input and host calls (changed_), component
    // rebuilds that changed elements (a render equal to the shown one changes nothing),
    // layout, ticking behaviours, animations and transitions, game
    // pictures that arrived, re-cut text.
    if (images || clamps || !ticking_.empty() || animated || delay <= 0.0 || counters_.touched > 0 ||
        counters_.laid_out > 0)
        changed_ = true;
    if (changed_)
        delay = 0.0;
    else if (GameImagesPending())
        delay = std::min(delay, 0.05); // a decoded picture is shown on the next frame
    delay = std::min(delay, routing);
    for (const Toast_ &toast : toasts_)
        if (toast.held < 0.0)
            delay = std::min(
                delay, std::max(0.0, (toast.leaving >= 0.0 ? toast.leaving + ToastLeaveSeconds() : toast.until) - now));
    TakeGameImageCost(counters_.picture_ms, counters_.pictures);
    if (tracer_.Active())
        Traced(tracer_.Poll(system_.GetElapsedTime(), opening_ != Opening::None || router_->Answering()));
    const bool draw = changed_ || !drawn_;
    if (draw)
        counters_.update_ms += Milliseconds(started, std::chrono::steady_clock::now());
    else
    {
        // Nothing to draw: this pass is not part of the next frame's cost (a thousand idle
        // passes summed made a tap's frame look like it took a second of styles).
        counters_.style_ms = style_before;
        if (switch_.drawn)
            ReportSwitch(true); // nothing more to draw: the screen has settled
        // The frame on the screen still shows everything: acknowledgements that wait
        // for a drawn frame are given for it.
        hud_->Drawn(false);
        PublishTouchMap(true);
        ReleaseHeld();
    }
    return draw;
}

// Context::Update, its time split for FrameStats: layout (the documents' own hooks), component
// rebuilds and game pictures (theirs); the rest is styles.
void HostImpl::UpdateContext()
{
    TakeGameImageCost(counters_.picture_ms, counters_.pictures);
    const double rebuilt = counters_.rebuild_ms, acquired = counters_.picture_ms, laid_out = counters_.layout_ms;
    const auto started = std::chrono::steady_clock::now();
    context_->Update();
    const double ms = Milliseconds(started, std::chrono::steady_clock::now());
    TakeGameImageCost(counters_.picture_ms, counters_.pictures); // acquired in their elements' update
    counters_.style_ms += std::max(0.0, ms - (counters_.rebuild_ms - rebuilt) - (counters_.picture_ms - acquired) -
                                            (counters_.layout_ms - laid_out));
}

// Config::verify_unchanged: the layout just drawn, much of it kept from the layouts before, is the one that laying
// everything out anew gives.
void HostImpl::VerifyLayout()
{
    struct Laid
    {
        Rml::Element *element;
        Rml::Vector2f position, size, scroll_size;
    };
    const FrameStats counters = counters_;
    bool mislaid = false;
    for (int i = 0; i < context_->GetNumDocuments(); ++i)
    {
        auto *document = static_cast<CountedDocument *>(context_->GetDocument(i));
        std::vector<Laid> kept;
        const std::function<void(Rml::Element *)> note = [&](Rml::Element *element) {
            if (element->GetDisplay() == Rml::Style::Display::None)
                return;
            kept.push_back({element,
                            element->GetAbsoluteOffset(Rml::BoxArea::Border),
                            element->GetBox().GetSize(Rml::BoxArea::Border),
                            {element->GetScrollWidth(), element->GetScrollHeight()}});
            for (int child = 0; child < element->GetNumChildren(); ++child)
                note(element->GetChild(child));
        };
        note(document);
        document->LayOutAnew();
        for (const Laid &laid : kept)
        {
            const Rml::Vector2f position = laid.element->GetAbsoluteOffset(Rml::BoxArea::Border);
            const Rml::Vector2f size = laid.element->GetBox().GetSize(Rml::BoxArea::Border);
            const Rml::Vector2f scroll_size(laid.element->GetScrollWidth(), laid.element->GetScrollHeight());
            if (position == laid.position && size == laid.size && scroll_size == laid.scroll_size)
                continue;
            Error("UI layout kept from an earlier one is not what a new one gives: " +
                  laid.element->GetAddress(true, true) +
                  Rml::CreateString(" at %g,%g size %g,%g contents %g,%g; anew at %g,%g size %g,%g contents %g,%g",
                                    laid.position.x, laid.position.y, laid.size.x, laid.size.y, laid.scroll_size.x,
                                    laid.scroll_size.y, position.x, position.y, size.x, size.y, scroll_size.x,
                                    scroll_size.y));
            mislaid = true;
            break;
        }
    }
    counters_ = counters;
    counters_.mislaid = mislaid;
}

double HostImpl::Frame()
{
    double delay = 0.0;
    Prepare(delay);
    Draw();
    return delay;
}

void HostImpl::Draw()
{
    const bool unchanged = !changed_ && drawn_;
    const auto updated = std::chrono::steady_clock::now();
    renderer_->BeginFrame();
    backend_->BeginFrame(true);
    context_->Render();
    backend_->EndFrame();
    renderer_->EndFrame();
    counters_.render_ms += Milliseconds(updated, std::chrono::steady_clock::now());
    counters_.mispredicted = config_.verify_unchanged && unchanged && renderer_->FrameHash() != shown_hash_;
    if (counters_.mispredicted)
        Error("UI frame predicted unchanged drew something else: a change that does not ask for a frame; " +
              renderer_->Difference());
    shown_hash_ = renderer_->FrameHash();
    // Textures made while drawing (a font atlas that grew for new glyphs) make RmlUi re-encode meshes and re-apply its
    // clip state in the next frame: that frame is drawn too.
    changed_ = counters_.textures > 0;
    drawn_ = true;
    if (config_.verify_unchanged && counters_.laid_out > 0)
        VerifyLayout();
    counters_.number = last_frame_.number + 1;
    counters_.shown = Shown();
    if (tracer_.Active())
        tracer_.Presented(TraceContent(counters_.shown));
    ReportSwitch(false);
    ReportSlowFrame();
    last_frame_ = counters_;
    counters_ = FrameStats(); // what happens until the next frame counts for it
    hud_->Drawn(true);
    if (last_frame_.laid_out > 0 || last_frame_.touched > 0)
        regions_moved_ = true; // boxes moved, or elements came, went or changed their classes
    PublishTouchMap(true);
    ReleaseHeld();
}

FrameStats HostImpl::LastFrameStats() const
{
    return last_frame_;
}

bool HostImpl::SetProps(const std::string &element_id, const std::string &json)
{
    changed_ = true;
    Rml::Element *element = document_ ? document_->GetElementById(element_id) : nullptr;
    auto *component = dynamic_cast<ComponentElement *>(element);
    const Json props = Json::parse(json, nullptr, false);
    if (!component || !props.is_object())
        return false;
    component->SetProps(props);
    return true;
}

void HostImpl::ScrollTo(const std::string &element_id)
{
    changed_ = true;
    if (Rml::Element *element = document_ ? document_->GetElementById(element_id) : nullptr)
        element->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Start));
}

void HostImpl::SetLanguage(const std::string &game_language)
{
    static const char *const codes[][2] = {{"russian", "ru"}, {"english", "en"}, {"german", "de"},
                                           {"french", "fr"},  {"spanish", "es"}, {"italian", "it"}};
    std::string code;
    for (const auto &pair : codes)
        if (SameNode(game_language, pair[0]))
            code = pair[1];
    if (!strings_.count(code))
    {
        // A game language the pack has no strings for (a mod, an empty name): English,
        // and said so once per language.
        if (unknown_languages_.insert(game_language).second)
            Error("no UI strings for the game language '" + game_language + "'; using en");
        code = "en";
    }
    if (code != language_)
        TemplateStringsChanged(); // the templates' tr() texts follow
    language_ = code;
    static const char *const system_scripts[][2] = {{"chinese", "zh-Hans"}, {"japanese", "ja"}, {"korean", "ko"}};
    for (const auto &pair : system_scripts)
        if (SameNode(game_language, pair[0]))
            LoadSystemFace(pair[1]);
}

// The pack's fonts are for Latin and Cyrillic; a script of thousands of signs comes from the system. A second language
// of this kind in one run adds its face behind the first one's.
void HostImpl::LoadSystemFace(const std::string &tag)
{
    if (!system_faces_.insert(tag).second)
        return;
    const SystemFace face = config_.system_face ? config_.system_face(tag) : SystemFace{};
    auto file = face.path.empty() ? std::nullopt : io::ReadFile<std::vector<uint8_t>>(face.path);
    if (!file)
    {
        Error("no system font for the language '" + tag + "'" + (face.path.empty() ? "" : ": " + face.path) +
              "; its letters are not drawn");
        return;
    }
    const std::vector<uint8_t> &data = system_font_files_.emplace_back(std::move(*file));
    if (!Rml::LoadFontFace({data.data(), data.size()}, "system-" + tag, Rml::Style::FontStyle::Normal,
                           Rml::Style::FontWeight::Normal, true, face.index))
        Error("the system font " + face.path + " failed to load; the letters of '" + tag + "' are not drawn");
}

std::string HostImpl::Text(const std::string &key)
{
    const auto table = strings_.find(language_);
    if (table != strings_.end())
    {
        const auto found = table->second.find(key);
        if (found != table->second.end() && found->is_string())
            return found->get<std::string>();
    }
    if (missing_strings_.insert(language_ + ":" + key).second)
        Error("UI string '" + key + "' is missing for language '" + language_ + "'");
    return key;
}

void HostImpl::Log(const std::string &line)
{
    Rml::Log::Message(Rml::Log::LT_INFO, "%s", line.c_str());
}

void HostImpl::Error(const std::string &line)
{
    Rml::Log::Message(Rml::Log::LT_ERROR, "%s", line.c_str());
    if (config_.show_errors)
        ShowLogged(line, "danger");
}

double HostImpl::Now() const
{
    return const_cast<System &>(system_).GetElapsedTime();
}

float HostImpl::Density() const
{
    return config_.density;
}

Json HostImpl::SafeArea() const
{
    return safe_;
}

double HostImpl::Seconds(const std::string &token) const
{
    const auto found = settings_.find(token);
    if (found == settings_.end() || !found->is_number())
        throw std::logic_error("the time " + token + " is not one the host requires of the pack (kTimes)");
    return found->get<double>() / (token.ends_with("Ms") ? 1000.0 : 1.0);
}

void HostImpl::Emit(ComponentElement &source, const std::string &verb, const std::string &value)
{
    std::string id;
    for (Rml::Element *element = &source; element && id.empty(); element = element->GetParentNode())
        id = element->GetId();
    if (tracer_.Active())
        tracer_.Named((hud_document_ && source.GetOwnerDocument() == hud_document_ ? std::string("hud")
                       : screen_root_ && source.GetOwnerDocument() == screen_root_ ? ScreenTag()
                                                                                   : std::string("document")) +
                      " " + id + " " + verb);
    if (overlay_ && source.GetOwnerDocument() == overlay_)
    {
        ToastTouched(source, verb); // the overlay holds only the toasts and the tooltip
        return;
    }
    if (hud_document_ && source.GetOwnerDocument() == hud_document_)
    {
        // A stick or lever let go is no tap with an answer: what the HUD shows next is the game's live state.
        if (verb == "change")
            tracer_.Drop();
        // The HUD: its scene maps the event to engine input.
        hud_->OnEvent({id, verb, value});
        return;
    }
    if (screen_root_)
    {
        // A game interface: its screen maps the event to engine actions.
        const uint64_t predicted = router_->Predicted();
        router_->OnEvent({id, verb, value});
        if (router_->Predicted() != predicted)
            tracer_.Predicted();
        return;
    }
    if (!config_.on_action)
        return;
    Action action;
    action.node = id;
    action.verb = verb;
    action.value = value;
    config_.on_action(action);
}

void HostImpl::Tooltip(Rml::Element *anchor, const std::string &text, bool below)
{
    changed_ = true;
    Rml::Element *tip = overlay_ ? overlay_->GetElementById("tooltip") : nullptr;
    if (!tip)
        return;
    if (!anchor || text.empty())
    {
        tip->SetClass("open", false);
        return;
    }
    const Rml::Vector2f origin = anchor->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f size = anchor->GetBox().GetSize(Rml::BoxArea::Border);
    const float gap = 6.0f * config_.density;
    const float width =
        std::min(static_cast<float>(config_.width) - 2.0f * gap, std::max(size.x, 280.0f * config_.density));
    const float left = std::clamp(origin.x, gap, static_cast<float>(config_.width) - gap - width);
    tip->SetInnerRML(Rml::StringUtilities::EncodeRml(BindWords(text)));
    tip->SetProperty(Rml::PropertyId::Left, Rml::Property(left, Rml::Unit::PX));
    tip->SetProperty(Rml::PropertyId::Width, Rml::Property(width, Rml::Unit::PX));
    if (below)
    {
        tip->SetProperty(Rml::PropertyId::Top, Rml::Property(origin.y + size.y + gap, Rml::Unit::PX));
        tip->RemoveProperty(Rml::PropertyId::Bottom);
    }
    else
    {
        tip->SetProperty(Rml::PropertyId::Bottom,
                         Rml::Property(static_cast<float>(config_.height) - origin.y + gap, Rml::Unit::PX));
        tip->RemoveProperty(Rml::PropertyId::Top);
    }
    tip->SetClass("open", true);
}

void HostImpl::RequestTicks(ComponentElement &component, bool enable)
{
    const auto found =
        std::find_if(ticking_.begin(), ticking_.end(), [&](const auto &entry) { return entry.get() == &component; });
    if (enable && found == ticking_.end())
        ticking_.push_back(component.GetObserverPtr());
    else if (!enable && found != ticking_.end())
        ticking_.erase(found);
}

void HostImpl::ComponentError(ComponentElement &component, const std::string &what)
{
    const std::string line = "Component <" + component.GetTagName() + "> (" + component.GetAddress() + "): " + what;
    // Once per component and text: a list's rows repeat their template's error, a changing value repeats it per update.
    if (component_errors_.insert("<" + component.GetTagName() + ">: " + what).second)
        Error(line);
    const Rml::ElementDocument *document = component.GetOwnerDocument();
    if (document && document == screen_root_ && screen_failure_.empty())
        screen_failure_ = line;
    else if (document && document == hud_document_ && hud_failure_.empty())
        hud_failure_ = line;
}

bool HostImpl::TakeComponentFailures()
{
    const std::string screen = std::exchange(screen_failure_, {}), hud = std::exchange(hud_failure_, {});
    if (!screen.empty())
        router_->DrawFailed(screen);
    if (!hud.empty())
        hud_->DrawFailed(hud);
    return !screen.empty() || !hud.empty();
}

void HostImpl::PressStarted(ComponentElement &component)
{
    // Game interfaces only (their scripts' click); the HUD and the application screens (the
    // launcher and the downloads, state channels of their own process) have none.
    if (!game_interface_ || !screen_root_ || component.GetOwnerDocument() != screen_root_)
        return;
    // A part that is no button in the game (the interlude: its Esc is silent) sets constants.pressSound false.
    if (!component.Spec().constants.value("pressSound", true))
        return;
    Action action;
    action.screen = "sound";
    action.verb = "press";
    Send(action);
}

FrameStats &HostImpl::Counters()
{
    return counters_;
}

void HostImpl::Forget(ComponentElement &component)
{
    ticking_.erase(std::remove_if(ticking_.begin(), ticking_.end(),
                                  [&](const auto &entry) { return !entry || entry.get() == &component; }),
                   ticking_.end());
}

std::string HostImpl::ScreenTag() const
{
    const Rml::Element *mounted = document_ ? document_->GetElementById("screen") : nullptr;
    return mounted ? mounted->GetTagName() : std::string("screen");
}

// FrameStats::shown.
std::string HostImpl::Shown() const
{
    std::string shown = "nothing";
    if (video_)
        shown = "video";
    else if (Rml::Element *screen = screen_root_ && document_ ? document_->GetElementById("screen") : nullptr)
        shown = screen->GetTagName() + " " + router_->Model().screen + "#" + std::to_string(router_->Model().opening) +
                "." + std::to_string(router_->Model().revision);
    else if (document_)
        shown = "document";
    else if (hud_document_ && hud_document_->IsVisible())
        shown = "hud";
    return opening_ == Opening::None ? shown : shown + " +opening";
}

std::shared_ptr<const PackImage> TakePackImage(const std::string &source)
{
    const std::optional<std::string> path = PackFiles::Normalise(source);
    const auto found = path ? g_pack.pictures.find(*path) : g_pack.pictures.end();
    if (found == g_pack.pictures.end())
    {
        Rml::Log::Message(Rml::Log::LT_ERROR, "UI pack picture %s is not in pack.json images", source.c_str());
        return nullptr;
    }
    if (found->second.decoded)
        return std::move(found->second.decoded);
    const auto start = std::chrono::steady_clock::now();
    std::string error;
    std::shared_ptr<const PackImage> image = DecodePackImage(*g_pack.files, *path, found->second.format, error);
    if (!image)
    {
        Rml::Log::Message(Rml::Log::LT_ERROR, "%s", error.c_str());
        return nullptr;
    }
    Rml::Log::Message(Rml::Log::LT_INFO, "UI pack: %s decoded again (%.1f ms)", path->c_str(),
                      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    return image;
}

size_t PackImageBytes()
{
    return g_pack_bytes;
}

std::unique_ptr<FileSource> DirectoryFiles(std::string root)
{
    return std::make_unique<DirectorySource>(std::move(root));
}

std::unique_ptr<Host> Host::Create(const Config &config, std::string *error)
{
    if (g_host_alive.exchange(true))
    {
        const std::string why =
            "a UI host already lives in this process: one host per process (RmlUi state is process-global)";
        Rml::Log::Message(Rml::Log::LT_ERROR, "%s", why.c_str());
        if (error)
            *error = why;
        return nullptr;
    }
    auto host = std::make_unique<HostImpl>();
    if (!host->Start(config, error))
        return nullptr;
    return host;
}

namespace tools
{

bool SetProps(Host &host, const std::string &element_id, const std::string &json)
{
    return static_cast<HostImpl &>(host).SetProps(element_id, json); // Host::Create makes HostImpl only
}

void ScrollTo(Host &host, const std::string &element_id)
{
    static_cast<HostImpl &>(host).ScrollTo(element_id);
}

} // namespace tools

} // namespace storm::ui
