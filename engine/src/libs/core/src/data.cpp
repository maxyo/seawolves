#include "data.h"
#include "script_numbers.hpp"

#include <charconv>
#include <cmath>
#include <stdexcept>

#include "platform/platform.hpp"
#include "string_compare.hpp"


const char *UNINIT_REF = {"Using reference variable without initializing"};
const char *INVALID_REF_OP = {"Invalid operation on reference object"};
const char *NO_INDEX = {"Missed array index"};
const char *INDEX_ON_SINGLE = {"Incorrect usage of index on single variable"};
const char *INCORRECT_TYPE_ASSIGMENT = {"Incorrect type assigment"};
const char *INCORRECT_INDEX = {"Incorrect index"};
const char *INVALID_TYPE = {"Invalid type"};
const char *INVALID_STRING = {"Invalid string"};

extern void DumpError(const char *data_PTR, ...);

DATA::DATA()
    : pValue(0), object_id(0)
{
    Data_type = UNKNOWN;
    Number_of_elements = 0;
    lValue = 0;
    fValue = 0;
    bArray = false;
    bEntity = false;
    pVCompiler = nullptr;
    pReference = nullptr;
    AttributesClass = nullptr;
    nGlobalVarTableIndex = 0xffffffff;
}

ArrayElements::ArrayElements() = default;
ArrayElements::ArrayElements(const ArrayElements &other)
    : elements_(other.elements_ ? std::make_unique<std::deque<DATA>>(*other.elements_) : nullptr)
{
}
ArrayElements::ArrayElements(ArrayElements &&other) noexcept = default;
ArrayElements &ArrayElements::operator=(const ArrayElements &other)
{
    if (this != &other)
        elements_ = other.elements_ ? std::make_unique<std::deque<DATA>>(*other.elements_) : nullptr;
    return *this;
}
ArrayElements &ArrayElements::operator=(ArrayElements &&other) noexcept = default;
ArrayElements::~ArrayElements() = default;
DATA &ArrayElements::operator[](size_t index)
{
    return (*elements_)[index];
}
size_t ArrayElements::size() const
{
    return elements_ ? elements_->size() : 0;
}
void ArrayElements::clear()
{
    elements_.reset();
}
void ArrayElements::resize(size_t size)
{
    if (size == 0)
    {
        elements_.reset();
        return;
    }
    if (!elements_)
        elements_ = std::make_unique<std::deque<DATA>>();
    elements_->resize(size);
}
DATA &ArrayElements::emplace_back(S_TOKEN_TYPE type)
{
    if (!elements_)
        elements_ = std::make_unique<std::deque<DATA>>();
    return elements_->emplace_back(type);
}
DATA &ArrayElements::back()
{
    return elements_->back();
}

DATA::DATA(const DATA &data)
{
    *this = data;
}

DATA::DATA(DATA &&data) noexcept(false)
    : pValue(0)
{
    Data_type = data.Data_type;
    Number_of_elements = data.Number_of_elements;
    lValue = data.lValue;
    fValue = data.fValue;
    sValue = std::move(data.sValue);
    bArray = data.bArray;
    bEntity = data.bEntity;
    pVCompiler = data.pVCompiler;
    pReference = data.pReference;
    AttributesClass = data.AttributesClass;
    arefHandle_ = data.arefHandle_;
    nGlobalVarTableIndex = data.nGlobalVarTableIndex;
    object_id = data.object_id;
    ArrayPTR = std::move(data.ArrayPTR);

    data.AttributesClass = nullptr;
}

DATA & DATA::operator=(const DATA &data)
{
    if (this == &data)
    {
        return *this;
    }

    Data_type = data.Data_type;
    Number_of_elements = data.Number_of_elements;
    lValue = data.lValue;
    fValue = data.fValue;
    sValue = data.sValue;
    bArray = data.bArray;
    bEntity = data.bEntity;
    pVCompiler = data.pVCompiler;
    pReference = data.pReference;
    if (data.AReferenceDangling())
    {
        CopyAReference(data);
    }
    else if (data.AttributesClass)
    {
        Assert(&data.AttributesClass->GetStringCodec() == pVCompiler->GetVSC());
        AttributesClass = new ATTRIBUTES(data.AttributesClass->Copy());
        if (Data_type == VAR_AREFERENCE)
            arefHandle_ = AttributesClass->GetHandle();
    }
    else
    {
        AttributesClass = nullptr;
    }

    nGlobalVarTableIndex = std::numeric_limits<decltype(nGlobalVarTableIndex)>::max();
    object_id = data.object_id;
    ArrayPTR = data.ArrayPTR;

    return *this;
}

DATA::DATA(S_TOKEN_TYPE _element_type)
    : pValue(0), object_id(0)
{
    Data_type = _element_type;
    Number_of_elements = 0;
    lValue = 0;
    fValue = 0;
    bArray = false;
    bEntity = false;
    pVCompiler = nullptr;
    pReference = nullptr;
    AttributesClass = nullptr;
    nGlobalVarTableIndex = 0xffffffff;
}

DATA::DATA(uint32_t _num_of_elements, S_TOKEN_TYPE _element_type)
    : pValue(0), object_id(0)
{
    nGlobalVarTableIndex = 0xffffffff;
    Number_of_elements = _num_of_elements;
    lValue = 0;
    fValue = 0;
    bArray = true;
    bEntity = false;
    Data_type = _element_type;
    pVCompiler = nullptr;
    pReference = nullptr;
    AttributesClass = nullptr;

    for (uint32_t n = 0; n < Number_of_elements; n++)
    {
        ArrayPTR.emplace_back(_element_type);
        // ArrayPTR[n] =
        // ArrayPTR[n]->SetVCompiler((VIRTUAL_COMPILER *)0);    // ???! compiler pointer isnt set for this constructor
    }
}

void DATA::Release()
{
    if (bArray)
    {
        ArrayPTR.clear();
    }
    if (!(Data_type == VAR_REFERENCE || Data_type == VAR_AREFERENCE))
    {
        if (AttributesClass)
        {
            delete AttributesClass;
            AttributesClass = nullptr;
        }
    }
}

DATA::~DATA()
{
    Release();
}

void DATA::Error(const char *text)
{
    pVCompiler->SetError(text);
}

namespace
{
const char *ValueTypeName(S_TOKEN_TYPE value_type)
{
    switch (value_type)
    {
    case VAR_INTEGER:
        return "int";
    case VAR_FLOAT:
        return "float";
    case VAR_STRING:
        return "string";
    case VAR_OBJECT:
        return "object";
    case VAR_REFERENCE:
        return "ref";
    case VAR_AREFERENCE:
        return "aref";
    case VAR_FREF:
        return "fref";
    case VAR_PTR:
        return "pointer";
    default:
        return "untyped";
    }
}
} // namespace

bool DATA::OperationRefused(const char *operation, const DATA *right)
{
    // An operation the VM has no rule for leaves the value and says so: a silent no-op hid `array += {list}`. A
    // script may run it at every pass of a loop: the log says it once.
    const std::string text = fmt::format("'{}' is not defined for {}{} and {}{}; the value is left", operation,
                                         ValueTypeName(Data_type), bArray ? " array" : "",
                                         right == nullptr ? "an unset reference" : ValueTypeName(right->Data_type),
                                         right != nullptr && right->bArray ? " array" : "");
    pVCompiler->SetRepeatedError(text.c_str());
    return false;
}

