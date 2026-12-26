// A save is one write of the whole record (CoreImpl::SaveState, SetSaveData): what the slot holds when the save
// stops at each step. A load checks the whole file before the running game is erased (CoreImpl::ReadStateFile):
// which records it refuses, and that the game runs on after a refusal. A script call cut at its limit ends the
// session, and no save is made after it.
#include "compiler.h"
#include "core_impl.h"
#include "game_profile.hpp"
#include "load_watch.hpp"
#include "platform/storage.hpp"
#include "save_file.hpp"
#include "save_state.hpp"
#include "save_trash.hpp"
#include "script_libriary.h"
#include "vma.hpp"

#include "../save_highseas/writer.hpp"

#include <catch2/catch.hpp>

#include <bit>
#include <functional>
#include <cmath>
#include <csignal>
#include <random>
#include <sys/resource.h>

namespace fs = std::filesystem;
using storm::save::Bytes;

namespace
{
fs::path SavesFolder()
{
    return fs::temp_directory_path() / "saves";
}

constexpr char kProgram[] = R"(
#libriary "save_session_library"
native void SetAttributeReference(ref holder, string name, ref target);

int gCounter = 7;
string gFailedRecord = "";
string gFailedReason = "";

#event_handler("AndroidSaveFailed", "AndroidSaveFailed");

void AndroidSaveFailed()
{
	gFailedRecord = GetEventData();
	gFailedReason = GetEventData();
}

string gLoadFailedRecord = "";
string gLoadFailedReason = "";

#event_handler("AndroidLoadFailed", "AndroidLoadFailed");

void AndroidLoadFailed()
{
	gLoadFailedRecord = GetEventData();
	gLoadFailedReason = GetEventData();
}

// what the games' save window does for a load: the record goes to their LoadGame through this event
void LoadGame()
{
	string record = GetEventData();
	DelEventHandler("evntLoad", "LoadGame");
	LoadEngineState(record);
}

int AskLoad()
{
	SetEventHandler("evntLoad", "LoadGame", 1);
	PostEvent("evntLoad", 0, "s", "SAVE\Hero\Port Royal");
	return 1;
}

int gLoadHandled = 0;

void CountLoad()
{
	gLoadHandled = gLoadHandled + 1;
	DelEventHandler("evntLoad", "CountLoad");
}

// events that are no load of a record: evntLoad with a number, another event with a record
int AskNoLoad()
{
	SetEventHandler("evntLoad", "CountLoad", 0);
	PostEvent("evntLoad", 0, "l", 3);
	PostEvent("evntSaveRecord", 0, "s", "SAVE\Hero\Port Royal");
	return 1;
}

int LoadHandled()
{
	return gLoadHandled;
}

void OnLoad()
{
}

int Bump()
{
	gCounter = gCounter + 1;
	return gCounter;
}

ref gRows[];
ref gRowsAlias[];
ref gCell;
ref gChain;

int MakeArrays()
{
	@gRows = 2;
	@gRowsAlias = 2;
	for (int i = 0; i < 2; i++)
	{
		gRows[i] = new string[3];
		gRows[i][2] = "row" + i;
		gRowsAlias[i] = gRows[i];
	}
	ref row = gRows[1];
	ref cell = row[2];
	gCell = cell;
	ref outer = new ref[1];
	ref inner = new int[2];
	inner[1] = 77;
	outer[0] = inner;
	gChain = outer;
	return 1;
}

int CheckArrays()
{
	int found = 0;
	if (@gRows == 2 && gRows[1][2] == "row1") found = found + 1;
	gRows[0][2] = "changed";
	if (gRowsAlias[0][2] == "changed") found = found + 2;
	if (gCell == "row1") found = found + 4;
	gRows[1][2] = "again";
	if (gCell == "again") found = found + 8;
	ref outer = gChain;
	ref inner = outer[0];
	if (inner[1] == 77) found = found + 16;
	return found;
}

fref gHandler;

int SetHandler()
{
	gHandler = &Bump;
	return 1;
}

int CallHandler()
{
	return gHandler();
}

object gSeatChars[3];
object gSession;

int MakeAttributeReferences()
{
	gSeatChars[2].id = "Hero";
	SetAttributeReference(&gSession, "actor", &gSeatChars[2]);
	ref cells = new int[2];
	cells[1] = 55;
	ref cell = cells[1];
	SetAttributeReference(&gSession, "cell", cell);
	object gone;
	SetAttributeReference(&gSession, "gone", &gone);
	return 1;
}

int CheckAttributeReferences()
{
	int found = 0;
	ref actor = gSession.actor;
	if (actor.id == "Hero") found = found + 1;
	gSeatChars[2].id = "Renamed";
	if (actor.id == "Renamed") found = found + 2;
	ref cell = gSession.cell;
	if (cell == 55) found = found + 4;
	if (CheckAttribute(&gSession, "gone") && gSession.gone == "") found = found + 8;
	return found;
}

object gOdd;
ref gObjs;

int MakeOddNamesAndNewOwner()
{
	gOdd.a.b = "text";
	SetAttributeReference(&gOdd, "", &gSeatChars[0]);
	SetAttributeReference(&gOdd, "a.b", &gSeatChars[0]);
	ref objs = new object[2];
	gObjs = objs;
	ref owner = objs[1];
	SetAttributeReference(owner, "actor", &gSeatChars[1]);
	gSeatChars[1].id = "Mate";
	return 1;
}

int CheckOddNamesAndNewOwner()
{
	int found = 0;
	if (gOdd.a.b == "text") found = found + 1;
	ref objs = gObjs;
	ref owner = objs[1];
	ref actor = owner.actor;
	if (actor.id == "Mate") found = found + 2;
	return found;
}

int gWhole[3];
ref gWholeRef;
aref gNewAttribute;
aref gOnlyAttribute;

int MakeWholeAndNewArefs()
{
	gWhole[2] = 9;
	makeref(gWholeRef, gWhole);
	ref objs = new object[2];
	gObjs = objs;
	objs[1].crew.boatswain = "Hans";
	makearef(gNewAttribute, objs[1].crew);
	ref alone = new object[2];
	alone[1].hold.deep = "rum";
	makearef(gOnlyAttribute, alone[1].hold.deep);
	return 1;
}

object gHolder;
aref gDeleted;

int MakeDeletedAref()
{
	gHolder.locator.x = "1";
	makearef(gDeleted, gHolder.locator);
	DeleteAttribute(&gHolder, "locator");
	return 1;
}

int CheckWholeAndNewArefs()
{
	int found = 0;
	if (gWholeRef[2] == 9) found = found + 1;
	gWhole[2] = 10;
	if (gWholeRef[2] == 10) found = found + 2;
	if (gNewAttribute.boatswain == "Hans") found = found + 4;
	ref objs = gObjs;
	objs[1].crew.boatswain = "Piet";
	if (gNewAttribute.boatswain == "Piet") found = found + 8;
	if (GetAttributeValue(gOnlyAttribute) == "rum") found = found + 16;
	return found;
}

int Spin()
{
	while (true)
	{
		gCounter = gCounter + 1;
	}
	return 0;
}
)";

// The program of the Caribbean Legend cases (HighSeas state model): attributes holding values, a handler set at run
// time, a posted event with an argument of every kind a script posts.
constexpr char kHighSeasProgram[] = R"(
int gFired = 0;
int gWide = 0;
float gReal = 0.0;
string gText = "";
string gAttribute = "";
string gCopy = "";
int gVariable = 0;
int gTarget = 41;
object gShop;
ref gObjects;

int Three()
{
	return 3;
}

void OnDelayed(int wide, float real, string text, aref attribute, aref copied, ref variable)
{
	gFired = gFired + 1;
	gWide = wide;
	gReal = real;
	gText = text;
	gAttribute = attribute.name;
	gCopy = copied.x;
	gVariable = variable;
}

void OnLoad()
{
}

int Prepare()
{
	gShop.money := 1099511627779;
	gShop.rate := 0.1;
	gShop.call := &Three;
	gShop.child.name = "Tortuga";
	ref objects = new object[1];
	objects[0].x = "copied";
	SetEventHandler("evDelayed", "OnDelayed", 0);
	PostEvent("evDelayed", 5000, "lfsaae", 1099511627779, 0.1, "text", &gShop.child, objects[0], &gTarget);
	PostEvent("evPlain", 7000);
	return 1;
}

int HoldNaN()
{
	float big = 1000000000.0;
	for (int i = 0; i < 6; i++) { big = big * big; }
	gShop.nan := big - big;
	return 1;
}

// A copy of an object no global owns, posted with an event, whose attributes hold a ref and an aref.
int PostHeldReferences()
{
	ref copies = new object[1];
	copies[0].who := &gShop;
	aref child;
	makearef(child, gShop.child);
	copies[0].where := child;
	SetEventHandler("evCopy", "OnCopy", 0);
	PostEvent("evCopy", 100, "a", copies[0]);
	return 1;
}

void OnCopy(aref copy)
{
}

// An aref held by an attribute whose target is deleted before the save.
int HoldDeletedAref()
{
	gShop.gone = "soon";
	aref gone;
	makearef(gone, gShop.gone);
	gShop.link := gone;
	DeleteAttribute(&gShop, "gone");
	return 1;
}

// An event whose delay runs by real time (the game's own engine saves the mark with it), with a wide argument.
int gRealValue = 0;

void OnReal(int value)
{
	gRealValue = value;
}

int PostRealTime()
{
	SetEventHandler("evReal", "OnReal", 0);
	PostEventNoTimeScale("evReal", 100, "l", 1099511627779);
	return 1;
}

int RealValueIsWide()
{
	return gRealValue == 1099511627779;
}

