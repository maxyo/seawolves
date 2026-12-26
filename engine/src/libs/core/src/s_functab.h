#pragma once
#include <optional>

#include "bytecode.hpp"
#include "s_import_func.h"
#include "s_vartab.h"
#include "string_compare.hpp"
#include <deque>
#include <unordered_map>
#include <vector>

#define INVALID_FUNC_CODE 0xffffffff
#define INVALID_FUNC_OFFSET 0xffffffff
#define INTERNAL_SEGMENT_ID 0xffffffff
#define IMPORTED_SEGMENT_ID 0xfffffffe

// when offset value of function is INVALID_FUNC_OFFSET, function segment
// isnt currently loaded and function call is impossible
// when segment_id is INTERNAL_SEGMENT_ID, this function is internal and offset
// means internal function number

struct LocalVarInfo
{
    LocalVarInfo() = default;

    bool IsArray()
    {
        return array || elements != 1; // 0: an array sized at run time
    }

    std::string name;
    size_t hash; // for faster comparison
    S_TOKEN_TYPE type;
    size_t elements;
    bool array{}; // declared with [], also "int a[1]"
    bool boolean{}; // declared bool (an int to the VM)
};

// value of a defaulted trailing parameter: NUMBER (int), FLOAT_NUMBER, STRING or, for a ref/aref
// parameter declared "= nullptr", VAR_REFERENCE (null reference)
struct DefaultArgument
{
    S_TOKEN_TYPE type;
    int64_t int_value{};
    double float_value{};
    std::string string_value;
};

struct FuncInfo
{
    FuncInfo();

    std::string name;

    std::vector<LocalVarInfo> local_vars;

    // compiler info
    uint32_t segment_id;
    uint32_t offset;
    uint32_t arguments;
    S_TOKEN_TYPE return_type;
    // what the VM runs, made at the first call; its segment's (nullptr again when that is unloaded)
    const storm::script::DecodedFunction *decoded{};

    // debug info
    std::string decl_file_name;
    uint32_t decl_line;

    // the function of an attached segment that scripts reach by this one's name (storm::script::Program::StandIn)
    uint32_t stand_in = INVALID_FUNC_CODE;

    // imported func info
    SIMPORTFUNC imported_func;
    uint32_t extern_arguments;
    // the native reads none of the declared arguments: the call drops them (IFUNCINFO::pOtherDeclaration)
    bool imported_drops_arguments{};

    // values of the last default_args.size() arguments, filled in when a call passes fewer
    std::vector<DefaultArgument> default_args;
    // declared with "..." after its named arguments: GetArg/GetArgCount read the extra ones
    bool varargs{};
    // declared "native": implemented by an engine library (segment_id becomes IMPORTED_SEGMENT_ID
    // when a library provides it)
    bool native{};
};

// The argument count a call with `called` arguments should have had, when the compiler must report it; nullopt for a
// matching call and for the functions whose count is not known here: imported ones, an unloaded segment's, a
// variable-count internal one (varArgs).
inline std::optional<uint32_t> CallArgumentsDeclared(const FuncInfo &fi, uint32_t called, bool varArgs)
{
    uint32_t declared = fi.arguments;
    if (fi.segment_id == IMPORTED_SEGMENT_ID)
        return std::nullopt;
    if (fi.offset == INVALID_FUNC_OFFSET && !fi.native) // a native no library provides keeps its declaration
    {
        // an unloaded segment's function has the segment id INVALID_SEGMENT_ID (the value of INTERNAL_SEGMENT_ID, whose
        // functions have their table index as offset); a segment's extern declaration has the segment's id
        if (fi.segment_id == INTERNAL_SEGMENT_ID)
            return std::nullopt;
        declared = fi.extern_arguments;
    }
    else if (fi.segment_id == INTERNAL_SEGMENT_ID && varArgs)
        return std::nullopt;
    // trailing parameters with a default may be left out; "..." takes any number more
    const auto defaults = static_cast<uint32_t>(fi.default_args.size());
    const uint32_t required = declared > defaults ? declared - defaults : 0;
    return called >= required && (fi.varargs || called <= declared) ? std::nullopt : std::optional<uint32_t>(declared);
}

