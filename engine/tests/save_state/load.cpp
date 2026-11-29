// Loading script globals the program cannot take back as a whole, with the production reader (save_state.hpp).
#include <algorithm>
#include <bit>
#include <cstdarg>
#include <cstring>
#include <deque>
#include <iostream>
#include <stdexcept>
#include <string>
#include <functional>
#include <vector>

#include <spdlog/spdlog.h>
#include "data.h"
#include "platform/platform.hpp"
#include "s_vartab.h"
#include "save_references.hpp"
#include "save_state.hpp"

namespace
{
void require(bool condition, const std::string &why)
{
    if (!condition)
        throw std::runtime_error(why);
}

class Codec final : public VSTRING_CODEC
{
    std::vector<std::string> names;

  public:
    uint32_t GetNum() override
    {
        return names.size();
    }
    uint32_t Convert(const char *name) override
    {
        if (!name)
            return 0xffffffff;
        auto found = std::find(names.begin(), names.end(), name);
        if (found != names.end())
            return found - names.begin();
        names.emplace_back(name);
        return names.size() - 1;
    }
    uint32_t Convert(const char *name, int32_t length) override
    {
        const std::string value(name, length);
        return Convert(value.c_str());
    }
    const char *Convert(uint32_t code) override
    {
        return names.at(code).c_str();
    }
    std::optional<uint32_t> Find(std::string_view name) const override
    {
        const auto found = std::find(names.begin(), names.end(), name);
        return found == names.end() ? std::nullopt : std::optional<uint32_t>(found - names.begin());
    }
    void VariableChanged() override
    {
    }
    // The names in code order, as STRING_CODEC walks its own for a save.
    const char *Get()
    {
        next = 0;
        return GetNext();
    }
    const char *GetNext()
    {
        return next < names.size() ? names[next++].c_str() : nullptr;
    }

  private:
    size_t next = 0;
};
} // namespace

// A bounded compiler fixture: the variable table, codec and errors; the state is written and read with
// save_state.hpp, as COMPILER::SerializeState and LoadState do.
class COMPILER final : public VIRTUAL_COMPILER
{
  public:
    Codec SCodec;
    VarTable VarTab;
    std::deque<DATA> newArrays; // COMPILER::newArrays_: the arrays of `new type[n]`
    std::vector<std::string> errors;
    storm::script::EventState events; // what a HighSeas save keeps of the events (COMPILER::CaptureEvents)
    COMPILER()
    {
        VarTab.SetVCompiler(this);
        SCodec.Convert("code-zero");
    }
    VSTRING_CODEC *GetVSC() override
    {
        return &SCodec;
    }
    void SetError(const char *format, ...) override
    {
        char text[512];
        va_list args;
        va_start(args, format);
        vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        errors.emplace_back(text);
    }

    DATA &add(const char *name, S_TOKEN_TYPE type, uint32_t count = 1)
    {
        VarInfo info;
        info.name = name;
        info.type = type;
        info.elements = count;
        info.segment_id = 0;
        return *VarTab.GetVarX(VarTab.AddVar(info))->value;
    }
    // COMPILER::SerializeState: the head, then the variables.
    std::vector<char> save()
    {
        const storm::save::ReferenceIndex references(VarTab, {}, &newArrays);
        storm::save::StateWriter out(*this);
        storm::save::writeHead(out, "PROGRAM\\", SCodec, "seadogs.c",
                               static_cast<uint32_t>(VarTab.GetVarNum() + references.NewArrays().size()));
        for (size_t n = 0; n < VarTab.GetVarNum(); ++n)
        {
            const VarInfo *variable = VarTab.GetVar(n);
            out.string(variable->name.c_str());
            out.variable(variable->value.get(), variable->name.c_str(), references);
        }
        storm::save::writeNewArrays(out, references);
        out.attributeReferences();
        if (storm::script::Numbers::wide())
            storm::save::writeEvents(out, events);
        return out.take();
    }
    // CoreImpl::ProcessStateLoading and COMPILER::LoadState: the whole state parses before
    // anything is touched, then the variables are applied.
    void load(const std::vector<char> &bytes)
    {
        storm::save::ParsedState state;
        std::string error;
        const bool parsed = storm::save::parseState(bytes.data(), bytes.size(), state, error);
        require(parsed, "the state does not parse: " + error);
        require(state.segments.size() == 1 && state.segments[0] == "seadogs.c", "the segment list was misread");
        for (const auto &name : state.codec)
            SCodec.Convert(name.c_str());
        const auto report = [this](const std::string &line) { errors.push_back(line); };
        const std::vector<DATA *> loaded = storm::save::applyVariables(
            bytes.data(), bytes.size(), state.variables, VarTab, *this, report,
            [this] {
                DATA &array = newArrays.emplace_back();
                array.SetVCompiler(this);
                return &array;
            },
            state.format);
        storm::save::applyAttributeReferences(state.attributeReferences, VarTab, loaded, *this, report);
    }
};