// What a save holds back: a handler the scripts set statically (it comes with its segment), one deleted in this frame,
// the event being run when the save is made.
#event_handler("evStatic", "OnStatic");

void OnStatic()
{
}

int DeleteDelayedHandler()
{
	DelEventHandler("evDelayed", "OnDelayed");
	return 1;
}

void SaveInHandler()
{
	SaveEngineState("SAVE\Hero\Port Royal");
}

int PostSaving()
{
	SetEventHandler("evSaving", "SaveInHandler", 0);
	PostEvent("evSaving", 0);
	return 1;
}

// Attribute arguments: written to by the handler (the attribute itself, not a copy), deleted before the save or
// after the load.
void OnWrite(aref attribute)
{
	attribute.seen = "yes";
}

int PostWrite()
{
	SetEventHandler("evWrite", "OnWrite", 0);
	PostEvent("evWrite", 100, "a", &gShop.child);
	return 1;
}

int WriteSeen()
{
	return gShop.child.seen == "yes";
}

int PostDeleted()
{
	gShop.temporary = "1";
	SetEventHandler("evDeleted", "OnWrite", 0);
	PostEvent("evDeleted", 100, "a", &gShop.temporary);
	DeleteAttribute(&gShop, "temporary");
	return 1;
}

int DeleteChild()
{
	DeleteAttribute(&gShop, "child");
	return 1;
}

// Variable arguments the edited state no longer resolves.
int gNamedTarget = 0;
int gList[3];

void OnVariable(ref variable)
{
}

int PostVariables()
{
	SetEventHandler("evNamed", "OnVariable", 0);
	PostEvent("evNamed", 100, "e", &gNamedTarget);
	SetEventHandler("evElement", "OnVariable", 0);
	PostEvent("evElement", 100, "e", &gList[2]);
	return 1;
}

// A handler whose function is in a segment the save's program does not load (cllib.c).
int SetLibraryHandler()
{
	SetEventHandler("evLibrary", "OnLibrary", 0);
	return 1;
}

int Check()
{
	int found = 0;
	if (gShop.money + 1 == 1099511627780) found = found + 1;
	if (gShop.rate + 1 == 1.1) found = found + 2;
	if (gShop.call() == 3) found = found + 4;
	if (gFired == 1 && gWide == 1099511627779 && gReal == 0.1 && gText == "text") found = found + 8;
	if (gAttribute == "Tortuga" && gCopy == "copied" && gVariable == 41) found = found + 16;
	return found;
}
)";

// A Caribbean Legend program whose posted events name entities ('i'): its OnLoad makes gShip's entity again, as the
// game's OnLoad makes its entities; gGhost's is not made again.
constexpr char kEntitiesProgram[] = R"(
object gShip;
object gGhost;
string gWho = "";
int gGhostFired = 0;

void OnShip(aref who)
{
	gWho = who.tag;
}

void OnGhost(aref who)
{
	gGhostFired = gGhostFired + 1;
}

void OnLoad()
{
	CreateEntity(&gShip, "SaveProbe");
}

int GhostFired()
{
	return gGhostFired;
}

int Prepare()
{
	CreateEntity(&gShip, "SaveProbe");
	CreateEntity(&gGhost, "SaveProbe");
	gShip.tag = "ship";
	SetEventHandler("evShip", "OnShip", 0);
	SetEventHandler("evGhost", "OnGhost", 0);
	PostEvent("evShip", 100, "i", &gShip);
	PostEvent("evGhost", 100, "i", &gGhost);
	return 1;
}
)";

// A segment the engine attaches for itself (the touch interface's scripts, the scene sweep's): a run-time handler and
// an event it posts, counted by a global of its own.
constexpr char kAttachedProgram[] = R"(
int gAttachedRuns = 0;

void OnAttached()
{
	gAttachedRuns = gAttachedRuns + 1;
}

int StartAttached()
{
	SetEventHandler("evAttached", "OnAttached", 0);
	PostEvent("evAttached", 1000);
	return 1;
}

int AttachedRuns()
{
	return gAttachedRuns;
}
)";

// The program the saves of Caribbean Legend's own engine below are made for (tests/save_highseas/writer.hpp writes
// them): one global of every kind their state keeps, and functions that read them back.
constexpr char kTheirsProgram[] = R"(
int gInts[2];
float gReal = 0.0;
bool gFlag = false;
string gTexts[3];
string gFn = "";
object gHero;
ref gWhole;
ref gElement;
aref gShip;
ref gWild;
ref gWildElement;
aref gSelf;
int gKept = 9;
int gTouched = 0;
object gCrew[2];
ref gLists[2];

int gCalls = 0;
string gArgs = "";

int Answer()
{
	return 1;
}

// The handler the saves below keep for their event "Tick": the second call is the event posted with arguments.
void fn()
{
	gCalls = gCalls + 1;
	if (gCalls == 2)
	{
		int number = GetEventData();
		string text = GetEventData();
		aref attribute = GetEventData();
		gArgs = "" + number + text + GetAttributeName(attribute);
	}
}

int Calls()
{
	return gCalls;
}

void OnLoad()
{
}

int IntsBack()
{
	return @gInts == 3 && gInts[0] == 5 && gInts[1] == -6 && gInts[2] == 4294967296;
}

int NumbersBack()
{
	return gReal == 0.1 && gFlag == 1;
}

int TextsBack()
{
	return gTexts[1] == "" && gTexts[2] == "Привет";
}

int HeroBack()
{
	return gHero.name == "Charles" && gHero.money == "2500" && CheckAttribute(&gHero, "Ship.list");
}

int HeldBack()
{
	aref ship = gHero.x;
	return gHero.held + 1 == 43 && gHero.y == 0.1 && gHero.z == "Answer" && gHero.aaaa == 3000000000 && gHero.ppq == "kept" && GetAttributeName(ship) == "Ship";
}

int RefsBack()
{
	int r = 0;
	if (gWhole[2] == 4294967296) r = r + 1;
	gElement = 11;
	if (gInts[2] == 11) r = r + 2;
	if (GetAttributeName(gShip) == "Ship") r = r + 4;
	return r;
}

int WildBack()
{
	gWildElement = 80;
	return gWild[0] == 7 && gWild[1] == 80 && gWild[2] == 9;
}

// The number the reference gWild names is the one the attribute gHero.held holds.
int SharedBack()
{
	gWild = 43;
	return gHero.held == 43;
}

int CrewBack()
{
	ref first = gLists[0];
	ref second = gLists[1];
	return @gCrew == 3 && gCrew[2].name == "third" && first[1] == 2 && second[0] == 3;
}

int HeroAttributes()
{
	return GetAttributesNum(&gHero);
}

int SelfEmpty()
{
	return !CheckAttribute(gSelf, "");
}

int KeptBack()
{
	return gKept == 9;
}
)";

void ChooseGame()
{
    static bool chosen = false;
    if (chosen)
        return;
    chosen = true;
    for (auto *c : __STORM_CLASSES_REGISTRY) // as CoreImpl::Init: FindVMA looks classes up by hash
        c->SetHash(MakeHashValue(c->GetName()));
    const fs::path game = fs::temp_directory_path() / "game";
    fs::create_directories(game / "PROGRAM");
    std::ofstream(game / "PROGRAM" / "main.c") << kProgram;
    std::ofstream(game / "PROGRAM" / "library.c") << "int gLibrary = 1;\n";
    std::ofstream(game / "PROGRAM" / "highseas.c") << kHighSeasProgram;
    std::ofstream(game / "PROGRAM" / "entities.c") << kEntitiesProgram;
    std::ofstream(game / "PROGRAM" / "attached.c") << kAttachedProgram;
    std::ofstream(game / "PROGRAM" / "cllib.c") << "void OnLibrary()\n{\n}\n";
    std::ofstream(game / "PROGRAM" / "theirs.c") << kTheirsProgram;
    fs::current_path(game);
    storm::setGameProfile(storm::GameProfile::Legacy);
    storm::storage::select({.game = game, .saves = SavesFolder()});
    fio->ScanResourcePaths();
}

// SetAttributeReference(ref holder, string name, ref target): holder's child attribute named exactly `name` (a dot or
// nothing included, as a native can make one) holds a script reference to target, as Caribbean Legend's
// DynamicObject_SetActorNative makes one.
uint32_t SetAttributeReference(VS_STACK *stack)
{
    auto *target = static_cast<VDATA *>(stack->Pop());
    auto *name = static_cast<VDATA *>(stack->Pop());
    auto *holder = static_cast<VDATA *>(stack->Pop());
    ATTRIBUTES *owner = holder->GetAClass();
    ATTRIBUTES *attribute = owner->GetAttributeClass(name->GetString());
    (attribute ? *attribute : owner->CreateAttribute(name->GetString())).SetReference(target->GetVarPointer());
    return IFUNCRESULT_OK;
}

// An entity of no behaviour: what the entities programs' objects are bound to.
struct SaveProbe final : Entity
{
    bool Init() override
    {
        return true;
    }
    void ProcessStage(Stage, uint32_t) override
    {
    }
};
CREATE_CLASS(SaveProbe)

class save_session_library : public SCRIPT_LIBRIARY
{
  public:
    bool Init() override
    {
        IFUNCINFO info;
        info.pFuncName = "SetAttributeReference";
        info.pReturnValueName = "void";
        info.nArguments = 3;
        info.pFuncAddress = SetAttributeReference;
        core.SetScriptFunction(&info);
        return true;
    }
};
} // namespace

CREATE_SCRIPTLIBRIARY(save_session_library)

namespace
{
// The program above in a compiler of its own, with an empty saves folder.
struct Game
{
    // the game's folders and profile before the compiler exists
    const bool chosen;
    std::vector<std::string> diagnostics;
    COMPILER compiler;