void DATA::ConversionError(S_TOKEN_TYPE type)
{
    pVCompiler->SetError("Invalid conversation: %s to %s", ValueTypeName(Data_type), ValueTypeName(type));
}

void DATA::SetReference(DATA *pRef)
{
    if (Data_type != VAR_REFERENCE)
    {
        Error("Isnt reference object");
        return;
    }
    // No chain of references comes back to where it started: every reader follows a chain to its end.
    for (DATA *next = pRef; next != nullptr; next = next->Data_type == VAR_REFERENCE && !next->bArray ? next->pReference : nullptr)
        if (next == this)
        {
            Error("a reference that refers back to itself is left unset");
            pReference = nullptr;
            return;
        }
    pReference = pRef;
}

bool ATTRIBUTES::SetAttributeUseInt(const char *name, int64_t val)
{
    // The narrow model keeps the unsigned text SetAttributeUseDword always wrote (its saves hold it); the wide model
    // reads 64 bits, so it gets the signed number.
    const std::string text =
        storm::script::Numbers::wide() ? std::to_string(val) : std::to_string(static_cast<uint32_t>(val));
    if (name)
        return SetAttribute(name, text) != 0;
    SetValue(text);
    return true;
}

// A copy of a value an attribute holds: a number, a text, a function, a `ref` (the same variable) or an `aref` (the
// same attribute). Not the copy constructor: that one copies an aref's attribute tree.
std::unique_ptr<VDATA> DATA::Clone() const
{
    auto copy = std::make_unique<DATA>(Data_type);
    copy->pVCompiler = pVCompiler;
    switch (Data_type)
    {
    case VAR_INTEGER:
        copy->lValue = lValue;
        break;
    case VAR_FLOAT:
        copy->fValue = fValue;
        break;
    case VAR_STRING:
    case VAR_FREF:
        copy->sValue = sValue;
        break;
    case VAR_REFERENCE:
        copy->pReference = pReference;
        break;
    case VAR_AREFERENCE:
        copy->CopyAReference(*this);
        break;
    default:
        // The VM holds only these (COMPILER::HoldInAttribute); a save's held value is checked where the file enters.
        throw std::logic_error("an attribute cannot hold a value of type " + std::to_string(Data_type));
    }
    return copy;
}

void ATTRIBUTES::Hold(const DATA &value)
{
    // A held value is a value of the VM (reads, conversions and operations reach it) and reports through the compiler
    // as every such value does: one without it would report through a null pointer.
    if (value.pVCompiler == nullptr)
        throw std::logic_error("an attribute is given a value to hold that has no compiler to report through");
    std::unique_ptr<VDATA> held = value.Clone();
    const auto &data = static_cast<const DATA &>(*held);
    std::optional<std::string> text;
    switch (data.Data_type)
    {
    case VAR_INTEGER: {
        DATA rendered(VAR_INTEGER);
        rendered.pVCompiler = data.pVCompiler;
        rendered.lValue = data.lValue;
        rendered.Convert(VAR_STRING);
        text = rendered.sValue;
        break;
    }
    case VAR_FLOAT:
        text = storm::script::Numbers::attributeText(data.fValue);
        break;
    case VAR_STRING:
    case VAR_FREF: // a function's name: obj.attr(...) calls it
        text = data.sValue;
        break;
    default:
        break; // a reference has no text: a read gives the reference
    }
    SetHeld(std::move(held), std::move(text));
}

void ATTRIBUTES::SetReference(DATA *target)
{
    if (target == nullptr)
    {
        SetHeld(nullptr, std::nullopt);
        return;
    }
    DATA reference(VAR_REFERENCE);
    reference.pVCompiler = target->pVCompiler; // a script variable's
    reference.SetReference(target);
    Hold(reference);
}

DATA *ATTRIBUTES::GetReference() const noexcept
{
    auto *held = static_cast<DATA *>(GetHeld());
    return held != nullptr && held->GetType() == VAR_REFERENCE ? held->GetReference() : nullptr;
}

void DATA::SetAReference(ATTRIBUTES *pARef)
{
    if (Data_type != VAR_AREFERENCE)
    {
        Error("Isnt A reference object");
        return;
    }
    AttributesClass = pARef;
    if (pARef)
        arefHandle_ = pARef->GetHandle();
}

ATTRIBUTES *DATA::AReferenceTarget()
{
    if (AttributesClass == nullptr)
    {
        Error("uninitialized aref");
        return nullptr;
    }
    if (!ATTRIBUTES::IsAlive(arefHandle_))
    {
        Error("aref names a deleted attribute (deleted after the aref was set)");
        return nullptr;
    }
    return AttributesClass;
}


void DATA::SetPtr(uintptr_t value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->SetPtr(value);
            return;
        }
        Error(UNINIT_REF);
        return;
    }

    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    Data_type = VAR_PTR;
    pValue = value;
}

void DATA::SetThroughReference(int64_t value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->SetInteger(value);
            return;
        }
        Error(UNINIT_REF);
        return;
    }

    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    Data_type = VAR_INTEGER;
    lValue = value;
}

void DATA::Set(float value)
{
    SetFloat(storm::script::fromNativeFloat(value));
}

void DATA::SetFloat(double value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->SetFloat(value);
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    Data_type = VAR_FLOAT;
    fValue = value;
    if (std::isnan(fValue))
        Error("NAN ERROR");
}

void DATA::Set(std::string value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->Set(value);
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    Data_type = VAR_STRING;

    sValue = std::move(value);
}

void DATA::SetText(std::string_view value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->SetText(value);
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    Data_type = VAR_STRING;
    sValue.assign(value);
}

void DATA::Set(const char *value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->Set(value);
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    Data_type = VAR_STRING;

    if (value != nullptr)
    {
        sValue = value;
    }
    else
    {
        sValue.clear();
    }
}

void DATA::Set(const char *attribute_name, const char *attribute_value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->Set(attribute_name, attribute_value);
            return;
        }
        Error(UNINIT_REF);
        return;
    }

    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    if (Data_type == VAR_AREFERENCE)
    {
        if (ATTRIBUTES *target = AReferenceTarget())
            target->SetAttribute(attribute_name, attribute_value);
        return;
    }
    if (AttributesClass == nullptr)
        AttributesClass = new ATTRIBUTES(pVCompiler->GetVSC());
    AttributesClass->SetAttribute(attribute_name, attribute_value);
}

void DATA::Set(entid_t eid)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->Set(eid);
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    if (Data_type == VAR_AREFERENCE)
    {
        memcpy(&object_id, &eid, sizeof(entid_t));
        return;
    }
    Data_type = VAR_OBJECT;
    memcpy(&object_id, &eid, sizeof(entid_t));
    bEntity = true;
}

void DATA::Get(entid_t &eid)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->Get(eid);
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return;
    }
    if (!(Data_type == VAR_OBJECT || Data_type == VAR_AREFERENCE))
    {
        Error("Not object");
        return;
    }
    eid = object_id;
}

