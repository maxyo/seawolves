// The texts of models: "text_locators" of a material file, and what a hull's paint makes of the boards they stand on.
#include "json_reader.hpp"

#include <charconv>
#include <cmath>

namespace storm::scene_data
{
using detail::Json;
using detail::Reader;

namespace
{
template <typename Value> struct Name
{
    std::string_view text;
    Value value;
};

template <typename Value, size_t N>
void Choice(Reader &reader, const Json &json, const std::string &path, const Name<Value> (&names)[N], Value &out)
{
    std::string text;
    if (!reader.String(json, path, text))
        return;
    for (const Name<Value> &name : names)
        if (name.text == text)
        {
            out = name.value;
            return;
        }
    reader.Error(path, "unknown value '" + text + "'");
}

// A number in [low, high]; one outside leaves the default.
void Ranged(Reader &reader, const Json &json, const std::string &path, float low, float high, float &out)
{
    float value = 0.0f;
    if (!reader.Float(json, path, value))
        return;
    if (value >= low && value <= high)
        out = value;
    else
        reader.Error(path, "out of range");
}

void Side(Reader &reader, const Json &json, const std::string &path, int &out)
{
    int value = 0;
    if (!reader.Int(json, path, value))
        return;
    if (value >= 16 && value <= 4096) // the largest texture every GPU of the game takes
        out = value;
    else
        reader.Error(path, "a texture's side is 16..4096");
}

bool Argb(Reader &reader, const Json &json, const std::string &path, uint32_t &out)
{
    if (!json.is_number_integer() || json.get<int64_t>() < 0 || json.get<int64_t>() > 0xFFFFFFFFll)
    {
        reader.Error(path, "expected a colour (ARGB in one number)");
        return false;
    }
    out = static_cast<uint32_t>(json.get<int64_t>());
    return true;
}

bool ReadTextLocator(Reader &reader, const std::string &key, const Json &value, const std::string &path,
                     TextLocator &out)
{
    using Align = TextLocator::Align;
    using Relief = TextLocator::Relief;
    constexpr float kAny = 1.0e6f;
    if (key == "source")
        reader.String(value, path, out.source);
    else if (key == "font")
        reader.String(value, path, out.font);
    else if (key == "scale")
        Ranged(reader, value, path, 0.01f, 100.0f, out.scale);
    else if (key == "fit")
        reader.Bool(value, path, out.fit);
    else if (key == "wrap_min_line_height")
        Ranged(reader, value, path, 0.0f, 1.0f, out.wrap_min_line_height);
    else if (key == "texture_width")
        Side(reader, value, path, out.texture_width);
    else if (key == "texture_height")
        Side(reader, value, path, out.texture_height);
    else if (key == "align")
    {
        constexpr Name<Align> kNames[] = {{"left", Align::Left}, {"center", Align::Center}, {"right", Align::Right}};
        Choice(reader, value, path, kNames, out.align);
    }
    else if (key == "color")
        Argb(reader, value, path, out.color);
    else if (key == "relief")
    {
        constexpr Name<Relief> kNames[] = {
            {"flat", Relief::Flat}, {"raised", Relief::Raised}, {"engraved", Relief::Engraved}};
        Choice(reader, value, path, kNames, out.relief);
    }
    else if (key == "relief_depth")
        Ranged(reader, value, path, 0.0f, 64.0f, out.relief_depth);
    else if (key == "relief_bevel")
        Ranged(reader, value, path, 0.0f, 16.0f, out.relief_bevel);
    else if (key == "width")
        Ranged(reader, value, path, 0.001f, kAny, out.width);
    else if (key == "height")
        Ranged(reader, value, path, 0.001f, kAny, out.height);
    else if (key == "offset")
        Ranged(reader, value, path, -kAny, kAny, out.offset);
    else if (key == "max_distance")
        Ranged(reader, value, path, 0.0f, kAny, out.max_distance);
    else if (key == "roughness")
        Ranged(reader, value, path, 0.0f, 1.0f, out.roughness);
    else if (key == "metallic")
        Ranged(reader, value, path, 0.0f, 1.0f, out.metallic);
    else if (key == "pom")
        reader.Bool(value, path, out.parallax);
    else
        return key.starts_with("pom_"); // the numbers of the parallax that nothing draws
    return true;
}

// "#RRGGBB"
void HexColor(Reader &reader, const Json &json, const std::string &path, std::optional<std::array<uint8_t, 3>> &out)
{
    std::string text;
    if (!reader.String(json, path, text))
        return;
    uint32_t rgb = 0;
    const char *const end = text.data() + text.size();
    if (text.size() == 7 && text[0] == '#')
        if (const auto [stop, error] = std::from_chars(text.data() + 1, end, rgb, 16);
            error == std::errc{} && stop == end)
        {
            out = {uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb)};
            return;
        }
    reader.Error(path, "'" + text + "' is not a colour #RRGGBB");
}
} // namespace

void detail::ReadTextLocators(Reader &reader, const Json &value, const std::string &path,
                              std::map<std::string, TextLocator> &out)
{
    reader.Object(value, path, [&](const std::string &name, const Json &locator, const std::string &child) {
        TextLocator &text = out[name];
        // The game's rule: the board a ship's name stands on shows it without saying so.
        if (name == "ship_name")
            text.source = "Ship.Name";
        reader.Object(locator, child, [&](const std::string &key, const Json &field, const std::string &at) {
            return ReadTextLocator(reader, key, field, at, text);
        });
        return true;
    });
}

std::map<std::string, HullDecor> ParseHullDecor(std::string_view json, Report &report)
{
    Reader reader(report);
    std::map<std::string, HullDecor> out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Object(root, "$", [&](const std::string &section, const Json &value, const std::string &path) {
        if (section != "decor")
            return true; // the names and swatches of the paint: its scripts read them
        reader.Object(value, path, [&](const std::string &model, const Json &decor, const std::string &child) {
            HullDecor &part = out[model];
            if (decor.is_string())
            {
                HexColor(reader, decor, child, part.color);
                return true;
            }
            reader.Object(decor, child, [&](const std::string &key, const Json &field, const std::string &at) {
                if (key == "color")
                    HexColor(reader, field, at, part.color);
                else if (key == "text_locators")
                    reader.Object(field, at, [&](const std::string &name, const Json &text, const std::string &where) {
                        reader.Object(text, where,
                                      [&](const std::string &setting, const Json &number, const std::string &w) {
                                          uint32_t color = 0;
                                          if (setting != "color")
                                              return false;
                                          if (Argb(reader, number, w, color))
                                              part.text_colors[name] = color;
                                          return true;
                                      });
                        return true;
                    });
                else
                    return false;
                return true;
            });
            return true;
        });
        return true;
    });
    return out;
}

} // namespace storm::scene_data