    explicit Game(storm::GameProfile profile = storm::GameProfile::Legacy, const char *program = "main.c")
        : chosen((ChooseGame(), storm::setGameProfile(profile), true))
    {
        fs::remove_all(SavesFolder());
        fs::create_directories(SavesFolder() / "Hero");
        core_internal.Compiler = &compiler;

        compiler.ConfigureCompileCheck(&diagnostics, true);
        compiler.SetProgramDirectory("PROGRAM");
        REQUIRE(compiler.BC_LoadSegment(program));
    }
    ~Game()
    {
        core_internal.ProcessSaveLoad(); // nothing of this case waits in the core
        storm::save::trash().rollback();
        compiler.Release();
        core_internal.Compiler = nullptr;
        storm::setGameProfile(storm::GameProfile::Legacy);
    }

    std::string Text(const char *variable)
    {
        return static_cast<VDATA *>(core_internal.GetScriptVariable(variable))->GetString();
    }
    int Run(const char *function)
    {
        std::string value;
        REQUIRE(compiler.RunScriptFunction(function, value));
        return std::stoi(value);
    }
};

constexpr char kSlot[] = "SAVE\\Hero\\Port Royal";

fs::path SlotFile()
{
    return SavesFolder() / "Hero" / "Port Royal";
}

Bytes Description(unsigned seed, size_t size = 3000)
{
    Bytes data(size);
    std::mt19937 random(seed);
    for (char &byte : data)
        byte = static_cast<char>(random());
    return data;
}

Bytes File(const fs::path &path)
{
    Bytes data;
    std::string error;
    REQUIRE(storm::save::readFile(path, data, error));
    return data;
}

bool Save(const Bytes &description, const char *record = kSlot)
{
    Bytes data = description;
    return core_internal.SaveState(record) &&
           core_internal.SetSaveData(record, data.data(), static_cast<int32_t>(data.size()));
}

// The record with this description is whole: its state and its description both read back.
bool Whole(const fs::path &path, const Bytes &description)
{
    const Bytes file = File(path);
    Bytes raw, data;
    std::string error;
    return storm::save::readState(file, raw, error) && storm::save::readExtData(file, data, error) &&
           data == description;
}

// The record's file with another head of its state: the program directory and the segments it names.
void RewriteProgram(const std::optional<std::string> &directory, const std::vector<std::string> &segments)
{
    const Bytes file = File(SlotFile());
    Bytes raw, description;
    std::string error;
    REQUIRE(storm::save::readState(file, raw, error));
    REQUIRE(storm::save::readExtData(file, description, error));
    // The head as the state lays it out (save_state.hpp): directory, name codec, segments.
    storm::save::StateReader in(raw.data(), raw.size());
    std::optional<std::string> text;
    uint32_t count = 0;
    REQUIRE(in.String(text));
    const size_t codec = in.Position();
    REQUIRE(in.VDword(count));
    for (uint32_t n = 0; n < count; ++n)
        REQUIRE(in.String(text));
    const size_t codec_end = in.Position();
    REQUIRE(in.VDword(count));
    for (uint32_t n = 0; n < count; ++n)
        REQUIRE(in.String(text));
    const size_t variables = in.Position();

    Bytes changed;
    const auto string = [&](const std::string &value) {
        changed.push_back(static_cast<char>(value.size() + 1));
        changed.insert(changed.end(), value.c_str(), value.c_str() + value.size() + 1);
    };
    if (directory)
        string(*directory);
    else
        changed.push_back(0);
    changed.insert(changed.end(), raw.begin() + codec, raw.begin() + codec_end);
    changed.push_back(static_cast<char>(segments.size()));
    for (const std::string &segment : segments)
        string(segment);
    changed.insert(changed.end(), raw.begin() + variables, raw.end());

    Bytes image;
    REQUIRE(storm::save::buildState("save", changed.data(), static_cast<uint32_t>(changed.size()), image, error));
    REQUIRE(storm::save::appendExtData(image, "save", description.data(), static_cast<uint32_t>(description.size()),
                                       error));
    std::ofstream(SlotFile(), std::ios::binary | std::ios::trunc).write(image.data(), image.size());
}

// More names than a bucket of the VM's name table takes: seven letters whose last three are the same share the low 9
// bits of the hash.
std::vector<std::string> NamesOfOneBucket()
{
    static constexpr std::string_view kDigits = "0123456789abcdefghijklmnopqrstuvwxyz";
    std::vector<std::string> names;
    for (size_t n = 0; names.size() <= STRING_CODEC::kBucketNames; ++n)
        names.push_back(
            {kDigits[n / 46656], kDigits[n / 1296 % 36], kDigits[n / 36 % 36], kDigits[n % 36], 'b', 'c', 'd'});
    return names;
}

// The record's file with its state changed by `edit`.
void RewriteState(const std::function<void(Bytes &)> &edit)
{
    const Bytes file = File(SlotFile());
    Bytes raw, description, image;
    std::string error;
    REQUIRE(storm::save::readState(file, raw, error));
    REQUIRE(storm::save::readExtData(file, description, error));
    edit(raw);
    REQUIRE(storm::save::buildState("save", raw.data(), static_cast<uint32_t>(raw.size()), image, error));
    REQUIRE(storm::save::appendExtData(image, "save", description.data(), static_cast<uint32_t>(description.size()),
                                       error));
    std::ofstream(SlotFile(), std::ios::binary | std::ios::trunc).write(image.data(), image.size());
}

// The events the record's state keeps.
storm::script::EventState SavedEvents(COMPILER &compiler)
{
    Bytes raw;
    std::string error;
    REQUIRE(storm::save::readState(File(SlotFile()), raw, error));
    storm::save::ParsedState state;
    REQUIRE(storm::save::parseState(raw.data(), raw.size(), state, error));
    storm::script::EventState events;
    storm::save::StateReader in(raw.data(), raw.size(), state.events, state.format);
    REQUIRE(storm::save::readEvents(in, &events, &compiler, error));
    return events;
}

std::vector<std::string> SavedHandlers(COMPILER &compiler)
{
    std::vector<std::string> handlers;
    for (const auto &handler : SavedEvents(compiler).handlers)
        handlers.push_back(handler.event + ":" + handler.function);
    return handlers;
}

std::vector<std::string> SavedPosted(COMPILER &compiler)
{
    std::vector<std::string> posted;
    for (const auto &event : SavedEvents(compiler).posted)
        posted.push_back(event.name);
    return posted;
}

// The record's file with its state cut to `size` bytes.
void CutState(size_t size)
{
    Bytes raw, image;
    std::string error;
    REQUIRE(storm::save::readState(File(SlotFile()), raw, error));
    REQUIRE(size < raw.size());
    REQUIRE(storm::save::buildState("save", raw.data(), static_cast<uint32_t>(size), image, error));
    std::ofstream(SlotFile(), std::ios::binary | std::ios::trunc).write(image.data(), image.size());
}

size_t StateSize()
{
    Bytes raw;
    std::string error;
    REQUIRE(storm::save::readState(File(SlotFile()), raw, error));
    return raw.size();
}

// What the save folder shows to a session that starts now (FILE_SERVICE lists a folder after Trash::recover).
std::vector<std::string> ListedByNextSession()
{
    storm::save::Trash next;
    next.recover(SavesFolder() / "Hero");
    std::vector<std::string> names;
    for (const auto &entry : fs::directory_iterator(SavesFolder() / "Hero"))
        if (!storm::save::isReservedName(entry.path().filename().string()))
            names.push_back(entry.path().filename().string());
    std::ranges::sort(names);
    return names;
}
} // namespace

TEST_CASE("a save is the bytes the state write followed by the description rewrite produced")
{
    Game game;
    const Bytes description = Description(1);
    REQUIRE(Save(description));
    const Bytes file = File(SlotFile());

    Bytes raw, composed;
    std::string error;
    REQUIRE(storm::save::readState(file, raw, error));
    REQUIRE(storm::save::buildState("save", raw.data(), static_cast<uint32_t>(raw.size()), composed, error));
    REQUIRE(storm::save::appendExtData(composed, "save", description.data(), static_cast<uint32_t>(description.size()),
                                       error));
    REQUIRE((file == composed));
    REQUIRE(ListedByNextSession() == std::vector<std::string>{"Port Royal"});
    REQUIRE(!storm::platform::saveInProgress());
}

TEST_CASE("a process that dies between the state and the description keeps the previous save")
{
    Game game;
    const Bytes previous_description = Description(2);
    REQUIRE(Save(previous_description));
    const Bytes previous = File(SlotFile());

    SECTION("the scripts replace the slot in place")
    {
        game.Run("Bump");
        REQUIRE(core_internal.SaveState(kSlot));
        CHECK(storm::platform::saveInProgress());
        CHECK((File(SlotFile()) == previous));
    }
    SECTION("the scripts delete the slot first")
    {
        REQUIRE(fio->_DeleteFile(kSlot));
        game.Run("Bump");
        REQUIRE(core_internal.SaveState(kSlot));
        CHECK(!fs::exists(SlotFile()));
    }
    REQUIRE(ListedByNextSession() == std::vector<std::string>{"Port Royal"});
    REQUIRE((File(SlotFile()) == previous));
}