namespace
{
int32_t integer(DATA &value)
{
    int32_t result = 0;
    require(value.GetType() == VAR_INTEGER && value.Get(result), "not an int");
    return result;
}
std::string text(DATA &value)
{
    const char *result = nullptr;
    require(value.GetType() == VAR_STRING && value.Get(result) && result, "not a string");
    return result;
}
float real(DATA &value)
{
    float result = 0;
    require(value.GetType() == VAR_FLOAT && value.Get(result), "not a float");
    return result;
}
bool reported(const COMPILER &compiler, const char *part)
{
    return std::any_of(compiler.errors.begin(), compiler.errors.end(),
                       [&](const std::string &line) { return line.find(part) != std::string::npos; });
}

// `iMoney += 0.5` on a global int (the narrow model converts the variable), `sName += ...` on an int:
// the save writes the run-time type. The variables after them must load, and the drifted
// ones come back as they were saved.
void typeDrift()
{
    std::vector<char> image;
    {
        COMPILER game;
        DATA &money = game.add("iMoney", VAR_INTEGER);
        DATA &label = game.add("iLabel", VAR_INTEGER);
        DATA &name = game.add("sName", VAR_STRING);
        DATA &day = game.add("iDay", VAR_INTEGER);
        money.Set(static_cast<int32_t>(100));
        DATA half;
        half.SetVCompiler(&game);
        half.Set(0.5f);
        money.Arithmetic(storm::script::Arithmetic::Add, &half, true);
        require(money.GetType() == VAR_FLOAT, "fixture: += float no longer changes the variable's type");
        label.Set("north");
        name.Set("Charles");
        day.Set(static_cast<int32_t>(7));
        image = game.save();
    }
    COMPILER loaded;
    DATA &money = loaded.add("iMoney", VAR_INTEGER);
    DATA &label = loaded.add("iLabel", VAR_INTEGER);
    DATA &name = loaded.add("sName", VAR_STRING);
    DATA &day = loaded.add("iDay", VAR_INTEGER);
    loaded.load(image);
    require(loaded.errors.empty(),
            "a drifted scalar was reported as lost: " + (loaded.errors.empty() ? "" : loaded.errors[0]));
    require(real(money) == 100.5f && text(label) == "north", "a drifted scalar was not restored as saved");
    require(text(name) == "Charles" && integer(day) == 7, "the variables after a drifted one were misread");
}

// A global ref declared before the array it points into, the array resized at run time
// (SetArraySize) beyond its declared size: the ref must be bound to the resized array.
void referenceBeforeResize()
{
    std::vector<char> image;
    {
        COMPILER game;
        DATA &current = game.add("rCurrent", VAR_REFERENCE);
        DATA &attribute = game.add("arCurrent", VAR_AREFERENCE);
        DATA &table = game.add("Table", VAR_INTEGER, 4);
        DATA &objects = game.add("Objects", VAR_OBJECT, 4);
        table.SetElementsNum(8);
        game.VarTab.SetElementsNum(game.VarTab.FindVar("Table"), 8);
        objects.SetElementsNum(8);
        game.VarTab.SetElementsNum(game.VarTab.FindVar("Objects"), 8);
        table.GetArrayElement(6)->Set(static_cast<int32_t>(42));
        current.SetReference(table.GetArrayElement(6));
        ATTRIBUTES *root = objects.GetArrayElement(6)->GetAClass();
        root->CreateSubAClass(root, "ship.name")->SetValue("Black Pearl");
        attribute.SetAReference(root->FindAClass(root, "ship.name"));
        image = game.save();
    }
    COMPILER loaded;
    DATA &current = loaded.add("rCurrent", VAR_REFERENCE);
    DATA &attribute = loaded.add("arCurrent", VAR_AREFERENCE);
    DATA &table = loaded.add("Table", VAR_INTEGER, 4);
    DATA &objects = loaded.add("Objects", VAR_OBJECT, 4);
    loaded.load(image);
    require(loaded.errors.empty(),
            "the resized arrays were reported: " + (loaded.errors.empty() ? "" : loaded.errors[0]));
    require(table.GetElementsNum() == 8 && objects.GetElementsNum() == 8, "the arrays did not take their saved size");
    require(current.GetReference() == table.GetArrayElement(6),
            "the ref does not name the element of the resized array");
    int32_t value = 0;
    require(current.Get(value) && value == 42, "the ref reads a wrong value");
    ATTRIBUTES *root = objects.GetArrayElement(6)->GetAClass();
    require(attribute.GetAClass() == root->FindAClass(root, "ship.name") &&
                attribute.GetAClass()->GetValue() == "Black Pearl",
            "the aref does not name the attribute of the resized array's element");
}

// Saved variables the program no longer declares, of every type including arrays of refs,
// arefs and pointers (a dynamically loaded segment's globals), and variables the program
// declares differently: each is reported and left, every other variable loads.
void variablesTheProgramCannotTake()
{
    std::vector<char> image;
    {
        COMPILER game;
        DATA &first = game.add("iFirst", VAR_INTEGER);
        DATA &target = game.add("Target", VAR_OBJECT);
        DATA &refs = game.add("goneRefs", VAR_REFERENCE, 3);
        DATA &arefs = game.add("goneArefs", VAR_AREFERENCE, 2);
        DATA &pointers = game.add("gonePointers", VAR_PTR, 2);
        DATA &strings = game.add("goneStrings", VAR_STRING, 2);
        DATA &object = game.add("nowInt", VAR_OBJECT);
        DATA &array = game.add("nowSingle", VAR_INTEGER, 3);
        DATA &last = game.add("sLast", VAR_STRING);
        first.Set(static_cast<int32_t>(1));
        ATTRIBUTES *root = target.GetAClass();
        root->CreateSubAClass(root, "a.b")->SetValue("kept");
        refs.GetArrayElement(1)->SetReference(&first);
        arefs.GetArrayElement(0)->SetAReference(root->FindAClass(root, "a.b"));
        pointers.GetArrayElement(1)->SetPtr(0x1234);
        strings.GetArrayElement(0)->Set("gone");
        object.GetAClass()->SetAttribute("x", "y");
        array.GetArrayElement(2)->Set(static_cast<int32_t>(5));
        last.Set("end");
        image = game.save();
    }
    COMPILER loaded;
    DATA &first = loaded.add("iFirst", VAR_INTEGER);
    DATA &target = loaded.add("Target", VAR_OBJECT);
    DATA &object = loaded.add("nowInt", VAR_INTEGER);
    DATA &array = loaded.add("nowSingle", VAR_INTEGER);
    DATA &last = loaded.add("sLast", VAR_STRING);
    object.Set(static_cast<int32_t>(-1));
    array.Set(static_cast<int32_t>(-2));
    loaded.load(image);
    for (const char *name : {"'goneRefs'", "'goneArefs'", "'gonePointers'", "'goneStrings'", "'nowInt'", "'nowSingle'"})
        require(reported(loaded, name), std::string("a variable the program cannot take was not reported: ") + name);
    require(loaded.errors.size() == 6, "unexpected load reports");
    require(integer(first) == 1 && text(last) == "end", "the variables the program can take were not all loaded");
    require(integer(object) == -1 && integer(array) == -2, "a variable the program cannot take was changed");
    ATTRIBUTES *root = target.GetAClass();
    require(root->FindAClass(root, "a.b") && root->FindAClass(root, "a.b")->GetValue() == "kept", "an object was lost");
}

// References to what the program does not have: a variable index beyond the table, an
// element beyond the array. Reported and left empty.
void referencesBeyondTheProgram()
{
    std::vector<char> image;
    {
        COMPILER game;
        DATA &ref = game.add("rFar", VAR_REFERENCE);
        DATA &aref = game.add("arFar", VAR_AREFERENCE);
        DATA &table = game.add("Table", VAR_INTEGER, 2);
        DATA &objects = game.add("Objects", VAR_OBJECT, 2);
        DATA &extra = game.add("Extra", VAR_INTEGER);
        ref.SetReference(&extra);
        ATTRIBUTES *root = objects.GetArrayElement(1)->GetAClass();
        aref.SetAReference(root->CreateSubAClass(root, "deep"));
        (void)table;
        image = game.save();
    }
    COMPILER loaded;
    DATA &ref = loaded.add("rFar", VAR_REFERENCE);
    DATA &aref = loaded.add("arFar", VAR_AREFERENCE);
    loaded.add("Table", VAR_INTEGER, 2);
    loaded.add("Objects", VAR_OBJECT, 3); // the saved Objects of 2 resizes it; Extra is gone
    loaded.load(image);
    require(reported(loaded, "'Extra' is not declared") && reported(loaded, "reference 'rFar' names variable #4"),
            "a reference to a variable the program does not have was not reported");
    require(ref.GetReference() == nullptr, "a reference to nothing was bound");
    require(aref.GetAClass() != nullptr && loaded.errors.size() == 2, "the aref into the resized array was lost");
}

// An element whose type changed at run time (`Table[1] += 0.5`, `Table[2] = "x" + ...` in an int
// array): elements carry no type in the save, so it is written converted, loudly.
void arrayElementDrift()
{
    std::vector<char> image;
    std::vector<std::string> saveErrors;
    {
        COMPILER game;
        DATA &table = game.add("Table", VAR_INTEGER, 3);
        DATA &after = game.add("sAfter", VAR_STRING);
        table.GetArrayElement(0)->Set(static_cast<int32_t>(3));
        table.GetArrayElement(1)->Set(2.5f);
        table.GetArrayElement(2)->Set("17");
        after.Set("after");
        image = game.save();
        saveErrors = game.errors;
    }
    require(saveErrors.size() == 2 &&
                saveErrors[0].find("element 1 of 'Table' is float in an array of int") != std::string::npos,
            "a drifted array element was not reported on save");
    COMPILER loaded;
    DATA &table = loaded.add("Table", VAR_INTEGER, 3);
    DATA &after = loaded.add("sAfter", VAR_STRING);
    loaded.load(image);
    require(loaded.errors.empty(), "the converted elements were reported on load");
    require(integer(*table.GetArrayElement(0)) == 3 && integer(*table.GetArrayElement(1)) == 2 &&
                integer(*table.GetArrayElement(2)) == 17,
            "the drifted elements were not saved converted to the array's type");
    require(text(after) == "after", "the variable after a drifted array was misread");
}

// An aref to an object's root attribute is saved with no path: it names the root again.
void rootAttributeReference()
{
    std::vector<char> image;
    {
        COMPILER game;
        DATA &hero = game.add("Hero", VAR_OBJECT);
        DATA &root = game.add("arHero", VAR_AREFERENCE);
        hero.GetAClass()->SetAttribute("name", "Blaze");
        root.SetAReference(hero.GetAClass());
        image = game.save();
    }
    COMPILER loaded;
    DATA &hero = loaded.add("Hero", VAR_OBJECT);
    DATA &root = loaded.add("arHero", VAR_AREFERENCE);
    loaded.load(image);
    require(root.GetAClass() == hero.GetAClass() && hero.GetAClass()->GetAttributeClass("name") &&
                hero.GetAClass()->GetAttributeClass("name")->GetValue() == "Blaze",
            "an aref to an object's root was not restored");
}

// A seated character's session (CL's dynamic objects): a global object's attribute holds a script reference to an
// element of the characters array (DynamicObject_SetActorNative). It comes back as that element; a reference whose
// target is gone at save time is saved empty and reported; an engine without the section refuses the state; a state
// without any reference keeps the original layout.
void attributeReferences()
{
    const auto build = [](COMPILER &game) -> DATA & {
        DATA &characters = game.add("Characters", VAR_OBJECT, 3);
        characters.GetAClass(2)->SetAttribute("id", "Bartender");
        game.add("iAfter", VAR_INTEGER).Set(static_cast<int32_t>(7));
        return game.add("Sessions", VAR_OBJECT);
    };
    std::vector<char> plain, image;
    {
        COMPILER game;
        DATA &sessions = build(game);
        ATTRIBUTES *session = sessions.GetAClass()->CreateSubAClass(sessions.GetAClass(), "Bartender");
        session->SetAttribute("seatId", "left");
        session->CreateAttribute("actor"); // the same tree without the reference: the attribute has no text
        plain = game.save();
        session->GetAttributeClass("actor")->SetReference(game.VarTab.GetVar(0)->value->GetArrayElement(2));
        image = game.save();
        require(game.errors.empty(), "a live attribute reference was reported");
        storm::save::ParsedState state;
        std::string error;
        require(storm::save::parseState(plain.data(), plain.size(), state, error) && state.attributeReferences.empty(),
                "a state without attribute references has the section");
        // The variables end where they ended without the reference: an engine without the section meets bytes after
        // the last variable and refuses the state.
        require(image.size() > plain.size() && std::equal(plain.begin(), plain.end(), image.begin()),
                "the attribute reference changed the state's layout before its section");
        // A damaged section is refused whole: a count its bytes cannot hold (not allocated first), an entry naming no
        // attribute owner.
        const auto withSection = [&](const std::function<void(storm::save::StateWriter &)> &write) {
            storm::save::StateWriter out(game);
            write(out);
            std::vector<char> damaged = plain;
            const std::vector<char> section = out.take();
            damaged.insert(damaged.end(), section.begin(), section.end());
            storm::save::ParsedState parsed;
            std::string why;
            return storm::save::parseState(damaged.data(), damaged.size(), parsed, why);
        };
        require(!withSection([](storm::save::StateWriter &out) {
            out.vdword(0x0fffffff);
            for (int n = 0; n < 10; ++n)
                out.vdword(0);
        }),
                "a section counting more entries than its bytes hold was accepted");
        require(!withSection([](storm::save::StateWriter &out) {
            out.vdword(1);
            out.vdword(0xffffffff); // no owner
            out.vdword(0);
            out.string("actor");
            out.vdword(0);
            out.vdword(0xffffffff);
        }),
                "an attribute reference without an owner was accepted");
        require(withSection([](storm::save::StateWriter &out) {
                    out.vdword(1);
                    out.vdword(2); // Sessions
                    out.vdword(0xffffffff);
                    out.string("Bartender.actor");
                    out.vdword(0);
                    out.vdword(2);
                }),
                "the intact form of the entries above was refused");
        DATA ghost(VAR_OBJECT);
        ghost.SetVCompiler(&game);
        session->GetAttributeClass("actor")->SetReference(&ghost);
        game.save();
        require(reported(game, "Ghost reference: attribute 'Sessions.Bartender.actor'"),
                "a reference to no global variable was not reported");
    }
    for (int pass = 0; pass < 2; ++pass)
    {
        COMPILER loaded;
        DATA &sessions = build(loaded);
        loaded.load(image);
        require(loaded.errors.empty(), "loading the attribute reference reported errors");
        ATTRIBUTES *actor = sessions.GetAClass()->FindAClass(sessions.GetAClass(), "Bartender.actor");
        require(actor && actor->GetReference() == loaded.VarTab.GetVar(0)->value->GetArrayElement(2),
                "the attribute reference does not name the saved element");
        require(!actor->HasValue(), "the attribute reference came back with text");
        require(integer(*loaded.VarTab.GetVar(1)->value) == 7, "a variable before the section was lost");
        require(loaded.save() == image, "the loaded state saves differently");
    }
}

// Damaged states are refused by parseState, before the caller erases the running game.
void damagedStates()
{
    COMPILER game;
    game.add("iFirst", VAR_INTEGER).Set(static_cast<int32_t>(1));
    DATA &hero = game.add("Hero", VAR_OBJECT);
    hero.GetAClass()->CreateSubAClass(hero.GetAClass(), "a.b.c")->SetValue("v");
    game.add("sLast", VAR_STRING).Set("end");
    const std::vector<char> image = game.save();
    storm::save::ParsedState state;
    std::string error;
    require(storm::save::parseState(image.data(), image.size(), state, error), "the intact state does not parse");
    require(state.variables.size() == 3 && state.programDirectory == "PROGRAM\\", "the intact state was misread");
    for (size_t size = 0; size < image.size(); ++size)
        require(!storm::save::parseState(image.data(), size, state, error), "a truncated state parsed");
    std::vector<char> longer = image;
    longer.push_back(0);
    require(!storm::save::parseState(longer.data(), longer.size(), state, error) &&
                error.find("after the last variable") != std::string::npos,
            "a state with trailing bytes parsed");
    std::vector<char> unknownType = image;
    // The first variable's type follows its name.
    const char name[] = "iFirst";
    const size_t type =
        std::search(image.begin(), image.end(), name, name + sizeof(name)) - image.begin() + sizeof(name);
    require(unknownType[type] == VAR_INTEGER, "fixture: the type offset moved");
    unknownType[type] = 99;
    const bool parsed = storm::save::parseState(unknownType.data(), unknownType.size(), state, error);
    require(!parsed && error.find("unknown value type 99") != std::string::npos,
            "a state with an unknown type parsed: " + error);
}
} // namespace

