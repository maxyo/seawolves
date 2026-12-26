#include "script_state.hpp"
#include "compiler.h"
#include "core_impl.h"
#include "debug-trap.h"
#include "game_profile.hpp"
#include "script_numbers.hpp"
#include "natives_ext.h"

#include <execution>
#include <fmt/format.h>
#include <spdlog/spdlog.h>

#define INVALID_FA "Invalid function argument"
#define BAD_FA "Bad function argument"
#define MISSING_PARAMETER "Missing function parameter(s)"


enum FUNCTION_CODE
{
    FUNC_RAND,
    FUNC_FRAND,
    FUNC_CREATE_CLASS,
    FUNC_CREATE_ENTITY,
    FUNC_DELETE_Entity,
    FUNC_SET_EVENT_HANDLER,
    FUNC_EXIT_PROGRAM,
    FUNC_GET_EVENTDATA,
    // FUNC_EXECUTE,
    FUNC_STOP,
    FUNC_SEND_MESSAGE,
    FUNC_LOAD_SEGMENT,
    FUNC_UNLOAD_SEGMENT,
    FUNC_TRACE,
    FUNC_MAKE_INT,
    FUNC_MAKE_FLOAT,
    // FUNC_LAYER_CREATE,
    // FUNC_LAYER_DELETE,
    FUNC_LAYER_DELETE_CONTENT,
    FUNC_LAYER_SET_REALIZE,
    FUNC_LAYER_SET_EXECUTE,
    FUNC_LAYER_SET_MESSAGES,
    FUNC_LAYER_ADDOBJECT,
    FUNC_LAYER_DELOBJECT,
    FUNC_LAYER_FREEZE,
    FUNC_ABS,
    FUNC_SQRT,
    FUNC_SQR,
    FUNC_SIN,
    FUNC_COS,
    FUNC_TAN,
    FUNC_ATAN,
    FUNC_ATAN2,
    FUNC_ASIN,
    FUNC_ACOS,
    FUNC_DELETE_ATTRIBUTE,
    FUNC_SEGMENT_IS_LOADED,
    FUNC_GET_ATTRIBUTES_NUM,
    FUNC_GET_ATTRIBUTE_BYN,
    FUNC_GET_ATTRIBUTE_NAME,
    FUNC_DEL_EVENT_HANDLER,
    FUNC_Entity_UPDATE,
    FUNC_IS_Entity_LOADED,
    FUNC_DUMP_ATTRIBUTES,
    FUNC_STI,
    FUNC_STF,
    FUNC_CHECK_ATTRIBUTE,
    FUNC_ARGB,
    FUNC_DELETE_ENTITIES,
    FUNC_CLEAR_EVENTS,
    FUNC_SAVEENGINESTATE,
    FUNC_LOADENGINESTATE,
    FUNC_EVENT,
    FUNC_POSTEVENT,
    FUNC_FTS,
    FUNC_CLEAR_POST_EVENTS,
    FUNC_SET_ARRAY_SIZE,
    FUNC_GET_ATTRIBUTE_VALUE,
    FUNC_VARTYPE,
    FUNC_BREAKPOINT,
    FUNC_POW,
    FUNC_COPYATTRIBUTES,
    // FUNC_GETEntity,
    // FUNC_GETEntityNEXT,
    // FUNC_GETEntityNAME,
    FUNC_STRCUT,
    FUNC_FINDSUBSTR,
    FUNC_CLEARREF,
    FUNC_STRLEN,
    // FUNC_SETSAVEDATA,
    // FUNC_GETSAVEDATA,
    FUNC_GETDELTATIME,
    FUNC_EVENTSBREAK,
    FUNC_SHL,
    FUNC_SHR,
    FUNC_AND,
    FUNC_OR,
    FUNC_DELETEENTITIESBYTYPE,
    FUNC_CREATE_CONTROL,
    FUNC_DELETE_CONTROL,
    FUNC_MAP_CONTROL,
    FUNC_SET_CONTROL_FLAGS,
    FUNC_CLEAR_Entity_AP,
    FUNC_GET_ARRAY_SIZE,
    FUNC_GETTARGETPLATFORM,
    FUNC_GETENTITY,
    FUNC_FINDENTITY,
    FUNC_FINDENTITYNEXT,
    FUNC_GETSYMBOL,
    FUNC_ISDIGIT,
    FUNC_SAVEVARIABLE,
    FUNC_LOADVARIABLE,
    FUNC_SET_CONTROL_TRESHOLD,
    FUNC_LOCK_CONTROL,
    FUNC_TEST_REF,
    FUNC_SETTIMESCALE,
    FUNC_CHECKFUNCTION,
    FUNC_GETENGINEVERSION,
    FUNC_SORT,
    FUNC_GET_ARG,
    FUNC_GET_ARG_COUNT,
    FUNC_SET_CLASSTABLE,
    FUNC_GET_TYPE_NAME_BY_TYPE_ID,
    // the built-ins of Caribbean Legend's scripts (natives_ext_list.h) come last
    FUNC_NATIVE_EXT_BASE,
    FUNC_NATIVE_EXT_BASE_PREV_ = FUNC_NATIVE_EXT_BASE - 1, // the first of them takes the base value
#define STORM_NATIVE(id, name, arguments, return_type, varargs) id,
#include "natives_ext_list.h"
#undef STORM_NATIVE
    FUNC_COUNT_
};

INTFUNCDESC IntFuncTable[] = {
    1, "Rand", VAR_INTEGER, 0, "frnd", VAR_FLOAT, 1, "CreateClass", VAR_OBJECT, 2, "CreateEntity", VAR_INTEGER, 1,
    "DeleteClass", TVOID, 3, "SetEventHandler", TVOID, 0, "ExitProgram", TVOID, 0, "GetEventData", UNKNOWN,
    // 1,"Execute",TVOID,
    0, "Stop", TVOID, 0, "SendMessage", VAR_PTR, 1, "LoadSegment", VAR_INTEGER, 1, "UnloadSegment", TVOID, 1, "Trace",
    TVOID, 1, "MakeInt", VAR_INTEGER, 1, "MakeFloat", VAR_FLOAT,
    // 2,"LayerCreate",TVOID,
    // 1,"LayerDelete",TVOID,
    1, "LayerDeleteContent", TVOID, 1, "LayerSetRealize", TVOID, 1, "LayerSetExecute", TVOID, 2, "LayerSetMessages",
    TVOID, 3, "LayerAddObject", TVOID, 2, "LayerDelObject", TVOID, 2, "LayerFreeze", TVOID, 1, "abs", UNKNOWN, 1,
    "sqrt", VAR_FLOAT, 1, "sqr", VAR_FLOAT, 1, "sin", VAR_FLOAT, 1, "cos", VAR_FLOAT, 1, "tan", VAR_FLOAT, 1, "atan",
    VAR_FLOAT, 2, "atan2", VAR_FLOAT, 1, "asin", VAR_FLOAT, 1, "acos", VAR_FLOAT, 2, "DeleteAttribute", TVOID, 1,
    "SegmentIsLoaded", VAR_INTEGER, 1, "GetAttributesNum", VAR_INTEGER, 2, "GetAttributeN", VAR_AREFERENCE, 1,
    "GetAttributeName", VAR_STRING, 2, "DelEventHandler", TVOID, 1, "EntityUpdate", TVOID, 1, "IsEntity", VAR_INTEGER,
    1, "DumpAttributes", TVOID, 1, "sti", VAR_INTEGER, 1, "stf", VAR_FLOAT, 2, "CheckAttribute", VAR_INTEGER, 4, "argb",
    VAR_INTEGER, 0, "DeleteEntities", TVOID, 0, "ClearEvents", TVOID, 1, "SaveEngineState", TVOID, 1, "LoadEngineState",
    TVOID, 0, "Event", TVOID, 0, "PostEvent", TVOID, 2, "fts", VAR_STRING, 0, "ClearPostEvents", TVOID, 2,
    "SetArraySize", TVOID, 1, "GetAttributeValue", VAR_STRING, 1, "Vartype", VAR_STRING, 0, "Breakpoint", TVOID, 2,
    "Pow", VAR_FLOAT, 2, "CopyAttributes", TVOID,
    // 2,"GetEntityPointer",VAR_INTEGER,
    // 1,"GetEntityNext",VAR_INTEGER,
    // 1,"GetEntityName",VAR_STRING,
    3, "strcut", VAR_STRING, 3, "findSubStr", VAR_STRING, 1, "ClearRef", TVOID, 1, "strlen", VAR_INTEGER, 0,
    "GetDeltaTime", VAR_INTEGER, 0, "EventsBreak", TVOID, 2, "shl", VAR_INTEGER, 2, "shr", VAR_INTEGER, 2, "and",
    VAR_INTEGER, 2, "or", VAR_INTEGER, 1, "DeleteEntitiesByType", TVOID, 1, "CreateControl", VAR_INTEGER, 1,
    "DeleteControl", TVOID, 2, "MapControl", TVOID, 2, "SetControlFlags", TVOID, 1, "ClearEntityAP", TVOID, 1,
    "GetArraySize", VAR_INTEGER, 0, "GetTargetPlatform", VAR_STRING, 2, "GetEntity", VAR_INTEGER, 2, "FindEntity",
    VAR_INTEGER, 1, "FindEntityNext", VAR_INTEGER, 2, "GetSymbol", VAR_STRING, 2, "IsDigit", VAR_INTEGER, 2,
    "SaveVariable", VAR_INTEGER, 2, "LoadVariable", VAR_INTEGER, 2, "SetControlTreshold", TVOID, 2, "LockControl",
    TVOID, 1, "TestRef", VAR_INTEGER, 1, "SetTimeScale", TVOID, 1, "CheckFunction", VAR_INTEGER, 0, "GetEngineVersion",
    VAR_INTEGER, 1, "sort", TVOID,
    // arguments of the running script function, also those passed to its "..."
    1, "GetArg", VAR_REFERENCE, 0, "GetArgCount", VAR_INTEGER,
    // object->Method: the class table (a global object) of an object; names of typeid values
    2, "SetClasstable", TVOID, 1, "GetTypeNameByTypeID", VAR_STRING,
#define STORM_NATIVE(id, name, arguments, return_type, varargs) arguments, name, return_type,
#include "natives_ext_list.h"
#undef STORM_NATIVE
};
static_assert(sizeof(IntFuncTable) / sizeof(INTFUNCDESC) == FUNC_COUNT_, "IntFuncTable must list every FUNCTION_CODE in order");