TEST_CASE("a save that fails keeps the previous save and tells the scripts")
{
    Game game;
    const Bytes previous_description = Description(3);
    REQUIRE(Save(previous_description));
    const Bytes previous = File(SlotFile());
    REQUIRE(fio->_DeleteFile(kSlot)); // as the game's save screen replaces a slot
    game.Run("Bump");

    SECTION("the description never comes")
    {
        REQUIRE(core_internal.SaveState(kSlot));
    }
    SECTION("the description is empty")
    {
        REQUIRE(core_internal.SaveState(kSlot));
        Bytes none(1);
        CHECK(!core_internal.SetSaveData(kSlot, none.data(), 0));
    }
    SECTION("the file cannot grow to the record's size: a short write, then a refused one")
    {
        Bytes description = Description(4, 64 * 1024);
        REQUIRE(core_internal.SaveState(kSlot));
        rlimit before{};
        REQUIRE(getrlimit(RLIMIT_FSIZE, &before) == 0);
        std::signal(SIGXFSZ, SIG_IGN);
        const rlimit small{4096, before.rlim_max};
        REQUIRE(setrlimit(RLIMIT_FSIZE, &small) == 0);
        const bool saved =
            core_internal.SetSaveData(kSlot, description.data(), static_cast<int32_t>(description.size()));
        REQUIRE(setrlimit(RLIMIT_FSIZE, &before) == 0);
        CHECK(!saved);
    }
    SECTION("the description names another record")
    {
        REQUIRE(core_internal.SaveState(kSlot));
        Bytes description = Description(5);
        CHECK(!core_internal.SetSaveData("SAVE\\Hero\\Tortuga", description.data(),
                                         static_cast<int32_t>(description.size())));
        CHECK(!fs::exists(SavesFolder() / "Hero" / "Tortuga"));
    }
    core_internal.ProcessSaveLoad();
    CHECK(!storm::platform::saveInProgress());
    CHECK(game.Text("gFailedRecord") == kSlot);
    CHECK(!game.Text("gFailedReason").empty());
    CHECK(ListedByNextSession() == std::vector<std::string>{"Port Royal"});
    CHECK((File(SlotFile()) == previous));
    CHECK(!fs::exists(storm::save::withSuffix(SlotFile(), storm::save::kTempSuffix)));
}

TEST_CASE("a description without a state changes no record")
{
    Game game;
    const Bytes description = Description(6);
    REQUIRE(Save(description));
    const Bytes previous = File(SlotFile());
    Bytes other = Description(7);
    CHECK(!core_internal.SetSaveData(kSlot, other.data(), static_cast<int32_t>(other.size())));
    CHECK((File(SlotFile()) == previous));
}

TEST_CASE("the save that replaces a slot makes the slot's delete final")
{
    Game game;
    REQUIRE(Save(Description(8)));
    REQUIRE(fio->_DeleteFile(kSlot));
    game.Run("Bump");
    const Bytes description = Description(9);
    REQUIRE(Save(description));
    REQUIRE(Whole(SlotFile(), description));
    REQUIRE(!fs::exists(storm::save::withSuffix(SlotFile(), storm::save::kDeletedSuffix)));
}

TEST_CASE("a save of another record does not make a slot's delete final")
{
    Game game;
    REQUIRE(Save(Description(14)));
    const Bytes previous = File(SlotFile());
    REQUIRE(fio->_DeleteFile(kSlot));                      // the scripts replace the slot: its save is still to come
    REQUIRE(Save(Description(15), "SAVE\\Hero\\Tortuga")); // another save lands first
    CHECK(fs::exists(storm::save::withSuffix(SlotFile(), storm::save::kDeletedSuffix)));
    REQUIRE(core_internal.SaveState(kSlot)); // the slot's own save fails
    Bytes none(1);
    CHECK(!core_internal.SetSaveData(kSlot, none.data(), 0));
    CHECK((File(SlotFile()) == previous));
    CHECK(ListedByNextSession() == std::vector<std::string>{"Port Royal", "Tortuga"});
}

// A load the player asked for: LoadEngineState, then the frame's step. True when the load was accepted.
bool Load()
{
    storm::loadWatch().Requested(kSlot);
    if (!core_internal.InitiateStateLoading(kSlot))
        return false;
    core_internal.ProcessSaveLoad();
    return true;
}

TEST_CASE("a save of this program loads")
{
    Game game;
    REQUIRE(Save(Description(10)));
    SECTION("as written")
    {
    }
    SECTION("with its program directory spelled another way")
    {
        RewriteProgram("program/", {"MAIN.C"});
    }
    REQUIRE(game.Run("Bump") == 8);
    REQUIRE(Load());
    REQUIRE(game.Run("Bump") == 8);
    REQUIRE(game.compiler.BC_SegmentIsLoaded("main.c"));
}

TEST_CASE("arrays made by new come back from a save as the references left them")
{
    Game game;
    REQUIRE(game.Run("MakeArrays") == 1);
    REQUIRE(game.Run("CheckArrays") == 31); // the program itself, before any save
    REQUIRE(game.Run("MakeArrays") == 1);
    REQUIRE(Save(Description(12)));
    // The arrays the saved references reach, each once: the two rows, the outer and the inner array; not the first
    // call's, which no reference reaches any more.
    Bytes raw;
    std::string error;
    REQUIRE(storm::save::readState(File(SlotFile()), raw, error));
    storm::save::ParsedState state;
    REQUIRE(storm::save::parseState(raw.data(), raw.size(), state, error));
    CHECK(std::ranges::count_if(state.variables, [](const auto &v) { return v.name.starts_with('#'); }) == 4);
    REQUIRE(Load());
    // all of it: the rows, one array behind both of their references, a reference to an element, an array reached only
    // through another new array
    CHECK(game.Run("CheckArrays") == 31);
    CHECK(game.diagnostics.empty());
}

TEST_CASE("a reference to a whole global array and arefs into new objects come back from a save")
{
    Game game;
    REQUIRE(game.Run("MakeWholeAndNewArefs") == 1);
    REQUIRE(game.Run("CheckWholeAndNewArefs") == 31); // the program itself, before any save
    REQUIRE(game.Run("MakeWholeAndNewArefs") == 1);
    REQUIRE(Save(Description(18)));
    CHECK(game.diagnostics.empty());
    game.diagnostics.clear();
    REQUIRE(Load());
    // the whole array, an aref into a new object a ref also reaches, one deep into element 1 of a new array only the
    // aref reaches
    CHECK(game.Run("CheckWholeAndNewArefs") == 31);
    CHECK(game.diagnostics.empty());
}

TEST_CASE("an aref to a deleted attribute is saved empty")
{
    Game game;
    REQUIRE(game.Run("MakeDeletedAref") == 1);
    REQUIRE(Save(Description(20)));
    CHECK(game.diagnostics.size() == 1); // the warning that the aref is cleared
    game.diagnostics.clear();
    REQUIRE(Save(Description(20)));
    CHECK(game.diagnostics.empty());
    REQUIRE(Load());
    CHECK(game.diagnostics.empty());
}

TEST_CASE("a function reference comes back from a save")
{
    Game game;
    REQUIRE(game.Run("SetHandler") == 1);
    REQUIRE(Save(Description(13)));
    REQUIRE(Load());
    CHECK(game.Run("CallHandler") == 8);
}

TEST_CASE("an attribute that holds a script reference comes back from a save, also loaded twice")
{
    Game game;
    REQUIRE(game.Run("MakeAttributeReferences") == 1);
    REQUIRE(game.Run("CheckAttributeReferences") == 7); // the program itself; "gone" names a local, not saved
    game.Run("MakeAttributeReferences");
    REQUIRE(Save(Description(16)));
    // the local the third attribute named is no global: saved empty and reported
    REQUIRE(game.diagnostics.size() == 1);
    CHECK(game.diagnostics[0].find("gSession.gone") != std::string::npos);
    game.diagnostics.clear();
    Bytes raw;
    std::string error;
    REQUIRE(storm::save::readState(File(SlotFile()), raw, error));
    storm::save::ParsedState state;
    REQUIRE(storm::save::parseState(raw.data(), raw.size(), state, error));
    CHECK(state.attributeReferences.size() == 3);
    // the new array is reached only through the attribute
    CHECK(std::ranges::count_if(state.variables, [](const auto &v) { return v.name.starts_with('#'); }) == 1);
    for (int load = 0; load < 2; ++load)
    {
        INFO("load " << load);
        REQUIRE(Load());
        CHECK(game.Run("CheckAttributeReferences") == 15);
        CHECK(game.diagnostics.empty());
    }
}

TEST_CASE("a reference on an attribute a path cannot name is not saved; one inside a new array is")
{
    Game game;
    REQUIRE(game.Run("MakeOddNamesAndNewOwner") == 1);
    REQUIRE(Save(Description(17)));
    // the empty and the dotted name: each reported, neither saved
    CHECK(game.diagnostics.size() == 2);
    game.diagnostics.clear();
    REQUIRE(Load());
    // the object's root and the nested a.b are not given the reference, a.b keeps its text
    auto *odd = static_cast<VDATA *>(core_internal.GetScriptVariable("gOdd"));
    REQUIRE(odd != nullptr);
    CHECK(odd->GetAClass()->GetReference() == nullptr);
    CHECK(game.Run("CheckOddNamesAndNewOwner") == 3);
    CHECK(game.diagnostics.empty());
}

TEST_CASE("a Caribbean Legend save keeps held attribute values, handlers and posted events with their time")
{
    Game game(storm::GameProfile::CaribbeanLegend, "highseas.c");
    REQUIRE(game.Run("Prepare") == 1);
    game.compiler.ProcessFrame(1000); // 4000 ms left
    REQUIRE(Save(Description(30)));
    CHECK(game.diagnostics.empty());
    REQUIRE(Load());
    CHECK(game.diagnostics.empty());
    CHECK(game.compiler.HasActiveEventHandler("evDelayed", "OnDelayed"));
    CHECK(game.compiler.EventPosted("evDelayed"));
    CHECK(game.compiler.EventPosted("evPlain"));
    CHECK(game.Run("Check") == 7); // the held values, not yet the event
    game.compiler.ProcessFrame(3999);
    CHECK(game.Run("Check") == 7);
    game.compiler.ProcessFrame(1);
    CHECK(game.Run("Check") == 31);
    CHECK(!game.compiler.EventPosted("evDelayed"));
    CHECK(game.compiler.EventPosted("evPlain"));
    CHECK(game.diagnostics.empty());
}