bool DATA::GetPtr(uintptr_t &value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->GetPtr(value);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return false;
    }
    if (Data_type == VAR_PTR)
    {
        value = pValue;
        return true;
    }
    return false;
}

bool DATA::Get(int32_t &value)
{
    int64_t wide;
    if (!Get(wide))
        return false;
    value = storm::script::toNativeInt(wide);
    return true;
}

bool DATA::Get(int64_t &value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(value);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return false;
    }
    if (Data_type == VAR_INTEGER)
    {
        value = lValue;
        return true;
    }
    return false;
}

bool DATA::Get(float &value)
{
    double wide;
    if (!Get(wide))
        return false;
    value = storm::script::toNativeFloat(wide);
    return true;
}

bool DATA::Get(double &value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(value);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return false;
    }
    if (Data_type == VAR_FLOAT)
    {
        value = fValue;
        return true;
    }
    return false;
}

bool DATA::Get(const char *&value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(value);
        }
        Error(UNINIT_REF);
        return false;
    }
    value = nullptr;
    if (bArray)
    {
        Error(NO_INDEX);
        return false;
    }
    if (Data_type == VAR_STRING)
    {
        value = sValue.c_str();
        return true;
    }
    return false;
}

bool DATA::Get(const char *attribute_name, const char *&value)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(attribute_name, value);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (bArray)
    {
        Error(NO_INDEX);
        return false;
    }
    if (AttributesClass == nullptr)
        return false;
    const ATTRIBUTES *target = Data_type == VAR_AREFERENCE ? AReferenceTarget() : AttributesClass;
    if (target == nullptr)
        return false;
    const char *pAValue = target->GetAttribute(attribute_name);
    if (pAValue == nullptr)
        return false;
    value = pAValue;
    return true;
}

bool DATA::Get(int32_t &value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_INTEGER)
    {
        Error(INCORRECT_TYPE_ASSIGMENT);
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    return ArrayPTR[index].Get(value);
}

bool DATA::Get(float &value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_FLOAT)
    {
        Error(INCORRECT_TYPE_ASSIGMENT);
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    return ArrayPTR[index].Get(value);
}

bool DATA::Get(const char *&value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_STRING)
    {
        Error(INCORRECT_TYPE_ASSIGMENT);
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    return ArrayPTR[index].Get(value);

}

bool DATA::Set(int32_t value, uint32_t index)
{
    return SetInteger(value, index);
}

bool DATA::SetInteger(int64_t value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->SetInteger(value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_INTEGER)
    {
        Error(INCORRECT_TYPE_ASSIGMENT);
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    ArrayPTR[index].SetInteger(value);
    return true;
}

bool DATA::Set(float value, uint32_t index)
{
    return SetFloat(storm::script::fromNativeFloat(value), index);
}

bool DATA::SetFloat(double value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->SetFloat(value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_FLOAT)
    {
        Error(INCORRECT_TYPE_ASSIGMENT);
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    ArrayPTR[index].SetFloat(value);
    return true;

}

bool DATA::Set(const char *value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Set(value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_STRING)
    {
        Error(INCORRECT_TYPE_ASSIGMENT);
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    if (value == nullptr)
    {
        Error(INVALID_STRING);
        return false;
    }
    ArrayPTR[index].Set(value);
    return true;

}

bool DATA::Set(const char *attribute_name, const char *attribute_value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Set(attribute_name, attribute_value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_OBJECT)
    {
        Error("Access to attributes of non object array");
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    ArrayPTR[index].Set(attribute_name, attribute_value);
    return true;
}

bool DATA::Get(const char *attribute_name, const char *&value, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Get(attribute_name, value, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_OBJECT)
    {
        Error("Access to attributes of non object array");
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    return ArrayPTR[index].Get(attribute_name, value);
}

bool DATA::Set(entid_t eid, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Set(eid, index);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return false;
    }
    if (Data_type != VAR_OBJECT)
    {
        Error("Access to attributes of non object array");
        return false;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return false;
    }
    ArrayPTR[index].Set(eid);
    return true;
}

void DATA::MakeArray(uint32_t array_size)
{
    bArray = true;
    ArrayPTR.clear();
    Number_of_elements = array_size;
    for (uint32_t n = 0; n < Number_of_elements; n++)
    {
        ArrayPTR.emplace_back(Data_type);
        ArrayPTR.back().SetVCompiler(pVCompiler);
    }
}

bool DATA::Convert(S_TOKEN_TYPE type)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Convert(type);
        }
        Error(UNINIT_REF);
        return false;
    }

    if (bArray)
    {
        Error("Array conversation not supported");
        return false;
    } // yet
    char buffer[128];
    if (Data_type == VAR_AREFERENCE && (type == VAR_STRING || type == VAR_INTEGER || type == VAR_FLOAT))
    {
        // the attribute's value (CL passes attribute references where values are expected); a held value converts
        // itself, without a text between
        if (auto *held = AttributesClass ? static_cast<DATA *>(AttributesClass->GetHeld()) : nullptr;
            held != nullptr && held->Data_type != VAR_REFERENCE && held->Data_type != VAR_AREFERENCE)
        {
            DATA value(*held);
            ClearType();
            Copy(&value);
            return Convert(type);
        }
        const std::string text = AttributesClass ? to_string(AttributesClass->GetThisAttr()) : std::string();
        ClearType();
        Set(text);
        return Convert(type);
    }
    if (Data_type == VAR_FREF || type == VAR_FREF)
    {
        // a function reference is the function's name
        if (Data_type == type)
            return true;
        if (Data_type == VAR_FREF && type == VAR_STRING)
        {
            Data_type = VAR_STRING;
            return true;
        }
        if (Data_type == VAR_STRING && type == VAR_FREF)
        {
            Data_type = VAR_FREF;
            return true;
        }
        ConversionError(type);
        return false;
    }
    switch (Data_type)
    {
    case VAR_INTEGER:
        switch (type)
        {
        case VAR_INTEGER:
            return true;
        case VAR_PTR:
            Data_type = type;
            pValue = static_cast<uintptr_t>(lValue);
            return true;
        case VAR_FLOAT:
            Data_type = type;
            fValue = storm::script::Numbers::toFloat(lValue);
            return true;
        case VAR_STRING:
            Data_type = type;
            *std::to_chars(buffer, buffer + sizeof(buffer) - 1, lValue).ptr = 0;
            Set(buffer);
            return true;
        default:
            ConversionError(type);
            return false;
        }
        break;
    case VAR_FLOAT:
        switch (type)
        {
        case VAR_INTEGER:
            Data_type = type;
            lValue = storm::script::Numbers::toInt(fValue);
            return true;
        case VAR_FLOAT:
            return true;
        case VAR_STRING:
            Data_type = type;
            Set(storm::script::Numbers::text(fValue));
            return true;
        default:
            ConversionError(type);
            return false;
        }
        break;
    case VAR_STRING:
        switch (type)
        {
        case NUMBER:
        case VAR_INTEGER:
            Data_type = VAR_INTEGER;
            lValue = storm::script::Numbers::parseInt(sValue);
            return true;
        case FLOAT_NUMBER:
        case VAR_FLOAT:
            Data_type = VAR_FLOAT;
            fValue = storm::script::Numbers::parseFloat(sValue);
            return true;
        case STRING:
        case VAR_STRING:
            return true;
        default:
            ConversionError(type);
            return false;
        }
        break;
    case VAR_OBJECT:
        switch (type)
        {
        case VAR_OBJECT:
            return true;
        }

        break;
    case VAR_AREFERENCE:
        switch (type)
        {
        case VAR_AREFERENCE:
            return true;
        case STRING:
        case VAR_STRING:
            if (!AttributesClass)
                break;
            if (!AReferenceTarget() || !AttributesClass->GetThisAttr())
                break;
            Set(to_string(AttributesClass->GetThisAttr()));
            AttributesClass = nullptr;
            return true;
        case NUMBER:
        case VAR_INTEGER:
            if (!AttributesClass)
                break;
            if (!AReferenceTarget() || !AttributesClass->GetThisAttr())
                break;
            Set(to_string(AttributesClass->GetThisAttr()));
            AttributesClass = nullptr;
            Data_type = VAR_INTEGER;
            lValue = storm::script::Numbers::parseInt(sValue);
            return true;
        case FLOAT_NUMBER:
        case VAR_FLOAT:
            if (!AttributesClass)
                break;
            if (!AReferenceTarget() || !AttributesClass->GetThisAttr())
                break;
            Set(to_string(AttributesClass->GetThisAttr()));
            AttributesClass = nullptr;
            Data_type = VAR_FLOAT;
            fValue = storm::script::Numbers::parseFloat(sValue);
            return true;
        }
        break;
    case VAR_PTR:
        switch (type)
        {
        case VAR_PTR:
            return true;
        case VAR_INTEGER:
            Data_type = type;
            lValue = storm::script::Numbers::wrap(static_cast<int64_t>(pValue));
            return true;
        default:
            ConversionError(type);
            return false;
        }
    }
    return false;
}

void DATA::SetFref(std::string name)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            pReference->SetFref(std::move(name));
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    Data_type = VAR_FREF;
    sValue = std::move(name);
}

