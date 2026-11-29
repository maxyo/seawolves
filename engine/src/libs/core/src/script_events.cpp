// COMPILER's event handlers and posted events as data, for a save of the HighSeas state model (script_events.hpp).
#include "compiler.h"
#include "core_impl.h"
#include "save_references.hpp"
#include "script_numbers.hpp"
#include "string_compare.hpp"

#include <sstream>

namespace
{
std::vector<std::string> SplitPath(const std::string &path)
{
    std::vector<std::string> steps;
    if (path.empty())
        return steps;
    std::stringstream stream(path);
    for (std::string step; std::getline(stream, step, '.');)
        steps.push_back(step);
    return steps;
}

std::string JoinPath(const std::vector<std::string> &path)
{
    std::string joined;
    for (const auto &step : path)
        joined += (joined.empty() ? "" : ".") + step;
    return joined;
}
} // namespace

storm::script::EventState COMPILER::CaptureEvents(const storm::save::ReferenceIndex &references)
{
    using namespace storm::script;
    EventState state;
    const auto variablePlace = [&](const storm::save::VariablePlace &place) {
        NamedVariable named{place.variable >= storm::save::kNewArrayPlace
                                ? storm::save::NewArrayName(place.variable - storm::save::kNewArrayPlace)
                                : VarTab.GetVarX(place.variable)->name,
                            std::nullopt};
        if (place.element != storm::save::kNoElement)
            named.element = place.element;
        return named;
    };

    EventTab.ForEachHandler([&](const EVENTINFO &event, const EVENT_FUNC_INFO &handler) {
        // A static handler comes with its segment (#event_handler); a deleted one is gone at the next frame.
        if (handler.bStatic || handler.status == FSTATUS_DELETED || SegmentAttached(handler.segment_id))
            return;
        if (const FuncInfo *function = FuncTab.GetFuncPtr(handler.func_code))
            state.handlers.push_back({event.name, function->name});
    });

    for (uint32_t n = 0; n < EventMsg.GetClassesNum(); n++)
    {
        S_EVENTMSG *event = EventMsg.Read(n);
        if (event == nullptr || event->bInvalide || event->pEventName == nullptr || event->attached)
            continue;
        PostedEvent saved;
        saved.name = event->pEventName;
        saved.remaining = event->nPeriod > event->nTime ? event->nPeriod - event->nTime : 0;
        const MESSAGE *message = event->pMessageClass;
        if (message == nullptr)
        {
            state.posted.push_back(std::move(saved));
            continue;
        }
        const std::string_view format = message->GetFormat();
        saved.format = std::string(format);
        const auto deleted = [&](size_t position) {
            for (const auto &[at, handle] : event->attributes)
                if (at == position)
                    return !ATTRIBUTES::IsAlive(handle);
            return false;
        };
        bool kept = true;
        for (size_t position = 0; position < format.size() && kept; position++)
        {
            const storm::MessageParam &param = message->ParamAt(position);
            switch (format[position])
            {
            case 'l':
                if (const auto *wide = std::get_if<int64_t>(&param))
                    saved.parameters.emplace_back(*wide);
                else
                    saved.parameters.emplace_back(int64_t{std::get<int32_t>(param)});
                break;
            case 'f':
                if (const auto *wide = std::get_if<double>(&param))
                    saved.parameters.emplace_back(*wide);
                else
                    saved.parameters.emplace_back(storm::script::fromNativeFloat(std::get<float>(param)));
                break;
            case 's':
                saved.parameters.emplace_back(std::get<std::string>(param));
                break;
            case 'p':
                saved.parameters.emplace_back(uint64_t{std::get<uintptr_t>(param)});
                break;
            case 'a': {
                EventAttribute argument;
                ATTRIBUTES *attribute = std::get<ATTRIBUTES *>(param);
                if (attribute != nullptr && !deleted(position))
                {
                    if (const auto place = references.Locate(attribute); place && !place->nameless)
                        argument.target = NamedAttribute{variablePlace(place->owner), SplitPath(place->path)};
                    else
                        argument.target = std::make_shared<ATTRIBUTES>(attribute->Copy());
                }
                saved.parameters.emplace_back(std::move(argument));
                break;
            }
            case 'i': {
                EventEntity argument;
                ATTRIBUTES *root = core_internal.Entity_GetAttributePointer(std::get<entid_t>(param));
                const auto loaded = std::ranges::find(event->entities, position, &S_EVENTMSG::LoadedEntity::position);
                if (loaded != event->entities.end())
                {
                    // restored by a load and not yet run: still its object, as the load restored it
                    DATA *object = LoadedEntityObject(*loaded);
                    if (const auto place = object != nullptr ? references.Place(object) : std::nullopt)
                        argument.object = variablePlace(*place);
                    else
                        SetError("Save: PostEvent(\"%s\"): argument %zu, object %s, is gone and is saved empty",
                                 event->pEventName, position + 1, loaded->name.c_str());
                }
                else if (const auto place = root != nullptr ? references.Locate(root) : std::nullopt;
                         place && place->path.empty())
                    argument.object = variablePlace(place->owner);
                else
                    SetError("Save: PostEvent(\"%s\"): argument %zu is an entity of no global object and is saved "
                             "empty",
                             event->pEventName, position + 1);
                saved.parameters.emplace_back(std::move(argument));
                break;
            }
            case 'e': {
                EventVariable argument;
                // Named by its address, never read: a local variable may be gone.
                if (const auto place = references.Place(static_cast<DATA *>(std::get<VDATA *>(param))))
                    argument.variable = variablePlace(*place);
                else
                    SetError("Save: PostEvent(\"%s\"): argument %zu names no global variable and is saved empty",
                             event->pEventName, position + 1);
                saved.parameters.emplace_back(std::move(argument));
                break;
            }
            default:
                SetError("Save: PostEvent(\"%s\") has an argument of format '%c', which a save cannot keep; the "
                         "event is not saved",
                         event->pEventName, format[position]);
                kept = false;
            }
        }
        if (kept)
            state.posted.push_back(std::move(saved));
    }
    return state;
}