// A NaN is a value an attribute can hold (the script's inf - inf; any NaN a file carries): its own save must neither
// refuse nor fail on it, and it comes back with its bits.
TEST_CASE("a Caribbean Legend attribute holding a NaN is saved and loaded with its bits")
{
    Game game(storm::GameProfile::CaribbeanLegend, "highseas.c");
    REQUIRE(game.Run("HoldNaN") == 1);
    const auto shop = [] { return static_cast<VDATA *>(core_internal.GetScriptVariable("gShop"))->GetAClass(); };
    const auto bits = [&](const char *name) {
        const ATTRIBUTES *attribute = shop()->GetAttributeClass(name);
        REQUIRE(attribute != nullptr);
        auto *held = static_cast<DATA *>(attribute->GetHeld());
        REQUIRE(held != nullptr);
        REQUIRE(held->GetType() == VAR_FLOAT);
        double value = 0;
        REQUIRE(held->Get(value));
        return std::bit_cast<uint64_t>(value);
    };
    constexpr uint64_t kPayload = 0x7ff4000000000123; // a signalling NaN with a payload: only bytes carry one
    DATA payload(VAR_FLOAT);
    payload.SetVCompiler(&game.compiler);
    payload.SetFloat(std::bit_cast<double>(kPayload));
    shop()->CreateAttribute("payload").Hold(payload);
    const uint64_t scripted = bits("nan");
    REQUIRE(std::isnan(std::bit_cast<double>(scripted)));
    game.diagnostics.clear();
    REQUIRE(Save(Description(32)));
    CHECK(game.diagnostics.empty());
    REQUIRE(Load());
    CHECK(bits("nan") == scripted);
    CHECK(bits("payload") == kPayload);
    // the load reports each NaN it sets, as it reports a NaN variable
    CHECK(game.diagnostics.size() == 2);
    for (const auto &line : game.diagnostics)
        CHECK_THAT(line, Catch::Matchers::Contains("NAN"));
}

// The load comes before the game's OnLoad makes the entities again: an event's entity is bound when it runs, by the
// object it was posted with (the game's own loader keeps the object), and one with no entity then is reported.
TEST_CASE("a Caribbean Legend posted event names its object's entity as the event runs after a load")
{
    Game game(storm::GameProfile::CaribbeanLegend, "entities.c");
    REQUIRE(game.Run("Prepare") == 1);
    REQUIRE(Save(Description(33)));
    REQUIRE(Load());
    REQUIRE(Save(Description(34))); // saved again before the events run: still by their objects
    REQUIRE(Load());
    CHECK(game.diagnostics.empty());
    game.compiler.ProcessFrame(0);
    game.compiler.ProcessFrame(100);
    CHECK(game.Text("gWho") == "ship");
    CHECK(game.Run("GhostFired") == 1);
    REQUIRE(game.diagnostics.size() == 1);
    CHECK_THAT(game.diagnostics[0], Catch::Matchers::Contains("gGhost") && Catch::Matchers::Contains("no entity"));
}

// Nothing of an attached segment is state of the game: not its variables, not its handlers, not the events it posts.
// The engine attaches it again after the load, and it sets its handlers and posts its events again.
TEST_CASE("a Caribbean Legend save keeps no handler or posted event of an attached segment")
{
    Game game(storm::GameProfile::CaribbeanLegend, "highseas.c");
    REQUIRE(game.compiler.Attach("attached.c") == storm::script::Attached::Yes);
    REQUIRE(game.Run("Prepare") == 1);
    REQUIRE(game.Run("StartAttached") == 1);
    REQUIRE(Save(Description(35)));
    REQUIRE(Load());
    CHECK(game.diagnostics.empty());
    CHECK(game.compiler.HasActiveEventHandler("evDelayed", "OnDelayed"));
    CHECK(!game.compiler.EventPosted("evAttached"));
    if (!game.compiler.BC_SegmentIsLoaded("attached.c"))
        REQUIRE(game.compiler.Attach("attached.c") == storm::script::Attached::Yes);
    REQUIRE(game.Run("StartAttached") == 1);
    game.compiler.ProcessFrame(0);
    game.compiler.ProcessFrame(1000);
    CHECK(game.Run("AttachedRuns") == 1);
    CHECK(game.diagnostics.empty());
}

TEST_CASE("a Caribbean Legend save reports what it cannot keep of held references, and loads what it kept")
{
    Game game(storm::GameProfile::CaribbeanLegend, "highseas.c");
    REQUIRE(game.Run("Prepare") == 1);
    const auto shop = [] { return static_cast<VDATA *>(core_internal.GetScriptVariable("gShop"))->GetAClass(); };
    SECTION("a ref and an aref held in a copied event argument")
    {
        REQUIRE(game.Run("PostHeldReferences") == 1);
        REQUIRE(Save(Description(36)));
        REQUIRE(game.diagnostics.size() == 2);
        CHECK_THAT(game.diagnostics[0], Catch::Matchers::Contains("evCopy") && Catch::Matchers::Contains("who"));
        CHECK_THAT(game.diagnostics[1], Catch::Matchers::Contains("evCopy") && Catch::Matchers::Contains("where"));
    }
    SECTION("an aref to a deleted attribute")
    {
        REQUIRE(game.Run("HoldDeletedAref") == 1);
        REQUIRE(Save(Description(37)));
        REQUIRE(game.diagnostics.size() == 1);
        CHECK_THAT(game.diagnostics[0], Catch::Matchers::Contains("gShop.link"));
        game.diagnostics.clear();
        REQUIRE(Load());
        auto *held = static_cast<DATA *>(shop()->GetAttributeClass("link")->GetHeld());
        REQUIRE(held != nullptr);
        CHECK(held->GetType() == VAR_AREFERENCE); // an empty aref, as an aref variable saved empty loads
        REQUIRE(Save(Description(38)));
        CHECK(game.diagnostics.empty());
    }
    SECTION("a handler whose function the loaded program does not have")
    {
        REQUIRE(game.compiler.BC_LoadSegment("cllib.c"));
        REQUIRE(game.Run("SetLibraryHandler") == 1);
        REQUIRE(Save(Description(39)));
        REQUIRE(Load());
        // the game's own loader warns and goes on; the line names the save, not a place in the scripts
        REQUIRE(game.diagnostics.size() == 1);
        CHECK_THAT(game.diagnostics[0], Catch::Matchers::StartsWith("WARNING in the loaded save:") &&
                                            Catch::Matchers::Contains("OnLibrary"));
        CHECK(game.compiler.HasActiveEventHandler("evDelayed", "OnDelayed"));
    }
}

TEST_CASE("a Caribbean Legend save marks the events whose delay runs by real time")
{
    Game game(storm::GameProfile::CaribbeanLegend, "highseas.c");
    REQUIRE(game.Run("Prepare") == 1);
    REQUIRE(game.Run("PostRealTime") == 1);
    const auto saved = [&] {
        std::vector<std::pair<std::string, bool>> marks;
        for (const auto &event : SavedEvents(game.compiler).posted)
            marks.emplace_back(event.name, event.noTimeScale);
        return marks;
    };
    const std::vector<std::pair<std::string, bool>> expected{
        {"evDelayed", false}, {"evPlain", false}, {"evReal", true}};
    REQUIRE(Save(Description(40)));
    CHECK(saved() == expected);
    REQUIRE(Load());
    REQUIRE(Save(Description(41))); // the loaded event keeps its mark
    CHECK(saved() == expected);
    game.compiler.ProcessFrame(0);
    game.compiler.ProcessFrame(100);
    CHECK(game.Run("RealValueIsWide") == 1);
    CHECK(game.diagnostics.empty());
}