bool DATA::IsNull()
{
    switch (Data_type)
    {
    case VAR_REFERENCE:
        // an array of references is an array, never a null reference
        return !bArray && (pReference == nullptr || pReference->IsNull());
    case VAR_AREFERENCE:
        return AttributesClass == nullptr;
    case VAR_FREF:
        return sValue.empty();
    default:
        return false;
    }
}

bool DATA::Truth()
{
    switch (Data_type)
    {
    case VAR_REFERENCE:
        return pReference != nullptr && pReference->Truth();
    case VAR_INTEGER:
        return lValue != 0;
    case VAR_PTR:
        return pValue != 0;
    case VAR_FLOAT:
        return storm::script::Numbers::boolOperand(fValue);
    case VAR_STRING:
        // attribute values are strings: "0", "" and "false" are false
        return !sValue.empty() && sValue != "0" && !storm::iEquals(sValue, "false");
    case VAR_AREFERENCE:
        return AttributesClass != nullptr;
    case VAR_FREF:
        return !sValue.empty();
    case VAR_OBJECT:
        return true;
    default:
        return false;
    }
}

void DATA::SetArraySize(uint32_t size)
{
    SetType(Data_type, size > 1 ? size : 2);
    if (size < 2)
    {
        ArrayPTR.resize(size);
        Number_of_elements = size;
    }
}

void DATA::SetElementsNum(uint32_t _asize)
{
    if (Data_type == VAR_REFERENCE && !bArray) // an array of references has its own elements
    {
        if (pReference)
        {
            pReference->SetElementsNum(_asize);
            return;
        }
        Error(UNINIT_REF);
        return;
    }
    if (!bArray)
    {
        Error("Not Array");
        return;
    }

    if (_asize == Number_of_elements)
        return;

    if (_asize < Number_of_elements)
    {
        Number_of_elements = _asize;
        ArrayPTR.resize(Number_of_elements);
        return;
    }

    for (auto n = Number_of_elements; n < _asize; n++)
    {
        ArrayPTR.emplace_back(Data_type);
        ArrayPTR.back().SetVCompiler(pVCompiler); // also when the array was empty
    }
    Number_of_elements = _asize;
}

uint32_t DATA::GetElementsNum()
{
    if (Data_type == VAR_REFERENCE && !bArray) // an array of references has its own elements
    {
        if (pReference)
        {
            return pReference->GetElementsNum();
        }
        Error(UNINIT_REF);
        return 0;
    }
    if (bArray)
        return Number_of_elements;
    return 1;
}

bool DATA::Inc()
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Inc();
        }
        Error(UNINIT_REF);
        return false;
    }
    if (Data_type != VAR_INTEGER)
    {
        Error("Invalid data type for INC operation");
        return false;
    }
    lValue = storm::script::Numbers::addInt(lValue, 1);
    return true;
}

bool DATA::Dec()
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Dec();
        }
        Error(UNINIT_REF);
        return false;
    }
    if (Data_type != VAR_INTEGER)
    {
        Error("Invalid data type for DEC operation");
        return false;
    }
    lValue = storm::script::Numbers::subInt(lValue, 1);
    return true;
}

bool DATA::Neg()
{
    switch (GetType())
    {
    case VAR_FLOAT:
        SetInteger(storm::script::Numbers::isZero(fValue) ? 1 : 0);
        break;
    case VAR_PTR:
        Convert(VAR_INTEGER);
    case VAR_INTEGER:
        if (lValue != 0)
            lValue = 0;
        else
            lValue = 1;
        SetInteger(lValue);
        break;
    case VAR_STRING:
        if (sValue.empty())
            lValue = 1;
        else
            lValue = 0;
        Convert(VAR_INTEGER);
        SetInteger(lValue);
        break;
    default:
        Error("Invalid argument type for '!' opearator");
        return false;
    }
    return true;
}

bool DATA::Inverse()
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Inverse();
        }
        Error(UNINIT_REF);
        return false;
    }
    if (IsArray())
        return false;
    if (Data_type == VAR_AREFERENCE && storm::script::Numbers::wide())
    {
        // Caribbean Legend negates only the value an attribute holds: one that holds text is refused
        const ATTRIBUTES *target = AttributesClass ? AReferenceTarget() : nullptr;
        const auto *held = target ? static_cast<const DATA *>(target->GetHeld()) : nullptr;
        if (held == nullptr)
        {
            pVCompiler->SetError("'-' is not defined for aref; the value is left");
            return false;
        }
        const std::unique_ptr<VDATA> copy = held->Clone();
        ClearType();
        Copy(static_cast<DATA *>(copy.get()));
        return Inverse();
    }
    switch (Data_type)
    {
    case VAR_INTEGER:
        lValue = storm::script::Numbers::subInt(0, lValue);
        break;
    case VAR_FLOAT:
        fValue = -fValue;
        break;
    }
    return true;
}

bool DATA::Power(DATA *pV)
{
    int64_t lV;
    if (pV->GetType() != VAR_INTEGER)
    {
        Error("bad power argument");
        return false;
    }
    pV->Get(lV);
    return RaiseTo(lV);
}