// Caribbean Legend's weather: `ref WeatherState[]`, sized at run time (`@WeatherState = 24`), each element bound to an
// array of `new string[16]`, which belongs to no variable; a reference to an element of a global array grown with `@`;
// an array emptied with `@a = 0`. All of it comes back, the references bound to the loaded arrays.
void newArraysAndRunTimeSizes()
{
    std::vector<char> image;
    {
        COMPILER game;
        DATA &states = game.add("WeatherState", VAR_REFERENCE, 0);
        DATA &grown = game.add("iGrown", VAR_INTEGER, 0);
        DATA &emptied = game.add("iEmptied", VAR_INTEGER, 3);
        DATA &cell = game.add("rCell", VAR_REFERENCE);
        DATA &refs = game.add("rRefs", VAR_REFERENCE);
        states.SetElementsNum(2); // `@`: the declaration keeps its size
        for (uint32_t hour = 0; hour < 2; ++hour)
        {
            DATA &row = game.newArrays.emplace_back();
            row.SetVCompiler(&game);
            row.SetType(VAR_STRING);
            row.SetArraySize(3);
            row.GetArrayElement(2)->Set(hour == 0 ? "calm" : "storm");
            states.GetArrayElement(hour)->SetReference(&row);
        }
        DATA &garbage = game.newArrays.emplace_back(); // no reference reaches it: not saved
        garbage.SetVCompiler(&game);
        garbage.SetType(VAR_INTEGER);
        garbage.SetArraySize(4);
        grown.SetElementsNum(5);
        grown.GetArrayElement(4)->Set(static_cast<int32_t>(42));
        cell.SetReference(grown.GetArrayElement(4));
        DATA &links = game.newArrays.emplace_back(); // `new ref[1]`, its element bound to a global
        links.SetVCompiler(&game);
        links.SetType(VAR_REFERENCE);
        links.SetArraySize(1);
        links.GetArrayElement(0)->SetReference(grown.GetArrayElement(4));
        refs.SetReference(&links);
        emptied.SetElementsNum(0);
        image = game.save();
        require(game.errors.empty(), "the save reported: " + (game.errors.empty() ? "" : game.errors[0]));
    }
    COMPILER loaded;
    DATA &states = loaded.add("WeatherState", VAR_REFERENCE, 0);
    DATA &grown = loaded.add("iGrown", VAR_INTEGER, 0);
    DATA &emptied = loaded.add("iEmptied", VAR_INTEGER, 3);
    DATA &cell = loaded.add("rCell", VAR_REFERENCE);
    DATA &refs = loaded.add("rRefs", VAR_REFERENCE);
    loaded.load(image);
    require(loaded.errors.empty(), "the load reported: " + (loaded.errors.empty() ? "" : loaded.errors[0]));
    require(loaded.newArrays.size() == 3, "the unreachable new array was saved, or a reached one was not");
    require(states.GetArraySize() == 2, "the run-time size of an array of references was lost");
    for (uint32_t hour = 0; hour < 2; ++hour)
    {
        DATA *row = states.GetArrayElement(hour)->GetReference();
        require(row && row->IsArray() && row->GetArraySize() == 3, "a reference to a new array was not bound");
        require(text(*row->GetArrayElement(2)) == (hour == 0 ? "calm" : "storm"), "a new array's value was lost");
    }
    require(cell.GetReference() == grown.GetArrayElement(4) && integer(*grown.GetArrayElement(4)) == 42,
            "a reference to an element of an array grown with @ was not bound");
    DATA *links = refs.GetReference();
    require(links && links->IsArray() && links->GetArrayElement(0)->GetReference() == grown.GetArrayElement(4),
            "a new array of references was not bound, or its element");
    require(emptied.IsArray() && emptied.GetArraySize() == 0, "an emptied array did not stay empty");
}