TEST_CASE("a Caribbean Legend save holds back what is no state of the game")
{
    Game game(storm::GameProfile::CaribbeanLegend, "highseas.c");
    REQUIRE(game.Run("Prepare") == 1);
    SECTION("a static handler and a handler deleted in this frame")
    {
        REQUIRE(game.compiler.HasActiveEventHandler("evStatic", "OnStatic"));
        REQUIRE(game.Run("DeleteDelayedHandler") == 1);
        REQUIRE(Save(Description(42)));
        CHECK(SavedHandlers(game.compiler).empty());
        REQUIRE(Load());
        CHECK(!game.compiler.HasActiveEventHandler("evDelayed", "OnDelayed"));
    }
    SECTION("the event being run")
    {
        REQUIRE(game.Run("PostSaving") == 1);
        game.compiler.ProcessFrame(0);
        game.compiler.ProcessFrame(0); // the event runs: its handler asks for the save
        Bytes data = Description(43);
        REQUIRE(core_internal.SetSaveData(kSlot, data.data(), static_cast<int32_t>(data.size())));
        core_internal.ProcessSaveLoad();
        CHECK(SavedPosted(game.compiler) == std::vector<std::string>{"evDelayed", "evPlain"});
    }
    SECTION("an attribute argument deleted before the save")
    {
        REQUIRE(game.Run("PostDeleted") == 1);
        REQUIRE(Save(Description(44)));
        const auto events = SavedEvents(game.compiler);
        REQUIRE(events.posted.size() == 3);
        const auto &argument = std::get<storm::script::EventAttribute>(events.posted[2].parameters[0]);
        CHECK(std::holds_alternative<std::monostate>(argument.target)); // saved empty, never read
    }
    SECTION("an attribute argument is the attribute itself, and one deleted after the load is reported")
    {
        REQUIRE(game.Run("PostWrite") == 1);
        REQUIRE(Save(Description(45)));
        REQUIRE(Load());
        game.compiler.ProcessFrame(0);
        game.compiler.ProcessFrame(100);
        CHECK(game.Run("WriteSeen") == 1);
        CHECK(game.diagnostics.empty());
        REQUIRE(Load());
        REQUIRE(game.Run("DeleteChild") == 1);
        game.compiler.ProcessFrame(0);
        game.compiler.ProcessFrame(100);
        REQUIRE(!game.diagnostics.empty()); // then the handler's own use of the empty aref
        CHECK_THAT(game.diagnostics[0], Catch::Matchers::Contains("deleted attribute"));
    }
    SECTION("an argument the loaded state does not have drops its event")
    {
        REQUIRE(game.Run("PostVariables") == 1);
        REQUIRE(Save(Description(46)));
        // the events are the state's last bytes: the last mention of each name is its argument's place
        RewriteState([](Bytes &raw) {
            const std::string named("gNamedTarget");
            auto at = std::find_end(raw.begin(), raw.end(), named.begin(), named.end());
            REQUIRE(at != raw.end());
            at[named.size() - 1] = 'X';
            const std::string list("gList");
            at = std::find_end(raw.begin(), raw.end(), list.begin(), list.end());
            REQUIRE(at != raw.end());
            const auto element = at + static_cast<ptrdiff_t>(list.size()) + 1; // after the name's zero
            REQUIRE(static_cast<uint8_t>(*element) == 2);
            *element = 7;
        });
        REQUIRE(Load());
        CHECK(!game.compiler.EventPosted("evNamed"));
        CHECK(!game.compiler.EventPosted("evElement"));
        CHECK(game.compiler.EventPosted("evDelayed"));
        REQUIRE(game.diagnostics.size() == 2);
        CHECK_THAT(game.diagnostics[0], Catch::Matchers::Contains("evNamed") && Catch::Matchers::Contains("dropped"));
        CHECK_THAT(game.diagnostics[1], Catch::Matchers::Contains("evElement") && Catch::Matchers::Contains("dropped"));
    }
}

TEST_CASE("a To Each His Own save keeps no posted events, as before")
{
    Game game;
    REQUIRE(game.Run("AskNoLoad") == 1);
    REQUIRE(game.compiler.EventPosted("evntSaveRecord"));
    REQUIRE(Save(Description(31)));
    REQUIRE(Load());
    CHECK(!game.compiler.EventPosted("evntSaveRecord"));
    CHECK(!game.compiler.HasActiveEventHandler("evntLoad", "CountLoad"));
}

TEST_CASE("a save the running program cannot take is refused with the game still running")
{
    Game game;
    REQUIRE(Save(Description(11)));
    const size_t size = StateSize();
    REQUIRE(game.Run("Bump") == 8);
    bool late = false; // the file changes between LoadEngineState and the frame that applies it

    SECTION("another program directory")
    {
        RewriteProgram("OTHER\\", {"main.c"});
    }
    SECTION("no program directory")
    {
        RewriteProgram(std::nullopt, {"main.c"});
    }
    SECTION("a directory outside the game")
    {
        RewriteProgram("..\\..\\elsewhere\\", {"main.c"});
    }
    SECTION("a segment the game does not run")
    {
        RewriteProgram("PROGRAM\\", {"missing.c"});
    }
    SECTION("a segment outside the program")
    {
        RewriteProgram("PROGRAM\\", {"main.c", "..\\..\\elsewhere.c"});
    }
    SECTION("no segment")
    {
        RewriteProgram("PROGRAM\\", {});
    }
    // A segment the game runs beside its main program: loading only it would leave no program to run.
    SECTION("a loaded segment that is not the main program")
    {
        REQUIRE(game.compiler.BC_LoadSegment("library.c"));
        RewriteProgram("PROGRAM\\", {"library.c"});
    }
    SECTION("a loaded segment before the main program")
    {
        REQUIRE(game.compiler.BC_LoadSegment("library.c"));
        RewriteProgram("PROGRAM\\", {"library.c", "main.c"});
    }
    SECTION("the main program and a loaded segment after it")
    {
        REQUIRE(game.compiler.BC_LoadSegment("library.c"));
        RewriteProgram("PROGRAM\\", {"main.c", "library.c"});
    }
    SECTION("a state cut inside its head")
    {
        CutState(40);
    }
    SECTION("a state cut inside its variables")
    {
        CutState(size - size / 3);
    }
    SECTION("a state cut before its last byte")
    {
        CutState(size - 1);
    }
    SECTION("a file cut inside the packed state")
    {
        fs::resize_file(SlotFile(), sizeof(storm::save::Header) + 2 * sizeof(uint32_t) + 20);
    }
    SECTION("a name table that fills a bucket")
    {
        RewriteState([](Bytes &raw) {
            storm::save::StateReader in(raw.data(), raw.size());
            std::optional<std::string> text;
            uint32_t count = 0;
            REQUIRE(in.String(text));
            const auto table = static_cast<ptrdiff_t>(in.Position());
            REQUIRE(in.VDword(count));
            const auto names = static_cast<ptrdiff_t>(in.Position());
            fixture::Writer more;
            const auto added = NamesOfOneBucket();
            more.VDword(count + static_cast<uint32_t>(added.size()));
            for (const auto &name : added)
                more.String(name);
            raw.erase(raw.begin() + table, raw.begin() + names);
            raw.insert(raw.begin() + table, more.bytes.begin(), more.bytes.end());
        });
    }
    SECTION("a segment the game does not run, in a file that changed after the load was accepted")
    {
        storm::loadWatch().Requested(kSlot);
        REQUIRE(core_internal.InitiateStateLoading(kSlot));
        RewriteProgram("PROGRAM\\", {"missing.c"});
        core_internal.ProcessSaveLoad();
        late = true;
    }
    if (!late)
    {
        CHECK(!Load());
        core_internal.ProcessSaveLoad();
    }
    CHECK(game.Text("gLoadFailedRecord") == kSlot);
    CHECK(!game.Text("gLoadFailedReason").empty());
    CHECK(game.compiler.BC_SegmentIsLoaded("main.c"));
    CHECK(game.Run("Bump") == 9); // the program and its state are as they were
}

// The description guard's verdict lives to the end of its frame: a load in a later frame reads the file again, also
// when it was replaced under the same size and write time (only the frame's own load may take the checked bytes).
TEST_CASE("a guard's verdict on a record does not outlive its frame")
{
    Game game;
    REQUIRE(Save(Description(14)));
    REQUIRE(game.Run("Bump") == 8);
    REQUIRE(core_internal.StateFileProblem(kSlot).empty());
    core_internal.ProcessSaveLoad(); // the frame ends without a load
    const auto written = fs::last_write_time(SlotFile());
    const auto size = fs::file_size(SlotFile());
    std::ofstream(SlotFile(), std::ios::binary | std::ios::trunc) << std::string(size, 'x');
    fs::last_write_time(SlotFile(), written);
    CHECK(!Load());
    core_internal.ProcessSaveLoad();
    CHECK(game.Run("Bump") == 9); // the program and its state are as they were
}