bool DATA::RaiseTo(int64_t Deg)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->RaiseTo(Deg);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (IsArray())
        return false;

    int64_t n;
    int64_t lBase;

    switch (Data_type)
    {
    case VAR_INTEGER:
        if (Deg == 0)
        {
            lValue = 1;
            return true;
        }
        lBase = lValue;
        if (Deg > 0)
        {
            for (n = (Deg - 1); n > 0; --n)
                lValue = storm::script::Numbers::mulInt(lValue, lBase);
        }
        else if (lBase == 0 && Deg < -1)
        {
            Error("Divide by zero");
            return false;
        }
        else
            lValue = storm::script::Numbers::powerNegative(lBase, Deg);
        break;
    case VAR_FLOAT:
        if (Deg == 0)
        {
            fValue = 1;
            return true;
        }
        fValue = storm::script::Numbers::powerFloat(fValue, Deg);
        break;
    }
    return true;
}

namespace
{
storm::script::Operand OperandOf(S_TOKEN_TYPE type)
{
    using storm::script::Operand;
    switch (type)
    {
    case VAR_INTEGER:
        return Operand::Int;
    case VAR_FLOAT:
        return Operand::Float;
    case VAR_STRING:
        return Operand::Text;
    case VAR_AREFERENCE:
        return Operand::Attribute;
    case VAR_PTR:
        return Operand::Pointer;
    default:
        return Operand::Other;
    }
}

const char *OperationName(storm::script::Arithmetic operation)
{
    switch (operation)
    {
    case storm::script::Arithmetic::Add:
        return "+";
    case storm::script::Arithmetic::Subtract:
        return "-";
    case storm::script::Arithmetic::Multiply:
        return "*";
    case storm::script::Arithmetic::Divide:
        return "/";
    }
    return "?";
}
} // namespace

bool DATA::Arithmetic(storm::script::Arithmetic operation, DATA *pV, bool compound)
{
    using storm::script::ArithmeticRule;
    using storm::script::Numbers;
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Arithmetic(operation, pV, compound);
        }
        Error(UNINIT_REF);
        return false;
    }
    const char *name = OperationName(operation);
    if (IsArray() || pV == nullptr)
        return OperationRefused(name, pV);
    pV = pV->GetVarPointer();
    if (pV == nullptr)
        return OperationRefused(name, pV);

    const S_TOKEN_TYPE left_type = Data_type;
    const auto left = OperandOf(Data_type);
    const auto right = OperandOf(pV->Data_type);
    bool done = false;
    switch (Numbers::wide() ? WideArithmetic(operation, left, right, compound)
                            : NarrowArithmetic(operation, left, right))
    {
    case ArithmeticRule::Ints:
        done = IntArithmetic(operation, pV->lValue);
        break;
    case ArithmeticRule::Floats:
        done = FloatArithmetic(operation, *pV);
        break;
    case ArithmeticRule::Concatenate:
        done = Concatenate(*pV);
        break;
    case ArithmeticRule::Attribute:
        done = AttributeArithmetic(operation, *pV, compound);
        break;
    case ArithmeticRule::Refused:
        return OperationRefused(name, pV);
    }
    // `int i; i -= 0.5;` computes in the float and keeps the variable an int, as Caribbean Legend converts it back
    if (done && compound && Numbers::wide() && Data_type != left_type)
        return Convert(left_type);
    return done;
}

bool DATA::IntArithmetic(storm::script::Arithmetic operation, int64_t right)
{
    using storm::script::Arithmetic;
    using storm::script::Numbers;
    switch (operation)
    {
    case Arithmetic::Add:
        lValue = Numbers::addInt(lValue, right);
        break;
    case Arithmetic::Subtract:
        lValue = Numbers::subInt(lValue, right);
        break;
    case Arithmetic::Multiply:
        lValue = Numbers::mulInt(lValue, right);
        break;
    case Arithmetic::Divide:
        if (right == 0)
        {
            Error("Divide by zero");
            return false;
        }
        lValue = Numbers::divInt(lValue, right);
        break;
    }
    return true;
}

bool DATA::FloatArithmetic(storm::script::Arithmetic operation, const DATA &right)
{
    using storm::script::Arithmetic;
    using storm::script::Numbers;
    const bool int_right = right.Data_type == VAR_INTEGER;
    if (operation == Arithmetic::Divide && (int_right ? right.lValue == 0 : Numbers::zeroDivisor(right.fValue)))
    {
        Error("Divide by zero");
        return false;
    }
    if (Data_type == VAR_INTEGER)
        Convert(VAR_FLOAT);
    const double value = int_right ? Numbers::toFloat(right.lValue) : right.fValue;
    switch (operation)
    {
    case Arithmetic::Add:
        fValue = Numbers::addFloat(fValue, value);
        break;
    case Arithmetic::Subtract:
        fValue = Numbers::subFloat(fValue, value);
        break;
    case Arithmetic::Multiply:
        fValue = Numbers::mulFloat(fValue, value);
        break;
    case Arithmetic::Divide:
        fValue = Numbers::divFloat(fValue, value);
        break;
    }
    return true;
}

std::optional<std::string> DATA::OperandText(DATA &right)
{
    switch (right.Data_type)
    {
    case VAR_STRING:
        return right.sValue;
    case VAR_INTEGER:
        return std::to_string(right.lValue);
    case VAR_FLOAT:
        return storm::script::Numbers::appendText(right.fValue);
    case VAR_PTR:
        return std::to_string(right.pValue);
    case VAR_AREFERENCE:
        // an attribute without text adds nothing (a node made for its children has an empty one)
        if (!right.AttributesClass || !right.AReferenceTarget() || !right.AttributesClass->HasValue() ||
            right.AttributesClass->GetValue().empty())
            return std::nullopt;
        return right.AttributesClass->GetValue();
    default:
        return std::nullopt;
    }
}

bool DATA::Concatenate(DATA &right)
{
    const auto text = OperandText(right);
    if (!text)
        return true;
    if (Data_type != VAR_STRING)
        Convert(VAR_STRING);
    Set(sValue + *text);
    return true;
}

bool DATA::AttributeArithmetic(storm::script::Arithmetic operation, DATA &right, bool compound)
{
    // An attribute holding a value (`:=`) takes part with that value; one holding text: + appends it, - * / refuse it.
    // The left one is the target of `a.b op= x` (or an aref in an expression, whose value is then the result).
    DATA &attribute = Data_type == VAR_AREFERENCE ? *this : right;
    if (attribute.AttributesClass == nullptr && operation != storm::script::Arithmetic::Add)
        return OperationRefused(OperationName(operation), &right);
    ATTRIBUTES *target = attribute.AReferenceTarget();
    if (target == nullptr)
        return false;
    if (const auto *held = static_cast<const DATA *>(target->GetHeld()))
    {
        // a copy: for an aref operand Caribbean Legend computes in the held value itself (`x = r * k` changes r's
        // attribute there); no script relies on it
        const std::unique_ptr<VDATA> copy = held->Clone();
        auto &value = static_cast<DATA &>(*copy);
        if (&attribute == &right)
            return Arithmetic(operation, &value, compound);
        if (!value.Arithmetic(operation, &right, compound))
            return false;
        if (compound)
            target->Hold(value);
        else
        {
            ClearType();
            Copy(&value);
        }
        return true;
    }
    if (operation != storm::script::Arithmetic::Add)
        return OperationRefused(OperationName(operation), &right);
    if (&attribute == &right)
        return Concatenate(right);
    if (const auto text = OperandText(right))
        target->SetValue((target->HasValue() ? target->GetValue() : std::string()) + *text);
    return true;
}

