// <ui-icon name="ship">: one icon of the pack's atlas (app/mobile-ui/design/icon-atlas, baked from the SVG symbols by
// tools/icon_bake.cpp), drawn as quads tinted by their vertex colour: the atlas's few pages for every icon, colour,
// size and fade, nothing rasterised on the device; a mesh per run of quads from one page. One-colour symbols take the
// element's `color`; full-colour symbols (nation-*, c-*) keep their own; `plain` draws a one-colour symbol in its own
// fills (black). The accent layer of a symbol, when it has one, is drawn on top, untinted.
//
// A one-colour glyph is fill * T + W (icon_bake.cpp): the glyph cell (T, coverage; coverage alone on a mask page when
// T = coverage) tinted by the colour, then where the symbol has white shading its light cell (W) added untinted. The
// atlas holds each icon at a chain of sizes; an icon draws the smallest at least as large as itself, scaled down (above
// the largest it is scaled up).
//
// `icon-shadow: <colour> <x> <y> <sigma>`: a drop shadow under the glyph (as `filter: drop-shadow(...)` without its
// offscreen layer): the atlas's blurred coverage whose blur at this size is nearest to sigma, offset and tinted; a
// sigma below half the finest blur draws the glyph cell itself: exact for a black shadow; a coloured one (the light
// engraving on parchment) shows the glyph's dark shading where it reaches the outline. Full-colour icons always take a
// blurred cell (no style gives them a hard one). `icon-shadow-weight: n` lays that shadow n times: its soft edge closes
// to a firm outline (a glyph bare over the game's picture).
#include "elements.h"
#include "shadow_element.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_set>

namespace storm::ui
{

namespace
{

struct Point
{
    int x = 0, y = 0, page = 0;
};

struct Atlas
{
    std::vector<int> levels; // px, largest first
    std::vector<int> shadow_levels;
    float shadow_sigma = 1.0f; // texels
    int shadow_margin = 0;     // texels around a shadow cell's glyph
    struct Page
    {
        std::string source;
        Rml::Vector2f size;
        int channels = 0;
    };
    std::vector<Page> pages;
    struct Icon
    {
        std::vector<Point> glyph, light, accent, colour, occluder, shadow; // a cell per level
    };
    std::map<std::string, Icon, std::less<>> icons;
    std::unordered_set<std::string> reported; // missing icons logged
};

Atlas &TheAtlas()
{
    static Atlas atlas;
    return atlas;
}

struct Shadow
{
    Rml::Colourb colour{0, 0, 0, 0};
    float x = 0, y = 0, sigma = 0; // pixels
    int weight = 1;                // times laid
    bool On() const
    {
        return colour.alpha > 0;
    }
    bool operator==(const Shadow &) const = default;
};

struct ShadowProperties
{
    Rml::PropertyId colour, x, y, sigma, weight;
} shadow_ids;

// An icon's quads in drawing order, a mesh per run of quads from one page; a faded shadow is a run of its own, drawn
// by the backend's "ui-icon-shadow" shader.
struct Meshes
{
    struct Run
    {
        int page = 0;
        Rml::Mesh mesh;
        Rml::Dictionary shader; // empty: drawn as the page's texture
    };
    std::vector<Run> runs;

    // Appends the quad showing `cell` (side `texels`) at `origin`, `side` px.
    void Quad(Point cell, int texels, Rml::Vector2f origin, float side, Rml::ColourbPremultiplied colour)
    {
        if (runs.empty() || runs.back().page != cell.page || !runs.back().shader.empty())
            runs.push_back({cell.page, {}, {}});
        const Rml::Vector2f page = TheAtlas().pages[size_t(cell.page)].size;
        const Rml::Vector2f from = {cell.x / page.x, cell.y / page.y};
        const Rml::Vector2f to = {(cell.x + texels) / page.x, (cell.y + texels) / page.y};
        Rml::MeshUtilities::GenerateQuad(runs.back().mesh, origin, {side, side}, colour, from, to);
    }