namespace
{
// A state of Caribbean Legend's own engine for kTheirsProgram: every kind of value, held values, references by name,
// wild values (wild ids: 0-5 the held values, 6 the array of gWild and 7-9 its elements, 10 gSelf's aref, then the
// arrays of gLists), an array of objects and a variable the program does not declare.
Bytes TheirState(std::string_view segment = "theirs.c")
{
    using namespace fixture;
    Writer w;
    Head(w, 17, segment);
    w.String("gInts").Array(Int, 3).Raw(int64_t{5}).Raw(int64_t{-6}).Raw(int64_t{4294967296});
    w.String("gReal").Single(Float).Raw(0.1);
    w.String("gFlag").Single(Bool).Raw(int64_t{1});
    w.String("gTexts").Array(String, 3).String(std::nullopt).String("").String("Привет");
    w.String("gFn").Single(String).String("Answer");
    w.String("gHero").Single(Object).Raw(uint64_t{0x1122334455667788});
    w.Attribute(9, Code("hero"), std::nullopt);
    w.Attribute(0, Code("name"), "Charles");
    w.Attribute(0, Code("money"), "2500");
    w.Attribute(1, Code("Ship"), std::nullopt).Attribute(0, Code("list"), "");
    w.HoldingAttribute(0, Code("held")).VDword(kInline).Single(Int, kWild).Raw(int64_t{42}).Observers();
    w.HoldingAttribute(0, Code("y")).VDword(kInline).Single(Float, kWild).Raw(0.1).Observers();
    w.HoldingAttribute(0, Code("z")).VDword(kInline).Single(FRef, kWild).String("Answer").Observers();
    w.HoldingAttribute(0, Code("aaaa")).VDword(kInline).Single(Uint, kWild).Raw(uint64_t{3000000000}).Observers();
    w.HoldingAttribute(0, Code("ppq")).VDword(kInline).Single(String, kWild).String("kept").Observers();
    w.HoldingAttribute(0, Code("x")).VDword(kInline).Single(ARef, kWild).VDword(kByName).VDword(kWhole);
    w.String("gHero").String("Ship").Observers();
    w.String("gWhole").Single(Ref).VDword(kByName).VDword(kWhole).String("gInts");
    w.String("gElement").Single(Ref).VDword(kByName).VDword(2).String("gInts");
    w.String("gShip").Single(ARef).VDword(kByName).VDword(kWhole).String("gHero").String("Ship");
    w.String("gWild").Single(Ref).VDword(kInline).Array(Int, 3, kWild).Raw(int64_t{7}).Raw(int64_t{8}).Raw(int64_t{9});
    w.String("gWildElement").Single(Ref).VDword(kEarlier).VDword(8);
    w.String("gSelf").Single(ARef).VDword(kInline).Single(ARef, kWild).VDword(kEarlier).VDword(10).String("x");
    w.String("x");
    w.String("gCrew").Array(Object, 3);
    for (const char *name : {"first", "second", "third"})
    {
        w.Raw(uint64_t{0}).Attribute(1, Code("hero"), std::nullopt);
        w.Attribute(0, Code("name"), name);
    }
    w.String("gLists").Array(Ref, 2);
    w.VDword(kInline).Array(Int, 2, kWild).Raw(int64_t{1}).Raw(int64_t{2});
    w.VDword(kInline).Array(Int, 1, kWild).Raw(int64_t{3});
    w.String("gGone").Single(Int).Raw(int64_t{1});
    w.String("gKept").Single(Int).Raw(int64_t{9});
    // The handler fn of "Tick"; "Tick" posted now without arguments, now with l, s and a, and in 250.4 ms.
    w.String("__eventsData").Single(Object).Raw(uint64_t{0});
    w.Attribute(2, Code("__eventsData"), std::nullopt);
    w.Attribute(1, Code("eventTable"), std::nullopt);
    w.Attribute(2, Code("Tick"), std::nullopt);
    w.Attribute(1, Code("common"), std::nullopt).Attribute(0, Code("fn"), "0");
    w.Attribute(0, Code("object"), std::nullopt);
    w.Attribute(3, Code("postEventTable"), std::nullopt);
    w.Attribute(3, Code("0"), std::nullopt);
    w.Attribute(0, Code("nPeriod"), "0").Attribute(0, Code("pEventName"), "Tick");
    w.Attribute(0, Code("bNoTimeScale"), "0");
    w.Attribute(4, Code("1"), std::nullopt);
    w.Attribute(0, Code("nPeriod"), "0").Attribute(0, Code("pEventName"), "Tick");
    w.Attribute(0, Code("bNoTimeScale"), "0");
    w.Attribute(3, Code("pEventMsg"), std::nullopt);
    w.Attribute(0, Code("format"), "lsa").Attribute(0, Code("isThisObject"), "0");
    w.Attribute(3, Code("params"), std::nullopt);
    w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("value"), "7");
    w.Attribute(1, Code("1"), std::nullopt).Attribute(0, Code("value"), "seven");
    w.Attribute(2, Code("2"), std::nullopt).Attribute(0, Code("varName"), "gHero");
    w.Attribute(1, Code("attributes"), std::nullopt).Attribute(0, Code("0"), "Ship");
    w.Attribute(3, Code("2"), std::nullopt);
    w.Attribute(0, Code("nPeriod"), "250.4").Attribute(0, Code("pEventName"), "Tick");
    w.Attribute(0, Code("bNoTimeScale"), "0");
    return w.bytes;
}

// A state of nothing but events: the handler fn of "Tick" with these flags, and "Tick" posted in 10 ms with this
// real-time mark.
Bytes EventsOf(const char *flags, const char *realTime)
{
    using namespace fixture;
    Writer w;
    Head(w, 1, "theirs.c");
    w.String("__eventsData").Single(Object).Raw(uint64_t{0});
    w.Attribute(2, Code("__eventsData"), std::nullopt);
    w.Attribute(1, Code("eventTable"), std::nullopt);
    w.Attribute(2, Code("Tick"), std::nullopt);
    w.Attribute(1, Code("common"), std::nullopt).Attribute(0, Code("fn"), flags);
    w.Attribute(0, Code("object"), std::nullopt);
    w.Attribute(1, Code("postEventTable"), std::nullopt);
    w.Attribute(3, Code("0"), std::nullopt);
    w.Attribute(0, Code("nPeriod"), "10").Attribute(0, Code("pEventName"), "Tick");
    w.Attribute(0, Code("bNoTimeScale"), realTime);
    return w.bytes;
}

void PutTheirs(const Bytes &state)
{
    const Bytes file =
        fixture::File(state, fixture::Description("savever=150\rlocname=Port\r", fixture::JpegPicture()));
    std::ofstream(SlotFile(), std::ios::binary | std::ios::trunc)
        .write(file.data(), static_cast<std::streamsize>(file.size()));
}
} // namespace

// A file of Caribbean Legend's own engine: the save container unpacks its zstd (or zlib); its state is read whole and
// its program bound at the entry, then put into the program as the game puts it.
TEST_CASE("a save of Caribbean Legend's own engine loads every kind of value it keeps")
{
    Game game(storm::GameProfile::CaribbeanLegend, "theirs.c");
    REQUIRE(game.Run("Answer") == 1);
    const Bytes state = TheirState();
    SECTION("zstd")
    {
        PutTheirs(state);
    }
    SECTION("zlib (the game's older builds)")
    {
        const Bytes file =
            fixture::File(state, fixture::Description("savever=150\r", {}), fixture::Pack::Zlib, fixture::Pack::Zlib);
        std::ofstream(SlotFile(), std::ios::binary).write(file.data(), static_cast<std::streamsize>(file.size()));
    }
    int32_t size = 0;
    const std::unique_ptr<char[]> data(static_cast<char *>(core_internal.GetSaveData(kSlot, size)));
    REQUIRE(data);
    CHECK(std::string_view(data.get() + 8, 7) == "savever");

    INFO(core_internal.StateFileProblem(kSlot).text);
    game.diagnostics.clear();
    REQUIRE(Load());
    CHECK(game.Run("IntsBack") == 1);
    CHECK(game.Run("NumbersBack") == 1);
    CHECK(game.Run("TextsBack") == 1);
    CHECK(game.Text("gFn") == "Answer");
    CHECK(game.Run("HeroBack") == 1);
    CHECK(game.Run("HeldBack") == 1);
    CHECK(game.Run("RefsBack") == 7);
    CHECK(game.Run("WildBack") == 1);
    CHECK(game.Run("CrewBack") == 1);
    CHECK(game.Run("SelfEmpty") == 1);
    CHECK(game.Run("KeptBack") == 1);
    // The handler and the posted events are back: the two due ones run at the next frame, the third 250 ms later.
    CHECK(game.Run("Calls") == 0);
    game.compiler.ProcessFrame(0);
    game.compiler.ProcessFrame(0);
    CHECK(game.Run("Calls") == 2);
    CHECK(game.Text("gArgs") == "7sevenShip");
    game.compiler.ProcessFrame(300);
    CHECK(game.Run("Calls") == 3);
    // Each value left is reported: gGone (not declared), gSelf (no object).
    CHECK(game.diagnostics.size() == 2);
}

