// The interpreter: script functions run here, from their decoded form (bytecode.hpp, core README "The interpreter").
#include "compiler.h"

#include "bytecode.hpp"
#include "core_impl.h"
#include "game_profile.hpp"
#include "logging.hpp"
#include "script_numbers.hpp"
#include "script_state.hpp"
#include "utf8.h"
#ifdef STORM_VM_VERIFY
#include "vm_verify.hpp"
#endif

#include <algorithm>
#include <cstring>
#include <stdexcept>

using storm::script::DecodedFunction;
using storm::script::Instruction;

namespace
{
constexpr int32_t kNoIndex = -1;

// The attribute an assignment writes, found before its right side runs: the right side may delete it, and the
// handle tells (an aref keeps one for the same reason).
struct LeftAttribute
{
    ATTRIBUTES *pointer = nullptr;
    ATTRIBUTES::Handle handle{};

    LeftAttribute &operator=(ATTRIBUTES *attribute)
    {
        pointer = attribute;
        handle = attribute ? attribute->GetHandle() : ATTRIBUTES::Handle{};
        return *this;
    }
    operator ATTRIBUTES *() const
    {
        return pointer;
    }
    ATTRIBUTES *operator->() const
    {
        return pointer;
    }
    ATTRIBUTES &operator*() const
    {
        return *pointer;
    }
    bool Deleted() const
    {
        return pointer != nullptr && !ATTRIBUTES::IsAlive(handle);
    }
};

// What the statement assigns to: a variable, its element, an element of that, or an attribute.
struct LeftOperand
{
    const Instruction *variable = nullptr; // the VARIABLE or LOCAL_VARIABLE that named it
    int32_t index = kNoIndex;
    LeftAttribute attribute;
    DATA *element = nullptr; // a[i][j]: the element itself

    void Set(const Instruction &at)
    {
        variable = &at;
        index = kNoIndex;
        attribute.pointer = nullptr;
        element = nullptr;
    }
};

storm::script::Arithmetic ArithmeticOf(uint8_t code)
{
    using storm::script::Arithmetic;
    switch (code)
    {
    case OP_PLUS:
    case OP_INCADD:
        return Arithmetic::Add;
    case OP_MINUS:
    case OP_DECADD:
        return Arithmetic::Subtract;
    case OP_MULTIPLY:
    case OP_MULTIPLYEQ:
        return Arithmetic::Multiply;
    default:
        return Arithmetic::Divide;
    }
}
} // namespace

// A register as an array index or size: a float or a text converts as in an assignment to an int; another type is
// a script error and the statement stops.
bool COMPILER::ReadIndex(DATA &value, int32_t &index)
{
    int64_t wide;
    if (!value.Convert(VAR_INTEGER) || !value.Get(wide))
    {
        SetError("array index or size is not a number");
        return false;
    }
    if (wide != static_cast<int32_t>(wide))
    {
        SetError("array index or size %lld is out of range", static_cast<long long>(wide));
        return false;
    }
    index = static_cast<int32_t>(wide);
    return true;
}

// The expression register as the integer a conditional jump tests (only for zero). A register that does not convert
// is an error and false: the jump must not follow whatever an earlier condition left.
inline bool COMPILER::Condition()
{
    if (ExpressionResult.Data_type == VAR_INTEGER && !ExpressionResult.bArray)
        return ExpressionResult.lValue != 0;
    if (ExpressionResult.Data_type == VAR_FLOAT && !ExpressionResult.bArray)
        return storm::script::Numbers::truth(ExpressionResult.fValue);
    int64_t wide;
    if (ExpressionResult.Convert(VAR_INTEGER) && ExpressionResult.Get(wide))
        return wide != 0;
    SetError("condition is not a number");
    return false;
}

// The global variable or register an operand names; nullptr, reported, for a global whose segment is unloaded.
inline DATA *COMPILER::Operand(uint8_t kind, uint32_t value)
{
    switch (kind)
    {
    case STACK_TOP:
        return SStack.Read();
    case AX:
        return &rAX;
    case BX:
        return &rBX;
    case EX:
        return &ExpressionResult;
    default: // VARIABLE
        DATA *const variable = VarTab.Value(value);
        if (!variable)
            SetError("Global variable not found");
        return variable;
    }
}

// The function a call or an event names, decoded at its first call; nullptr when it cannot run, reported.
const DecodedFunction *COMPILER::DecodedCode(uint32_t function_code, const FuncInfo &function)
{
    if (function.decoded)
        return function.decoded;
    if (function.segment_id == INTERNAL_SEGMENT_ID)
    {
        SetError("Function (%s) is internal", function.name.c_str());
        return nullptr;
    }
    if (function.segment_id == IMPORTED_SEGMENT_ID)
    {
        SetError("Function (%s) is imported", function.name.c_str());
        return nullptr;
    }
    const uint32_t segment_index = GetSegmentIndex(function.segment_id);
    if (segment_index == INVALID_SEGMENT_INDEX)
    {
        SetError("Function (%s) segment not loaded", function.name.c_str());
        return nullptr;
    }
    SEGMENT_DESC &segment = SegmentTable[segment_index];
    if (function.offset >= segment.code.size())
    {
        SetError("Segment (%s) not loaded", segment.name.c_str());
        return nullptr;
    }
    segment.decoded.push_back(storm::script::Decode(segment.code, function.offset, function, VarTab.GetVarNum(),
                                                    checkAttributeFunction(), true));
    FuncTab.SetDecoded(function_code, segment.decoded.back().get());
    return function.decoded;
}

// The same without joined instructions, for a caller with a stray else (DecodedFunction::strayElse).
const DecodedFunction &COMPILER::SeparateCode(const FuncInfo &function)
{
    std::unique_ptr<DecodedFunction> &separate = function.decoded->separate;
    if (!separate)
        separate = storm::script::Decode(SegmentTable[GetSegmentIndex(function.segment_id)].code, function.offset,
                                         function, VarTab.GetVarNum(), checkAttributeFunction(), false);
    return *separate;
}

#ifdef STORM_VM_VERIFY
void COMPILER::VerifyDecoded(const FuncInfo &function)
{
    storm::vm_verify::Count(storm::vm_verify::Check::DecodedFunction);
    const auto &segment = SegmentTable[GetSegmentIndex(function.segment_id)].code;
    const auto now =
        storm::script::Decode(segment, function.offset, function, VarTab.GetVarNum(), checkAttributeFunction(), true);
    if (now->code.size() != function.decoded->code.size() || now->locals.size() != function.decoded->locals.size() ||
        std::memcmp(now->code.data(), function.decoded->code.data(), now->code.size() * sizeof(Instruction)) != 0)
        storm::vm_verify::Mismatch("function %s differs from its bytecode", function.name.c_str());
}
#endif

// The program is exiting: a call's frames end at the next source line as an aborted call's do. Returning alone would
// leave a frame's variables on the stack, under the events the engine raises in what is left of the frame. The flag is
// set by what a script calls, so it is looked at where a frame starts and after a call: the frame goes on in a copy of
// its code that stops at every line.
const Instruction *COMPILER::StopAtNextLine(FuncFrame &frame, const Instruction *next)
{
    const std::vector<Instruction> &code = frame.decoded->code;
    if (!frame.stopping)
    {
        frame.stopping = std::make_unique<std::vector<Instruction>>(code);
        for (Instruction &at : *frame.stopping)
            if (at.statement)
                at.code = storm::script::kStop;
        return frame.stopping->data() + (next - code.data());
    }
    return next;
}

bool COMPILER::BC_CallFunction(uint32_t func_code, uint32_t arguments, DATA *&pVResult)
{
    CompilerStage = CS_RUNTIME;

    func_code = static_cast<uint32_t>(FuncTab.Called(func_code, RunningSegmentID));
    const FuncInfo *const call_pfi = FuncTab.GetFuncPtr(func_code);
    if (call_pfi == nullptr)
    {
        SetError("Invalid function call");
        return false;
    }
    // no deep copy: the table entry address is stable (see FuncTable::funcs_)
    const FuncInfo &call_fi = *call_pfi;
    const uint32_t call_segment_id = call_fi.segment_id;
    const S_TOKEN_TYPE call_return_type = call_fi.return_type;

    const uint32_t check_sp = SStack.GetDataNum() - arguments;
    const CallStack::Entry entry(
        callStack_, {call_fi.decl_file_name.c_str(), call_fi.decl_line, call_fi.name.c_str(), check_sp, arguments});

    if (call_segment_id == INTERNAL_SEGMENT_ID)
    {
        BC_CallIntFunction(func_code, pVResult, arguments);
    }
    else if (call_segment_id == IMPORTED_SEGMENT_ID)
    {
        // a native reads its arguments after it pushes its result into the same stack slot (the
        // value's type is reset by then): give numbers and text the declared parameter types now
        // (CL passes ints to float parameters, e.g. Degree2Radian(14))
        for (uint32_t n = 0; n < arguments && n < call_fi.local_vars.size(); n++)
        {
            const S_TOKEN_TYPE declared = call_fi.local_vars[n].type;
            DATA *argument = SStack.Read(check_sp, n);
            const S_TOKEN_TYPE type = argument->GetType();
            auto scalar = [](S_TOKEN_TYPE t) { return t == VAR_INTEGER || t == VAR_FLOAT || t == VAR_STRING; };
            if (type != declared && scalar(type) && scalar(declared) && !argument->IsArray())
                argument->Convert(declared);
        }
        if (call_fi.imported_drops_arguments)
            for (uint32_t n = 0; n < arguments; n++)
                SStack.Pop();
        pVResult = nullptr;
        if (call_fi.imported_func(&SStack) == IFUNCRESULT_OK && call_return_type != TVOID)
            pVResult = SStack.Read();
    }
    else
    {
        BC_Execute(func_code, pVResult, arguments);
    }

    if (abort_execution_)
    {
        // A native function aborted the running scripts (AbortExecution): no stack check, the caller's frame
        // returns too and the outermost one drops what the aborted frames left.
        return false;
    }

    if (check_sp != SStack.GetDataNum() - (pVResult ? 1 : 0))
    {
        if (call_segment_id != INTERNAL_SEGMENT_ID && call_segment_id != IMPORTED_SEGMENT_ID &&
            arguments != call_fi.arguments)
            SetError("function '%s' stack error: declared with %u arguments, called with %u", call_fi.name.c_str(),
                     call_fi.arguments, arguments);
        else
            SetError("function '%s' stack error", call_fi.name.c_str());
        SStack.DropStrayValues(check_sp, pVResult);
    }
    if (pVResult == nullptr && call_return_type != TVOID)
    {
        // A function that failed (a built-in that refused its arguments, a script function a runtime error ended) has
        // reported it and left nothing: the call still leaves its type's zero (an int for a built-in typed by its
        // argument), as the code after it takes a value, which would be one of the caller's own or none at all.
        pVResult = SStack.Push();
        switch (call_return_type)
        {
        case VAR_FLOAT:
            pVResult->Set(0.0f);
            break;
        case VAR_STRING:
            pVResult->Set(std::string());
            break;
        case VAR_PTR:
            pVResult->SetPtr(0);
            break;
        case VAR_OBJECT:
        case VAR_REFERENCE:
        case VAR_AREFERENCE:
            pVResult->SetType(call_return_type);
            break;
        default:
            pVResult->Set(int32_t{0});
            break;
        }
    }

    return true;
}

