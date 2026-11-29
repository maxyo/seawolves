#include "internal.hpp"

#include <algorithm>
#include <string_view>

namespace storm::save_highseas
{
namespace
{
class EventReader
{
  public:
    EventReader(const State &state, Error &error) : state_(state), error_(error)
    {
    }

    bool Run(Events &events)
    {
        const auto variable = std::find_if(state_.variables.begin(), state_.variables.end(),
                                           [](const Variable &v) { return v.name.view() == "__eventsData"; });
        if (variable == state_.variables.end())
            return Fail(Problem::NoEvents, "no __eventsData", "");
        const auto &value = variable->value;
        if (value.type != Type::Object || value.array)
            return Fail(Problem::EventsNotObject, "__eventsData is not one object", "");
        const auto &root = std::get<std::vector<Object>>(value.elements).front().root;
        const Attribute *handlers = nullptr, *posted = nullptr;
        return Container(root, "__eventsData") &&
               Children(root, "__eventsData", {{"eventTable", &handlers}, {"postEventTable", &posted}}) &&
               Required(handlers, "__eventsData.eventTable") && Required(posted, "__eventsData.postEventTable") &&
               Handlers(*handlers, events.handlers) && Posted(*posted, events.posted);
    }

  private:
    struct Slot
    {
        std::string_view name;
        const Attribute **found;
    };

    bool Fail(Problem problem, const std::string &what, const std::string &path)
    {
        return refuse(error_, Section::Events, problem, 0, path.empty() ? what : path + ": " + what);
    }

    std::string_view Name(const Attribute &attribute) const
    {
        return state_.names[attribute.name].view();
    }

    std::string Path(const std::string &parent, const Attribute &attribute) const
    {
        return parent + "." + std::string(Name(attribute));
    }

    // A node that only groups its children: no text, no held value.
    bool Container(const Attribute &attribute, const std::string &path)
    {
        if (attribute.held || !attribute.text.null())
            return Fail(Problem::GroupHoldsValue, "a group holds a value", path);
        return true;
    }

    bool Leaf(const Attribute &attribute, const std::string &path, Text &text)
    {
        if (attribute.held || attribute.text.null() || !attribute.children.empty())
            return Fail(Problem::NotText, "not a text without children", path);
        text = attribute.text;
        return true;
    }

    bool Required(const Attribute *attribute, const std::string &path)
    {
        return attribute != nullptr || Fail(Problem::MissingChild, "missing", path);
    }

    // Each child must be one of `slots`, at most once.
    bool Children(const Attribute &attribute, const std::string &path, std::initializer_list<Slot> slots)
    {
        for (const auto &child : attribute.children)
        {
            const auto slot =
                std::find_if(slots.begin(), slots.end(), [&](const Slot &s) { return s.name == Name(child); });
            if (slot == slots.end())
                return Fail(Problem::UnknownChild, "unknown child", Path(path, child));
            if (*slot->found != nullptr)
                return Fail(Problem::DuplicateChild, "written twice", Path(path, child));
            *slot->found = &child;
        }
        return true;
    }

    // The children of a list are named 0, 1, 2...
    bool Indexed(const Attribute &attribute, const std::string &path)
    {
        for (size_t index = 0; index < attribute.children.size(); ++index)
            if (Name(attribute.children[index]) != std::to_string(index))
                return Fail(Problem::ListEntryName,
                            "list entry " + std::to_string(index) + " is named '" +
                                std::string(Name(attribute.children[index])) + "'",
                            path);
        return Container(attribute, path);
    }