uint32_t COMPILER::GetInternalFunctionArgumentsNum(uint32_t code)
{
    if (GetIntFunctionsNum() <= code)
    {
        SetError("invalid internal function code");
        return 0;
    }
    return IntFuncTable[code].dwArgsNum;
}

uint32_t COMPILER::GetIntFunctionsNum()
{
    return sizeof(IntFuncTable) / sizeof(INTFUNCDESC);
}

namespace
{
// Built-ins that take a range of argument counts, so that one signature serves every game: fts(value[, digits])
// (Caribbean Legend declares the one-argument form), MapControl(control, key[, group]) (Caribbean Legend binds keys per
// control group), findSubStr(&text, part, start) (Caribbean Legend declares no parameters).
struct ArgumentRange
{
    uint32_t code;
    uint32_t min;
    uint32_t max;
};
constexpr ArgumentRange kArgumentRanges[] = {{FUNC_FTS, 1, 2}, {FUNC_MAP_CONTROL, 2, 3}, {FUNC_FINDSUBSTR, 3, 3}};

const ArgumentRange *FindArgumentRange(uint32_t code)
{
    for (const auto &range : kArgumentRanges)
        if (range.code == code)
            return &range;
    return nullptr;
}

S_TOKEN_TYPE ToTokenType(storm::ScriptType type)
{
    switch (type)
    {
    case storm::ScriptType::Int:
        return VAR_INTEGER;
    case storm::ScriptType::Float:
        return VAR_FLOAT;
    case storm::ScriptType::String:
        return VAR_STRING;
    case storm::ScriptType::Void:
        break;
    }
    return TVOID;
}

// Caribbean Legend's findSubStr compares characters with this fold, not a full Unicode one: ASCII and Latin-1
// capitals, the case pairs of Latin Extended-A, Cyrillic capitals and the Cyrillic case pairs from U+0460.
int32_t FoldCharacter(int32_t c)
{
    const auto even = (c & 1) == 0;
    if (static_cast<uint32_t>(c - 0x41) < 0x1a || static_cast<uint32_t>(c - 0xc0) < 0x17 ||
        static_cast<uint32_t>(c - 0xd8) < 7 || static_cast<uint32_t>(c - 0x410) < 0x20)
        return c + 0x20;
    if ((static_cast<uint32_t>(c - 0x100) < 0x38 && even) || (static_cast<uint32_t>(c - 0x139) < 0x10 && !even) ||
        (static_cast<uint32_t>(c - 0x14a) < 0x35 && even) || (static_cast<uint32_t>(c - 0x460) < 0xd0 && even))
        return c + 1;
    if (static_cast<uint32_t>(c - 0x400) < 0x10)
        return c + 0x50;
    return c;
}

// The first `count` characters of text equal those of part, case folded (a text that ends first matches only when
// exactly `count` characters were compared).
bool EqualFoldedCharacters(const char *text, const char *part, int32_t count)
{
    int32_t compared = 0;
    for (; *text && *part && compared < count; ++compared)
    {
        if (FoldCharacter(utf8::Utf8ToCodepoint(text)) != FoldCharacter(utf8::Utf8ToCodepoint(part)))
            return false;
        text += utf8::u8_inc(text);
        part += utf8::u8_inc(part);
    }
    return compared == count;
}
} // namespace

S_TOKEN_TYPE COMPILER::GetIntFunctionReturnType(uint32_t code)
{
    const INTFUNCDESC &desc = IntFuncTable[code];
    for (const auto &entry : storm::gameProfileFacts().builtin_returns)
        if (entry.name == desc.pName)
            return ToTokenType(entry.type);
    return desc.ReturnType;
}

bool COMPILER::IntFuncArgumentsInRange(uint32_t code, uint32_t arguments)
{
    const auto *range = FindArgumentRange(code);
    if (!range || (arguments >= range->min && arguments <= range->max))
        return true;
    SetError("function '%s' takes %u to %u arguments, not %u", IntFuncTable[code].pName, range->min, range->max,
             arguments);
    for (uint32_t n = 0; n < arguments; n++)
        SStack.Pop();
    return false;
}

bool COMPILER::IsIntFuncVarArgsNum(uint32_t code)
{
    if (FindArgumentRange(code))
        return true;
    if (code >= FUNC_NATIVE_EXT_BASE)
        return storm::natives::isNativeExtVarArgs(code - FUNC_NATIVE_EXT_BASE);
    switch (code)
    {
    case FUNC_SEND_MESSAGE:
    case FUNC_EVENT:
    case FUNC_POSTEVENT:

        return true;
    }
    return false;
}