// A state from elsewhere: an array of no elements still has a known type; a "#new" entry out of order and a reference
// to a new array the state does not have are reported and left, the rest loads.
void untrustedNewArrays()
{
    {
        COMPILER game;
        storm::save::StateWriter out(game);
        storm::save::writeHead(out, "PROGRAM\\", game.SCodec, "seadogs.c", 1);
        out.string("#new 0");
        const uint32_t header[2] = {99, 0};
        out.data(header, sizeof(header));
        const std::vector<char> image = out.take();
        storm::save::ParsedState state;
        std::string error;
        require(!storm::save::parseState(image.data(), image.size(), state, error) &&
                    error.find("unknown value type 99") != std::string::npos,
                "an empty array of an unknown type parsed: " + error);
    }
    std::vector<char> image;
    {
        COMPILER game;
        DATA &rows = game.add("rRows", VAR_REFERENCE, 2);
        game.add("iAfter", VAR_INTEGER).Set(static_cast<int32_t>(5));
        for (uint32_t n = 0; n < 2; ++n)
        {
            DATA &row = game.newArrays.emplace_back();
            row.SetVCompiler(&game);
            row.SetType(VAR_INTEGER);
            row.SetArraySize(1);
            rows.GetArrayElement(n)->SetReference(&row);
        }
        image = game.save();
    }
    const auto replace = [](std::vector<char> bytes, const std::string &from, const std::string &to) {
        const auto at = std::search(bytes.begin(), bytes.end(), from.begin(), from.end());
        require(at != bytes.end(), "fixture: '" + from + "' is not in the state");
        std::copy(to.begin(), to.end(), at);
        return bytes;
    };
    const auto load = [](const std::vector<char> &bytes, const char *problem) {
        COMPILER loaded;
        DATA &rows = loaded.add("rRows", VAR_REFERENCE, 2);
        DATA &after = loaded.add("iAfter", VAR_INTEGER);
        loaded.load(bytes);
        require(reported(loaded, problem), std::string("not reported: ") + problem);
        require(integer(after) == 5, "a variable after the damaged entry was lost");
        return rows.GetArrayElement(1)->GetReference() != nullptr;
    };
    require(!load(replace(image, "#new 1", "#new 7"), "is no saved new array"),
            "a reference to a new array saved out of order was bound");
    const char place1[] = {char(0xff), 1, 0, 0, 0x40};
    const char place9[] = {char(0xff), 9, 0, 0, 0x40};
    require(!load(replace(image, std::string(place1, 5), std::string(place9, 5)), "names variable #"),
            "a reference to a new array the state does not have was bound");
}