// Per-call view of a function. A frame (copying FuncInfo with its two strings
// and local variable vector on every script call would be costly)
// only snapshots the scalar fields and points at the table entry, whose
// address is stable for the lifetime of the table (see FuncTable::funcs_).
struct FuncFrame
{
    void Enter(const FuncInfo &fi, const storm::script::DecodedFunction &code)
    {
        info = &fi;
        segment_id = fi.segment_id;
        arguments = fi.arguments;
        return_type = fi.return_type;
        decoded = &code;
        at = code.code.data();
    }

    const FuncInfo *info{};
    uint32_t segment_id{INVALID_SEGMENT_ID};
    uint32_t stack_offset{};
    uint32_t arguments{};
    S_TOKEN_TYPE return_type{TVOID};
    const storm::script::DecodedFunction *decoded{};
    const storm::script::Instruction *at{}; // the instruction being executed
    std::unique_ptr<std::vector<storm::script::Instruction>> stopping; // COMPILER::StopAtNextLine
    // arguments passed after the declared ones to a function declared with "..." (GetArg)
    std::vector<DATA> varargs;
};

class FuncTable
{
  public:
    FuncTable() = default;
    ~FuncTable();

    size_t FindFunc(std::string_view func_name) const;
    // add func to table, returns func index
    size_t AddFunc(const FuncInfo &fi);
    // get func by index, returns true if func is registered and loaded
    bool GetFunc(FuncInfo &fi, size_t func_index) const;
    // get func by index, returns true if func is registered
    bool GetFuncX(FuncInfo &fi, size_t func_index) const;
    // same validity rules as GetFunc, but without copying: returns the table entry
    // or nullptr. The pointer stays valid until Release(); the entry itself may be
    // updated when its segment is unloaded or reloaded.
    const FuncInfo *GetFuncPtr(size_t func_index) const;
    // the table entry whether loaded or not, nullptr for an invalid index (compiler checks)
    const FuncInfo *GetFuncInfo(size_t func_index) const;
    void SetDecoded(size_t func_index, const storm::script::DecodedFunction *decoded)
    {
        funcs_[func_index].decoded = decoded;
    }
    size_t FuncsNum() const
    {
        return funcs_.size();
    }
    // defaults of the trailing arguments and "..." from the declaration
    void SetFuncSignature(size_t func_index, std::vector<DefaultArgument> default_args, bool varargs);
    // the function calls of `func_index` reach from the segment `caller`: its stand-in, but for that one's own segment
    size_t Called(size_t func_index, uint32_t caller) const
    {
        const size_t stand_in = func_index < funcs_.size() ? funcs_[func_index].stand_in : INVALID_FUNC_CODE;
        return stand_in == INVALID_FUNC_CODE || funcs_[stand_in].segment_id == caller ? func_index : stand_in;
    }
    // calls of `func_index` reach `stand_in` until either's segment is gone
    void StandIn(size_t func_index, size_t stand_in)
    {
        funcs_[func_index].stand_in = static_cast<uint32_t>(stand_in);
    }
    // invalidate all segment's functions
    void InvalidateBySegmentID(uint32_t segment_id);

    // set func's compiler offset
    bool SetFuncOffset(const std::string &func_name, uint32_t offset);
    bool AddFuncVar(size_t func_index, const LocalVarInfo &lvi);
    // add arg to func (must precede all regular local vars in order not to break compiler logic)
    bool AddFuncArg(size_t func_index, const LocalVarInfo &lvi, bool is_extern = false);
    // get func's local var or arg index by name
    // the local variable code of the bytecode, INVALID_VAR_CODE when there is none
    uint32_t FindVar(size_t func_index, const std::string &var_name) const;
    // get local var or arg by index
    bool GetVar(LocalVarInfo &lvi, size_t func_index, size_t var_index) const;

    void Release(); // clear table

  private:
    // deque: entries never move when functions are added, so FuncFrame::info and
    // GetFuncPtr results survive runtime segment loading
    std::deque<FuncInfo> funcs_;
    storm::iStrHasher hasher_;
    std::unordered_map<std::string, size_t, ScriptNameHash, ScriptNameEqual> hash_table_;
};