DATA *COMPILER::BC_CallIntFunction(uint32_t func_code, DATA *&pVResult, uint32_t arguments)
{
    entid_t ent;
    uint32_t functions_num;
    uint32_t function_code;

    functions_num = sizeof(IntFuncTable) / sizeof(INTFUNCDESC);

    if (func_code >= functions_num)
        return nullptr;

    DATA *pResult;
    DATA *pV;
    DATA *pV2;
    DATA *pV3;
    DATA *pV4;

    // an argument of another type than a function reads leaves these at zero
    float TempFloat1 = 0;
    float TempFloat2 = 0;
    int32_t TempLong1 = 0;
    int32_t TempLong2 = 0;
    int32_t TempLong = 0;
    bool TempBool;
    const char *pChar;
    const char *pChar2;
    entid_t TempEid;
    entid_t pEid = 0;
    uint32_t n;
    ATTRIBUTES *pA;
    ATTRIBUTES *pRoot;
    Entity *pE;
    uint32_t s_off;
    
    static std::remove_reference_t<entity_container_cref>::const_iterator entity_iterator;
    static std::remove_reference_t<entity_container_cref>::const_iterator entity_iterator_end;

    pResult = nullptr;
    TempFloat1 = 0;
    TempLong1 = 0;

    pVResult = nullptr; // default - no return value

    int32_t slen, slen2;
    char sVarName[64];

    // the wide model (Caribbean Legend): an int read as int64 or a float as a double, the CRT's double function
    const auto wideArgument = [](DATA *argument, double &value) {
        if (argument->GetType() == VAR_INTEGER)
        {
            int64_t integer = 0;
            argument->Get(integer);
            value = static_cast<double>(integer);
            return true;
        }
        if (argument->GetType() != VAR_FLOAT)
            return false;
        argument->Get(value);
        return true;
    };
    const auto pushFloat = [&](double value) {
        pVResult = SStack.Push();
        pVResult->SetFloat(value);
        return pVResult;
    };
    const auto wideMath = [&](DATA *argument, const char *name, double (*function)(double)) -> DATA * {
        double value = 0;
        if (!wideArgument(argument, value))
        {
            SetError("Invalid func '%s' argument", name);
            return nullptr;
        }
        return pushFloat(function(value));
    };

    if (func_code >= FUNC_NATIVE_EXT_BASE)
    {
        // the call stack's top is the native itself, then the function calling it, then that one's caller
        auto calls = callStack_;
        const auto pop_name = [&calls] {
            if (!calls.empty())
                calls.pop();
            return calls.empty() ? std::string_view{} : std::string_view(std::get<2>(calls.back()));
        };
        const std::string_view caller = pop_name();
        storm::natives::NativeCall call{*this, SStack, EventMsg, caller, pop_name(), InstructionPointer, arguments,
                                                FuncTab, VarTab, DefTab};
        return storm::natives::callNativeExt(func_code - FUNC_NATIVE_EXT_BASE, call, pVResult);
    }

    switch (func_code)
    {
    case FUNC_GETENGINEVERSION:
        pV = SStack.Push();
        pV->Set(storm::gameProfileFacts().script_version);
        pVResult = pV;
        return pV;
        break;
    case FUNC_CHECKFUNCTION:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (pV->GetType() == VAR_STRING)
        {
            pV->Get(pChar);
            if (FuncTab.FindFunc(pChar) == INVALID_FUNC_CODE)
            {
                pV = SStack.Push();
                pV->Set(0);
            }
            else
            {
                pV = SStack.Push();
                pV->Set(1);
            }
            pVResult = pV;
        }
        else
            SetError("incorrect argument type");
        break;
    case FUNC_SETTIMESCALE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (pV->GetType() == VAR_FLOAT)
        {
            pV->Get(TempFloat1);
            core_internal.SetTimeScale(TempFloat1);
        }
        else if (pV->GetType() == VAR_INTEGER)
        {
            pV->Get(TempLong1);
            core_internal.SetTimeScale(static_cast<float>(TempLong1));
        }
        else
            SetError("incorrect argument type");
        break;
    case FUNC_TEST_REF:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (pV == nullptr)
        {
            TempLong1 = 0;
        }
        else
        {
            switch (pV->GetType())
            {
            case VAR_REFERENCE:
                if (pV->pReference)
                    TempLong1 = 1;
                else
                    TempLong1 = 0;
                break;
            case VAR_AREFERENCE:
                if (pV->AttributesClass && !pV->AReferenceDangling())
                    TempLong1 = 1;
                else
                    TempLong1 = 0;
                break;
            default:
                TempLong1 = 1;
                break;
            }
        }
        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;

    case FUNC_LOCK_CONTROL:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        pV2->Get(TempLong1);
        if (core_internal.Controls != nullptr)
            core_internal.Controls->LockControl(pChar, TempLong1 != 0);
        break;

    case FUNC_ISDIGIT:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = pV2->GetVarPointer(); // string
        pV->Get(TempLong1);
        pV2->Get(pChar);
        if (static_cast<uint32_t>(TempLong1) >= strlen(pChar))
        {
            pV = SStack.Push();
            pV->Set(0);
            pVResult = pV;
            return pV;
        }
        pV = SStack.Push();
        if (pChar[TempLong1] >= 0x30 && pChar[TempLong1] <= 0x39)
            pV->Set(1);
        else
            pV->Set(0);
        pVResult = pV;
        return pV;

        break;
    case FUNC_GETSYMBOL:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = pV2->GetVarPointer(); // string
        pV->Get(TempLong1);
        pV2->Get(pChar);
        if (static_cast<uint32_t>(TempLong1) >= utf8::Utf8StringLength(pChar))
        {
            pV = SStack.Push();
            pV->Set("");
            pVResult = pV;
            return pV;
        }
        TempLong = utf8::u8_offset(pChar, TempLong1); // begin
        TempLong2 = utf8::u8_inc(pChar + TempLong); // len
    {
        // Copied first: the result takes the stack slot whose string pChar points into.
        const std::string character(pChar + TempLong, TempLong2);
        pV = SStack.Push();
        pV->Set(character.c_str());
        pVResult = pV;
        return pV;
    }

    case FUNC_GETENTITY:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }

        pV->Convert(VAR_STRING);
        pV->Get(pChar);

        ent = core.GetEntityId(pChar);

        pV2 = pV2->GetVarPointer();
        pV2->Set(ent);
        pV2->SetType(VAR_AREFERENCE);
        pV2->SetAReference(core_internal.Entity_GetAttributePointer(ent));

        if (core.IsEntityValid(ent))
            TempLong1 = 1;
        else
            TempLong1 = 0;

        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;

    case FUNC_FINDENTITY:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }

        pV->Convert(VAR_STRING);
        pV->Get(pChar);
        {
            auto &&entities = core.GetEntityIds(pChar);
            entity_iterator = std::cbegin(entities);
            entity_iterator_end = std::cend(entities);
        }
        if (entity_iterator != entity_iterator_end)
        {
            ent = *entity_iterator;
        }
        else
        {
            ent = invalid_entity;
        }

        pV2 = pV2->GetVarPointer();
        pV2->Set(ent);
        pV2->SetType(VAR_AREFERENCE);
        pV2->SetAReference(core_internal.Entity_GetAttributePointer(ent));

        if (core.IsEntityValid(ent))
            TempLong1 = 1;
        else
            TempLong1 = 0;
        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;

    case FUNC_FINDENTITYNEXT:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }

        ++entity_iterator;
        if (entity_iterator != entity_iterator_end)
        {
            ent = *entity_iterator;
        }
        else
        {
            ent = invalid_entity;
        }

        pV2 = pV2->GetVarPointer();
        pV2->Set(ent);
        pV2->SetType(VAR_AREFERENCE);
        pV2->SetAReference(core_internal.Entity_GetAttributePointer(ent));

        if (core.IsEntityValid(ent))
            TempLong1 = 1;
        else
            TempLong1 = 0;

        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;

    case FUNC_GETTARGETPLATFORM:
        pV = SStack.Push();
        pV->Set("pc");
        pVResult = pV;
        return pV;

    case FUNC_CLEAR_Entity_AP:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempEid);
        core_internal.Entity_SetAttributePointer(TempEid, nullptr);
        break;
    case FUNC_CREATE_CONTROL:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        if (core_internal.Controls != nullptr)
            TempLong1 = core_internal.Controls->CreateControl(pChar);
        else
            TempLong1 = -1;
        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;

    case FUNC_DELETE_CONTROL:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);

        break;

    case FUNC_MAP_CONTROL: {
        // MapControl(control, key[, group]): without a group the binding holds in every group.
        if (!IntFuncArgumentsInRange(func_code, arguments))
            return nullptr;
        int32_t group = 0;
        if (arguments == 3)
        {
            pV = SStack.Pop();
            if (!pV)
            {
                SetError(INVALID_FA);
                break;
            }
            pV->Get(group);
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2->Get(TempLong1);

        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong2);

        if (core_internal.Controls == nullptr)
            break;
        if (arguments == 3)
            core_internal.Controls->MapControl(TempLong2, TempLong1, group);
        else
            core_internal.Controls->MapControl(TempLong2, TempLong1);
        break;
    }

    case FUNC_SET_CONTROL_TRESHOLD:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2->Get(TempFloat1);

        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong2);

        core_internal.Controls->SetControlTreshold(TempLong2, TempFloat1);

        break;

    case FUNC_SET_CONTROL_FLAGS:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2->Get(TempLong1);

        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong2);

        core_internal.Controls->SetControlFlags(TempLong2, TempLong1);
        break;

    case FUNC_DELETEENTITIESBYTYPE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        {
            const auto entities = core.GetEntityIds(pChar);
            for (auto ent : entities)
            {
                core.EraseEntity(ent);
            }
        }
        break;
    case FUNC_SHL:
    case FUNC_SHR:
    case FUNC_AND:
    case FUNC_OR: {
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        int64_t left, right;
        const bool right_int = pV->Get(right);
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (!right_int || !pV->Get(left))
        {
            SetError("%s: an argument is not an int", IntFuncTable[func_code].pName);
            break;
        }
        // a shift count is taken modulo the width, as x86 and arm64 do
        const int64_t count = right & (storm::script::Numbers::wide() ? 63 : 31);
        switch (func_code)
        {
        case FUNC_SHL:
            left = static_cast<int64_t>(static_cast<uint64_t>(left) << count);
            break;
        case FUNC_SHR:
            left = left >> count;
            break;
        case FUNC_AND:
            left = left & right;
            break;
        default:
            left = left | right;
            break;
        }
        pV = SStack.Push();
        pV->SetInteger(storm::script::Numbers::wrap(left));
        pVResult = pV;
        return pV;
    }

    case FUNC_EVENTSBREAK:
        bEventsBreak = true;
        break;
    case FUNC_GETDELTATIME:
        pV = SStack.Push();
        if (GetIntFunctionReturnType(func_code) == VAR_FLOAT)
            pV->Set(static_cast<float>(core_internal.GetDeltaTime()));
        else
            pV->Set(static_cast<int32_t>(core_internal.GetDeltaTime()));
        pVResult = pV;
        return pV;


    case FUNC_STRLEN:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        } // string or ref
        pV = pV->GetVarPointer();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (pV->GetType() != VAR_STRING)
        {
            SetError("invalid argument type");
            break;
        }
        pV->Get(pChar);
        if (pChar == nullptr)
        {
            TempLong1 = 0;
        }
        else
        {
            TempLong1 = storm::gameProfileFacts().text_positions_in_characters ? utf8::Utf8StringLength(pChar)
                                                                               : strlen(pChar);
        }
        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;
    case FUNC_CLEARREF:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        switch (pV->GetType())
        {
        case VAR_REFERENCE:
            pV->SetReference(nullptr);
            break;
        case VAR_AREFERENCE:
            pV->SetAReference(nullptr);
            break;
        }
        break;

    case FUNC_STRCUT:

        pV3 = SStack.Pop();
        if (!pV3)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        if (pChar == nullptr)
        {
            SetError("Invalid string argument");
            pV = SStack.Push();
            pV->Set("");
            pVResult = pV;
            return pV;
        }
        pV2->Get(TempLong1);
        pV3->Get(TempLong2);
        if (storm::gameProfileFacts().text_positions_in_characters)
        {
            // Caribbean Legend: characters; a negative start is the first character
            if (TempLong1 > TempLong2 || TempLong1 >= utf8::Utf8StringLength(pChar) ||
                TempLong2 >= utf8::Utf8StringLength(pChar))
            {
                SetError("Invalid range");
                pV = SStack.Push();
                pV->Set("");
                pVResult = pV;
                return pV;
            }
            const int32_t begin = utf8::u8_offset(pChar, TempLong1);
            // Caribbean Legend counts end - start + 1 in 32 bits: a count past the int range wraps, cutting nothing
            const auto count =
                static_cast<int32_t>(static_cast<uint32_t>(TempLong2) - static_cast<uint32_t>(TempLong1) + 1u);
            const std::string cut(pChar + begin, utf8::u8_offset(pChar + begin, count));
            pV = SStack.Push();
            pV->Set(cut.c_str());
            pVResult = pV;
            return pV;
        }
        slen = strlen(pChar);
        if (TempLong1 < 0 || TempLong1 > TempLong2 || TempLong2 >= slen)
        {
            SetError("Invalid range");
            pV = SStack.Push();
            pV->Set("");
            pVResult = pV;
            return pV;
        }
    {
        // Copied first: the result takes the stack slot whose string pChar points into.
        const std::string cut(pChar + TempLong1, pChar + TempLong2 + 1);
        pV = SStack.Push();
        pV->Set(cut.c_str());
        pVResult = pV;
        return pV;
    }

    case FUNC_FINDSUBSTR:
        if (!IntFuncArgumentsInRange(func_code, arguments))
            return nullptr;
        pV3 = SStack.Pop();
        if (!pV3)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        pV2->Get(pChar2);
        pV3->Get(TempLong1);
        if (pChar == nullptr || pChar2 == nullptr)
        {
            SetError("Invalid string argument");
            pV = SStack.Push();
            pV->Set("");
            pVResult = pV;
            return pV;
        }
        // A negative start is no position in the text (the unsigned loop below would read before it); the result is
        // that of a start beyond the text.
        if (TempLong1 < 0)
        {
            SetError("%s: negative start %d", IntFuncTable[func_code].pName, TempLong1);
            pV = SStack.Push();
            pV->Set(-1);
            pVResult = pV;
            return pV;
        }
        if (storm::gameProfileFacts().text_positions_in_characters)
        {
            // Caribbean Legend: character positions, letters compared case folded
            const int32_t characters = utf8::Utf8StringLength(pChar);
            const int32_t part_characters = utf8::Utf8StringLength(pChar2);
            int32_t found = -1;
            if (characters >= part_characters)
            {
                int32_t offset = utf8::u8_offset(pChar, TempLong1);
                // as Caribbean Legend, while start + part <= count, written so that a start near INT32_MAX cannot wrap
                for (int32_t at = TempLong1; at <= characters - part_characters; ++at)
                {
                    if (EqualFoldedCharacters(pChar + offset, pChar2, part_characters))
                    {
                        found = at;
                        break;
                    }
                    offset += utf8::u8_inc(pChar + offset);
                }
            }
            pV = SStack.Push();
            pV->Set(found);
            pVResult = pV;
            return pV;
        }
        slen = strlen(pChar);
        slen2 = strlen(pChar2);
        if (slen < slen2)
        {
            pV = SStack.Push();
            pV->Set(-1);
            pVResult = pV;
            return pV;
        }

        n = TempLong1;
        while (n + static_cast<uint32_t>(slen2) <= static_cast<uint32_t>(slen))
        {
            if (storm::iEquals(pChar + n, pChar2, slen2))
            {
                pV = SStack.Push();
                pV->Set(static_cast<int32_t>(n));
                pVResult = pV;
                return pV;
            }
            n++;
        }
        pV = SStack.Push();
        pV->Set(-1);
        pVResult = pV;
        return pV;

    case FUNC_POW: {
        double exponent = 0, base = 0;
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Convert(VAR_FLOAT);
        pV->Get(exponent);

        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2->Convert(VAR_FLOAT);
        pV2->Get(base);

        // Caribbean Legend: pow of the doubles, rounded to float32; the narrow model: of the float32 arguments
        TempFloat1 = static_cast<float>(storm::script::Numbers::wide()
                                            ? std::pow(base, exponent)
                                            : pow(static_cast<float>(base), static_cast<float>(exponent)));
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;
    }
    case FUNC_BREAKPOINT:
#ifdef _DEBUG
        psnip_trap();
#endif
        break;
    case FUNC_VARTYPE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetReference();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (pV->IsReference())
            strcpy_s(sVarName, "ref:");
        else
            sVarName[0] = 0;
        pV = pV->GetVarPointer();
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            strcat_s(sVarName, "int");
            break;
        case VAR_FLOAT:
            strcat_s(sVarName, "float");
            break;
        case VAR_STRING:
            strcat_s(sVarName, "string");
            break;
        case VAR_OBJECT:
            strcat_s(sVarName, "object");
            break;
        case VAR_REFERENCE:
            strcat_s(sVarName, "ref");
            break;
        case VAR_AREFERENCE:
            strcat_s(sVarName, "aref");
            break;
        }
        pV = SStack.Push();
        pV->Set(sVarName);
        pVResult = pV;
        return pV;

    case FUNC_SET_ARRAY_SIZE:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }

        if (pV->GetType() != VAR_REFERENCE)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (pV == nullptr)
        {
            SetError(INVALID_FA);
            break;
        }
        if (!pV->IsArray())
        {
            SetError("Not array");
            break;
        }
        pV2->Get(TempLong1);
        if (TempLong1 < 0)
        {
            SetError(INVALID_FA);
            break;
        }
        ResizeArray(*pV, static_cast<uint32_t>(TempLong1));
        break;

    case FUNC_GET_ARRAY_SIZE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (pV->GetType() != VAR_REFERENCE)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (pV == nullptr)
        {
            SetError(INVALID_FA);
            break;
        }
        if (!pV->IsArray())
        {
            SetError("Not array");
            break;
        }
        TempLong1 = pV->GetElementsNum();
        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;

        break;
    case FUNC_LAYER_SET_REALIZE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong1);
        core.SetLayerType(TempLong1, layer_type_t::realize);
        break;
    case FUNC_LAYER_SET_EXECUTE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong1);
        core.SetLayerType(TempLong1, layer_type_t::execute);
        break;
    case FUNC_LAYER_ADDOBJECT:
        pV3 = SStack.Pop();
        if (!pV3)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong2);
        pV2->Get(TempEid);
        pV3->Get(TempLong1);
        core.AddToLayer(TempLong2, TempEid, TempLong1);
        break;
    case FUNC_LAYER_DELOBJECT:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong2);
        pV2->Get(TempEid);
        core.RemoveFromLayer(TempLong2, TempEid);
        break;
    case FUNC_LAYER_FREEZE:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong2);
        pV2->Get(TempLong1);
        core.SetLayerFrozen(TempLong2, TempLong1);
        break;

    case FUNC_IS_Entity_LOADED:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        pV->Get(TempEid);
        pV = SStack.Push();
        if (core.IsEntityValid(TempEid))
            TempLong1 = 1;
        else
            TempLong1 = 0;
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;

    case FUNC_Entity_UPDATE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong1);
        if (TempLong1)
            bEntityUpdate = true;
        else
            bEntityUpdate = false;
        break;

    case FUNC_FRAND:
        TempFloat1 = static_cast<float>(rand()) / RAND_MAX;
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;

    case FUNC_RAND: {
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }

        int64_t range = 0;
        pV->Get(range);
        const bool neg = range < 0;
        if (neg)
            range = storm::script::Numbers::subInt(0, range);
        const int64_t value = rand() % storm::script::Numbers::addInt(range, 1);
        pV = SStack.Push();
        pV->SetInteger(neg ? storm::script::Numbers::subInt(0, value) : value);
        pVResult = pV;
        return pV;
    }
    case FUNC_CREATE_ENTITY:

        pV2 = SStack.Pop(); // class name
        if (!pV2)
        {
            SetError(MISSING_PARAMETER);
            break;
        }
        pV = SStack.Read(); // object reference
        if (!pV)
        {
            SetError(MISSING_PARAMETER);
            break;
        }

        pV2->Get(pChar);
        if (ent = core.CreateEntity(pChar, pV->GetAClass()))
        {
            pV->Set(ent);
            SStack.Pop();
            pV = SStack.Push();
            pV->Set(1);
            pVResult = pV;
            return pV;
        }
        SStack.Pop();
        pV = SStack.Push();
        pV->Set(0);
        pVResult = pV;
        SetError("Cant create class: %s", pChar);
        return pV;
        break;

    case FUNC_CREATE_CLASS:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        if (ent = core.CreateEntity(pChar))
        {
            pV = SStack.Push();
            pV->Set(ent);
            pVResult = pV;
            return pV;
        }
        SetError("Cant create class: %s", pChar);
        break;
    case FUNC_DELETE_Entity:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        DeleteScriptEntity(*pV, [](entid_t entity) { core.EraseEntity(entity); });
        break;
    case FUNC_DEL_EVENT_HANDLER:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        pV2->Get(pChar2);
        DelEventHandler(pChar, pChar2);
        break;
    case FUNC_SET_EVENT_HANDLER:
        pV3 = SStack.Pop();
        if (!pV3)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        pV2->Get(pChar2);
        pV3->Get(TempLong1);
        SetEventHandler(pChar, pChar2, TempLong1);
        break;
    case FUNC_EXIT_PROGRAM:
        ExitProgram();
        break;
    case FUNC_GET_EVENTDATA:
        if (pEventMessage == nullptr)
        {
            SetError("No data on this event");
            return nullptr;
        }
        pVResult = PushEventValue(*pEventMessage);
        return pVResult;
    case FUNC_LOAD_SEGMENT:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
    {
        // The name is copied: the result takes the argument's stack slot.
        DATA name;
        name.SetVCompiler(this);
        name.Copy(pV);
        name.Get(pChar);
        pV = SStack.Push();
        if (LoadGameSegment(pChar))
            pV->Set(1);
        else
            pV->Set(0);
        pVResult = pV;
        return pV;
    }
    case FUNC_UNLOAD_SEGMENT:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        UnloadSegment(pChar);
        break;
    case FUNC_SEGMENT_IS_LOADED: {
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        const bool isLoaded = BC_SegmentIsLoaded(pChar);
        pV = SStack.Push();
        if (isLoaded)
            pV->Set(1);
        else
            pV->Set(0);
        pVResult = pV;
        break;
    }
    case FUNC_STOP:
        bCompleted = true;
        break;

    case FUNC_EVENT:
        s_off = SStack.GetDataNum() - arguments; // set stack offset
        pV = SStack.Read(s_off, 0);
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        if (arguments > 1)
        {
            MESSAGE ms;
            if (CreateMessage(&ms, s_off, 1, true))
            {
                ms.Move2Start();
                ProcessEvent(pChar, &ms);
            }
            else
                SetError("Event(\"%s\") is not raised: its arguments do not match the format", pChar ? pChar : "");
        }
        else
            ProcessEvent(pChar);
        for (n = 0; n < arguments; n++)
        {
            SStack.Pop();
        }
        // set stack pointer to correct position (vars in stack remain valid)
        break;
    case FUNC_POSTEVENT:
        MESSAGE *pMS;
        S_EVENTMSG *pEM;
        s_off = SStack.GetDataNum() - arguments; // set stack offset
        pV = SStack.Read(s_off, 0);
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(pChar);
        pV = SStack.Read(s_off, 1);
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong1);
        pMS = nullptr;
        if (arguments >= 4) // event w/o message
        {
            pMS = new MESSAGE();
            if (CreateMessage(pMS, s_off, 2, true))
                pMS->Move2Start();
            else
            {
                delete pMS;
                pMS = nullptr;
                SetError("PostEvent(\"%s\") is not posted: its arguments do not match the format", pChar ? pChar : "");
            }
        }
        if (arguments < 4 || pMS != nullptr)
        {
            pEM = new S_EVENTMSG(pChar, pMS, TempLong1);
            AddPostEvent(pEM);
        }
        for (n = 0; n < arguments; n++)
        {
            SStack.Pop();
        }
        break;
    case FUNC_SEND_MESSAGE: {
        s_off = SStack.GetDataNum() - arguments; // set stack offset

        pV = SStack.Read(s_off, 0);
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(ent);

        MESSAGE ms;
        const bool created = CreateMessage(&ms, s_off, 1);

        uint64_t mresult = 0;
        pE = core.GetEntityPointerSafe(ent);
        if (!created)
            SetError("SendMessage to entity %llu is not sent (returns 0): its arguments do not match the format",
                     static_cast<unsigned long long>(ent));
        else if (pE)
        {
            ms.Move2Start();
            const auto classCode = core.GetClassCode(ent);
            const auto stackBefore = SStack.GetDataNum();
            MESSAGE *const eventBefore = pEventMessage;
            try { mresult = pE->ProcessMessage(ms); }
            catch (MessageFormatError &error)
            {
                FindErrorSource();
                auto *receiver = core_internal.FindVMA(classCode);
                error.AppendContext(fmt::format("script SendMessage destination={} receiver={} classHash={} source={}:{}",
                    ent, receiver && receiver->GetName() ? receiver->GetName() : "<unknown>", classCode, DebugSourceFileName, DebugSourceLine + 1));
                // Raised under a script the receiver ran in between: that script's frame has unwound, its values not.
                SStack.InvalidateFrom(stackBefore);
                pEventMessage = eventBefore;
                mresult = 0;
                SetError("SendMessage is not understood by its receiver (returns 0): %s", error.what());
                CollectCallStack();
            }
        }
        for (n = 0; n < arguments; n++)
        {
            SStack.Pop();
        }
        // set stack pointer to correct position (vars in stack remain valid)

        pV = SStack.Push();
        pV->SetPtr(mresult); // SendMessage returns uint64_t, could be truncated to 32
        pVResult = pV;

        return pV;
    }
    case FUNC_TRACE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->RefConvert();
        pV->Convert(VAR_STRING);
        pV->Get(pChar);