    bool Handlers(const Attribute &table, std::vector<Event> &events)
    {
        const std::string path = "__eventsData.eventTable";
        if (!Container(table, path))
            return false;
        events.reserve(table.children.size());
        for (const auto &node : table.children)
        {
            const std::string eventPath = Path(path, node);
            const Attribute *common = nullptr, *object = nullptr;
            if (!Container(node, eventPath) || !Children(node, eventPath, {{"common", &common}, {"object", &object}}) ||
                !Required(common, eventPath + ".common") || !Required(object, eventPath + ".object") ||
                !Container(*common, eventPath + ".common") || !Container(*object, eventPath + ".object"))
                return false;
            if (!object->children.empty())
                return Fail(Problem::ObjectHandlers, "handlers of objects: not supported", eventPath + ".object");
            auto &event = events.emplace_back();
            event.name = state_.names[node.name];
            for (const auto &handler : common->children)
            {
                auto &entry = event.handlers.emplace_back();
                entry.function = state_.names[handler.name];
                if (!Leaf(handler, Path(eventPath + ".common", handler), entry.flags))
                    return false;
            }
        }
        return true;
    }

    bool Posted(const Attribute &table, std::vector<PostEvent> &posted)
    {
        const std::string path = "__eventsData.postEventTable";
        if (!Indexed(table, path))
            return false;
        posted.reserve(table.children.size());
        for (const auto &node : table.children)
        {
            const std::string eventPath = Path(path, node);
            const Attribute *period = nullptr, *name = nullptr, *noTimeScale = nullptr, *message = nullptr;
            auto &event = posted.emplace_back();
            if (!Container(node, eventPath) ||
                !Children(node, eventPath,
                          {{"nPeriod", &period},
                           {"pEventName", &name},
                           {"bNoTimeScale", &noTimeScale},
                           {"pEventMsg", &message}}) ||
                !Required(period, eventPath + ".nPeriod") || !Required(name, eventPath + ".pEventName") ||
                !Leaf(*period, eventPath + ".nPeriod", event.period) ||
                !Leaf(*name, eventPath + ".pEventName", event.name))
                return false;
            if (noTimeScale && !Leaf(*noTimeScale, eventPath + ".bNoTimeScale", event.noTimeScale))
                return false;
            if (message && !Message(*message, eventPath + ".pEventMsg", event))
                return false;
        }
        return true;
    }

    bool Message(const Attribute &message, const std::string &path, PostEvent &event)
    {
        const Attribute *format = nullptr, *thisObject = nullptr, *parameters = nullptr;
        event.hasMessage = true;
        if (!Container(message, path) ||
            !Children(message, path, {{"format", &format}, {"isThisObject", &thisObject}, {"params", &parameters}}) ||
            !Required(format, path + ".format") || !Required(thisObject, path + ".isThisObject") ||
            !Required(parameters, path + ".params") || !Leaf(*format, path + ".format", event.format) ||
            !Leaf(*thisObject, path + ".isThisObject", event.isThisObject) || !Indexed(*parameters, path + ".params"))
            return false;
        if (parameters->children.size() != event.format.view().size())
            return Fail(Problem::ParameterCount,
                        std::to_string(parameters->children.size()) + " parameters for format '" +
                            std::string(event.format.view()) + "'",
                        path);
        for (const auto &node : parameters->children)
        {
            const std::string parameterPath = Path(path + ".params", node);
            const Attribute *value = nullptr, *variable = nullptr, *indexes = nullptr;
            auto &parameter = event.parameters.emplace_back();
            if (!Container(node, parameterPath) ||
                !Children(node, parameterPath, {{"value", &value}, {"varName", &variable}, {"indexes", &indexes}}))
                return false;
            if (value && !variable && !indexes)
            {
                if (!Leaf(*value, parameterPath + ".value", parameter.value))
                    return false;
                continue;
            }
            if (value || !variable || !indexes)
                return Fail(Problem::ParameterShape, "neither a value nor a variable with indexes", parameterPath);
            if (!Leaf(*variable, parameterPath + ".varName", parameter.variable) ||
                !Indexed(*indexes, parameterPath + ".indexes"))
                return false;
            for (const auto &index : indexes->children)
                if (!Leaf(index, Path(parameterPath + ".indexes", index), parameter.indexes.emplace_back()))
                    return false;
        }
        return true;
    }

    const State &state_;
    Error &error_;
};
} // namespace

bool readEvents(const State &state, Events &events, Error &error)
{
    events = Events();
    return EventReader(state, error).Run(events);
}
} // namespace storm::save_highseas