    // The shadow quad of a faded icon. Drawn under the glyph, both faded by `fade`, the shadow would show through the
    // glyph by fade * (1 - fade) of its coverage; the shader scales it by (1 - a) / (1 - fade * a), a the glyph's alpha
    // (its coverage, from `occluder`, a cell on the shadow's page, times `alpha`, the glyph colour's alpha), so the two
    // quads add up to the icon composited whole and then faded: no shadow where the glyph covers it.
    void FadedShadow(Point cell, int texels, Rml::Vector2f origin, float side, Rml::ColourbPremultiplied colour,
                     Point occluder, int occluder_texels, Rml::Vector2f occluder_origin, float occluder_side,
                     float fade, float alpha, int weight)
    {
        runs.push_back({cell.page, {}, {}});
        Quad(cell, texels, origin, side, colour);
        const Atlas::Page &page = TheAtlas().pages[size_t(cell.page)];
        // The occluder's texture coordinate as an affine function of the shadow's, per axis.
        const Rml::Vector2f scale = Rml::Vector2f(side * occluder_texels / (texels * occluder_side));
        const Rml::Vector2f offset =
            (Rml::Vector2f(float(occluder.x), float(occluder.y)) +
             (origin - occluder_origin - Rml::Vector2f(float(cell.x), float(cell.y)) * (side / float(texels))) *
                 (float(occluder_texels) / occluder_side)) /
            page.size;
        // Outside its cell the occluder reads the cell's transparent border.
        const Rml::Vector2f low =
            (Rml::Vector2f(float(occluder.x), float(occluder.y)) - Rml::Vector2f(0.5f)) / page.size;
        const Rml::Vector2f high =
            (Rml::Vector2f(float(occluder.x + occluder_texels), float(occluder.y + occluder_texels)) +
             Rml::Vector2f(0.5f)) /
            page.size;
        // Which channels hold the shadow's tint factor and coverage and the occluder's coverage: R8 (R), RG8 (R, G),
        // RGBA8 premultiplied white (A).
        const Rml::Vector4f r(1, 0, 0, 0), g(0, 1, 0, 0), a(0, 0, 0, 1);
        const bool rgba = page.channels == 4;
        Rml::Dictionary &shader = runs.back().shader;
        shader["pick_tint"] = rgba ? a : r;
        shader["pick_coverage"] = rgba ? a : page.channels == 2 ? g : r;
        shader["map"] = Rml::Vector4f(scale.x, scale.y, offset.x, offset.y);
        shader["bounds"] = Rml::Vector4f(low.x, low.y, high.x, high.y);
        shader["fade"] = Rml::Vector4f(fade, alpha, float(weight), 0);
    }
};

// The debug builds' mark of an icon the atlas lacks: a red frame with a cross, untextured.
void MissingIconMarker(Rml::Mesh &mesh, Rml::Vector2f origin, float side)
{
    const Rml::ColourbPremultiplied red = Rml::Colourb(0xc4, 0x47, 0x3a, 0xff).ToPremultiplied(); // dangerFill
    const float line = std::max(1.0f, std::round(side / 12.0f));
    Rml::MeshUtilities::GenerateQuad(mesh, origin, {side, line}, red);
    Rml::MeshUtilities::GenerateQuad(mesh, origin + Rml::Vector2f(0, side - line), {side, line}, red);
    Rml::MeshUtilities::GenerateQuad(mesh, origin, {line, side}, red);
    Rml::MeshUtilities::GenerateQuad(mesh, origin + Rml::Vector2f(side - line, 0), {line, side}, red);
    for (float at = 0.0f; at < side; at += line) // the cross, in steps
    {
        Rml::MeshUtilities::GenerateQuad(mesh, origin + Rml::Vector2f(at, at), {line, line}, red);
        Rml::MeshUtilities::GenerateQuad(mesh, origin + Rml::Vector2f(side - line - at, at), {line, line}, red);
    }
}

class IconElement final : public ShadowedElement
{
  public:
    explicit IconElement(const Rml::String &tag) : ShadowedElement(tag)
    {
    }