TEST_CASE("a save of Caribbean Legend's own engine that this VM cannot take is refused at the entry")
{
    Game game(storm::GameProfile::CaribbeanLegend, "theirs.c");
    using namespace fixture;
    storm::LoadRefusal expected = storm::LoadRefusal::Damaged;
    Bytes state;
    const auto one = [](const std::function<void(Writer &)> &variable) {
        Writer w;
        Head(w, 2, "theirs.c");
        variable(w);
        EmptyEvents(w);
        return w.bytes;
    };
    SECTION("another program")
    {
        state = TheirState("other.c");
        expected = storm::LoadRefusal::OtherProgram;
    }
    SECTION("a damaged state")
    {
        state = TheirState();
        state.pop_back();
        expected = storm::LoadRefusal::Damaged;
    }
    SECTION("a variable of another type than declared")
    {
        state = one([](Writer &w) { w.String("gKept").Single(Float).Raw(2.5); });
        expected = storm::LoadRefusal::Damaged;
    }
    // Two children of one name, the first holding the value a later reference names by its wild id: the load would
    // put both into one attribute and free that value.
    SECTION("two children of one name")
    {
        Writer w;
        Head(w, 3, "theirs.c");
        w.String("gHero").Single(Object).Raw(uint64_t{0});
        w.Attribute(2, Code("hero"), std::nullopt);
        w.HoldingAttribute(0, Code("held")).VDword(kInline).Single(Int, kWild).Raw(int64_t{42}).Observers();
        w.Attribute(0, Code("held"), "text");
        w.String("gWildElement").Single(Ref).VDword(kEarlier).VDword(0);
        EmptyEvents(w);
        state = w.bytes;
        expected = storm::LoadRefusal::Damaged;
    }
    SECTION("a uint beyond the int64 range")
    {
        state = one([](Writer &w) { w.String("gKept").Single(Uint).Raw(uint64_t{1} << 63); });
        expected = storm::LoadRefusal::ForeignEngine;
    }
    SECTION("an attribute holding an array")
    {
        state = one([](Writer &w) {
            w.String("gHero").Single(Object).Raw(uint64_t{0});
            w.Attribute(1, Code("hero"), std::nullopt);
            w.HoldingAttribute(0, Code("held")).VDword(kInline).Array(Int, 1, kWild).Raw(int64_t{1}).Observers();
        });
        expected = storm::LoadRefusal::ForeignEngine;
    }
    // Attributes holding a value written before (marker 0xcc): only a value no other attribute holds can be one with
    // the attribute here.
    const auto earlier = [&](const std::function<void(Writer &)> &value, uint32_t id) {
        Writer w;
        Head(w, 3, "theirs.c");
        w.String("gWild").Single(Ref).VDword(kInline);
        value(w);
        w.String("gHero").Single(Object).Raw(uint64_t{0});
        w.Attribute(1, Code("hero"), std::nullopt);
        w.HoldingAttribute(0, Code("held")).VDword(kEarlier).VDword(id).Observers();
        EmptyEvents(w);
        return w.bytes;
    };
    SECTION("an attribute holding an object written before")
    {
        state = earlier(
            [](Writer &w) { w.Single(Object, kWild).Raw(uint64_t{0}).Attribute(0, Code("hero"), std::nullopt); }, 0);
        expected = storm::LoadRefusal::ForeignEngine;
    }
    SECTION("an attribute holding an array written before")
    {
        state = earlier([](Writer &w) { w.Array(Int, 2, kWild).Raw(int64_t{7}).Raw(int64_t{8}); }, 0);
        expected = storm::LoadRefusal::ForeignEngine;
    }
    SECTION("an attribute holding an element of an array written before")
    {
        state = earlier([](Writer &w) { w.Array(Int, 2, kWild).Raw(int64_t{7}).Raw(int64_t{8}); }, 1);
        expected = storm::LoadRefusal::ForeignEngine;
    }
    SECTION("two attributes holding one value")
    {
        state = one([](Writer &w) {
            w.String("gHero").Single(Object).Raw(uint64_t{0});
            w.Attribute(2, Code("hero"), std::nullopt);
            w.HoldingAttribute(0, Code("held")).VDword(kInline).Single(Int, kWild).Raw(int64_t{1}).Observers();
            w.HoldingAttribute(0, Code("x")).VDword(kEarlier).VDword(0).Observers();
        });
        expected = storm::LoadRefusal::ForeignEngine;
    }
    // More names than one bucket of this VM's name table takes: the load registers them after the game is erased.
    SECTION("a name table that fills a bucket of this VM's")
    {
        const auto names = NamesOfOneBucket();
        Writer w;
        Head(w, 2, "theirs.c", names);
        w.String("gFn").Single(String).String(std::string(1 << 20, 'x')); // the reader's budget grows with the state
        EmptyEvents(w);
        state = w.bytes;
        expected = storm::LoadRefusal::ForeignEngine;
    }
    // A null string takes a byte in the file and a whole script value in the VM.
    SECTION("arrays that take far more memory than their bytes")
    {
        Writer w;
        Head(w, 3, "theirs.c");
        w.String("gInts").Array(Int, 20000);
        w.bytes.resize(w.bytes.size() + 20000 * sizeof(int64_t));
        w.String("gTexts").Array(String, 100000);
        w.bytes.resize(w.bytes.size() + 100000);
        EmptyEvents(w);
        state = w.bytes;
        expected = storm::LoadRefusal::ForeignEngine;
    }
    SECTION("an aref to a variable that is no object")
    {
        state = one([](Writer &w) {
            w.String("gShip").Single(ARef).VDword(kByName).VDword(kWhole).String("gKept").String(std::nullopt);
        });
        expected = storm::LoadRefusal::Damaged;
    }
    SECTION("an aref to a written value that is no object")
    {
        state = one([](Writer &w) {
            w.String("gShip").Single(ARef).VDword(kInline).Single(Int, kWild).Raw(int64_t{1}).String(std::nullopt);
        });
        expected = storm::LoadRefusal::Damaged;
    }
    SECTION("an aref naming another aref")
    {
        state = one([](Writer &w) {
            w.String("gSelf").Single(ARef).VDword(kInline).Single(ARef, kWild).VDword(kByName).VDword(kWhole);
            w.String("gShip").String("list").String("list");
        });
        expected = storm::LoadRefusal::ForeignEngine;
    }
    // Not ported: a handler with other flags.
    SECTION("a handler with other flags")
    {
        state = EventsOf("4", "0");
        expected = storm::LoadRefusal::ForeignEngine;
    }
    PutTheirs(state);
    const storm::LoadProblem problem = core_internal.StateFileProblem(kSlot);
    INFO(problem.text);
    CHECK(!problem.empty());
    CHECK(problem.kind == expected);
    // The failed load the player asked for carries the same kind to the player's message.
    storm::loadWatch().Requested(kSlot);
    CHECK(!core_internal.InitiateStateLoading(kSlot));
    const auto failure = storm::loadWatch().Poll(0.0);
    CHECK((failure && failure->kind == expected));
    REQUIRE(game.Run("Answer") == 1);
    CHECK(!Load());
    core_internal.ProcessSaveLoad();
    CHECK(game.compiler.BC_SegmentIsLoaded("theirs.c"));
    CHECK(game.Run("KeptBack") == 1);
}

// What a save of the game's own engine may hold beside the plain values of TheirState.
TEST_CASE("a save of Caribbean Legend's own engine keeps what its references and attributes share")
{
    Game game(storm::GameProfile::CaribbeanLegend, "theirs.c");
    using namespace fixture;
    Writer w;
    SECTION("an attribute and a reference written before it name one number")
    {
        Head(w, 3, "theirs.c");
        w.String("gWild").Single(Ref).VDword(kInline).Single(Int, kWild).Raw(int64_t{42});
        w.String("gHero").Single(Object).Raw(uint64_t{0});
        w.Attribute(1, Code("hero"), std::nullopt);
        w.HoldingAttribute(0, Code("held")).VDword(kEarlier).VDword(0).Observers();
        EmptyEvents(w);
        PutTheirs(w.bytes);
        INFO(core_internal.StateFileProblem(kSlot).text);
        REQUIRE(Load());
        CHECK(game.Run("SharedBack") == 1);
    }
    SECTION("an event posted by real time keeps its mark")
    {
        PutTheirs(EventsOf("0", "1"));
        REQUIRE(Load());
        CHECK(game.compiler.EventPosted("Tick"));
        game.compiler.ProcessFrame(20);
        game.compiler.ProcessFrame(0);
        CHECK(game.Run("Calls") == 1);
    }
    SECTION("an aref to an attribute its object does not have is left empty")
    {
        Head(w, 3, "theirs.c");
        w.String("gHero").Single(Object).Raw(uint64_t{0}).Attribute(0, Code("hero"), std::nullopt);
        w.String("gShip").Single(ARef).VDword(kByName).VDword(kWhole).String("gHero").String("Ship.list");
        EmptyEvents(w);
        PutTheirs(w.bytes);
        game.diagnostics.clear();
        REQUIRE(Load());
        CHECK(game.Run("HeroAttributes") == 0);
        CHECK(game.diagnostics.size() == 1);
    }
}

// Damaged copies of TheirState: whatever the entry accepts loads without an exception, for the running game is gone
// by then.
TEST_CASE("a save of Caribbean Legend's own engine that passes the entry loads")
{
    Game game(storm::GameProfile::CaribbeanLegend, "theirs.c");
    const Bytes base = TheirState();
    std::mt19937 random(7);
    size_t loaded = 0;
    for (int n = 0; n < 1500; ++n)
    {
        Bytes state = base;
        for (int edit = 0; edit <= n % 2; ++edit)
        {
            const size_t at = random() % state.size();
            if (random() % 2 != 0)
                state[at] = static_cast<char>(random());
            else
                state[at] ^= static_cast<char>(1 << random() % 8);
        }
        PutTheirs(state);
        INFO("copy " << n);
        bool accepted = false;
        REQUIRE_NOTHROW(accepted = Load());
        loaded += accepted;
        core_internal.ProcessSaveLoad();
        REQUIRE(game.compiler.BC_SegmentIsLoaded("theirs.c"));
    }
    CHECK(loaded > 100); // else the copies only meet the refusals
}

// The same record of this engine is described and loads: only a state without the wide mark is refused.
TEST_CASE("a Caribbean Legend save of this engine is described and loads")
{
    Game game(storm::GameProfile::CaribbeanLegend, "highseas.c");
    REQUIRE(Save(Description(31)));
    int32_t size = 0;
    const std::unique_ptr<char[]> data(static_cast<char *>(core_internal.GetSaveData(kSlot, size)));
    CHECK(Bytes(data.get(), data.get() + size) == Description(31));
    CHECK(Load());
}

TEST_CASE("a load the game's own window asks for is watched: a record that cannot load is reported")
{
    Game game;
    REQUIRE(Save(Description(19)));
    CutState(StateSize() - 1);
    REQUIRE(game.Run("AskLoad") == 1);
    for (int frame = 0; frame < 2; ++frame) // the posted event runs at the next frame: LoadGame, refused
        game.compiler.ProcessFrame(0);
    core_internal.ProcessSaveLoad();
    CHECK(game.Text("gLoadFailedRecord") == kSlot);
    CHECK(!game.Text("gLoadFailedReason").empty());
}

TEST_CASE("only evntLoad with a record arms the load watch")
{
    Game game;
    REQUIRE(Save(Description(21)));
    storm::loadWatch().Loaded(); // nothing watched before
    REQUIRE(game.Run("AskNoLoad") == 1);
    for (int frame = 0; frame < 2; ++frame)
        game.compiler.ProcessFrame(0);
    CHECK(game.Run("LoadHandled") == 1);
    CHECK(!storm::loadWatch().Armed());
}

TEST_CASE("a script call over its limit stops the scripts and every save after it")
{
    Game game;
    REQUIRE(Save(Description(12)));
    const Bytes previous = File(SlotFile());
    game.compiler.SetScriptCallLimit(1 << 20);
    REQUIRE(game.Run("Bump") == 8);
    REQUIRE(game.compiler.ScriptsStopped().empty());
    REQUIRE_NOTHROW(core_internal.EndStoppedSession());

    std::string value;
    CHECK(!game.compiler.RunScriptFunction("Spin", value));
    // The session ends with the reason: the frame loop shows what its frame throws.
    CHECK(!game.compiler.ScriptsStopped().empty());
    CHECK_THROWS_WITH(core_internal.EndStoppedSession(), Catch::Matchers::Contains("did not finish"));
    // The half-run program neither runs on nor is saved.
    CHECK(!game.compiler.RunScriptFunction("Bump", value));
    CHECK(!Save(Description(13)));
    core_internal.ProcessSaveLoad();
    CHECK((File(SlotFile()) == previous));
    CHECK(ListedByNextSession() == std::vector<std::string>{"Port Royal"});
}