bool DATA::Modul(DATA *pV)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Modul(pV);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (IsArray())
        return false;
    if (pV == nullptr)
        return false;
    pV = pV->GetVarPointer();
    if (pV == nullptr)
        return false;
    switch (Data_type)
    {
    case VAR_INTEGER:
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            if (pV->lValue == 0)
            {
                Error("Divide by zero");
                return false;
            }
            lValue = storm::script::Numbers::modInt(lValue, pV->lValue);
            break;
        case VAR_FLOAT:
            if (storm::script::Numbers::zeroDivisor(pV->fValue))
            {
                Error("Divide by zero");
                return false;
            }
            // the divisor is floored to an int, which may be 0 for a nonzero float
            if (const auto divisor = storm::script::Numbers::toInt(std::floor(pV->fValue)); divisor != 0)
                lValue = storm::script::Numbers::modInt(lValue, divisor);
            else
            {
                Error("Divide by zero");
                return false;
            }
            break;
        default:
            return false;
        }
        break;
    case VAR_FLOAT:
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            if (pV->lValue == 0)
            {
                Error("Divide by zero");
                return false;
            }
            fValue = storm::script::Numbers::divFloat(fValue, storm::script::Numbers::toFloat(pV->lValue));
            fValue = std::floor(fValue);
            break;
        case VAR_FLOAT:
            if (storm::script::Numbers::zeroDivisor(pV->fValue))
            {
                Error("Divide by zero");
                return false;
            }
            fValue = storm::script::Numbers::divFloat(fValue, pV->fValue);
            fValue = std::floor(fValue);
            break;
        default:
            return false;
        }
        break;
    default:
        return false;
    }
    return true;
}

// copy data from pV variable to this variable
// arrays must be the same type and size
bool DATA::CopyAny(DATA *pV)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Copy(pV);
        }
        if (pV != nullptr)
        {
            if (pV->GetType() == VAR_REFERENCE)
            {
                SetReference(pV->GetVarPointer());
                return true;
            }
            if (pV->GetType() == VAR_OBJECT)
            {
                SetReference(pV->GetVarPointer());
                return true;
            }
        }
        Error(UNINIT_REF);
        return false;
    }

    if (pV == nullptr)
    {
        Error("Invalid DATA in copy operation");
        return false;
    }
    if (pV->IsReference() && !pV->IsArray()) // an array of references copies as any array
    {
        if (Data_type == VAR_REFERENCE)
        {
            SetReference(pV->GetReference());
            return true;
        }
        if (Data_type == UNKNOWN) // stack
        {
            SetType(VAR_REFERENCE);
            SetReference(pV->GetReference());
            return true;
        }
        pV = pV->GetReference();
        if (pV == nullptr)
        {
            Error("Invalid reference v in copy operation");
            return false;
        }
    }

    if (Data_type == UNKNOWN && pV->IsArray())
    {
        // a fresh value (stack slot, expression register, return value) takes the whole array
        Data_type = pV->Data_type;
        bArray = true;
        Number_of_elements = pV->Number_of_elements;
        ArrayPTR = pV->ArrayPTR;
        return true;
    }
    if (IsArray() && !pV->IsArray())
    {
        Error("Incorrect copy from single to array");
        return false;
    }
    if (!IsArray() && pV->IsArray())
    {
        Error("Incorrect copy from array to single");
        return false;
    }

    if (IsArray())
    {
        if (Data_type != pV->Data_type)
        {
            Error("Can't copy two arrays with different data type");
            return false;
        }
        // the destination takes the source's size, as Caribbean Legend does
        Number_of_elements = pV->Number_of_elements;
        ArrayPTR = pV->ArrayPTR;
        return true;
    }

    switch (pV->Data_type)
    {
    case VAR_INTEGER:
        SetInteger(pV->lValue);
        break;
    case VAR_PTR:
        SetPtr(pV->pValue);
        break;
    case VAR_FLOAT:
        SetFloat(pV->fValue);
        break;
    case VAR_STRING:
        SetText(pV->sValue);
        break;
    case VAR_FREF:
        SetFref(pV->sValue);
        break;
    case VAR_OBJECT:
        Set(pV->object_id);

        if (Data_type == VAR_REFERENCE)
        {
            auto *pVV = GetVarPointer();
            if (pVV == nullptr)
            {
                Error(UNINIT_REF);
                return false;
            }
            if (pVV->AttributesClass == nullptr)
            {
                if (pV->AttributesClass != nullptr)
                {
                    Assert(&pV->AttributesClass->GetStringCodec() == pVCompiler->GetVSC());
                    pVV->AttributesClass = new ATTRIBUTES(pV->AttributesClass->Copy());
                }
                else
                {
                    pVV->AttributesClass = new ATTRIBUTES(*pVCompiler->GetVSC());
                }
            }
            else if (pV->AttributesClass != nullptr) {
                Assert(&pV->AttributesClass->GetStringCodec() == pVCompiler->GetVSC());
                *pVV->AttributesClass = pV->AttributesClass->Copy();
            }

        }
        else
        {
            if (Data_type == VAR_AREFERENCE)
            {
                AttributesClass = pV->AttributesClass;
                if (AttributesClass)
                    arefHandle_ = AttributesClass->GetHandle();
            }
            else
            {
                if (AttributesClass == nullptr) {
                    if (pV->AttributesClass != nullptr) {
                        Assert(&pV->AttributesClass->GetStringCodec() == pVCompiler->GetVSC());
                        AttributesClass = new ATTRIBUTES(pV->AttributesClass->Copy());
                    }
                    else {
                        AttributesClass = new ATTRIBUTES(*pVCompiler->GetVSC());
                    }
                }
                else if (pV->AttributesClass != nullptr) {
                    Assert(&pV->AttributesClass->GetStringCodec() == pVCompiler->GetVSC());
                    *AttributesClass = pV->AttributesClass->Copy();
                }
            }
        }
        break;
    case VAR_AREFERENCE:
        if (Data_type == UNKNOWN)
        {
            SetType(VAR_AREFERENCE);
            CopyAReference(*pV);
            object_id = pV->object_id;
            break;
        }
        if (Data_type != VAR_AREFERENCE)
        {
            Error("invalid aref usage");
            return false;
        }
        CopyAReference(*pV);
        object_id = pV->object_id;
        break;

    case VAR_REFERENCE:
        if (Data_type == UNKNOWN)
        {
            SetType(VAR_REFERENCE);
            SetReference(pV->GetVarPointer());
            break;
        }
        if (Data_type != VAR_REFERENCE)
        {
            Error("invalid ref usage");
            return false;
        }
        break;

    default:
        Error("Unknown data type");
        return false;
    }
    return true;
}