// What cannot be restored is warned about and skipped, as the game's own loader does ("event handler '%s' not found",
// "error during loading message").
void COMPILER::RestoreEvents(const storm::script::EventState &state, const std::vector<DATA *> &newArrays)
{
    using namespace storm::script;
    for (const auto &handler : state.handlers)
    {
        const uint32_t function = FuncTab.FindFunc(handler.function.c_str());
        FuncInfo info;
        if (function == INVALID_FUNC_CODE || !FuncTab.GetFunc(info, function))
        {
            LoadWarning("handler '" + handler.function + "' of event '" + handler.event +
                        "' is no function of the loaded program; not set");
            continue;
        }
        EventTab.AddEventHandler(handler.event.c_str(), function, info.segment_id, 0);
    }

    const auto variable = [&](const NamedVariable &place) -> DATA * {
        DATA *value = nullptr;
        if (place.variable.starts_with('#'))
        {
            for (uint32_t n = 0; n < newArrays.size() && value == nullptr; n++)
                if (place.variable == storm::save::NewArrayName(n))
                    value = newArrays[n];
        }
        else if (const size_t code = VarTab.FindVar(place.variable); code != INVALID_VAR_CODE)
            if (const VarInfo *info = VarTab.GetVarX(code))
                value = info->value.get();
        if (value == nullptr || !place.element)
            return value;
        return value->IsArray() && *place.element < value->GetArraySize() ? value->GetArrayElement(*place.element)
                                                                          : nullptr;
    };
    const auto where = [](const NamedVariable &place) {
        return place.variable + (place.element ? "[" + std::to_string(*place.element) + "]" : std::string());
    };

    for (const auto &posted : state.posted)
    {
        auto event = std::make_unique<S_EVENTMSG>(posted.name.c_str(), nullptr, posted.remaining);
        event->bProcess = true; // its time counts from the next frame on, as before the save
        std::string problem;
        if (posted.format)
        {
            auto message = std::make_unique<MESSAGE>();
            message->Reset(*posted.format);
            for (size_t position = 0; position < posted.parameters.size() && problem.empty(); position++)
            {
                const auto &parameter = posted.parameters[position];
                if (const auto *number = std::get_if<int64_t>(&parameter))
                    storm::script::Numbers::wide() ? message->SetScriptLong(*number)
                                                   : message->Set(static_cast<int32_t>(*number));
                else if (const auto *real = std::get_if<double>(&parameter))
                    storm::script::Numbers::wide() ? message->SetScriptFloat(*real)
                                                   : message->Set(storm::script::toNativeFloat(*real));
                else if (const auto *text = std::get_if<std::string>(&parameter))
                    message->Set(*text);
                else if (const auto *pointer = std::get_if<uint64_t>(&parameter))
                    message->Set(static_cast<uintptr_t>(*pointer));
                else if (std::holds_alternative<std::array<float, 3>>(parameter))
                    problem = "a vector argument"; // posted only by the game's own engine
                else if (const auto *attribute = std::get_if<EventAttribute>(&parameter))
                {
                    ATTRIBUTES *target = nullptr;
                    if (const auto *place = std::get_if<NamedAttribute>(&attribute->target))
                    {
                        DATA *owner = variable(place->owner);
                        ATTRIBUTES *root = owner != nullptr ? owner->GetAClass() : nullptr;
                        target = root == nullptr || place->path.empty()
                                     ? root
                                     : root->FindAClass(root, JoinPath(place->path).c_str());
                        if (target == nullptr)
                            problem = "attribute " + where(place->owner) + "." + JoinPath(place->path) +
                                      " is not in the loaded state";
                    }
                    else if (const auto *tree = std::get_if<AttributeTree>(&attribute->target))
                    {
                        event->trees.push_back(*tree);
                        target = tree->get();
                    }
                    message->Set(target);
                }
                else if (const auto *entity = std::get_if<EventEntity>(&parameter))
                {
                    DATA *object = entity->object ? variable(*entity->object) : nullptr;
                    if (entity->object && (object == nullptr || object->GetType() != VAR_OBJECT))
                        problem = "object " + where(*entity->object) + " is not in the loaded state";
                    else if (object != nullptr)
                        event->entities.push_back({position, variable({entity->object->variable, std::nullopt}),
                                                   entity->object->element, where(*entity->object)});
                    message->SetEntity(invalid_entity); // bound when the event runs (BindLoadedEntities)
                }
                else if (const auto *named = std::get_if<EventVariable>(&parameter))
                {
                    DATA *value = named->variable ? variable(*named->variable) : nullptr;
                    if (named->variable && value == nullptr)
                        problem = "variable " + where(*named->variable) + " is not in the loaded state";
                    message->Set(static_cast<VDATA *>(value));
                }
            }
            message->Move2Start();
            event->pMessageClass = message.release();
        }
        if (!problem.empty())
        {
            LoadWarning("posted event '" + posted.name + "' is dropped: " + problem);
            continue;
        }
        event->NoteAttributes();
        EventMsg.Add(event.release());
    }
}