// An argument of a call against its declared type; false, reported, when it cannot be one.
bool COMPILER::ArgumentAsDeclared(const FuncInfo &function, uint32_t n, DATA *pV)
{
    const LocalVarInfo &declared = function.local_vars[n];
    if (ConvertsToDeclared(declared.type))
    {
        if (ToDeclaredType(*pV, declared.type, declared.boolean))
            return true;
        SetError("argument %u of %s(): %s cannot be its declared %s", n + 1, function.name.c_str(),
                 Token.GetTypeName(pV->GetType()), declared.boolean ? "bool" : Token.GetTypeName(declared.type));
        return false;
    }
    if (pV->GetType() == declared.type)
        return true;
    if (pV->GetType() == VAR_REFERENCE && pV->pReference == nullptr &&
        (declared.type == VAR_AREFERENCE || declared.type == VAR_FREF))
        return true; // nullptr for an aref or fref parameter
    if (!pV->GetVarPointer())
    {
        SetError("uninitialized function argument");
        return false;
    }
    return true; // another type: the narrow model keeps the value's
}

bool COMPILER::BC_Execute(uint32_t function_code, DATA *&pVReturnResult, uint32_t passed_args)
{
    // This invocation's scalar snapshot of the function, including its own stack offset.
    FuncFrame frame;
    // The caller's position (none for the engine's call) is current again once this frame ends: an error raised then
    // names the caller's statement, not this frame's last line.
    // AbortExecution unwinds every frame (CALL_FUNCTION returns false); the outermost one drops the stack values
    // the aborted frames left and clears the request.
    struct Running
    {
        COMPILER &compiler;
        const FuncFrame &frame;
        FuncFrame *const caller = compiler.pRun_fi;
        const uint32_t segment = compiler.RunningSegmentID;
        const bool keeps_register = compiler.keepsRegister_;
        Running(COMPILER &c, const FuncFrame &f) : compiler(c), frame(f)
        {
            if (compiler.execute_depth_++ != 0)
                return;
            storm::ScriptRunning(true);
            // A call from the engine (the outermost BC_Execute) may execute kScriptCallLimit instructions.
            compiler.scriptCallInstructions_ = 0;
        }
        ~Running()
        {
            compiler.pRun_fi = caller;
            compiler.RunningSegmentID = segment;
            compiler.keepsRegister_ = keeps_register;
            if (--compiler.execute_depth_ != 0)
                return;
            storm::ScriptRunning(false);
            if (compiler.abort_execution_)
            {
                compiler.abort_execution_ = false;
                compiler.SStack.InvalidateFrom(frame.stack_offset);
            }
        }
    } running(*this, frame);

    CompilerStage = CS_RUNTIME;
    pVReturnResult = nullptr;
    if (!scriptsStopped_.empty() || abort_execution_)
        return false; // also a call made while an aborted script call returns (an event its native raised)

    const FuncInfo *const function = FuncTab.GetFuncPtr(function_code);
    if (function == nullptr)
    {
        SetError("Invalid function: %s", "");
        return false;
    }
    const DecodedFunction *decoded = DecodedCode(function_code, *function);
    if (decoded == nullptr)
        return false;
    keepsRegister_ |= decoded->strayElse;
    if (keepsRegister_ && !decoded->strayElse) [[unlikely]]
        decoded = &SeparateCode(*function);
#ifdef STORM_VM_VERIFY
    VerifyDecoded(*function);
#endif
    frame.Enter(*function, *decoded);

    RunningSegmentID = frame.segment_id;
    if (passed_args != kArgsAsDeclared && passed_args != frame.arguments &&
        !BindPassedArguments(*function, frame, passed_args))
        return false;
    frame.stack_offset = SStack.GetDataNum() - frame.arguments; // set stack offset
    for (uint32_t n = 0; n < frame.arguments; n++)
        if (function->local_vars[n].type != VAR_REFERENCE &&
            !ArgumentAsDeclared(*function, n, SStack.Read(frame.stack_offset, n)))
            return false;
    for (const DecodedFunction::Local &local : decoded->locals)
    {
        DATA *const variable = SStack.Push();
        if (local.sized)
        {
            variable->SetType(local.type);
            variable->SetArraySize(local.elements);
        }
        else
            variable->SetType(local.type, local.elements);
    }
    pRun_fi = &frame; // set pointer to 'this' function info

    // The instruction executed next, and where the run of instructions without a taken jump that it ends began: such
    // runs are counted when they end (scriptCallInstructions_).
    const Instruction *next = decoded->code.data();
    const Instruction *run = next;
    const auto countRun = [&](const Instruction &last) { scriptCallInstructions_ += &last + 1 - run; };
    const auto jump = [&](const Instruction &at) {
        countRun(at);
        run = next = &at + at.distance;
        // an endless loop jumps back at every turn, or calls
        return at.distance > 0 || scriptCallInstructions_ <= scriptCallLimit_;
    };
    if (scriptCallInstructions_ > scriptCallLimit_)
    {
        StopScripts();
        return false;
    }
    if (core_internal.Exit_flag) [[unlikely]]
        run = next = StopAtNextLine(frame, next);

    // After an expression that reported an error the stack may be short: a local variable then lies above its top,
    // where the next push goes.
    const auto local = [&](uint32_t slot) { return SStack.Read(frame.stack_offset, slot); };
    const auto operand = [&](uint8_t kind, uint32_t value) {
        return kind == LOCAL_VARIABLE ? local(value) : Operand(kind, value);
    };
    // The same for a joined instruction, which reads it before the pushes it does without; nullptr: the plain way.
    const auto operandInPlace = [&](uint8_t kind, uint32_t value) {
        return kind == LOCAL_VARIABLE ? SStack.Inside(frame.stack_offset + value) : Operand(kind, value);
    };
    LeftOperand left;
    // The variable the statement assigns to (not its element or attribute); nullptr, reported.
    const auto leftVariable = [&]() -> DATA * {
        if (left.variable == nullptr)
        {
            SetError("no Lvalue");
            return nullptr;
        }
        return operand(left.variable->operand, left.variable->value);
    };
    // The same, or its element; nullptr, reported.
    const auto leftValue = [&]() -> DATA * {
        DATA *const variable = leftVariable();
        if (variable == nullptr || left.index == kNoIndex)
            return variable;
        DATA *const element = variable->GetArrayElement(left.index);
        if (element == nullptr)
            SetError("invalid array index");
        return element;
    };
    // left.attribute is the attribute the next name of the path is looked up in; false, reported.
    const auto leftAttributes = [&] {
        if (left.attribute == nullptr)
        {
            DATA *const variable = leftVariable();
            if (variable == nullptr)
                return false;
            left.attribute = left.index == kNoIndex ? variable->GetAClass() : variable->GetAClass(left.index);
        }
        if (left.attribute == nullptr)
        {
            SetError("AClass ERROR n1");
            return false;
        }
        return true;
    };
    // Calls a function; false when this frame ends too.
    const auto call = [&](uint32_t function_called, uint32_t arguments, DATA *&result) {
        result = nullptr;
        if (!BC_CallFunction(function_called, arguments, result))
            return false;
        if (core_internal.Exit_flag) [[unlikely]]
            next = run = StopAtNextLine(frame, next);
        return true;
    };

    // An assignment that has no use for the register itself still leaves its value there, for a stray else.
    const auto keepInRegister = [&](DATA &value) {
        if (!keepsRegister_)
            return;
        ExpressionResult.ClearType();
        ExpressionResult.Copy(&value);
    };
    // The assignment of the value on the stack's top (`hold`: obj.attr := value); false when the frame ends.
    const auto assign = [&](DATA *pVSrc, bool hold) {
        if (left.element)
        {
            // a[i][j] = value
            if (pVSrc->GetType() == VAR_REFERENCE && left.element->GetType() == VAR_REFERENCE)
                left.element->SetReference(pVSrc->GetReference());
            else
                AssignValue(left.element->GetVarPointer(), pVSrc);
            return true;
        }
        DATA *pVDst = leftVariable();
        if (!pVDst)
            return false;
        if (left.attribute.Deleted())
        {
            SetError("the attribute assigned to was deleted while its value was computed");
            return false;
        }
        if (left.attribute != nullptr)
        {
            if (hold)
            {
                keepInRegister(*pVSrc);
                if (!HoldInAttribute(*left.attribute, pVSrc))
                    return false;
            }
            // an object (a variable, a reference to one or a literal) assigned to an attribute
            // replaces the attribute's value and children with a copy of the object's tree
            else if (DATA *object = Deref(pVSrc); object && object->GetType() == VAR_OBJECT && !object->IsArray())
            {
                keepInRegister(*pVSrc);
                if (!object->GetAClass())
                {
                    SetError("object without attributes assigned to an attribute");
                    return false;
                }
                *left.attribute = object->GetAClass()->Copy();
            }
            else
            {
                if (!WriteAttribute(*left.attribute, pVSrc))
                    return true;
            }

            if (left.index != kNoIndex)
            {
                // the element of an object array, directly or through a reference to it
                pVDst = pVDst->GetVarPointer();
                if (pVDst)
                    pVDst = pVDst->GetArrayElement(left.index);
            }
            if (!pVDst)
                return false;

            AttributeChanged(pVDst, left.attribute);
            return true;
        }

        if (pVSrc->GetType() == VAR_REFERENCE && left.index != kNoIndex)
        {
            // refs[i] = reference: an element of an array of references (directly or through
            // a reference to it) refers to the value
            DATA *container = pVDst->IsArray() ? pVDst : pVDst->GetVarPointer();
            DATA *element = container && container->IsArray() ? container->GetArrayElement(left.index) : nullptr;
            if (element && element->GetType() == VAR_REFERENCE)
            {
                element->SetReference(pVSrc->GetReference());
                return true;
            }
        }
        if (pVSrc->GetType() == VAR_REFERENCE && pVDst->GetType() == VAR_REFERENCE && pVSrc->IsArray() &&
            pVDst->IsArray() && left.index == kNoIndex)
        {
            // refs = otherRefs: an element bound to something takes the value of what the other's element
            // refers to, so the two arrays' rows stay apart (Caribbean Legend refills its next day's weather
            // rows after copying them to today's); an element bound to nothing is bound to it
            ResizeArray(*pVDst, pVSrc->GetArraySize());
            for (uint32_t i = 0; i < pVSrc->GetArraySize(); ++i)
            {
                DATA *element = pVDst->GetArrayElement(i);
                DATA *other = pVSrc->GetArrayElement(i);
                if (element->GetReference() == nullptr)
                    element->SetReference(other->GetReference());
                else if (other->GetVarPointer() == nullptr)
                {
                    SetError("[%u] = a reference bound to nothing", i);
                    return false;
                }
                else if (!AssignValue(element->GetVarPointer(), other))
                    return false;
            }
            return true;
        }
        if (pVSrc->GetType() == VAR_REFERENCE && pVDst->GetType() == VAR_REFERENCE)
        {
            pVDst->SetReference(pVSrc->GetReference());
            return true;
        }
        if (pVSrc->GetType() == VAR_AREFERENCE && pVDst->GetType() == VAR_REFERENCE && !pVDst->IsArray() &&
            pVDst->GetReference() == nullptr && left.index == kNoIndex)
        {
            // ref r = attribute reference, r bound to nothing: r refers to the attribute, as a ref argument given
            // one does (a ref bound to a variable, such as an aref out-parameter, is written through below)
            ATTRIBUTES *attribute = pVSrc->AttributesClass;
            pVDst->ClearType();
            pVDst->SetType(VAR_AREFERENCE);
            pVDst->SetAReference(attribute);
            return true;
        }

        pVDst = pVDst->GetVarPointer();
        if (!pVDst)
        {
            SetError("no DST");
            return false;
        }

        if (left.index != kNoIndex)
            pVDst = pVDst->GetArrayElement(left.index);
        if (!pVDst)
            return false;

        DATA *pVTTSrc;
        DATA *pVTTDst;
        pVTTDst = pVDst->GetVarPointer();
        if (!pVTTDst)
        {
            SetError("assignment through a reference bound to nothing");
            return false;
        }
        if (pVSrc->GetType() == VAR_REFERENCE && pVSrc->IsNull())
        {
            // nullptr, a reference to nothing: an aref or fref holds it as empty, no other variable can
            const S_TOKEN_TYPE type = pVTTDst->GetType();
            if (type != VAR_AREFERENCE && type != VAR_FREF)
            {
                SetError("nullptr assigned to a %s variable", Token.GetTypeName(type));
                return false;
            }
            pVTTDst->ClearType();
            pVTTDst->SetType(type);
            return true;
        }
        pVTTSrc = pVSrc->GetVarPointer();

        // Caribbean Legend: aref = number or text writes the attribute the aref names, as obj.attr = value does
        // (`:=` makes it hold the value); the narrow model refuses the conversion
        if (storm::script::Numbers::wide() && pVTTDst->GetType() == VAR_AREFERENCE && !pVTTDst->IsArray() &&
            !pVTTSrc->IsArray() &&
            (pVTTSrc->GetType() == VAR_INTEGER || pVTTSrc->GetType() == VAR_FLOAT || pVTTSrc->GetType() == VAR_STRING))
        {
            ATTRIBUTES *attribute = pVTTDst->AttributesClass ? pVTTDst->AReferenceTarget() : nullptr;
            if (attribute == nullptr)
            {
                SetError("a value assigned to an aref that names no attribute");
                return false;
            }
            if (hold)
            {
                if (!HoldInAttribute(*attribute, pVTTSrc))
                    return false;
            }
            else if (!WriteAttribute(*attribute, pVTTSrc))
                return false;
            AttributeChanged(pVTTDst, attribute);
            return true;
        }

        // aref = object: the aref names the object's root attribute (DATA::Copy), the object is not converted
        if (pVTTSrc->GetType() != pVTTDst->GetType() && !(pVTTDst->GetType() == VAR_AREFERENCE && !pVTTDst->IsArray() &&
                                                          pVTTSrc->GetType() == VAR_OBJECT && !pVTTSrc->IsArray()))
        {
            if (!ConvertedValue(ExpressionResult, pVSrc, pVTTDst->GetType()))
                return true;                          // the conversion reported why
            pVSrc = ExpressionResult.GetVarPointer(); // converted source
        }

        pVDst->Copy(pVSrc);
        return true;
    };

    // The value an instruction names goes to the stack's top.
    const auto write = [&](DATA *top, const Instruction &at, uint8_t kind, uint32_t value) {
        switch (kind)
        {
        case NUMBER:
            top->SetInteger(at.integer);
            return;
        case FLOAT_NUMBER:
            top->SetFloat(at.number);
            return;
        case STRING:
            top->SetText(std::string_view(at.text, value));
            return;
        default:
            DATA *const from = operand(kind, value);
            if (!from)
                return;
            if (from->IsReference() && !from->IsArray() && (kind == VARIABLE || kind == LOCAL_VARIABLE))
            {
                top->SetType(VAR_REFERENCE);
                top->SetReference(from->GetReference());
                return;
            }
            top->Copy(from);
        }
    };
    // The value of the attribute rAP names.
    const auto writeAttribute = [&](DATA *top) {
        if (!rAP)
        {
            SetError("no rAP data");
            top->Set("error");
        }
        else if (DATA *target = rAP->GetReference())
        {
            // an attribute that holds a script reference reads as that reference
            top->ClearType();
            top->SetType(VAR_REFERENCE);
            top->SetReference(target);
        }
        else if (auto *held = static_cast<DATA *>(rAP->GetHeld()))
        {
            // an attribute that holds a value (`:=`) reads as that value
            top->ClearType();
            top->Copy(held);
        }
        else
            top->SetText(rAP->HasValue() ? std::string_view(rAP->GetValue()) : std::string_view());
    };
    // &variable; false when the frame ends.
    const auto writeReference = [&](DATA *top, const Instruction &at) {
        top->SetType(VAR_REFERENCE);
        DATA *const variable = operand(at.operand, at.value);
        if (!variable)
            return false;
        top->SetReference(variable->GetVarPointer());
        return true;
    };
    // variable[BX]; false when the frame ends.
    const auto writeElement = [&](DATA *top, const Instruction &at) {
        int32_t index;
        if (!ReadIndex(rBX, index))
            return false;
        DATA *from = operand(at.operand, at.value);
        if (!from)
            return true;
        if (at.operand != VARIABLE && at.operand != LOCAL_VARIABLE)
        {
            top->Copy(from);
            return true;
        }
        if (PushAttributeChild(top, from, index))
            return true;
        if (from->IsReference() && !from->IsArray()) // an array of references indexes as any array
        {
            from = from->GetVarPointer();
            from = from ? from->GetArrayElement(index) : nullptr;
            if (!from)
            {
                SetError("invalid ref");
                return true;
            }
            top->SetType(VAR_REFERENCE);
            top->SetReference(from);
            return true;
        }
        from = from->GetArrayElement(index);
        if (!from)
        {
            SetError("invalid array index");
            return true;
        }
        top->Copy(from);
        return true;
    };
    // rAP = the attributes of a variable or (`indexed`) of its element BX; false when the frame ends.
    const auto attributesOf = [&](const Instruction &at, bool indexed, bool quiet = false) {
        int32_t index = 0;
        if (indexed && !ReadIndex(rBX, index))
            return false;
        DATA *variable = operand(at.operand, at.value);
        if (!variable)
            return false;
        if (indexed)
        {
            variable = variable->GetVarPointer(); // r[i].name: r may be a reference to the array
            variable = variable ? variable->GetArrayElement(index) : nullptr;
            if (!variable)
            {
                SetError("invalid array index");
                return false;
            }
        }
        if (DATA *aref = variable->GetVarPointer(); quiet && aref != nullptr && aref->GetType() == VAR_AREFERENCE &&
                                                    (aref->AttributesClass == nullptr || aref->AReferenceDangling()))
            rAP = nullptr;
        else
            rAP = variable->GetAClass();
        return true;
    };
    // The attribute rAP names, null too.
    const auto pushAttributeReference = [&] {
        DATA *const top = SStack.Push();
        top->SetType(VAR_AREFERENCE);
        top->SetAReference(rAP);
    };
    // a.b$type(x): the attribute reference on the stack, under x, becomes the attribute's value, or x when the
    // attribute is missing, as `target`; false when the frame ends.
    const auto attributeOrDefault = [&](S_TOKEN_TYPE target) {
        DATA *const fallback = SStack.Pop();
        DATA *const top = SStack.Read();
        ATTRIBUTES *const attribute = top->AttributesClass; // the one PUSH_AP took
        if (attribute == nullptr)
        {
            top->ClearType();
            top->Copy(fallback);
        }
        if (target == VAR_REFERENCE) // a.b$ref(x): the attribute reference itself
            return true;
        if (attribute != nullptr)
        {
            auto *const held = static_cast<DATA *>(attribute->GetHeld());
            top->ClearType();
            if (held != nullptr && held->GetType() != VAR_REFERENCE)
                top->Copy(held); // converts to the type itself, without a text between
            else
                top->Set(to_string(attribute->GetThisAttr()));
        }
        return CastValue(top, target);
    };
    // The right operand of a binary operation. One the joined instruction names, or left on the stack for it, is read
    // where a push puts it: through AX, as the row did, unless a copy of it reports nothing.
    const auto rightOperand = [&](const Instruction &at, const auto &push) -> DATA * {
        if (at.operand2 == AX)
            return &rAX;
        if (at.operand2 != STACK_POP)
            push(SStack.Push(), at, at.operand2, at.value2);
        DATA *const popped = SStack.Pop();
        if (popped->Plain().type != UNKNOWN)
            return popped;
        rAX.ClearType();
        rAX.Copy(popped);
        return &rAX;
    };
    // Only Caribbean Legend's scripts compare objects; the older games' run with the refusal they were written against.
    const bool comparesObjects = storm::script::Numbers::wide();
    // A comparison's operand: a copy of an object would not be the object it is compared with.
    const auto writeCompared = [&](DATA *top, const Instruction &at, uint8_t kind, uint32_t value) {
        DATA *const variable =
            comparesObjects && (kind == VARIABLE || kind == LOCAL_VARIABLE) ? operandInPlace(kind, value) : nullptr;
        if (variable && variable->GetType() == VAR_OBJECT && !variable->IsArray())
        {
            top->SetType(VAR_REFERENCE);
            top->SetReference(variable);
            return;
        }
        write(top, at, kind, value);
    };
    const auto compare = [&](DATA &left, DATA *right, S_TOKEN_TYPE comparison) {
        if (comparesObjects && (comparison == OP_BOOL_EQUAL || comparison == OP_NOT_EQUAL))
            if (const std::optional<bool> same = right ? DATA::SameObject(left, *right) : std::nullopt)
            {
                // an expression pushed the object itself, not a reference: the stack holds a copy, which is no other
                // object
                if (left.GetType() == VAR_OBJECT || right->GetType() == VAR_OBJECT)
                    SetError("an object's copy is compared: compare a ref to the object");
                left.ClearType();
                left.Set(static_cast<int32_t>(*same == (comparison == OP_BOOL_EQUAL)));
                return;
            }
        left.RefConvert();
        left.CompareAndSetResult(right, comparison);
    };
    // The number or text a joined instruction's operand is, read where it lies.
    const auto plain = [&](const Instruction &at, uint8_t kind, uint32_t value) {
        using storm::script::Value;
        switch (kind)
        {
        case NUMBER:
            return Value::Integer(at.integer);
        case FLOAT_NUMBER:
            return Value::Number(at.number);
        case STRING:
            return Value::Text(std::string_view(at.text, value));
        case LOCAL_VARIABLE: {
            const DATA *const variable = SStack.Inside(frame.stack_offset + value);
            return variable ? variable->Plain() : Value{};
        }
        case VARIABLE: {
            const DATA *const variable = VarTab.Value(value);
            return variable ? variable->Plain() : Value{};
        }
        default:
            return Value{};
        }
    };
    // The place the n-th next push would take, when a joined instruction can do without the push: a referenced value
    // leaves no number there.
    const auto unpushed = [&](uint32_t n) -> DATA * {
        DATA *const place = SStack.Above(n);
        return place && place->OwnsNothing() ? place : nullptr;
    };
    const auto leaveNumber = [](DATA *place, const storm::script::Value &value) {
        if (!value.referenced)
            place->LeaveNumber(value);
    };
    // top OP right, for numbers and texts; false: nothing done, the plain way is needed. `calculate`: the operation on
    // two values.
    const auto operate = [&](const Instruction &at, auto &&calculate) {
        using storm::script::Value;
        if (at.operand != STACK_TOP || at.operand2 == AX)
            return false;
        const bool pop = at.operand2 == STACK_POP;
        if (SStack.GetDataNum() < (pop ? 2u : 1u))
            return false;
        DATA *const place = pop ? nullptr : unpushed(0);
        if (!pop && !place)
            return false;
        const Value right = pop ? SStack.Read()->Plain() : plain(at, at.operand2, at.value2);
        DATA *const top = pop ? SStack.Read() - 1 : SStack.Read();
        const Value left = top->Plain();
        Value result;
        if (!left.IsNumber() || !right.IsNumber() || !calculate(left, right, result))
            return false;
#ifdef STORM_VM_VERIFY
        VerifyOperation(at.code, left, right, result);
#endif
        if (pop)
            SStack.Pop();
        else
            leaveNumber(place, right);
        top->BecomeResult(left, result);
        return true;
    };
    // variable = value without the general assignment; false: nothing done.
    const auto store = [&](DATA &variable, const storm::script::Value &value) {
        if (!variable.Assign(value))
            return false;
#ifdef STORM_VM_VERIFY
        VerifyAssignment(*variable.GetVarPointer(), value);
#endif
        return true;
    };
    // The conditional jump after a joined condition; false when the program stops.
    const auto branch = [&](bool truth) {
        // the jump may lead to another one that tests the same register (`else if`, `else`)
        if (ExpressionResult.Data_type == VAR_INTEGER && !ExpressionResult.bArray)
            ExpressionResult.lValue = truth;
        else
            ExpressionResult.SetFresh(truth);
        const Instruction &conditional = *next++;
        if (truth != (conditional.code == JUMP_NZ) || jump(conditional))
            return true;
        frame.at = &conditional;
        StopScripts();
        return false;
    };
    // The frame ends with the value in the expression register.
    const auto returnValue = [&](const Instruction &at) {
        if (frame.return_type == TVOID)
        {
            SetError("void function return value");
            return false;
        }
        countRun(at);
        SStack.InvalidateFrom(frame.stack_offset);

        DATA *const result = SStack.Push();
        result->Copy(&ExpressionResult);
        pVReturnResult = result;
        const S_TOKEN_TYPE type = result->GetType();
        if (frame.return_type == type)
            return true;
        if (frame.return_type == VAR_INTEGER && type == VAR_PTR)
        {
            result->Convert(VAR_INTEGER);
            return true;
        }
        if (ConvertsToDeclared(frame.return_type))
            return ToDeclaredType(*result, frame.return_type, false);
        // a number converts to the declared number type, as in C: a float parameter keeps the int an argument gave it
        if ((frame.return_type == VAR_INTEGER || frame.return_type == VAR_FLOAT) &&
            (type == VAR_INTEGER || type == VAR_FLOAT))
        {
            result->Convert(frame.return_type);
            return true;
        }
        // nullptr from a function returning an aref or fref: its empty value
        if (type == VAR_REFERENCE && result->IsNull() &&
            (frame.return_type == VAR_AREFERENCE || frame.return_type == VAR_FREF))
        {
            result->ClearType();
            result->SetType(frame.return_type);
            return true;
        }
        SetError("%s function return %s value", Token.GetTypeName(frame.return_type), Token.GetTypeName(type));
        return false;
    };

    entid_t eid;
    int32_t lvalue;
    uint32_t func_code;
    int32_t index;
    DATA *pV;
    DATA *pVV;
    DATA *pVResult;
    DATA *pVDst;
    DATA *pVSrc;
    std::string accessName;

    for (;;)
    {
        const Instruction &at = *next++;
        frame.at = &at;
        switch (at.code)
        {
        case STACK_COMPARE:
            pV = SStack.Read();
            ExpressionResult.CompareAndSetResult(pV, OP_BOOL_EQUAL);
            break;
        case POP_EXPRESULT:
            pV = SStack.Pop();
            ExpressionResult.ClearType();
            ExpressionResult.Copy(pV);
            break;
        case PUSH_EXPRESULT:
            pV = SStack.Push();
            pV->Copy(&ExpressionResult);
            break;
        case POP_NZ:
            if (Condition())
                SStack.Pop();
            break;
        case POP_VOID:
        case STACK_POP_VOID:
            SStack.Pop();
            break;
        case JUMP_Z:
            if (Condition())
                break;
            if (!jump(at))
            {
                StopScripts();
                return false;
            }
            break;
        case JUMP_NZ:
            if (!Condition())
                break;
            [[fallthrough]];
        case JUMP:
            if (!jump(at))
            {
                StopScripts();
                return false;
            }
            break;
        case LOCAL_VARIABLE:
        case VARIABLE:
            left.Set(at);
            break;
        case ACCESS_WORD_CODE:
            if (!leftAttributes())
                return false;
            left.attribute = left.attribute->VerifyAttributeClassByCode(at.value);
            break;
        case ACCESS_WORD:
            if (!leftAttributes())
                return false;
            left.attribute = left.attribute->VerifyAttributeClass(at.text);
            break;
        case ACCESS_VAR:
            if (!leftAttributes())
                return false;
            pVV = operand(at.operand, at.value);
            if (!pVV || !AccessName(pVV, accessName))
                return false;
            left.attribute = left.attribute->CreateSubAClass(left.attribute, accessName.c_str());
            break;
        case storm::script::kStop:
            AbortExecution();
            return false;
        default:
            SetError("Incorrect instruction code");
            return false;

        case CALL: { // undetermined function call
            pVV = operand(at.operand, at.value);
            if (!pVV)
                return false;
            pVV = pVV->GetVarPointer();
            if (!pVV)
            {
                SetError("call through a reference bound to nothing");
                return false;
            }
            if (pVV->GetType() != VAR_STRING && pVV->GetType() != VAR_FREF)
            {
                SetError("string call argument isnt string var");
                return false;
            }
            const char *name = nullptr;
            if (pVV->GetType() == VAR_FREF)
            {
                if (pVV->sValue.empty())
                {
                    SetError("call through a null function reference");
                    return false;
                }
                name = pVV->sValue.c_str(); // a function reference holds the name
            }
            else
                pVV->Get(name); // func name
            func_code = FuncTab.FindFunc(name);
            if (func_code == INVALID_FUNC_CODE)
            {
                SetError("function '%s' not found", name);
                return false;
            }
            if (!call(func_code, at.value2, pVResult))
                return false;
            ExpressionResult.SetFresh(pVResult != nullptr ? 1 : 0);
            break;
        }
        case CALL_FUNCTION:
            if (!call(at.value, at.value2, pVResult))
                return false;
            break;
        case FUNCTION_RETURN_VOID:
            if (frame.return_type != TVOID)
            {
                SetError("function must return value");
                return false;
            }
            countRun(at);
            SStack.InvalidateFrom(frame.stack_offset);
            return true;
        case FUNCTION_RETURN:
            return returnValue(at);
        case storm::script::kReturnValue: {
            DATA *const value = SStack.Read();
            if (value->Data_type == frame.return_type && value->Data_type != VAR_REFERENCE &&
                value->Plain().type != UNKNOWN)
            {
                // the value moves down to where the call's result belongs
                countRun(at);
#ifdef STORM_VM_VERIFY
                ExpressionResult.ClearType(); // not the value: a condition that read it now would be an error
#endif
                const int64_t integer = value->lValue;
                const double number = value->fValue;
                std::string text = std::move(value->sValue);
                SStack.InvalidateFrom(frame.stack_offset);
                DATA *const result = SStack.Push();
                result->Data_type = frame.return_type;
                if (frame.return_type == VAR_INTEGER)
                    result->lValue = integer;
                else if (frame.return_type == VAR_FLOAT)
                    result->fValue = number;
                else
                    result->sValue = std::move(text);
                pVReturnResult = result;
                return true;
            }
            ExpressionResult.ClearType();
            ExpressionResult.Copy(SStack.Pop());
            return returnValue(at);
        }
        case OP_MULTIPLYEQ:
        case OP_DIVIDEEQ:
        case OP_INCADD:
        case OP_DECADD:
        case OP_OREQ:
        case OP_ANDEQ:
            pV = leftValue();
            if (!pV)
                return false;
            pVV = SStack.Read();
            if (DATA *array = pV->GetVarPointer(); at.code == OP_INCADD && array != nullptr && array->IsArray())
            {
                AppendToArray(*array, pVV);
                break;
            }
            if (at.code == OP_OREQ || at.code == OP_ANDEQ)
            {
                int64_t a, b;
                if (BitOperand(pV, a) && BitOperand(pVV, b))
                    pV->SetInteger(at.code == OP_OREQ ? storm::script::Numbers::bitOr(a, b)
                                                      : storm::script::Numbers::bitAnd(a, b));
                break;
            }
            if (left.attribute == nullptr)
            {
                // r op= x through an aref writes the attribute it names: its entity is told, as for a.b op= x
                DATA *variable = pV->GetVarPointer();
                ATTRIBUTES *named =
                    variable && variable->GetType() == VAR_AREFERENCE ? variable->AttributesClass : nullptr;
                if (pV->Arithmetic(ArithmeticOf(at.code), pVV, true) && named != nullptr)
                    AttributeChanged(variable, named);
                break;
            }
            if (left.attribute.Deleted())
            {
                SetError("the attribute assigned to was deleted while its value was computed");
                return false;
            }
            {
                // `a.b op= x`: the attribute is the left operand
                DATA attribute(VAR_AREFERENCE);
                attribute.SetVCompiler(this);
                attribute.SetAReference(left.attribute);
                if (attribute.Arithmetic(ArithmeticOf(at.code), pVV, true))
                    AttributeChanged(pV, left.attribute);
            }
            break;

        case OP_INC:
            pV = leftValue();
            if (!pV)
                return false;
            pV->Inc();
            break;
        case OP_DEC:
            pV = leftValue();
            if (!pV)
                return false;
            pV->Dec();
            break;

        case CASE_COMMAND:
            return false;

        case PUSH_OBJID_BXINDEX:
        case PUSH_OBJID:
            if (at.code == PUSH_OBJID_BXINDEX && !ReadIndex(rBX, index))
                return false;
            pV = SStack.Push();
            pV->ClearType();
            pVV = operand(at.operand, at.value);
            if (!pVV)
                return false;
            if (at.code == PUSH_OBJID_BXINDEX)
            {
                pVV = pVV->GetVarPointer(); // r[i].name: r may be a reference to the array
                pVV = pVV ? pVV->GetArrayElement(index) : nullptr;
                if (!pVV)
                {
                    SetError("invalid array index");
                    return false;
                }
            }
            if (!(pVV->GetType() == VAR_AREFERENCE || pVV->GetType() == VAR_REFERENCE || pVV->GetType() == VAR_OBJECT))
            {
                SetError("not aref or ref or object");
            }
            pVV->Get(eid);
            pV->Set(eid);
            break;

        case SETAREF:
            // the aref on the stack, under the entity PUSH_OBJID left, names rAP
            pV = SStack.Pop();
            pV->Get(eid);
            pVDst = SStack.Read()->GetVarPointer();
            if (!pVDst)
            {
                SetError("invalid argument for setaref (dst)");
                return false;
            }
            if (pVDst->GetType() != VAR_AREFERENCE)
            {
                SetError("isnt aref");
                return false;
            }
            pVDst->Set(eid);
            pVDst->SetAReference(rAP);
            break;
        case SETREF_BXINDEX:
        case SETREF:
            if (at.code == SETREF_BXINDEX && !ReadIndex(rBX, index))
                return false;
            pVDst = operand(at.operand, at.value);
            if (!pVDst)
                return false;
            if (at.operand == STACK_TOP)
            {
                pVDst->ClearType();
                pVDst->SetType(VAR_REFERENCE);
            }
            else if (pVDst->GetType() != VAR_REFERENCE)
            {
                if (at.operand == VARIABLE)
                    SetError("'%s' isnt reference", VarTab.GetVar(at.value)->name.c_str());
                else
                    SetError("Local variable is not reference");
                return false;
            }
            pVSrc = operand(at.operand2, at.value2);
            if (!pVSrc)
                return false;
            if (at.code == SETREF_BXINDEX)
            {
                // &a[i]: an element of the array, also of one a reference names (`ref a = new int[2]`)
                DATA *array = pVSrc->IsArray() ? pVSrc : pVSrc->GetVarPointer();
                pVSrc = array ? array->GetArrayElement(index) : nullptr;
                if (!pVSrc)
                {
                    SetError("&[%d]: not an element of an array", index);
                    return false;
                }
            }
            pVDst->SetReference(pVSrc->GetVarPointer());
            break;
        case MOVE:
        case MOVE_HOLD:
            if (!assign(SStack.Read(), at.code == MOVE_HOLD))
                return false;
            break;
        case STACK_ALLOC:
            SStack.Push();
            break;

        case STACK_WRITE_BXINDEX:
            if (!writeElement(SStack.Read(), at))
                return false;
            break;
        case storm::script::kPushElement:
            if (!writeElement(SStack.Push(), at))
                return false;
            break;
        case STACK_PUSH:
            write(SStack.Push(), at, at.operand, at.value);
            break;
        case STACK_WRITE:
            if (at.operand == AP_VALUE)
                writeAttribute(SStack.Read());
            else
                write(SStack.Read(), at, at.operand, at.value);
            break;
        case storm::script::kPushAttribute:
        case storm::script::kWriteAttribute: {
            DATA *const top = at.code == storm::script::kPushAttribute ? SStack.Push() : SStack.Read();
            if (!attributesOf(at, at.code == storm::script::kWriteAttribute && at.integer != 0))
                return false;
            if (!rAP)
                SetError("null ap");
            else if (rAP = rAP->GetAttributeClassByCode(at.value2); !rAP)
                SetError("missed attribute: %s", SCodec.Convert(at.value2));
            writeAttribute(top);
            break;
        }
        case storm::script::kCheckAttribute: {
            // the pushes and the call, when nothing can go wrong in them: an object's tree or a live aref's
            DATA *const place = unpushed(0);
            const DATA *variable = operandInPlace(at.operand, at.value);
            const DATA *object = variable;
            while (object && object->Data_type == VAR_REFERENCE && !object->bArray)
                object = object->pReference;
            if (place && unpushed(1) && object && !object->bArray && object->AttributesClass &&
                (object->Data_type == VAR_OBJECT
                     ? at.operand2 == SETREF || object != variable
                     : object->Data_type == VAR_AREFERENCE && !object->AReferenceDangling()))
            {
                if (object == variable && at.operand2 != SETREF)
                    place->LeaveAReference(*object);
                const ATTRIBUTES *attribute = object->AttributesClass;
                for (storm::script::Name *name = &decoded->names[at.value2];; ++name)
                {
                    if (name->code == STRING_CODEC::kInvalidCode)
                        name->code = SCodec.Convert(name->text); // registered here, as the call would
                    attribute = attribute->GetAttributeClassByCode(name->code);
                    if (attribute == nullptr || name->last)
                        break;
                }
                const bool found = attribute != nullptr;
#ifdef STORM_VM_VERIFY
                storm::vm_verify::Count(storm::vm_verify::Check::JoinedLookup);
                if (found != (object->AttributesClass->FindAClass(object->AttributesClass, at.text) != nullptr))
                    storm::vm_verify::Mismatch("CheckAttribute of '%s': %d", at.text, found);
#endif
                SStack.Push()->SetInteger(found);
                break;
            }
            if (at.operand2 == SETREF)
            {
                if (!writeReference(SStack.Push(), at))
                    return false;
            }
            else
                write(SStack.Push(), at, at.operand, at.value);
            SStack.Push()->SetText(at.text);
            if (!call(checkAttributeFunction(), 2, pVResult))
                return false;
            break;
        }
        case storm::script::kPushReference: {
            if (!writeReference(SStack.Push(), at))
                return false;
            break;
        }
        case storm::script::kLoadIndex: {
            DATA *const place = unpushed(0);
            const storm::script::Value index = plain(at, at.operand, at.value);
            if (place && index.type == VAR_INTEGER)
            {
                leaveNumber(place, index);
                rBX.SetFresh(0);
                rBX.lValue = index.integer;
                break;
            }
            write(SStack.Push(), at, at.operand, at.value);
            rBX.ClearType();
            rBX.Copy(SStack.Pop());
            break;
        }
        case storm::script::kIncrement:
        case storm::script::kDecrement: {
            left.Set(at);
            DATA *const variable = leftVariable();
            if (!variable)
                return false;
            if (at.code == storm::script::kIncrement)
                variable->Inc();
            else
                variable->Dec();
            break;
        }
        case storm::script::kTest:
        case storm::script::kTestKeep: {
            DATA *const top = SStack.Read();
            if (top->Data_type == VAR_INTEGER && !top->bArray)
            {
                const bool truth = top->lValue != 0;
                if (at.code == storm::script::kTest)
                    SStack.Pop();
                if (!branch(truth))
                    return false;
                break;
            }
            ExpressionResult.ClearType(); // the jump tests it
            ExpressionResult.Copy(at.code == storm::script::kTest ? SStack.Pop() : top);
            break;
        }
        case storm::script::kCompare:
        case storm::script::kCompareKeep: {
            using storm::script::Value;
            const bool keep = at.code == storm::script::kCompareKeep;
            const uint8_t comparison = storm::script::ComparisonOf(at);
            DATA *const place = unpushed(0);
            DATA *const second = unpushed(1);
            if (place && second)
            {
                const Value left = plain(at, at.operand, at.value);
                const Value right = plain(at, at.operand2, at.value2);
                Value result = Value::Integer(0);
                if (bool truth; storm::script::Compare(comparison, left, right, truth))
                {
                    result.integer = truth;
#ifdef STORM_VM_VERIFY
                    VerifyOperation(comparison, left, right, result);
#endif
                    leaveNumber(second, right);
                    if (keep)
                        SStack.Push()->BecomeResult(left, result);
                    else
                    {
                        place->LeaveNumber(left);
                        place->LeaveNumber(result);
                    }
                    if (!branch(truth))
                        return false;
                    break;
                }
            }
            DATA *const top = SStack.Push();
            writeCompared(top, at, at.operand, at.value);
            compare(*top, rightOperand(at, writeCompared), static_cast<S_TOKEN_TYPE>(comparison));
            if (!keep)
                SStack.Pop();
            ExpressionResult.ClearType(); // the jump tests it
            ExpressionResult.Copy(top);
            break;
        }
        case storm::script::kAssign: {
            left.Set(at); // `a = b = x`: the second assignment is to `a` again
            DATA *const place = unpushed(0);
            const storm::script::Value value = plain(at, at.operand2, at.value2);
            DATA *const variable = operandInPlace(at.operand, at.value);
            if (place && variable && store(*variable, value))
            {
                leaveNumber(place, value);
                break;
            }
            write(SStack.Push(), at, at.operand2, at.value2);
            if (!assign(SStack.Read(), false))
                return false;
            SStack.Pop();
            break;
        }
        case storm::script::kMovePop: {
            DATA *const value = SStack.Read();
            if (!left.element && left.attribute == nullptr && left.variable && left.index == kNoIndex)
                if (DATA *const variable = operand(left.variable->operand, left.variable->value);
                    variable && store(*variable, value->Plain()))
                {
                    SStack.Pop();
                    break;
                }
            if (!assign(value, false))
                return false;
            SStack.Pop();
            break;
        }

        case STACK_POP:
        case STACK_READ:
            if (SStack.GetDataNum() == 0)
                break;
            pV = at.code == STACK_POP ? SStack.Pop() : SStack.Read();
            if (at.operand == LEFTOP_INDEX)
            {
                if (!ReadIndex(*pV, left.index))
                    return false;
                break;
            }
            pVV = operand(at.operand, at.value);
            if (!pVV)
                break;
            if (at.operand != VARIABLE && at.operand != LOCAL_VARIABLE)
                pVV->ClearType(); // a register takes the value whatever it held
            pVV->Copy(pV);
            break;

        case OP_BIT_OR:
        case OP_BIT_AND:
        case OP_SHL:
        case OP_SHR: {
            pVV = rightOperand(at, write);
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            int64_t a, b;
            if (!BitOperand(pV, a) || !BitOperand(pVV, b))
                break;
            int64_t r = 0;
            switch (at.code)
            {
            case OP_BIT_OR:
                r = storm::script::Numbers::bitOr(a, b);
                break;
            case OP_BIT_AND:
                r = storm::script::Numbers::bitAnd(a, b);
                break;
            case OP_SHL:
                r = storm::script::Numbers::shiftLeft(a, b);
                break;
            default:
                r = storm::script::Numbers::shiftRight(a, b);
                break;
            }
            pV->ClearType();
            pV->SetInteger(r);
            break;
        }
        case OP_BIT_NOT: {
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            int64_t a;
            if (!BitOperand(pV, a))
                break;
            pV->ClearType();
            pV->SetInteger(storm::script::Numbers::bitNot(a));
            break;
        }
        case OP_CAST: {
            // int(x) float(x) string(x) bool(x) fref(x): a converted copy of the value on the stack top
            const uint32_t target = at.value;
            pV = SStack.Read();
            if (!CastValue(pV, static_cast<S_TOKEN_TYPE>(target)))
                return false;
            break;
        }
        case PUSH_NULL:
            pV = SStack.Push();
            pV->ClearType();
            pV->SetType(VAR_REFERENCE);
            break;
        case OP_IS_NULL: {
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            const bool null = pV->IsNull();
            pV->ClearType();
            pV->Set(static_cast<int32_t>(null));
            break;
        }
        case OP_TYPEID: {
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            const int32_t id = TypeidOf(pV);
            pV->ClearType();
            pV->Set(id);
            break;
        }
        case OP_IS_TYPE: {
            const auto test = static_cast<int32_t>(at.value);
            pV = SStack.Read();
            const bool match = IsOfType(pV, test);
            pV->ClearType();
            pV->Set(static_cast<int32_t>(match));
            break;
        }
        case PUSH_AP:
            pushAttributeReference();
            break;
        case storm::script::kPushOptional:
            if (!attributesOf(at, false, at.integer != 0))
                return false;
            if (rAP)
                rAP = rAP->GetAttributeClassByCode(at.value2);
            pushAttributeReference();
            break;
        case ATTR_DEFAULT:
            if (!attributeOrDefault(static_cast<S_TOKEN_TYPE>(at.value)))
                return false;
            break;
        case storm::script::kDefault: {
            const auto target = static_cast<S_TOKEN_TYPE>(at.operand2);
            DATA *const place = unpushed(0);
            const storm::script::Value fallback = plain(at, at.operand, at.value);
            DATA *const top = SStack.Read();
            const ATTRIBUTES *const attribute = top->AttributesClass;
            if (place && fallback.type != UNKNOWN && (attribute == nullptr || attribute->GetHeld() == nullptr))
            {
                using storm::script::Value;
                const Value from = attribute == nullptr    ? fallback
                                   : attribute->HasValue() ? Value::Text(attribute->GetValue())
                                                           : Value::Text({});
                if (Value result; storm::script::Cast(from, target, result))
                {
#ifdef STORM_VM_VERIFY
                    VerifyOperation(OP_CAST, from, {.type = target}, result);
#endif
                    leaveNumber(place, fallback);
                    leaveNumber(top, from); // copied there, then converted
                    top->Become(result);
                    break;
                }
            }
            write(SStack.Push(), at, at.operand, at.value);
            if (!attributeOrDefault(target))
                return false;
            break;
        }
        case ADVANCE_AP_QUIET: {
            // as ADVANCE_AP without creating or reporting missing attributes: rAP becomes null
            if (at.operand == ACCESS_WORD_CODE)
            {
                if (rAP)
                    rAP = rAP->GetAttributeClassByCode(at.value);
                break;
            }
            pVV = operand(at.operand, at.value);
            if (!pVV)
                return false;
            const char *name = nullptr;
            ExpressionResult.ClearType();
            ExpressionResult.Copy(pVV);
            if (!ExpressionResult.Convert(VAR_STRING) || !ExpressionResult.Get(name))
            {
                SetError("invalid type for attribute var");
                return false;
            }
            if (rAP)
                rAP = rAP->FindAClass(rAP, name);
            break;
        }
        case OP_IN: {
            // stack: key, object reference / attribute reference -> 1 if the attribute (path) exists
            pVV = SStack.Pop();
            pV = SStack.Read();
            ATTRIBUTES *root = AttributesOf(pVV);
            ExpressionResult.ClearType();
            ExpressionResult.Copy(pV);
            const char *key = nullptr;
            if (!ExpressionResult.Convert(VAR_STRING) || !ExpressionResult.Get(key))
            {
                SetError("'in': the key must be a string");
                return false;
            }
            const bool found = root != nullptr && root->FindAClass(root, key) != nullptr;
            pV->ClearType();
            pV->Set(static_cast<int32_t>(found));
            break;
        }
        case OP_SIZEOF_REF: {
            // @x: elements of an array, attributes of an object or attribute reference, characters of a text (UTF-8)
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            DATA *target = Deref(pV);
            int32_t count = 0;
            if (target && target->IsArray())
                count = static_cast<int32_t>(target->GetElementsNum());
            else if (target && target->GetType() == VAR_STRING)
                count = utf8::Utf8StringLength(target->sValue.c_str());
            else if (ATTRIBUTES *attributes = AttributesOf(pV))
                count = static_cast<int32_t>(attributes->GetAttributesNum());
            else if (!(target == nullptr || pV->IsNull() || (target && target->IsNull())))
            {
                // a null reference has no attributes: 0 (CL: x = a.b$aref; @x when b is missing)
                SetError("'@' of a %s value", Token.GetTypeName(target->GetType()));
                return false;
            }
            pV->ClearType();
            pV->Set(count);
            break;
        }
        case RESIZE_ARRAY: // @array = BX
            pV = operand(at.operand, at.value);
            if (!pV || !(pV = pV->GetVarPointer()) || !pV->IsArray())
            {
                SetError("'@x = size': x is not an array");
                return false;
            }
            if (!ReadIndex(rBX, lvalue))
                return false;
            if (lvalue < 0)
            {
                SetError("array size %d", lvalue);
                return false;
            }
            ResizeArray(*pV, static_cast<uint32_t>(lvalue));
            break;
        case CALL_METHOD: {
            func_code = FindMethod(SStack.Read(SStack.GetDataNum() - at.value2, 0), at.text + sizeof(uint32_t));
            if (func_code == INVALID_FUNC_CODE)
                return false;
            if (!call(func_code, at.value2, pVResult))
                return false;
            ExpressionResult.SetFresh(pVResult != nullptr ? 1 : 0);
            break;
        }
        case RANGE_NEXT: {
            // container, position, item, index (locals): the next element or attribute, EX = 0 at the end
            uint32_t slots[4];
            memcpy(slots, at.text, sizeof(slots));
            DATA *container = local(slots[0]);
            DATA *position = local(slots[1]);
            DATA *item = local(slots[2]);
            const int32_t at = position->GetInt();
            DATA *array = container->GetType() == VAR_REFERENCE ? Deref(container) : nullptr;
            ATTRIBUTES *attributes = array ? nullptr : AttributesOf(container);
            const int32_t count = array        ? (array->IsArray() ? static_cast<int32_t>(array->GetElementsNum()) : 1)
                                  : attributes ? static_cast<int32_t>(attributes->GetAttributesNum())
                                               : 0;
            ExpressionResult.ClearType();
            if (at >= count)
            {
                ExpressionResult.Set(int32_t{0});
                break;
            }
            if (array)
            {
                DATA *element = array->IsArray() ? array->GetArrayElement(at) : array;
                if (item->GetType() == VAR_REFERENCE)
                    item->SetReference(element->GetVarPointer());
                else
                    item->Copy(element);
            }
            else
                item->SetAReference(attributes->GetAttributeClass(static_cast<uint32_t>(at)));
            if (slots[3] != INVALID_VAR_CODE)
            {
                // the key: the position, or for attributes into a string key the attribute's name
                DATA *key = local(slots[3]);
                if (!array && key->GetType() == VAR_STRING)
                    key->Set(attributes->GetAttributeClass(static_cast<uint32_t>(at))->GetThisName());
                else
                    key->Set(at);
            }
            position->Set(at + 1);
            ExpressionResult.Set(int32_t{1});
            break;
        }
        case OP_SLICE: {
            // stack: slot or text, [start], [end]; operand: the text (a variable or the stack top)
            const uint32_t flags = at.value;
            int32_t end = INT32_MAX, start = 0;
            if (flags & 2)
                end = IntValue(SStack.Pop());
            if (flags & 1)
                start = IntValue(SStack.Pop());
            const bool character = flags & 4; // text[i]
            pVV = operand(at.operand2, at.value2);
            pV = SStack.Read();
            if (!pVV || !pV)
                return false;
            ExpressionResult.ClearType();
            if (DATA *text = Deref(pVV))
                ExpressionResult.Copy(text);
            const char *chars = nullptr;
            if (!ExpressionResult.Convert(VAR_STRING) || !ExpressionResult.Get(chars))
            {
                SetError("slice of a value that is not text");
                return false;
            }
            // positions are characters where the game's engine counts them so (strlen and strcut alike)
            const bool characters = storm::gameProfileFacts().text_positions_in_characters;
            const auto length = characters ? utf8::Utf8StringLength(chars) : static_cast<int32_t>(strlen(chars));
            auto clamp = [length](int32_t i) { return std::clamp(i < 0 ? length + i : i, 0, length); };
            if (characters)
            {
                // Caribbean Legend refuses a bound outside the text, loudly; a slice keeps the text whole
                const bool given_end = flags & 2;
                const char *refused = nullptr;
                if (character)
                {
                    if (start >= length || start < -length)
                    {
                        SetError("Wrong index %d for string '%s'", start, chars);
                        pV->ClearType();
                        pV->Set(std::string());
                        break;
                    }
                }
                else if (start < -length || (given_end && end < -length) ||
                         (given_end && (start < 0) == (end < 0) && end < start))
                    refused = "String out of bounds";
                else if (clamp(start) > clamp(end))
                    refused = "Right index should be greater or equals that left index.";
                if (refused)
                {
                    SetError("%s", refused);
                    const std::string whole = chars;
                    pV->ClearType();
                    pV->Set(whole);
                    break;
                }
            }
            start = clamp(start);
            end = character ? std::min(start + 1, length) : clamp(end);
            if (characters)
            {
                const int32_t from = utf8::u8_offset(chars, start);
                end = from + utf8::u8_offset(chars + from, end - start);
                start = from;
            }
            const std::string slice = start < end ? std::string(chars + start, end - start) : std::string();
            pV->ClearType();
            pV->Set(slice);
            break;
        }
        case ARRAY_BUILD: {
            // stack: count items -> an array of the first item's type
            const uint32_t count = at.value;
            std::vector<DATA> items(count);
            for (uint32_t n = count; n-- > 0;)
            {
                items[n].SetVCompiler(this);
                DATA *value = Deref(SStack.Pop());
                if (!value)
                {
                    SetError("array literal item is a null reference");
                    return false;
                }
                items[n].Copy(value);
            }
            pV = SStack.Push();
            pV->ClearType();
            pV->SetType(count ? items[0].GetType() : VAR_INTEGER);
            pV->SetArraySize(count);
            for (uint32_t n = 0; n < count; n++)
                pV->GetArrayElement(n)->Copy(&items[n]);
            break;
        }
        case ADVANCE_AP_EXPR: {
            // stack: saved attribute reference, key -> rAP = its attribute named key
            const uint32_t mode = at.value;
            ExpressionResult.ClearType();
            ExpressionResult.Copy(SStack.Pop());
            const char *key = nullptr;
            if (!ExpressionResult.Convert(VAR_STRING) || !ExpressionResult.Get(key))
            {
                SetError("attribute name expression is not text");
                return false;
            }
            pV = SStack.Pop();
            rAP = pV->AttributesClass;
            if (!rAP)
            {
                if (mode != kAccessQuiet)
                    SetError("missed attribute before (%s)", key);
                break;
            }
            ATTRIBUTES *base = rAP;
            rAP = mode == kAccessCreate ? base->CreateSubAClass(base, key) : base->FindAClass(base, key);
            if (!rAP && mode == kAccessRead)
                SetError("missed attribute: %s", key);
            break;
        }
        case ACCESS_EXPR: {
            // left side: the attribute named by the text on the stack
            ExpressionResult.ClearType();
            ExpressionResult.Copy(SStack.Pop());
            const char *key = nullptr;
            if (!ExpressionResult.Convert(VAR_STRING) || !ExpressionResult.Get(key))
            {
                SetError("attribute name expression is not text");
                return false;
            }
            if (!leftAttributes())
                return false;
            left.attribute = left.attribute->CreateSubAClass(left.attribute, key);
            break;
        }
        case CALL_NAMED: {
            // stack: function name, arguments: calls it; the result (if any) replaces the name
            const uint32_t name_slot = SStack.GetDataNum() - at.value2 - 1;
            DATA *name = Deref(SStack.Read(name_slot, 0));
            std::string function;
            if (name && name->GetType() == VAR_FREF)
                function = name->sValue;
            else if (name)
            {
                ExpressionResult.ClearType();
                ExpressionResult.Copy(name);
                const char *text = nullptr;
                if (ExpressionResult.Convert(VAR_STRING) && ExpressionResult.Get(text))
                    function = text;
            }
            func_code = function.empty() ? INVALID_FUNC_CODE : FuncTab.FindFunc(function);
            if (func_code == INVALID_FUNC_CODE)
            {
                SetError("call: function '%s' not found", function.c_str());
                return false;
            }
            if (!call(func_code, at.value2, pVResult))
                return false;
            if (pVResult)
            {
                SStack.Read(name_slot, 0)->ClearType();
                SStack.Read(name_slot, 0)->Copy(pVResult);
            }
            SStack.Pop();
            ExpressionResult.SetFresh(pVResult != nullptr ? 1 : 0);
            break;
        }
        case NEW_ARRAY: {
            // stack: size -> a reference to a new array of the type
            const uint32_t type = at.value;
            pV = SStack.Read();
            const int32_t size = IntValue(pV);
            if (size < 0)
            {
                SetError("new array of %d elements", size);
                return false;
            }
            DATA &array = newArrays_.emplace_back();
            array.SetVCompiler(this);
            array.SetType(static_cast<S_TOKEN_TYPE>(type));
            array.SetArraySize(static_cast<uint32_t>(size));
            pV->ClearType();
            pV->SetType(VAR_REFERENCE);
            pV->SetReference(&array);
            break;
        }
        case STACK_INDEX: {
            // the stack top (an array or a reference to one) becomes a reference to its element BX
            pV = SStack.Read();
            DATA *array = Deref(pV);
            if (!ReadIndex(rBX, lvalue))
                return false;
            DATA *element = array && array->IsArray() ? array->GetArrayElement(lvalue) : nullptr;
            if (!element)
            {
                SetError("[%d]: not an array element", lvalue);
                return false;
            }
            pV->ClearType();
            pV->SetType(VAR_REFERENCE);
            pV->SetReference(element);
            break;
        }
        case LEFTOP_SUBINDEX: {
            // left side a[i][j]: from the element a[i] (an array or a reference to one) to its element BX
            DATA *base = left.element;
            if (!base)
            {
                base = leftVariable();
                if (!base)
                    return false;
                DATA *container = base->IsArray() ? base : base->GetVarPointer();
                base = container && left.index != kNoIndex && container->IsArray()
                           ? container->GetArrayElement(left.index)
                           : nullptr;
            }
            DATA *array = base ? Deref(base) : nullptr;
            if (!ReadIndex(rBX, lvalue))
                return false;
            left.element = array && array->IsArray() ? array->GetArrayElement(lvalue) : nullptr;
            if (!left.element)
            {
                SetError("[%d]: not an array element", lvalue);
                return false;
            }
            break;
        }
        case AP_FROM_STACK: // rAP = the attributes of the value on the stack (popped)
            pV = SStack.Pop();
            rAP = pV ? AttributesOf(pV) : nullptr;
            if (!rAP)
                SetError("attribute of a call result that has no attributes");
            break;
        case AP_CHILD: // rAP = its BX-th attribute (aref[i])
            if (!ReadIndex(rBX, lvalue))
                return false;
            rAP = rAP && lvalue >= 0 && static_cast<size_t>(lvalue) < rAP->GetAttributesNum()
                      ? rAP->GetAttributeClass(static_cast<uint32_t>(lvalue))
                      : nullptr;
            if (!rAP)
                SetError("aref[%d]: no such attribute", lvalue);
            break;
        case ATTR_PARENT: {
            pV = SStack.Read();
            ATTRIBUTES *attribute = AttributesOf(pV);
            ATTRIBUTES *parent = attribute ? attribute->GetParent() : nullptr;
            pV->ClearType();
            pV->SetType(VAR_AREFERENCE);
            pV->SetAReference(parent);
            break;
        }
        case ATTR_DELETE: {
            // leaves 0 for the statement form to drop
            pV = SStack.Read();
            ATTRIBUTES *attribute = AttributesOf(pV);
            ATTRIBUTES *parent = attribute ? attribute->GetParent() : nullptr;
            if (parent)
                parent->DeleteAttributeClassX(attribute);
            pV->ClearType();
            pV->Set(int32_t{0});
            break;
        }
        case OBJ_NEW:
            pV = SStack.Push();
            pV->ClearType();
            pV->SetType(VAR_OBJECT);
            break;
        case OBJ_SET: {
            // stack: object, value
            const char *key = at.text + sizeof(uint32_t);
            pVV = SStack.Pop();
            pV = SStack.Read();
            ATTRIBUTES *object = pV->GetAClass();
            if (!object)
            {
                SetError("object literal without attributes");
                return false;
            }
            DATA *value = Deref(pVV);
            if (value && value->GetType() == VAR_OBJECT && !value->IsArray())
            {
                ATTRIBUTES *child = object->CreateSubAClass(object, key);
                if (value->GetAClass())
                    *child = value->GetAClass()->Copy();
                break;
            }
            ExpressionResult.ClearType();
            ExpressionResult.Copy(pVV);
            if (ExpressionResult.GetType() == VAR_FLOAT)
            {
                double value;
                ExpressionResult.Get(value);
                ExpressionResult.Set(storm::script::Numbers::attributeText(value));
            }
            const char *text = nullptr;
            if (!ExpressionResult.Convert(VAR_STRING) || !ExpressionResult.Get(text))
            {
                SetError("object literal: '%s' has no text value", key);
                return false;
            }
            object->SetAttribute(key, text);
            break;
        }
        case SET_ARRAY_SIZE: // array local sized at run time: BX elements
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            if (!ReadIndex(rBX, lvalue))
                return false;
            if (lvalue < 0)
            {
                SetError("negative array size %d", lvalue);
                return false;
            }
            pV->SetArraySize(static_cast<uint32_t>(lvalue));
            break;
        case OP_BOOL_CONVERT:
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            pV->BoolConvert();
            break;
        case OP_BOOL_AND:
        case OP_BOOL_OR:
            if (operate(at, [&](const auto &left, const auto &right, auto &result) {
                    bool truth;
                    if (!storm::script::Compare(at.code, left, right, truth))
                        return false;
                    result = storm::script::Value::Integer(truth);
                    return true;
                }))
                break;
            pVV = rightOperand(at, write);
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;

            pV->BoolConvert();
            pV->RefConvert();
            pV->CompareAndSetResult(pVV, static_cast<S_TOKEN_TYPE>(at.code));
            break;
        case OP_NOT_EQUAL:
        case OP_LESSER_OR_EQUAL:
        case OP_LESSER:
        case OP_GREATER_OR_EQUAL:
        case OP_GREATER:
        case OP_BOOL_EQUAL:
            if (operate(at, [&](const auto &left, const auto &right, auto &result) {
                    bool truth;
                    if (!storm::script::Compare(at.code, left, right, truth))
                        return false;
                    result = storm::script::Value::Integer(truth);
                    return true;
                }))
                break;
            pVV = rightOperand(at, writeCompared);
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            compare(*pV, pVV, static_cast<S_TOKEN_TYPE>(at.code));
            break;
        case OP_PLUS:
        case OP_MINUS:
        case OP_MULTIPLY:
        case OP_DIVIDE:
            if (operate(at, [&](const auto &left, const auto &right, auto &result) {
                    return storm::script::Calculate(ArithmeticOf(at.code), left, right, result);
                }))
                break;
            pVV = rightOperand(at, write);
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            // a reference on the left is its value: the operation must not write into the referenced variable
            pV->RefConvert();
            pV->Arithmetic(ArithmeticOf(at.code), pVV, false);
            break;
        case OP_MODUL:
            pVV = rightOperand(at, write);
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            pV->RefConvert();
            pV->Modul(pVV);
            break;
        case OP_POWER:
            pVV = rightOperand(at, write);
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            pV->RefConvert();
            pV->Power(pVV);
            break;
        case OP_SMINUS:
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            pV->RefConvert();
            pV->Inverse();
            break;
        case OP_BOOL_NEG:
            pV = operand(at.operand, at.value);
            if (!pV)
                return false;
            pV->RefConvert();
            pV->Neg();
            break;

        case MOVEAP_BXINDEX:
        case MOVEAP_QUIET:
        case MOVEAP:
            if (!attributesOf(at, at.code == MOVEAP_BXINDEX, at.code == MOVEAP_QUIET))
                return false;
            break;
        case VERIFY_AP:
        case ADVANCE_AP: {
            if (!rAP)
            {
                SetError("null ap");
                break;
            }
            if (at.operand == ACCESS_WORD_CODE)
            {
                rAP = at.code == VERIFY_AP ? rAP->VerifyAttributeClassByCode(at.value)
                                           : rAP->GetAttributeClassByCode(at.value);
                if (!rAP)
                    SetError("missed attribute: %s", SCodec.Convert(at.value));
                break;
            }
            pVV = operand(at.operand, at.value);
            if (!pVV)
                break;
            ExpressionResult.ClearType();
            ExpressionResult.Copy(pVV);
            if (!ExpressionResult.Convert(VAR_STRING))
            {
                SetError("invalid type for attribute var");
                break;
            }
            const char *name = nullptr;
            ExpressionResult.Get(name);
            rAP = at.code == VERIFY_AP ? rAP->CreateSubAClass(rAP, name) : rAP->FindAClass(rAP, name);
            if (!rAP)
                SetError("missed attribute: %s", name);
            break;
        }
        }
    }
}