// A state whose two references name each other: the second is left unset and reported, so that no chain of references
// loops (every reader follows a chain to its end).
void referencesNamingEachOther()
{
    COMPILER game;
    storm::save::StateWriter out(game);
    storm::save::writeHead(out, "PROGRAM\\", game.SCodec, "seadogs.c", 2);
    for (const uint32_t other : {1u, 0u})
    {
        out.string(other == 1 ? "rFirst" : "rSecond");
        const uint32_t header[2] = {VAR_REFERENCE, 1};
        out.data(header, sizeof(header));
        out.vdword(other);
        out.vdword(storm::save::kNoElement);
    }
    COMPILER loaded;
    DATA &first = loaded.add("rFirst", VAR_REFERENCE);
    DATA &second = loaded.add("rSecond", VAR_REFERENCE);
    loaded.load(out.take());
    require(reported(loaded, "refers back to itself"), "a loop of references was not reported");
    require(first.GetReference() == &second && second.IsNull(), "the loop was not cut at its second reference");
}

// The layout the original engine's saves have: a compact number is one byte below 0xfe, 0xfe and a 16-bit number below
// 0xffff, else 0xff and a 32-bit one; a variable is its type and element count, at least 1 (an unset reference too).
void compactLayout()
{
    COMPILER compiler;
    storm::save::StateWriter out(compiler);
    for (const uint32_t value : {0xfdu, 0xfeu, 0xfffeu, 0xffffu})
        out.vdword(value);
    DATA unset(VAR_REFERENCE);
    const storm::save::ReferenceIndex references(compiler.VarTab);
    out.variable(&unset, "unset", references);
    const auto bytes = out.take();
    const std::vector<uint8_t> expected{0xfd, 0xfe, 0xfe, 0x00, 0xfe, 0xfe, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00};
    require(bytes.size() == expected.size() + 2 * sizeof(uint32_t) + 5,
            "compact numbers or a variable's header resized");
    require(std::equal(expected.begin(), expected.end(), reinterpret_cast<const uint8_t *>(bytes.data())),
            "compact numbers laid out otherwise");
    uint32_t header[2];
    std::memcpy(header, bytes.data() + expected.size(), sizeof(header));
    require(header[0] == VAR_REFERENCE && header[1] == 1, "an unset reference's header");
    require(static_cast<uint8_t>(bytes[expected.size() + sizeof(header)]) == 0xff, "an unset reference is not empty");
}

// The narrow model's state, byte for byte as the original engine lays it out: no mark, 4-byte int and float values.
void narrowLayout()
{
    COMPILER game;
    game.add("iCount", VAR_INTEGER).Set(static_cast<int32_t>(-2));
    game.add("fRate", VAR_FLOAT).Set(1.5f);
    std::vector<char> expected;
    const auto put = [&](const auto &value) {
        const char *bytes = reinterpret_cast<const char *>(&value);
        expected.insert(expected.end(), bytes, bytes + sizeof(value));
    };
    const auto string = [&](const std::string &text) {
        expected.push_back(static_cast<char>(text.size() + 1));
        expected.insert(expected.end(), text.c_str(), text.c_str() + text.size() + 1);
    };
    string("PROGRAM\\");
    expected.push_back(1);
    string("code-zero");
    expected.push_back(1);
    string("seadogs.c");
    expected.push_back(2);
    string("iCount");
    put(uint32_t{VAR_INTEGER});
    put(uint32_t{1});
    put(int32_t{-2});
    string("fRate");
    put(uint32_t{VAR_FLOAT});
    put(uint32_t{1});
    put(uint32_t{0x3fc00000}); // 1.5f
    require(game.save() == expected, "the narrow state's bytes changed");
}