  protected:
    bool GetIntrinsicDimensions(Rml::Vector2f &dimensions, float &ratio) override
    {
        float dp = 1.0f;
        if (Rml::Context *context = GetContext())
            dp = context->GetDensityIndependentPixelRatio();
        const float size = GetAttribute<float>("size", 24.0f) * dp;
        dimensions = {size, size};
        ratio = 1.0f;
        return true;
    }

    void OnAttributeChange(const Rml::ElementAttributes &changed) override
    {
        Rml::Element::OnAttributeChange(changed);
        if (changed.count("size"))
            DirtyLayout();
    }

    void OnRender() override
    {
        ShadowedElement::OnRender();
        Rml::RenderManager *manager = GetRenderManager();
        const Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
        const std::string name = GetAttribute<Rml::String>("name", "");
        if (!manager || size.x < 1.0f || size.y < 1.0f || name.empty())
            return;
        Drawn drawn;
        drawn.plain = HasAttribute("plain");
        drawn.id = IconSymbolId(name, drawn.plain);
        drawn.colour = GetComputedValues().color();
        drawn.opacity = GetComputedValues().opacity();
        drawn.pixels = std::max(1, static_cast<int>(std::lround(std::min(size.x, size.y))));
        if (const Rml::Property *shadow_colour = GetProperty(shadow_ids.colour))
            drawn.shadow.colour = shadow_colour->Get<Rml::Colourb>();
        if (drawn.shadow.On())
        {
            drawn.shadow.x = ResolveLength(GetProperty(shadow_ids.x)->GetNumericValue());
            drawn.shadow.y = ResolveLength(GetProperty(shadow_ids.y)->GetNumericValue());
            drawn.shadow.sigma = std::max(0.0f, ResolveLength(GetProperty(shadow_ids.sigma)->GetNumericValue()));
            drawn.shadow.weight = std::max(1, GetProperty(shadow_ids.weight)->Get<int>());
        }
        if (!(drawn == built_))
            Build(*manager, size, drawn);
        const Rml::Vector2f offset = GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rml::Vector2f at = {std::round(offset.x), std::round(offset.y)};
        for (const Run &run : runs_)
            run.geometry.Render(at, manager->LoadTexture(TheAtlas().pages[size_t(run.page)].source), run.shader);
        if (marker_)
            marker_.Render(at);
    }

  private:
    struct Drawn
    {
        std::string id;
        bool plain = false;
        Rml::Colourb colour;
        float opacity = 1.0f;
        int pixels = 0;
        Shadow shadow;
        bool operator==(const Drawn &other) const
        {
            return id == other.id && plain == other.plain && colour == other.colour && opacity == other.opacity &&
                   pixels == other.pixels && shadow == other.shadow;
        }
    };