// copy data from pV array on index to this single variable
bool DATA::Copy(DATA *pV, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->Copy(pV, index);
        }
        Error(UNINIT_REF);
        return false;
    }


    if (pV == nullptr)
    {
        Error("Invalid DATA in copy operation");
        return false;
    }
    if (pV->IsReference())
    {
        pV = pV->GetReference();
        if (pV == nullptr)
        {
            Error("Invalid reference v in copy operation");
            return false;
        }
    }
    if (IsArray())
    {
        Error("Incorrect copy from single element to array");
        return false;
    }

    if (!pV->IsArray())
    {
        Error("Incorrect copy: using index on single variable");
        return false;
    }

    if (index >= pV->GetElementsNum())
    {
        Error("Incorrect copy: invalid index");
        return false;
    }

    return Copy(&pV->ArrayPTR[index]);


}

bool DATA::CopyOnElement(DATA *pV, uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->CopyOnElement(pV, index);
        }
        Error(UNINIT_REF);
        return false;
    }

    if (pV == nullptr)
    {
        Error("Invalid DATA in copy operation");
        return false;
    }

    if (pV->IsReference())
    {
        pV = pV->GetReference();
        if (pV == nullptr)
        {
            Error("Invalid reference v in copy operation");
            return false;
        }
    }

    if (Data_type != pV->GetType())
    {
        Error("Incorrect copy: different types");
        return false;
    }

    if (!IsArray())
    {
        Error("Incorrect copy: using index on single variable");
        return false;
    }

    if (pV->IsArray())
    {
        Error("Incorrect copy: using array as single");
        return false;
    }

    if (index >= GetElementsNum())
    {
        Error("Incorrect copy: invalid index");
        return false;
    }
    return ArrayPTR[index].Copy(pV);
}

ATTRIBUTES *DATA::GetAClass()
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->GetAClass();
        }
        Error(UNINIT_REF);
        return nullptr;
    }
    if (Data_type == VAR_AREFERENCE)
        return AReferenceTarget();
    if (AttributesClass == nullptr)
        AttributesClass = new ATTRIBUTES(pVCompiler->GetVSC());
    return AttributesClass;
}

ATTRIBUTES *DATA::GetAClass(uint32_t index)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->GetAClass(index);
        }
        Error(UNINIT_REF);
        return nullptr;
    }
    if (!IsArray())
    {
        Error("Incorrect copy: using index on single variable");
        return nullptr;
    }
    if (index >= GetElementsNum())
    {
        Error("Incorrect copy: invalid index");
        return nullptr;
    }

    return ArrayPTR[index].GetAClass();
}

DATA *DATA::GetArrayElement(uint32_t index)
{
    if (!bArray)
    {
        Error(INDEX_ON_SINGLE);
        return nullptr;
    }
    if (index >= Number_of_elements)
    {
        BadIndex(index, Number_of_elements);
        return nullptr;
    }
    return &ArrayPTR[index];
}

void DATA::SetVCompiler(VIRTUAL_COMPILER *pVC)
{
    pVCompiler = pVC;
    if (bArray)
    {
        for (uint32_t n = 0; n < Number_of_elements; n++)
        {
            ArrayPTR[n].SetVCompiler(pVC);
        }
    }
}

DATA *DATA::GetReferencedVar()
{
    if (pReference)
    {
        return pReference->GetVarPointer();
    }
    Error(UNINIT_REF);
    return nullptr;
}

std::optional<bool> DATA::SameObject(DATA &left, DATA &right)
{
    struct Named
    {
        bool object = false;
        const ATTRIBUTES *attributes = nullptr; // null: an empty reference
    };
    const auto named = [](DATA &operand) {
        DATA *const value = operand.Data_type == VAR_REFERENCE && !operand.bArray
                                ? (operand.pReference ? operand.pReference->GetVarPointer() : nullptr)
                                : &operand;
        if (value == nullptr)
            return Named{true};
        if (value->bArray)
            return Named{};
        if (value->Data_type == VAR_OBJECT)
            return Named{true, value->GetAClass()};
        if (value->Data_type == VAR_AREFERENCE)
            return Named{true, value->AttributesClass ? value->AReferenceTarget() : nullptr};
        return Named{};
    };
    const Named first = named(left);
    const Named second = named(right);
    if (!first.object || !second.object)
        return std::nullopt;
    return first.attributes == second.attributes;
}