// A state of the wide number model: marked, its 64-bit ints and doubles (a drifted element's too) come back bit for
// bit.
void wideRoundTrip()
{
    storm::script::Numbers::select(true);
    constexpr int64_t big = (int64_t{1} << 40) + 3;
    constexpr double tenth = 0.1; // no float32
    const auto build = [](COMPILER &game) {
        game.add("iBig", VAR_INTEGER);
        game.add("fTenth", VAR_FLOAT);
        game.add("Table", VAR_INTEGER, 2);
        game.add("Rates", VAR_FLOAT, 2);
    };
    std::vector<char> image;
    {
        COMPILER game;
        build(game);
        game.VarTab.GetVar(0)->value->SetInteger(big);
        game.VarTab.GetVar(1)->value->SetFloat(tenth);
        game.VarTab.GetVar(2)->value->GetArrayElement(1)->SetInteger(-big);
        game.VarTab.GetVar(3)->value->GetArrayElement(0)->SetInteger(big); // saved converted to the array's float
        image = game.save();
    }
    const uint8_t head[] = {0xff, 0xff, 0xff, 0xff, 0xff, storm::save::kWideFormat, 0, 0, 0};
    require(image.size() > sizeof(head) && std::equal(head, head + sizeof(head), (const uint8_t *)image.data()),
            "the wide state does not begin with its mark and format word");
    COMPILER loaded;
    build(loaded);
    loaded.load(image);
    require(loaded.errors.empty(), "the wide load reported: " + (loaded.errors.empty() ? "" : loaded.errors[0]));
    const auto integer = [&](size_t variable, int element) {
        DATA *value = loaded.VarTab.GetVar(variable)->value.get();
        value = element < 0 ? value : value->GetArrayElement(element);
        int64_t result = 0;
        require(value->GetType() == VAR_INTEGER && value->Get(result), "not an int");
        return result;
    };
    const auto real = [&](size_t variable, int element) {
        DATA *value = loaded.VarTab.GetVar(variable)->value.get();
        value = element < 0 ? value : value->GetArrayElement(element);
        double result = 0;
        require(value->GetType() == VAR_FLOAT && value->Get(result), "not a float");
        return std::bit_cast<uint64_t>(result);
    };
    require(integer(0, -1) == big && integer(2, 1) == -big, "a 64-bit int did not come back");
    require(real(1, -1) == std::bit_cast<uint64_t>(tenth), "a double did not come back bit for bit");
    require(real(3, 0) == std::bit_cast<uint64_t>(static_cast<double>(big)), "a drifted element lost its width");
    require(loaded.save() == image, "the loaded wide state saves differently");
    storm::script::Numbers::select(false);
}

// A state of the other number model is refused where it enters, before anything of it is applied.
void otherModelRefused()
{
    COMPILER game;
    game.add("iCount", VAR_INTEGER).Set(static_cast<int32_t>(7));
    const std::vector<char> narrow = game.save();
    storm::script::Numbers::select(true);
    const std::vector<char> wide = game.save();
    storm::save::ParsedState state;
    std::string error;
    require(storm::save::parseState(wide.data(), wide.size(), state, error), "the wide state does not parse: " + error);
    require(!storm::save::parseState(narrow.data(), narrow.size(), state, error) &&
                error.find("earlier test build") != std::string::npos,
            "an unmarked state was not refused under the wide model: " + error);
    std::vector<char> otherFormat = wide;
    // 2: the word between held values and events, which no build wrote
    for (const uint32_t word : {uint32_t{0}, uint32_t{2}, storm::save::kWideFormat + 1})
    {
        otherFormat[5] = static_cast<char>(word);
        require(!storm::save::parseState(otherFormat.data(), otherFormat.size(), state, error) &&
                    error.find("unknown format word " + std::to_string(word)) != std::string::npos,
                "a state of another wide format was not refused: " + error);
    }
    storm::script::Numbers::select(false);
    require(storm::save::parseState(narrow.data(), narrow.size(), state, error),
            "the narrow state does not parse: " + error);
    require(!storm::save::parseState(wide.data(), wide.size(), state, error) &&
                error.find("wide number model") != std::string::npos,
            "a marked state was not refused under the narrow model: " + error);
}