    void Build(Rml::RenderManager &manager, Rml::Vector2f size, const Drawn &drawn)
    {
        built_ = drawn;
        const Atlas &atlas = TheAtlas();
        runs_.clear();
        Meshes meshes;
        Rml::Mesh marker = marker_.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        const float px = static_cast<float>(drawn.pixels);
        const Rml::Vector2f origin = {std::round((size.x - px) * 0.5f), std::round((size.y - px) * 0.5f)};
        const auto found = atlas.icons.find(drawn.id);
        if (found == atlas.icons.end())
        {
            // No silent blank: logged once per icon, and in debug builds drawn as a crossed red box.
            if (TheAtlas().reported.insert(drawn.id).second)
                Rml::Log::Message(Rml::Log::LT_ERROR, "Icon '%s' is not in the icon pack", drawn.id.c_str());
            const Rml::ElementDocument *document = GetOwnerDocument();
            if (document && document->IsClassSet(kDebugMarksClass))
                MissingIconMarker(marker, origin, px);
            Make(manager, marker_, std::move(marker));
            return;
        }
        const Atlas::Icon &icon = found->second;
        // The smallest level at least as large as the icon.
        size_t level = 0;
        while (level + 1 < atlas.levels.size() && atlas.levels[level + 1] >= drawn.pixels)
            ++level;
        const int texels = atlas.levels[level];
        const auto tint = [&](Rml::Colourb c) { return c.ToPremultiplied(drawn.opacity); };
        const Rml::ColourbPremultiplied white = tint(Rml::Colourb(255, 255, 255, 255));
        const bool full_colour = !icon.colour.empty();
        if (drawn.shadow.On())
        {
            // The shadow level whose blur at this size (px / level * sigma texels) is nearest to the asked one.
            const float wanted = drawn.shadow.sigma;
            size_t best = 0;
            for (size_t i = 1; i < atlas.shadow_levels.size(); ++i)
                if (std::fabs(std::log(wanted * atlas.shadow_levels[i] / (px * atlas.shadow_sigma))) <
                    std::fabs(std::log(wanted * atlas.shadow_levels[best] / (px * atlas.shadow_sigma))))
                    best = i;
            const float finest = px * atlas.shadow_sigma / static_cast<float>(atlas.shadow_levels.front());
            const Rml::Vector2f shift = {drawn.shadow.x, drawn.shadow.y};
            const bool hard = wanted < 0.5f * finest && !full_colour;
            const int glyph = atlas.shadow_levels[best], margin = atlas.shadow_margin;
            const float scale = px / static_cast<float>(glyph);
            const Point cell = hard ? icon.glyph[level] : icon.shadow[best];
            const int cell_texels = hard ? texels : glyph + 2 * margin;
            const Rml::Vector2f at = hard ? origin + shift : origin + shift - Rml::Vector2f(margin * scale);
            const float side = hard ? px : (glyph + 2 * margin) * scale;
            // At full opacity the glyph drawn over the shadow is already the whole icon.
            if (drawn.opacity >= 1.0f)
                for (int i = 0; i < drawn.shadow.weight; ++i)
                    meshes.Quad(cell, cell_texels, at, side, tint(drawn.shadow.colour));
            else
            {
                // What covers the shadow, on its page: an accent icon's occluder for a blurred shadow, else the glyph
                // (a hard shadow is the glyph's own cell) or the full-colour cell.
                const Point occluder = !hard && !icon.occluder.empty() ? icon.occluder[level]
                                       : full_colour                   ? icon.colour[level]
                                                                       : icon.glyph[level];
                const float alpha = full_colour || drawn.plain ? 1.0f : drawn.colour.alpha / 255.0f;
                meshes.FadedShadow(cell, cell_texels, at, side, tint(drawn.shadow.colour), occluder, texels, origin, px,
                                   drawn.opacity, alpha, drawn.shadow.weight);
            }
        }
        if (full_colour)
            meshes.Quad(icon.colour[level], texels, origin, px, white);
        else
        {
            meshes.Quad(icon.glyph[level], texels, origin, px,
                        tint(drawn.plain ? Rml::Colourb(0, 0, 0, 255) : drawn.colour));
            if (!icon.light.empty()) // added: alpha 0
                meshes.Quad(icon.light[level], texels, origin, px, {white.red, white.green, white.blue, 0});
            if (!icon.accent.empty() && !drawn.plain)
                meshes.Quad(icon.accent[level], texels, origin, px, white);
        }
        for (Meshes::Run &run : meshes.runs)
            runs_.push_back(
                {run.page, manager.MakeGeometry(std::move(run.mesh)),
                 run.shader.empty() ? Rml::CompiledShader() : manager.CompileShader("ui-icon-shadow", run.shader)});
    }