// array += value / array += {list} / array += other: the value, or each element, appended as a copy (Caribbean
// Legend's engine, its `+` with an array on the left); the element type must be the array's.
void COMPILER::AppendToArray(DATA &array, DATA *source)
{
    DATA *value = Deref(source);
    if (value == nullptr)
    {
        SetError("'+=': cannot append an unset reference to an array");
        return;
    }
    if (value->GetType() != array.GetType())
    {
        SetError("Unable to concatenate %s array and %s%s", Token.GetTypeName(array.GetType()),
                 Token.GetTypeName(value->GetType()), value->IsArray() ? " array" : "");
        return;
    }
    const uint32_t start = array.GetArraySize();
    if (!value->IsArray())
    {
        // copied before the resize: the value may be an element of the array, which the resize moves
        DATA single;
        single.SetVCompiler(this);
        single.Copy(value);
        ResizeArray(array, start + 1);
        array.GetArrayElement(start)->Copy(&single);
        return;
    }
    const uint32_t added = value->GetArraySize();
    ResizeArray(array, start + added); // `value` may be the array itself: its elements are read after the resize
    for (uint32_t n = 0; n < added; n++)
        array.GetArrayElement(start + n)->Copy(value->GetArrayElement(n));
}

void COMPILER::ResizeArray(DATA &array, uint32_t elements)
{
    array.SetElementsNum(elements);
    if (array.nGlobalVarTableIndex != 0xffffffff)
        VarTab.SetElementsNum(array.nGlobalVarTableIndex, elements);
}