// Attributes holding values (Caribbean Legend's `:=`, format 2): an int, a double, a text, a function, a `ref` and an
// `aref` come back held, with their texts; a damaged holds field or held type is refused; a state of format 1 (an
// earlier test build's) still loads, its attributes as text.
void heldValues()
{
    storm::script::Numbers::select(true);
    constexpr int64_t big = (int64_t{1} << 40) + 3;
    const auto build = [](COMPILER &game) -> ATTRIBUTES & {
        game.add("Characters", VAR_OBJECT, 2);
        DATA &shop = game.add("Shop", VAR_OBJECT);
        return *shop.GetAClass();
    };
    std::vector<char> image;
    {
        COMPILER game;
        ATTRIBUTES &shop = build(game);
        DATA value(VAR_INTEGER);
        value.SetVCompiler(&game);
        value.SetInteger(big);
        shop.CreateAttribute("money").Hold(value);
        DATA rate(VAR_FLOAT);
        rate.SetVCompiler(&game);
        rate.SetFloat(0.1);
        shop.CreateAttribute("rate").Hold(rate);
        DATA name(VAR_STRING);
        name.SetVCompiler(&game);
        name.Set("Tortuga");
        shop.CreateAttribute("name").Hold(name);
        DATA function(VAR_FREF);
        function.SetVCompiler(&game);
        function.SetFref("Shop_Price");
        shop.CreateAttribute("price").Hold(function);
        shop.CreateAttribute("owner").SetReference(game.VarTab.GetVar(0)->value->GetArrayElement(1));
        ATTRIBUTES *id = game.VarTab.GetVar(0)->value->GetAClass(1)->CreateSubAClass(
            game.VarTab.GetVar(0)->value->GetAClass(1), "ship.name");
        id->SetValue(std::string_view("Black Pearl"));
        DATA aref(VAR_AREFERENCE);
        aref.SetVCompiler(&game);
        aref.SetAReference(id);
        shop.CreateAttribute("ship").Hold(aref);
        shop.CreateAttribute("plain").SetValue(std::string_view("text"));
        image = game.save();
        require(game.errors.empty(), "saving held values reported: " + (game.errors.empty() ? "" : game.errors[0]));
    }
    COMPILER loaded;
    ATTRIBUTES &shop = build(loaded);
    loaded.load(image);
    require(loaded.errors.empty(), "loading held values reported: " + (loaded.errors.empty() ? "" : loaded.errors[0]));
    const auto held = [&](const char *name) {
        ATTRIBUTES *attribute = shop.GetAttributeClass(name);
        require(attribute != nullptr, std::string("attribute ") + name + " is missing");
        return static_cast<DATA *>(attribute->GetHeld());
    };
    int64_t integerValue = 0;
    double realValue = 0;
    require(held("money") && held("money")->GetType() == VAR_INTEGER && held("money")->Get(integerValue) &&
                integerValue == big && shop.GetAttributeClass("money")->GetValue() == std::to_string(big),
            "a held int did not come back");
    require(held("rate") && held("rate")->GetType() == VAR_FLOAT && held("rate")->Get(realValue) && realValue == 0.1 &&
                shop.GetAttributeClass("rate")->GetValue() == "0.1",
            "a held double did not come back");
    require(held("name") && held("name")->GetType() == VAR_STRING &&
                shop.GetAttributeClass("name")->GetValue() == "Tortuga",
            "a held text did not come back");
    require(held("price") && held("price")->GetType() == VAR_FREF &&
                shop.GetAttributeClass("price")->GetValue() == "Shop_Price",
            "a held function did not come back");
    require(shop.GetAttributeClass("owner")->GetReference() == loaded.VarTab.GetVar(0)->value->GetArrayElement(1),
            "a held ref did not come back");
    require(held("ship") && held("ship")->GetType() == VAR_AREFERENCE && held("ship")->AttributesClass &&
                held("ship")->AttributesClass->GetValue() == "Black Pearl",
            "a held aref did not come back");
    require(!held("plain") && shop.GetAttributeClass("plain")->GetValue() == "text", "a text attribute came back held");
    require(loaded.save() == image, "the loaded held values save differently");

    // Damaged: find the holds field of "money" (its int follows: type 6, then the value).
    const auto refused = [&](std::vector<char> bytes, const char *what, const char *reason) {
        storm::save::ParsedState state;
        std::string error;
        require(!storm::save::parseState(bytes.data(), bytes.size(), state, error) &&
                    error.find(reason) != std::string::npos,
                std::string(what) + " was not refused for its reason: " + error);
    };
    const char needle[] = {6, 0, 0, 0};
    std::vector<char> pattern(needle, needle + 4);
    const int64_t bigBytes = big;
    pattern.insert(pattern.end(), (const char *)&bigBytes, (const char *)&bigBytes + 8);
    const auto at = std::search(image.begin(), image.end(), pattern.begin(), pattern.end());
    require(at != image.end() && at != image.begin() && at[-1] == 1, "the held int's bytes were not found");
    std::vector<char> damaged = image;
    damaged[at - image.begin() - 1] = 2;
    refused(damaged, "a holds field of 2", "attribute holds 2");
    damaged = image;
    damaged[at - image.begin()] = VAR_OBJECT;
    refused(damaged, "a held object", "attribute holds a value of type");

    // Format 1: the same tree without holds fields, no section.
    storm::save::StateWriter out(loaded);
    out.vdword(storm::save::kWideMark);
    const uint32_t one = 1;
    out.data(&one, sizeof(one));
    out.string("PROGRAM\\");
    out.vdword(loaded.SCodec.GetNum());
    for (uint32_t n = 0; n < loaded.SCodec.GetNum(); n++)
        out.string(n == 0 ? loaded.SCodec.Get() : loaded.SCodec.GetNext());
    out.vdword(1);
    out.string("seadogs.c");
    out.vdword(1);
    out.string("Shop");
    const uint32_t object = VAR_OBJECT, single = 1;
    out.data(&object, sizeof(object));
    out.data(&single, sizeof(single));
    const uint64_t entity = 0;
    out.data(&entity, sizeof(entity));
    out.vdword(1); // root: one child
    out.vdword(loaded.SCodec.Convert("root"));
    out.string(nullptr);
    out.vdword(0);
    out.vdword(loaded.SCodec.Convert("money"));
    out.string("5");
    const std::vector<char> old = out.take();
    COMPILER earlier;
    earlier.add("Shop", VAR_OBJECT);
    earlier.load(old);
    ATTRIBUTES *money = earlier.VarTab.GetVar(0)->value->GetAClass()->GetAttributeClass("money");
    require(earlier.errors.empty() && money && !money->GetHeld() && money->GetValue() == "5",
            "a format 1 state did not load its attributes as text");
    storm::script::Numbers::select(false);
}