#ifndef _TOFF
        DTrace(pChar);
#endif
        break;
    case FUNC_STI:
    case FUNC_MAKE_INT:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Convert(VAR_INTEGER);
        {
            int64_t value = 0;
            pV->Get(value);
            pV = SStack.Push();
            pV->SetInteger(value);
        }
        pVResult = pV;
        return pV;
    case FUNC_STF:
    case FUNC_MAKE_FLOAT:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Convert(VAR_FLOAT);
        {
            double value = 0;
            pV->Get(value);
            pV = SStack.Push();
            pV->SetFloat(value);
        }
        pVResult = pV;
        return pV;
    case FUNC_FTS:
        // fts(value): 6 significant digits, as printf's %g; fts(value, n): n digits after the point
        // (Caribbean Legend's scripts cut the text at its '.')
        if (!IntFuncArgumentsInRange(func_code, arguments))
            return nullptr;
        TempLong1 = -1;
        if (arguments == 2)
        {
            pV2 = SStack.Pop();
            if (!pV2 || pV2->GetType() != VAR_INTEGER)
            {
                SetError(INVALID_FA);
                break;
            }
            pV2->Get(TempLong1);
            if (TempLong1 < 0)
            {
                SetError("fts: %d digits after the point", TempLong1);
                break;
            }
        }
        pV = SStack.Pop();
        if (pV)
            pV = Deref(pV);
        if (!pV || (pV->GetType() != VAR_FLOAT && pV->GetType() != VAR_INTEGER))
        {
            SetError(INVALID_FA);
            break;
        }
        {
            double value = 0;
            if (int64_t integer = 0; pV->GetType() == VAR_INTEGER && pV->Get(integer))
                value = static_cast<double>(integer);
            else
                pV->Get(value);
            const std::string text = TempLong1 < 0 ? fmt::format("{:.6g}", value) : fmt::format("{:.{}f}", value, TempLong1);
            pV = SStack.Push();
            pV->Set(text.c_str());
        }
        pVResult = pV;
        return pV;
    case FUNC_ABS:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }

        switch (pV->GetType())
        {
        case VAR_INTEGER:
        {
            int64_t value = 0;
            pV->Get(value);
            pV = SStack.Push();
            pV->SetInteger(value < 0 ? storm::script::Numbers::subInt(0, value) : value);
        }
            pVResult = pV;
            return pV;
        case VAR_FLOAT:
        {
            double value = 0;
            pV->Get(value);
            pV = SStack.Push();
            pV->SetFloat(std::fabs(value));
        }
            pVResult = pV;
            return pV;
        default:
            SetError("Invalid func 'abs' argument");
            return nullptr;
        }
        break;

    case FUNC_SQRT:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (storm::script::Numbers::wide() && (pV->GetType() == VAR_INTEGER || pV->GetType() == VAR_FLOAT))
        {
            // an int's root is an int, a float's a double
            const bool integer = pV->GetType() == VAR_INTEGER;
            double value = 0;
            wideArgument(pV, value);
            if (!(value >= 0)) // Caribbean Legend refuses a NaN with the negatives
            {
                SetError("Negative func 'sqrt' argument");
                return nullptr;
            }
            if (!integer)
                return pushFloat(std::sqrt(value));
            pVResult = SStack.Push();
            pVResult->SetInteger(static_cast<int64_t>(std::sqrt(value)));
            return pVResult;
        }
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            pV->Get(TempLong1);
            if (TempLong1 < 0)
            {
                SetError("Negative func 'sqrt' argument");
                return nullptr;
            }
            TempLong1 = static_cast<int32_t>(sqrtf(static_cast<float>(TempLong1)));
            pV = SStack.Push();
            pV->Set(TempLong1);
            pVResult = pV;
            return pV;
        case VAR_FLOAT:
            pV->Get(TempFloat1);
            if (TempFloat1 < 0)
            {
                SetError("Negative func 'sqrt' argument");
                return nullptr;
            }
            TempFloat1 = static_cast<float>(sqrt(TempFloat1));
            pV = SStack.Push();
            pV->Set(TempFloat1);
            pVResult = pV;
            return pV;
        default:
            SetError("Invalid func 'sqrt' argument");
            return nullptr;
        }
        break;
    case FUNC_SQR:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        switch (pV->GetType())
        {
        case VAR_INTEGER:
        {
            int64_t value = 0;
            pV->Get(value);
            pV = SStack.Push();
            pV->SetInteger(storm::script::Numbers::mulInt(value, value));
        }
            pVResult = pV;
            return pV;
        case VAR_FLOAT:
        {
            double value = 0;
            pV->Get(value);
            pV = SStack.Push();
            pV->SetFloat(storm::script::Numbers::mulFloat(value, value));
        }
            pVResult = pV;
            return pV;
        default:
            SetError("Invalid func 'sqr' argument");
            return nullptr;
        }
        break;
    case FUNC_SIN:
        pV = SStack.Pop();
        if (pV == nullptr)
        {
            SetError("Missing func 'sin' argument(s)");
            return nullptr;
        }
        if (storm::script::Numbers::wide())
            return wideMath(pV, "sin", [](double x) { return std::sin(x); });
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            pV->Get(TempLong1);
            TempFloat1 = static_cast<float>(sinf(static_cast<float>(TempLong1)));
            break;
        case VAR_FLOAT:
            pV->Get(TempFloat1);
            TempFloat1 = static_cast<float>(sin(TempFloat1));
            break;
        default:
            SetError("Invalid func 'sin' argument");
            return nullptr;
        }
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;

    case FUNC_COS:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (storm::script::Numbers::wide())
            return wideMath(pV, "cos", [](double x) { return std::cos(x); });
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            pV->Get(TempLong1);
            TempFloat1 = static_cast<float>(cosf(static_cast<float>(TempLong1)));
            break;
        case VAR_FLOAT:
            pV->Get(TempFloat1);
            TempFloat1 = static_cast<float>(cos(TempFloat1));
            break;
        default:
            SetError("Invalid func 'cos' argument");
            return nullptr;
        }
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;
    case FUNC_TAN:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (storm::script::Numbers::wide())
            return wideMath(pV, "tan", [](double x) { return std::tan(x); });
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            pV->Get(TempLong1);
            TempFloat1 = static_cast<float>(tanf(static_cast<float>(TempLong1)));
            break;
        case VAR_FLOAT:
            pV->Get(TempFloat1);
            TempFloat1 = static_cast<float>(tan(TempFloat1));
            break;
        default:
            SetError("Invalid func 'tan' argument");
            return nullptr;
        }
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;
    case FUNC_ATAN:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        if (storm::script::Numbers::wide())
            return wideMath(pV, "atan", [](double x) { return std::atan(x); });
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            pV->Get(TempLong1);
            TempFloat1 = static_cast<float>(atanf(static_cast<float>(TempLong1)));
            break;
        case VAR_FLOAT:
            pV->Get(TempFloat1);
            TempFloat1 = static_cast<float>(atan(TempFloat1));
            break;
        default:
            SetError("Invalid func 'atan' argument");
            return nullptr;
        }
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;
    case FUNC_ATAN2:

        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        switch (pV->GetType())
        {
        case VAR_FLOAT:
        case VAR_INTEGER:
            pV->Convert(VAR_FLOAT);
            switch (pV->GetType())
            {
            case VAR_FLOAT:
            case VAR_INTEGER:
                pV2->Convert(VAR_FLOAT);
                break;
            default:
                SetError("Invalid func 'atan2' argument");
                return nullptr;
            }
            if (storm::script::Numbers::wide())
            {
                double y = 0, x = 0;
                pV->Get(y);
                pV2->Get(x);
                return pushFloat(std::atan2(y, x));
            }
            pV->Get(TempFloat1);
            pV2->Get(TempFloat2);
            TempFloat1 = static_cast<float>(atan2(TempFloat1, TempFloat2));
            pV = SStack.Push();
            pV->Set(TempFloat1);
            pVResult = pV;
            return pV;
        default:
            SetError("Invalid func 'atan2' argument");
            return nullptr;
        }
        break;
    case FUNC_ASIN:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        };
        if (storm::script::Numbers::wide())
        {
            double value = 0;
            if (wideArgument(pV, value) && (value < -1.0 || value > 1.0))
            {
                SetError("Illegal func 'asin' argument");
                return nullptr;
            }
            return wideMath(pV, "asin", [](double x) { return std::asin(x); });
        }
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            pV->Get(TempLong1);
            if (TempLong1 < -1 || TempLong1 > 1)
            {
                SetError("Illegal func 'asin' argument");
                return nullptr;
            }
            TempFloat1 = (float)asinf((float)TempLong1);
            break;
        case VAR_FLOAT:
            pV->Get(TempFloat1);
            if (TempFloat1 < -1.0f || TempFloat1 > 1.0f)
            {
                SetError("Illegal func 'asin' argument");
                return nullptr;
            }
            TempFloat1 = (float)asin(TempFloat1);
            break;
        default:
            SetError("Invalid func 'asin' argument");
            return nullptr;
        }
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;
    case FUNC_ACOS:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        };
        if (storm::script::Numbers::wide())
        {
            double value = 0;
            if (wideArgument(pV, value) && (value < -1.0 || value > 1.0))
            {
                SetError("Illegal func 'acos' argument");
                return nullptr;
            }
            return wideMath(pV, "acos", [](double x) { return std::acos(x); });
        }
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            pV->Get(TempLong1);
            if (TempLong1 < -1 || TempLong1 > 1)
            {
                SetError("Illegal func 'acos' argument");
                return nullptr;
            }
            TempFloat1 = (float)acosf((float)TempLong1);
            break;
        case VAR_FLOAT:
            pV->Get(TempFloat1);
            if (TempFloat1 < -1.0f || TempFloat1 > 1.0f)
            {
                SetError("Illegal func 'acos' argument");
                return nullptr;
            }
            TempFloat1 = (float)acos(TempFloat1);
            break;
        default:
            SetError("Invalid func 'acos' argument");
            return nullptr;
        }
        pV = SStack.Push();
        pV->Set(TempFloat1);
        pVResult = pV;
        return pV;
    case FUNC_COPYATTRIBUTES:
        // source
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        // destination
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }

        pRoot = pV->GetAClass();
        pA = pV2->GetAClass();

        if (pA == nullptr || pRoot == nullptr)
        {
            SetError("AClass ERROR n1");
            break;
        }
        Assert(&pRoot->GetStringCodec() == &pA->GetStringCodec());
        *pRoot = pA->Copy();
        break;
    case FUNC_DELETE_ATTRIBUTE:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2->Get(pChar);

        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pRoot = pV->GetAClass();
        if (pRoot == nullptr)
        {
            SetError("AClass ERROR n1");
            break;
        }
        pA = pRoot->FindAClass(pRoot, pChar);
        pRoot->DeleteAttributeClassX(pA);
        break;
    case FUNC_CHECK_ATTRIBUTE:
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2->Get(pChar);
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }

        pV = pV->GetVarPointer();
        if (!pV)
            TempLong1 = 0;
        else
        {
            switch (pV->GetType())
            {
            case VAR_AREFERENCE:
                if (!pV->AttributesClass)
                {
                    TempLong1 = 0;
                    break;
                }

            default:
                pRoot = pV->GetAClass();
                if (pRoot)
                {
                    pA = pRoot->FindAClass(pRoot, pChar);
                    if (pA)
                        TempLong1 = 1;
                    else
                        TempLong1 = 0;
                }
                else
                    TempLong1 = 0;
                break;
            }
        }
        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;
    case FUNC_GET_ATTRIBUTES_NUM:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (!(pV->GetType() == VAR_AREFERENCE || pV->GetType() == VAR_OBJECT))
        {
            SetError(BAD_FA);
            break;
        }
        pA = pV->GetAClass();
        if (pA)
            TempLong1 = pA->GetAttributesNum();
        else
            TempLong1 = 0;
        pV = SStack.Push();
        pV->Set(TempLong1);
        pVResult = pV;
        return pV;
    case FUNC_GET_ATTRIBUTE_BYN:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Get(TempLong1);

        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (!(pV->GetType() == VAR_AREFERENCE || pV->GetType() == VAR_OBJECT))
        {
            SetError(BAD_FA);
            break;
        }
        pA = pV->GetAClass();

        if (pA)
            pA = pA->GetAttributeClass(TempLong1);
        if (pA == nullptr)
        {
            SetError("incorrect argument index");
            break;
        }
        pV = SStack.Push();
        pV->SetType(VAR_AREFERENCE);
        pV->SetAReference(pA);
        pVResult = pV;
        return pV;
    case FUNC_GET_ATTRIBUTE_VALUE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (!(pV->GetType() == VAR_AREFERENCE || pV->GetType() == VAR_OBJECT))
        {
            SetError(BAD_FA);
            break;
        }
        pA = pV->GetAClass();
        if (pA)
            pChar = pA->GetThisAttr();
        else
            pChar = "AClass ERROR n1";
        pV = SStack.Push();
        pV->Set(pChar);
        pVResult = pV;
        return pV;
    case FUNC_GET_ATTRIBUTE_NAME:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (!(pV->GetType() == VAR_AREFERENCE || pV->GetType() == VAR_OBJECT))
        {
            SetError(BAD_FA);
            break;
        }
        pA = pV->GetAClass();
        if (pA)
            pChar = pA->GetThisName();
        else
            pChar = "AClass ERROR n1";
        pV = SStack.Push();
        pV->Set(pChar);
        pVResult = pV;
        return pV;
    case FUNC_DUMP_ATTRIBUTES:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = pV->GetVarPointer();
        if (!(pV->GetType() == VAR_AREFERENCE || pV->GetType() == VAR_OBJECT))
        {
            SetError(BAD_FA);
            break;
        }
        pA = pV->GetAClass();
        if (pA == nullptr)
        {
            SetError("AClass ERROR n1");
            break;
        }
