#include "json_attributes.hpp"

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include <string>

namespace storm
{
void JsonToAttributes(const nlohmann::json &value, ATTRIBUTES &attributes, JsonArrays arrays)
{
    using json = nlohmann::json;
    switch (value.type())
    {
    case json::value_t::object:
        for (const auto &[key, child] : value.items())
            JsonToAttributes(child, attributes.CreateAttribute(key), arrays);
        break;
    case json::value_t::array:
        if (arrays == JsonArrays::Text)
        {
            attributes.SetValue(value.dump());
            break;
        }
        for (size_t i = 0; i < value.size(); ++i)
            JsonToAttributes(value[i], attributes.CreateAttribute(std::to_string(i)), arrays);
        break;
    case json::value_t::string:
        attributes.SetValue(value.get_ref<const std::string &>());
        break;
    case json::value_t::boolean:
        attributes.SetValue(std::string_view(value.get<bool>() ? "1" : "0"));
        break;
    case json::value_t::number_integer:
    case json::value_t::number_unsigned:
        attributes.SetValue(std::to_string(value.get<int64_t>()));
        break;
    case json::value_t::number_float:
        attributes.SetValue(fmt::format("{}", value.get<double>()));
        break;
    default:
        break;
    }
}
} // namespace storm