// The events section (format 3): handlers and posted events with an argument of every kind come back as written; a
// damaged section is refused whole.
void eventsSection()
{
    storm::script::Numbers::select(true);
    using namespace storm::script;
    COMPILER game;
    game.add("Shop", VAR_OBJECT).GetAClass()->CreateAttribute("name").SetValue(std::string_view("Tortuga"));
    auto tree = std::make_shared<ATTRIBUTES>(game.SCodec);
    tree->CreateAttribute("x").SetValue(std::string_view("copied"));
    game.events.handlers = {{"evTick", "OnTick"}, {"evDay", "OnDay"}};
    PostedEvent full{"evDelayed", 4000, true, std::string("lfspaaaiiee"), {}};
    full.parameters = {int64_t{1} << 40,
                       0.1,
                       std::string("text"),
                       uint64_t{0xdeadbeef},
                       EventAttribute{},
                       EventAttribute{NamedAttribute{{"Shop", std::nullopt}, {"name"}}},
                       EventAttribute{tree},
                       EventEntity{},
                       EventEntity{NamedVariable{"Shop", std::nullopt}},
                       EventVariable{NamedVariable{"#new 0", 2u}},
                       EventVariable{}};
    game.events.posted = {full, PostedEvent{"evPlain", 0, false, std::nullopt, {}}};
    const std::vector<char> image = game.save();
    storm::save::ParsedState state;
    std::string error;
    require(storm::save::parseState(image.data(), image.size(), state, error), "the events do not parse: " + error);
    require(state.format == 3 && state.events != 0, "the state has no events section");
    EventState read;
    storm::save::StateReader in(image.data(), image.size(), state.events, state.format);
    require(storm::save::readEvents(in, &read, &game, error), "the events do not read: " + error);
    require(read.handlers.size() == 2 && read.handlers[1].event == "evDay" && read.handlers[1].function == "OnDay",
            "the handlers did not come back");
    require(read.posted.size() == 2 && !read.posted[1].format && read.posted[1].name == "evPlain",
            "an event without arguments did not come back");
    const PostedEvent &back = read.posted[0];
    require(back.name == "evDelayed" && back.remaining == 4000 && back.noTimeScale && back.format == full.format &&
                back.parameters.size() == 11 && !read.posted[1].noTimeScale,
            "the posted event's head did not come back");
    const auto &p = back.parameters;
    require(std::get<int64_t>(p[0]) == int64_t{1} << 40 && std::get<double>(p[1]) == 0.1 &&
                std::get<std::string>(p[2]) == "text" && std::get<uint64_t>(p[3]) == 0xdeadbeef,
            "a value argument did not come back");
    require(std::holds_alternative<std::monostate>(std::get<EventAttribute>(p[4]).target),
            "an empty attribute argument did not come back");
    const auto &place = std::get<NamedAttribute>(std::get<EventAttribute>(p[5]).target);
    require(place.owner.variable == "Shop" && !place.owner.element && place.path == std::vector<std::string>{"name"},
            "an attribute place did not come back");
    const auto &copy = std::get<AttributeTree>(std::get<EventAttribute>(p[6]).target);
    require(copy && copy->GetAttributeClass("x") && copy->GetAttributeClass("x")->GetValue() == "copied",
            "an attribute copy did not come back");
    require(!std::get<EventEntity>(p[7]).object && std::get<EventEntity>(p[8]).object->variable == "Shop",
            "an entity argument did not come back");
    require(std::get<EventVariable>(p[9]).variable->variable == "#new 0" &&
                std::get<EventVariable>(p[9]).variable->element == 2u && !std::get<EventVariable>(p[10]).variable,
            "a variable argument did not come back");

    // Damaged: a format letter no event has, an argument kind beyond the known ones, a cut section.
    const auto refused = [&](const std::vector<char> &bytes, const char *what, const char *reason) {
        storm::save::ParsedState parsed;
        std::string why;
        require(!storm::save::parseState(bytes.data(), bytes.size(), parsed, why) &&
                    why.find(reason) != std::string::npos,
                std::string(what) + " was not refused for its reason: " + why);
    };
    std::vector<char> damaged = image;
    const std::string format = "lfspaaaiiee";
    const auto at = std::search(damaged.begin(), damaged.end(), format.begin(), format.end());
    require(at != damaged.end(), "the format's bytes were not found");
    *at = 'q';
    refused(damaged, "a format letter 'q'", "format letter 'q'");
    // after the format and its zero: int64, double, "text" (length byte and 5 bytes), uint64, then the empty
    // attribute argument's kind and the place's kind
    const size_t kindAt = static_cast<size_t>(at - damaged.begin()) + format.size() + 1 + 8 + 8 + 6 + 8 + 1;
    damaged = image;
    require(damaged[kindAt - 1] == 0 && damaged[kindAt] == 1, "the argument kinds are not where they were expected");
    damaged[kindAt] = 3;
    refused(damaged, "an attribute argument of kind 3", "attribute argument of kind 3");
    refused(std::vector<char>(image.begin(), image.end() - 1), "a cut events section", "truncated");

    // An event of one argument: the argument is the state's last bytes.
    const auto single = [&](PostedEvent event) {
        COMPILER one;
        one.events.posted = {std::move(event)};
        return one.save();
    };
    damaged = single(PostedEvent{"evOne", 0, false, std::string("e"), {EventVariable{}}});
    require(damaged.back() == 0, "the variable argument's kind is not last");
    damaged.back() = 2;
    refused(damaged, "a variable argument of kind 2", "variable argument of kind 2");
    damaged = single(PostedEvent{"evOne", 0, false, std::string("s"), {std::string()}});
    require(damaged[damaged.size() - 2] == 1 && damaged.back() == 0, "the empty text is not last");
    damaged.pop_back();
    damaged.back() = 0; // a null string where the text was
    refused(damaged, "a null text argument", "truncated argument");
    COMPILER unnamed;
    unnamed.events.handlers = {{"", "OnNothing"}};
    refused(unnamed.save(), "a handler of an unnamed event", "no event name");

    // An attribute reference of a type no reference has (the section's entries, written by hand after the variables).
    COMPILER held;
    held.add("Sessions", VAR_OBJECT).GetAClass()->CreateAttribute("actor");
    const std::vector<char> plain = held.save(); // ends: no attribute references, no handlers, no posted events
    require(plain.size() > 3 && plain[plain.size() - 3] == 0 && plain[plain.size() - 2] == 0 && plain.back() == 0,
            "the plain state does not end with its empty sections");
    for (const uint32_t type : {uint32_t{VAR_REFERENCE}, uint32_t{99}})
    {
        storm::save::StateWriter out(held);
        out.vdword(1);
        out.vdword(0); // Sessions
        out.vdword(0xffffffff);
        out.string("actor");
        out.data(&type, sizeof(type));
        out.vdword(0xffffffff); // saved empty
        out.vdword(0);
        out.vdword(0);
        std::vector<char> bytes(plain.begin(), plain.end() - 3);
        const std::vector<char> tail = out.take();
        bytes.insert(bytes.end(), tail.begin(), tail.end());
        storm::save::ParsedState parsed;
        std::string why;
        if (type == VAR_REFERENCE)
            require(storm::save::parseState(bytes.data(), bytes.size(), parsed, why),
                    "the intact attribute reference was refused: " + why);
        else
            refused(bytes, "an attribute reference of type 99", "attribute reference of type 99");
    }
    storm::script::Numbers::select(false);
}

int main()
{
    heldValues();
    eventsSection();
    narrowLayout();
    wideRoundTrip();
    otherModelRefused();
    storm::script::Numbers::select(true);
    damagedStates();
    storm::script::Numbers::select(false);
    compactLayout();
    typeDrift();
    referenceBeforeResize();
    variablesTheProgramCannotTake();
    referencesBeyondTheProgram();
    arrayElementDrift();
    rootAttributeReference();
    damagedStates();
    newArraysAndRunTimeSizes();
    untrustedNewArrays();
    referencesNamingEachOther();
    attributeReferences();
    std::cout << "PASS: a state is parsed whole before it is applied; drifted scalars and elements, resized arrays, "
                 "references into them and variables the program cannot take load without desynchronising the rest\n";
}