#ifndef _TOFF
        DumpAttributes(pA, 0);
#endif
        break;
    case FUNC_ARGB:
        pV4 = SStack.Pop();
        if (!pV4)
        {
            SetError(INVALID_FA);
            break;
        }
        pV3 = SStack.Pop();
        if (!pV3)
        {
            SetError(INVALID_FA);
            break;
        }
        pV2 = SStack.Pop();
        if (!pV2)
        {
            SetError(INVALID_FA);
            break;
        }
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }

    {
        int64_t alpha = 0, red = 0, green = 0, blue = 0;
        pV->Get(alpha);
        pV2->Get(red);
        pV3->Get(green);
        pV4->Get(blue);
        pV = SStack.Push();
        pV->SetInteger(storm::script::Numbers::wrap(alpha << 24 | red << 16 | green << 8 | blue));
        pVResult = pV;
        return pVResult;
    }
    case FUNC_DELETE_ENTITIES:
        core_internal.EraseEntities();
        break;
    case FUNC_CLEAR_EVENTS:
        core_internal.ClearEvents();
        break;
    case FUNC_CLEAR_POST_EVENTS:
        EventMsg.InvalidateAll();
        break;
    case FUNC_SAVEENGINESTATE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Convert(VAR_STRING);
        pV->Get(pChar);
        TempBool = core_internal.SaveState(pChar);
        if (GetIntFunctionReturnType(func_code) == TVOID)
            break;
        pV = SStack.Push(); // whether the state was saved, where the game declares it so
        pV->Set(static_cast<int32_t>(TempBool));
        pVResult = pV;
        return pV;
    case FUNC_LOADENGINESTATE:
        pV = SStack.Pop();
        if (!pV)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Convert(VAR_STRING);
        pV->Get(pChar);
        core_internal.InitiateStateLoading(pChar);
        break;
    case FUNC_GET_ARG: {
        pV = SStack.Pop();
        pV = pV ? pV->GetVarPointer() : nullptr;
        if (!pV || !pRun_fi)
        {
            SetError(INVALID_FA);
            break;
        }
        pV->Convert(VAR_INTEGER);
        pV->Get(TempLong1);
        const auto passed = pRun_fi->arguments + static_cast<uint32_t>(pRun_fi->varargs.size());
        if (TempLong1 < 0 || static_cast<uint32_t>(TempLong1) >= passed)
        {
            SetError("GetArg(%d): '%s' was passed %u arguments", TempLong1, pRun_fi->info->name.c_str(), passed);
            break;
        }
        const auto index = static_cast<uint32_t>(TempLong1);
        pV = index < pRun_fi->arguments ? SStack.Read(pRun_fi->stack_offset, index)
                                         : &pRun_fi->varargs[index - pRun_fi->arguments];
        pResult = SStack.Push();
        pResult->SetType(VAR_REFERENCE);
        pResult->SetReference(pV->GetVarPointer());
        pVResult = pResult;
        return pResult;
    }
    case FUNC_SET_CLASSTABLE: {
        // SetClasstable(object, table): object->Method calls the function table.Method names
        pV2 = SStack.Pop(); // table
        pV = SStack.Pop();  // object
        DATA *table = pV2 ? Deref(pV2) : nullptr;
        ATTRIBUTES *object = pV ? AttributesOf(pV) : nullptr;
        const VarInfo *global = nullptr;
        for (size_t n = 0; table && !global && n < VarTab.GetVarNum(); n++)
            if (const auto *vi = VarTab.GetVarX(n); vi && vi->value.get() == table && !table->IsArray())
                global = vi;
        if (!global || !object)
        {
            SetError("SetClasstable: the class table must be a global object");
            break;
        }
        object->SetAttribute("classtable", global->name);
        break;
    }
    case FUNC_GET_TYPE_NAME_BY_TYPE_ID: {
        pV = SStack.Pop();
        static constexpr const char *names[] = {"", "int", "string", "float", "aref", "object", "ref", "bool", "fref"};
        const int32_t id = pV ? IntValue(pV) : 0;
        pResult = SStack.Push();
        pResult->Set(std::string(id > 0 && id < static_cast<int32_t>(std::size(names)) ? names[id] : ""));
        pVResult = pResult;
        return pResult;
    }
    case FUNC_GET_ARG_COUNT:
        if (!pRun_fi)
        {
            SetError("GetArgCount outside a script function");
            break;
        }
        pResult = SStack.Push();
        pResult->Set(static_cast<int32_t>(pRun_fi->arguments + pRun_fi->varargs.size()));
        pVResult = pResult;
        return pResult;
    case FUNC_SORT:
        pV = SStack.Pop();
        if (!pV || pV->GetType() != VAR_AREFERENCE)
        {
            SetError(INVALID_FA);
            break;
        }
        pA = pV->GetAClass();

        storm::ScriptStateChanged(); // reorders the children
        pA->SortByName();

        break;
    }
    return nullptr;
}