    static void Make(Rml::RenderManager &manager, Rml::Geometry &geometry, Rml::Mesh mesh)
    {
        if (!mesh.indices.empty())
            geometry = manager.MakeGeometry(std::move(mesh));
    }

    struct Run
    {
        int page = 0;
        Rml::Geometry geometry;
        Rml::CompiledShader shader;
    };
    std::vector<Run> runs_;
    Rml::Geometry marker_;
    Drawn built_;
};

} // namespace

std::string IconSymbolId(std::string name, bool &plain)
{
    if (name.rfind("i-", 0) == 0)
        name = name.substr(2);
    if (name.size() > 4 && name.compare(name.size() - 4, 4, "-acc") == 0)
        name.resize(name.size() - 4); // the accent layer is never drawn alone
    const bool colour_art = name.rfind("c-", 0) == 0;
    plain = plain || colour_art || name.rfind("nation-", 0) == 0;
    return colour_art ? name : "i-" + name;
}

bool HasIcon(const std::string &name)
{
    bool plain = false;
    return TheAtlas().icons.count(IconSymbolId(name, plain)) > 0;
}

void LoadIconPack(const Json &table, const std::string &dir)
{
    Atlas atlas;
    for (const Json &level : table.value("levels", Json::array()))
        atlas.levels.push_back(level.get<int>());
    if (const Json shadow = table.value("shadow", Json::object()); !shadow.empty())
    {
        for (const Json &level : shadow.at("levels"))
            atlas.shadow_levels.push_back(level.get<int>());
        atlas.shadow_sigma = shadow.at("sigma").get<float>();
        atlas.shadow_margin = shadow.at("margin").get<int>();
    }
    for (const Json &page : table.value("pages", Json::array()))
        atlas.pages.push_back({dir + page.at("file").get<std::string>(),
                               {page.at("size")[0].get<float>(), page.at("size")[1].get<float>()},
                               page.at("channels").get<int>()});
    const Json icons = table.value("icons", Json::object());
    for (const auto &item : icons.items())
    {
        Atlas::Icon &icon = atlas.icons[item.key()];
        const std::pair<const char *, std::vector<Point> *> parts[] = {
            {"glyph", &icon.glyph},   {"light", &icon.light},       {"accent", &icon.accent},
            {"colour", &icon.colour}, {"occluder", &icon.occluder}, {"shadow", &icon.shadow}};
        for (const auto &[part, cells] : parts)
            for (const Json &cell : item.value().value(part, Json::array()))
                cells->push_back({cell[0].get<int>(), cell[1].get<int>(), cell[2].get<int>()});
    }
    TheAtlas() = std::move(atlas);
}

void RegisterIconElement()
{
    using Rml::StyleSheetSpecification;
    shadow_ids.colour = StyleSheetSpecification::RegisterProperty("icon-shadow-color", "transparent", false, false)
                            .AddParser("color")
                            .GetId();
    shadow_ids.x =
        StyleSheetSpecification::RegisterProperty("icon-shadow-x", "0px", false, false).AddParser("length").GetId();
    shadow_ids.y =
        StyleSheetSpecification::RegisterProperty("icon-shadow-y", "0px", false, false).AddParser("length").GetId();
    shadow_ids.sigma =
        StyleSheetSpecification::RegisterProperty("icon-shadow-sigma", "0px", false, false).AddParser("length").GetId();
    shadow_ids.weight =
        StyleSheetSpecification::RegisterProperty("icon-shadow-weight", "1", false, false).AddParser("number").GetId();
    StyleSheetSpecification::RegisterShorthand("icon-shadow",
                                               "icon-shadow-color, icon-shadow-x, icon-shadow-y, icon-shadow-sigma",
                                               Rml::ShorthandType::FallThrough);
    static Rml::ElementInstancerGeneric<IconElement> instancer;
    Rml::Factory::RegisterElementInstancer("ui-icon", &instancer);
}

} // namespace storm::ui