bool DATA::CompareAndSetResult(DATA *pV, S_TOKEN_TYPE op)
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->CompareAndSetResult(pV, op);
        }
        Error(UNINIT_REF);
        return false;
    }
    if (IsArray())
        return false;
    if (pV == nullptr)
        return false;
    pV = pV->GetVarPointer();
    if (pV == nullptr)
    {
        Set(0);
        return false;
    }

    if (Data_type == VAR_FREF || pV->GetType() == VAR_FREF)
    {
        // function references compare by function name
        const bool equal = (Data_type == VAR_FREF || Data_type == VAR_STRING) &&
                           (pV->GetType() == VAR_FREF || pV->GetType() == VAR_STRING) &&
                           storm::iEquals(sValue, pV->sValue);
        if (op != OP_BOOL_EQUAL && op != OP_NOT_EQUAL)
        {
            Error("function references can only be compared with == and !=");
            Set(0);
            return false;
        }
        ClearType();
        Set(static_cast<int32_t>(op == OP_BOOL_EQUAL ? equal : !equal));
        return true;
    }
    // Caribbean Legend compares a text with a number as two doubles; the narrow model converts the text to
    // the number's type
    const bool number_right = pV->GetType() == VAR_INTEGER || pV->GetType() == VAR_FLOAT;
    if (storm::script::Numbers::wide() && Data_type == VAR_STRING && number_right)
        SetFloat(storm::script::WideNumbers::comparedText(sValue));
    if (storm::script::Numbers::wide() && (Data_type == VAR_INTEGER || Data_type == VAR_FLOAT) &&
        pV->GetType() == VAR_STRING)
    {
        DATA number;
        number.SetVCompiler(pVCompiler); // SetFloat reports a NaN through the compiler
        number.SetFloat(storm::script::WideNumbers::comparedText(pV->sValue));
        return CompareAndSetResult(&number, op);
    }
    if (Data_type == VAR_STRING && pV->GetType() == VAR_INTEGER)
    {
        if (!Convert(VAR_INTEGER))
        {
            Set(0);
            return false;
        }
    }

    if (Data_type == VAR_STRING && pV->GetType() == VAR_FLOAT)
    {
        if (!Convert(VAR_FLOAT))
        {
            Set(0);
            return false;
        }
    }

    switch (Data_type)
    {
    case VAR_PTR:
        Convert(VAR_INTEGER);
    case VAR_INTEGER:
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            switch (op)
            {
            case VAR_PTR:
                pV->Convert(VAR_INTEGER);
            case OP_BOOL_EQUAL:
                if (lValue == pV->lValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER:
                if (lValue > pV->lValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER_OR_EQUAL:
                if (lValue >= pV->lValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER:
                if (lValue < pV->lValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER_OR_EQUAL:
                if (lValue <= pV->lValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_NOT_EQUAL:
                if (lValue != pV->lValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_AND:
                if (lValue != 0 && pV->lValue != 0)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_OR:
                if (lValue != 0 || pV->lValue != 0)
                    Set(1);
                else
                    Set(0);
                break;
            }
            break;

        case VAR_FLOAT:
            switch (op)
            {
            case OP_BOOL_EQUAL:
                if (storm::script::Numbers::equalFloat(storm::script::Numbers::toFloat(lValue), pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER:
                if (storm::script::Numbers::toFloat(lValue) > pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER_OR_EQUAL:
                if (storm::script::Numbers::toFloat(lValue) >= pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER:
                if (storm::script::Numbers::toFloat(lValue) < pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER_OR_EQUAL:
                if (storm::script::Numbers::toFloat(lValue) <= pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_NOT_EQUAL:
                if (!storm::script::Numbers::equalFloat(storm::script::Numbers::toFloat(lValue), pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_AND:
                if (lValue != 0 && storm::script::Numbers::boolOperand(pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_OR:
                if (lValue != 0 || storm::script::Numbers::boolOperand(pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            }
            break;
        default:
            Set(0);
            return false;
        }
        break;
    case VAR_FLOAT:
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            switch (op)
            {
            case OP_BOOL_EQUAL:
                if (storm::script::Numbers::equalFloat(fValue, storm::script::Numbers::toFloat(pV->lValue)))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER:
                if (fValue > storm::script::Numbers::toFloat(pV->lValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER_OR_EQUAL:
                if (fValue >= storm::script::Numbers::toFloat(pV->lValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER:
                if (fValue < storm::script::Numbers::toFloat(pV->lValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER_OR_EQUAL:
                if (fValue <= storm::script::Numbers::toFloat(pV->lValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_NOT_EQUAL:
                if (!storm::script::Numbers::equalFloat(fValue, storm::script::Numbers::toFloat(pV->lValue)))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_AND:
                if (storm::script::Numbers::boolOperand(fValue) && pV->lValue != 0)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_OR:
                if (storm::script::Numbers::boolOperand(fValue) || pV->lValue != 0)
                    Set(1);
                else
                    Set(0);
                break;
            }
            break;
        case VAR_FLOAT:
            switch (op)
            {
            case OP_BOOL_EQUAL:
                if (storm::script::Numbers::equalFloat(fValue, pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER:
                if (fValue > pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_GREATER_OR_EQUAL:
                if (fValue >= pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER:
                if (fValue < pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_LESSER_OR_EQUAL:
                if (fValue <= pV->fValue)
                    Set(1);
                else
                    Set(0);
                break;
            case OP_NOT_EQUAL:
                if (!storm::script::Numbers::equalFloat(fValue, pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_AND:
                if (storm::script::Numbers::boolOperand(fValue) && storm::script::Numbers::boolOperand(pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            case OP_BOOL_OR:
                if (storm::script::Numbers::boolOperand(fValue) || storm::script::Numbers::boolOperand(pV->fValue))
                    Set(1);
                else
                    Set(0);
                break;
            }
            break;
        default:
            Set(0);
            return false;
        }
        break;
    case VAR_STRING:
        switch (pV->GetType())
        {
        case VAR_STRING:
            switch (op)
            {
            case OP_BOOL_EQUAL:
                Set(static_cast<int32_t>(storm::iEquals(sValue, pV->sValue)));
                break;
            case OP_GREATER:
                Set(static_cast<int32_t>(storm::iGreater(sValue, pV->sValue)));
                break;
            case OP_GREATER_OR_EQUAL:
                Set(static_cast<int32_t>(storm::iGreaterOrEqual(sValue, pV->sValue)));
                break;
            case OP_LESSER:
                Set(static_cast<int32_t>(storm::iLess(sValue, pV->sValue)));
                break;
            case OP_LESSER_OR_EQUAL:
                Set(static_cast<int32_t>(storm::iLessOrEqual(sValue, pV->sValue)));
                break;
            case OP_NOT_EQUAL:
                Set(static_cast<int32_t>(!storm::iEquals(sValue, pV->sValue)));
                break;
            case OP_BOOL_AND:
            case OP_BOOL_OR:
                Error("bool operation on string");
                return false;
            }

            break;
        default:
            Set(0);
            return false;
        }
        break;
    default:
        return false;
    }
    return false;
}

bool DATA::BoolConvert()
{
    if (Data_type == VAR_REFERENCE)
    {
        if (pReference)
        {
            return pReference->BoolConvert();
        }
        Error(UNINIT_REF);
        return false;
    }
    if (IsArray())
        return false;
    switch (Data_type)
    {
    case VAR_INTEGER:
        if (lValue != 0)
            Set(1);
        else
            Set(0);
        break;
    case VAR_FLOAT:
        if (storm::script::Numbers::boolOperand(fValue))
            Set(1);
        else
            Set(0);
        break;
    case VAR_STRING:
        Set(static_cast<int32_t>(!sValue.empty()));
        break;
    case VAR_PTR:
        if (pValue != 0)
            Set(1);
        else
            Set(0);
        break;
    default:

        return false;
    }
    return true;
}

bool DATA::RefConvert()
{
    if (Data_type != VAR_REFERENCE)
        return false;
    if (IsArray())
        return false;
    if (!pReference)
    {
        Error(UNINIT_REF);
        return false;
    }
    auto *const pV = pReference->GetVarPointer();
    if (!pV)
    {
        Error(UNINIT_REF);
        return false;
    }
    ClearType();
    Copy(pV);
    return true;
}

void DATA::BadIndex(uint32_t index, uint32_t array_size)
{
    char buffer[MAX_PATH];
    sprintf_s(buffer, "invalid index %d [size:%d]", index, array_size);
    Error(buffer);
}

int32_t DATA::GetInt()
{
    // natives read arguments through these getters: convert numbers and text by the value's type
    // (CL passes ints where floats are declared, e.g. Degree2Radian(14))
    switch (Data_type)
    {
    case VAR_FLOAT:
        return storm::script::toNativeInt(storm::script::Numbers::toInt(fValue));
    case VAR_STRING:
        return static_cast<int32_t>(strtoll(sValue.c_str(), nullptr, 10));
    case VAR_REFERENCE:
        return pReference ? pReference->GetInt() : storm::script::toNativeInt(lValue);
    default:
        return storm::script::toNativeInt(lValue);
    }
}

uintptr_t DATA::GetPtr()
{
    return pValue;
}

float DATA::GetFloat()
{
    switch (Data_type)
    {
    case VAR_INTEGER:
        return storm::script::toNativeFloat(storm::script::Numbers::toFloat(lValue));
    case VAR_STRING:
        return static_cast<float>(atof(sValue.c_str()));
    case VAR_REFERENCE:
        return pReference ? pReference->GetFloat() : storm::script::toNativeFloat(fValue);
    default:
        return storm::script::toNativeFloat(fValue);
    }
}

const char *DATA::GetString()
{
    return sValue.c_str();
}

entid_t DATA::GetEntityID()
{
    return object_id;
}