void COMPILER::DumpAttributes(ATTRIBUTES *pA, int32_t level)
{
    char buffer[128];
    if (pA == nullptr)
        return;

    if (level >= 128)
        level = 127;
    if (level != 0)
        memset(buffer, ' ', level);
    buffer[level] = 0;

    for (uint32_t n = 0; n < pA->GetAttributesNum(); n++)
    {
        DTrace("%s%s = %s", buffer, pA->GetAttributeName(n), static_cast<const char*>(pA->GetAttribute(n)));
        DumpAttributes(pA->GetAttributeClass(pA->GetAttributeName(n)), level + 2);
    }
}

// assume first param - format string
// Fills pMs from the script arguments after the format string. A mismatch is a script error
// (SetError names the script file and line, the call stack goes to the stack log) and the
// message must not be delivered: MESSAGE refuses to read past what was set, so a receiver of a
// half-built message would throw (std::bad_variant_access) and end the session.
bool COMPILER::CreateMessage(MESSAGE *pMs, uint32_t s_off, uint32_t var_offset, bool s2s)
{
    // A message for scripts (Event, PostEvent) keeps the wide model's 64-bit ints and doubles; one for an entity has
    // its 32-bit values.
    const bool wide = s2s && storm::script::Numbers::wide();
    uintptr_t TempPtr;
    int32_t TempLong1;
    float TempFloat1;
    entid_t TempEid;
    ATTRIBUTES *pA;
    const char *Format_string;
    const char *pChar;

    if (pMs == nullptr)
        return false;

    auto *pV = SStack.Read(s_off, var_offset);
    if (!pV)
    {
        SetError(INVALID_FA);
        return false;
    }
    var_offset++;
    pV->Get(Format_string);
    if (Format_string == nullptr)
    {
        SetError("format string is null");
        return false;
    }
    pMs->Reset(Format_string);
    const auto invalid = [&](uint32_t index, const char *expected, DATA *argument) {
        SetError("message \"%s\": argument %u ('%c') must be %s, got %s; the message is not sent", Format_string,
                 index + 1, Format_string[index], expected,
                 argument == nullptr ? "an uninitialised reference" : Token.GetTypeName(argument->GetType()));
        CollectCallStack();
        return false;
    };
    // scan format string
    uint32_t n = 0;
    while (Format_string[n])
    {
        pV = SStack.Read(s_off, var_offset);
        var_offset++;
        if (!pV)
        {
            SetError("message \"%s\": argument %u ('%c') is missing; the message is not sent", Format_string, n + 1,
                     Format_string[n]);
            CollectCallStack();
            return false;
        }

        switch (Format_string[n])
        {
        case 'l':
            pV = pV->GetVarPointer();
            if (pV == nullptr || pV->GetType() != VAR_INTEGER)
                return invalid(n, "int", pV);
            if (wide)
            {
                int64_t value;
                pV->Get(value);
                pMs->SetScriptLong(value);
                break;
            }
            pV->Get(TempLong1);
            pMs->Set(TempLong1);
            break;
        case 'p':
            pV = pV->GetVarPointer();
            if (pV == nullptr || pV->GetType() != VAR_PTR)
                return invalid(n, "a pointer", pV);
            pV->GetPtr(TempPtr);
            pMs->Set(TempPtr);
            break;
        case 'f':
            pV = pV->GetVarPointer();
            if (pV == nullptr || (pV->GetType() != VAR_FLOAT && pV->GetType() != VAR_INTEGER))
                return invalid(n, "float or int", pV);
            if (pV->GetType() == VAR_INTEGER)
                pV->Convert(VAR_FLOAT);
            if (wide)
            {
                double value;
                pV->Get(value);
                pMs->SetScriptFloat(value);
                break;
            }
            pV->Get(TempFloat1);
            pMs->Set(TempFloat1);
            break;
        case 'i':
            pV = pV->GetVarPointer();
            if (pV == nullptr || !(pV->GetType() == VAR_OBJECT || pV->GetType() == VAR_AREFERENCE))
                return invalid(n, "an object", pV);
            pV->Get(TempEid);
            pMs->SetEntity(TempEid);
            break;
        case 'e':
            pV = pV->GetVarPointer();
            if (pV == nullptr)
                return invalid(n, "a variable", pV);
            pMs->Set(pV);
            break;
        case 's':
            if (pV->GetType() != VAR_STRING)
                return invalid(n, "string", pV);
            pV->Get(pChar);
            if (pChar != nullptr)
            {
                pMs->Set(pChar);
            }
            else
            {
                pMs->Set("");
            }
            break;
        case 'a':
            pV = pV->GetVarPointer();
            if (pV == nullptr || !(pV->GetType() == VAR_OBJECT || pV->GetType() == VAR_AREFERENCE))
                return invalid(n, "an object or aref", pV);
            pA = pV->GetAClass();
            pMs->Set(pA);
            break;
        }
        n++;
    }
    return true;
}
