#pragma once

#include "token.h"

#include <deque>
#include <memory>
#include <optional>
#include <string>
#include "v_data.h"
#include "script_arithmetic.hpp"
#include "script_value.hpp"

class VIRTUAL_COMPILER
{
  public:
    virtual void SetError(const char *data_PTR, ...){};

    virtual void SetWarning(const char *data_PTR, ...){};

    // An error that may repeat at one instruction: reported every time, its log line written once per instruction
    // and text.
    virtual void SetRepeatedError(const char *text)
    {
        SetError("%s", text);
    }

    virtual VSTRING_CODEC *GetVSC()
    {
        return nullptr;
    }
};


class COMPILER;
namespace storm::save
{
class StateWriter;
}

// The elements of an array: a deque, so that growing the array (`+=`, SetArraySize, `@a = n`) never moves an element
// and a `ref` to one stays valid; held through a pointer because the standard library takes a deque of a complete type
// only, and DATA holds its own elements. Defined in data.cpp.
class ArrayElements
{
  public:
    ArrayElements();
    ArrayElements(const ArrayElements &other);
    ArrayElements(ArrayElements &&other) noexcept;
    ArrayElements &operator=(const ArrayElements &other);
    ArrayElements &operator=(ArrayElements &&other) noexcept;
    ~ArrayElements();
    DATA &operator[](size_t index);
    [[nodiscard]] size_t size() const;
    void clear();
    void resize(size_t size);
    DATA &emplace_back(S_TOKEN_TYPE type);
    DATA &back();

  private:
    std::unique_ptr<std::deque<DATA>> elements_; // null while empty
};

class DATA final : public VDATA
{
    friend COMPILER;
    friend storm::save::StateWriter;
    friend ATTRIBUTES; // Hold renders the value it copies

    // What a push, a copy of a number and an attribute reference touch comes first, in one cache line.
    VIRTUAL_COMPILER *pVCompiler;
    S_TOKEN_TYPE Data_type;
    uint32_t Number_of_elements;
    bool bArray;
    bool bEntity;
    uint32_t nGlobalVarTableIndex;

  public:
    ATTRIBUTES *AttributesClass;

  private:
    DATA *pReference;
    // Wide for every game; the number model keeps them within int32 and float32 where it is narrow (script_numbers.hpp).
    int64_t lValue;
    double fValue;
    std::string sValue;
    uintptr_t pValue;
    entid_t object_id;
    ATTRIBUTES::Handle arefHandle_{}; // an aref's AttributesClass, which it does not own
    ArrayElements ArrayPTR; // empty unless bArray

    void CopyAReference(const DATA &from)
    {
        AttributesClass = from.AttributesClass;
        arefHandle_ = from.arefHandle_;
    }

  public:
    // An aref's attribute; nullptr, reported as a script error, when the aref is unset or names an attribute that
    // was deleted since (DeleteAttribute, a branch replaced by a copy, a destroyed object).
    ATTRIBUTES *AReferenceTarget();
    [[nodiscard]] bool AReferenceDangling() const
    {
        return Data_type == VAR_AREFERENCE && AttributesClass != nullptr && !ATTRIBUTES::IsAlive(arefHandle_);
    }
    DATA *GetReference() override
    {
        return pReference;
    }
    void SetReference(DATA *pRef) override;
    void SetAReference(ATTRIBUTES *pARef) override;
    void SetVCompiler(VIRTUAL_COMPILER *pVC);
    DATA();
    DATA(const DATA &);
    DATA(DATA &&) noexcept(false);
    DATA &operator=(const DATA &);
    DATA(S_TOKEN_TYPE _element_type);
    DATA(uint32_t num_of_elements, S_TOKEN_TYPE _element_type);
    ~DATA() override;
    [[nodiscard]] std::unique_ptr<VDATA> Clone() const override;
    void Set(int32_t value) override
    {
        SetInteger(value);
    }
    void SetInteger(int64_t value)
    {
        if (Data_type == VAR_REFERENCE || bArray)
        {
            SetThroughReference(value);
            return;
        }
        Data_type = VAR_INTEGER;
        lValue = value;
    }
    void SetPtr(uintptr_t value) override;
    bool GetPtr(uintptr_t &value) override;

    void Set(float value) override;
    void SetFloat(double value);
    void Set(std::string value) override;
    // As Set(std::string), into the storage the value already has.
    void SetText(std::string_view value);
    void Set(const char* value) override;
    void Set(const char *attribute_name, const char *attribute_value) override;
    bool Get(int32_t &value) override;
    bool Get(float &value) override;
    // the slot itself, for the VM's own readers (natives get the 32-bit forms)
    bool Get(int64_t &value);
    bool Get(double &value);
    bool Get(const char *&value) override;
    bool Get(const char *attribute_name, const char *&value) override;

    bool Set(int32_t value, uint32_t index) override;
    bool Set(float value, uint32_t index) override;
    bool SetInteger(int64_t value, uint32_t index);
    bool SetFloat(double value, uint32_t index);
    bool Set(const char *value, uint32_t index) override;

    bool Get(int32_t &value, uint32_t index) override;
    bool Get(float &value, uint32_t index) override;
    bool Get(const char *&value, uint32_t index) override;

    bool Set(const char *attribute_name, const char *attribute_value, uint32_t index) override;
    bool Get(const char *attribute_name, const char *&value, uint32_t index) override;

    void Set(entid_t eid) override;
    void Get(entid_t &eid);

    bool Set(entid_t eid, uint32_t index) override;

    ATTRIBUTES *GetAClass() override;
    ATTRIBUTES *GetAClass(uint32_t index) override;

    // SetType and ClearType are part of every stack push: inlined there whatever the compiler's size limits say.
    [[gnu::always_inline]] void SetType(S_TOKEN_TYPE type, uint32_t array_size = 1)
    {
        ClearType();
        Data_type = type;
        if (array_size > 1)
        {
            MakeArray(array_size);
            return;
        }
        Number_of_elements = 1;
    }
    // The variable becomes this integer: a reference or attribute reference it held is dropped, never written through
    // (the register `call name()` leaves its status in).
    void SetFresh(int32_t value)
    {
        ClearType();
        Set(value);
    }
    bool Convert(S_TOKEN_TYPE type);
    void Error(const char *);
    void ConversionError(S_TOKEN_TYPE type);
    // A refused arithmetic operation, reported; always false.
    bool OperationRefused(const char *operation, const DATA *right);
    DATA *GetArrayElement(uint32_t index) override;

    S_TOKEN_TYPE GetType()
    {
        return Data_type;
    };
    uint32_t GetElementsNum() override;
    void SetElementsNum(uint32_t asize) override;
    // makes this an array of `size` elements of its type (also 0 or 1 element)
    void SetArraySize(uint32_t size);
    // function reference: the function's name, empty for a null reference
    void SetFref(std::string name);
    // null reference, attribute reference or function reference
    bool IsNull();
    // value of the referenced variable, an attribute reference's attribute value as a string
    bool Truth();

    bool IsArray() override
    {
        return bArray;
    };
    // The elements of this variable itself; GetElementsNum of a `ref` follows the reference
    // (an array of refs answers 0 there).
    uint32_t GetArraySize() const
    {
        return bArray ? Number_of_elements : 1;
    }
    bool IsReference() override
    {
        return Data_type == VAR_REFERENCE;
    }
    bool IsAReference() override
    {
        return Data_type == VAR_AREFERENCE;
    }
    bool IsObject() override
    {
        return Data_type == VAR_OBJECT;
    }
    // The variable itself, or the one a chain of references ends at (nullptr: an unset reference, reported).
    DATA *GetVarPointer() override
    {
        return Data_type != VAR_REFERENCE || bArray ? this : GetReferencedVar(); // an array of refs is a variable
    }
    [[gnu::always_inline]] void ClearType()
    {
        if (Data_type != VAR_AREFERENCE)
        {
            delete AttributesClass;
        }
        AttributesClass = nullptr;
        Data_type = UNKNOWN;
        pReference = nullptr;
        sValue.clear();
        if (bArray) [[unlikely]] // a register or stack slot that held an array (array literals and returns)
        {
            bArray = false;
            ArrayPTR.clear();
            Number_of_elements = 1;
        }
    }

    entid_t GetObjectIDPTR() override
    {
        return object_id;
    }

    // operations
    bool Inc() override;
    bool Dec() override;
    // Most copies move a number between the stack, a register and a local: those are done here.
    bool Copy(DATA *pV) override
    {
        if (pV && !bArray && !pV->bArray &&
            (Data_type == UNKNOWN || Data_type == VAR_INTEGER || Data_type == VAR_FLOAT || Data_type == VAR_STRING))
        {
            if (pV->Data_type == VAR_INTEGER)
            {
                Data_type = VAR_INTEGER;
                lValue = pV->lValue;
                return true;
            }
            if (pV->Data_type == VAR_FLOAT && pV->fValue == pV->fValue) // a NaN is reported by the full copy
            {
                Data_type = VAR_FLOAT;
                fValue = pV->fValue;
                return true;
            }
        }
        return CopyAny(pV);
    }
    bool Copy(DATA *pV, uint32_t index) override;
    bool CopyOnElement(DATA *pV, uint32_t index) override;
    bool Inverse() override;
    bool Power(DATA *pV) override;
    bool RaiseTo(int64_t Deg); // the exponent at the slot's width
    // + - * / with pV on the right; `compound` for `x op= pV` (README "Script arithmetic")
    bool Arithmetic(storm::script::Arithmetic operation, DATA *pV, bool compound);
    bool Modul(DATA *pV) override;
    bool Neg() override;
    bool CompareAndSetResult(DATA *pV, S_TOKEN_TYPE op);
    // Whether two objects, references or attribute references name the same object or attribute (README "Comparing
    // objects"); nullopt: one of them names a number, a text, a function or an array.
    static std::optional<bool> SameObject(DATA &left, DATA &right);

    bool BoolConvert();
    bool RefConvert();

    // The number or text this variable, or the one a reference leads to, holds.
    [[nodiscard]] storm::script::Value Plain() const
    {
        const DATA *from = this;
        while (from->Data_type == VAR_REFERENCE && !from->bArray && from->pReference != nullptr)
            from = from->pReference;
        storm::script::Value value;
        if (from->bArray)
            return value;
        if (from->Data_type == VAR_INTEGER)
            value = storm::script::Value::Integer(from->lValue);
        else if (from->Data_type == VAR_FLOAT)
            value = storm::script::Value::Number(from->fValue);
        else if (from->Data_type == VAR_STRING)
            value = storm::script::Value::Text(from->sValue);
        value.referenced = from != this;
        return value;
    }
    // variable = value, a number converted to the variable's type; false, nothing done: another type of either.
    bool Assign(const storm::script::Value &value)
    {
        DATA *into = this;
        while (into->Data_type == VAR_REFERENCE && !into->bArray && into->pReference != nullptr)
            into = into->pReference;
        if (into->bArray || (into != this && value.referenced)) // a reference assigned to a reference binds it
            return false;
        if (into->Data_type == VAR_INTEGER && value.IsNumber())
            into->lValue = value.type == VAR_INTEGER ? value.integer : storm::script::Numbers::toInt(value.number);
        else if (into->Data_type == VAR_FLOAT && value.IsNumber())
            into->fValue = value.AsFloat();
        else if (into->Data_type == VAR_STRING && value.type == VAR_STRING)
            into->sValue.assign(value.text);
        else
            return false;
        return true;
    }

    void BadIndex(uint32_t index, uint32_t array_size);

    int32_t GetInt() override;
    uintptr_t GetPtr() override;
    float GetFloat() override;
    const char *GetString() override;
    entid_t GetEntityID() override;

    void SetGlobalVarTableIndex(uint32_t index)
    {
        nGlobalVarTableIndex = index;
    };

    void Release();

  private:
    // For the VM's joined instructions, on a stack slot. A push deletes what the slot owned and leaves the number it
    // held last: a local variable declared without a value starts with it.
    [[nodiscard]] bool OwnsNothing() const
    {
        return !bArray && (AttributesClass == nullptr || Data_type == VAR_AREFERENCE);
    }
    // Leaves the number a push of the value would leave.
    void LeaveNumber(const storm::script::Value &value)
    {
        if (value.type == VAR_INTEGER)
            lValue = value.integer;
        else if (value.type == VAR_FLOAT)
            fValue = value.number;
    }
    // The same for an attribute reference.
    void LeaveAReference(const DATA &from)
    {
        arefHandle_ = from.arefHandle_;
        object_id = from.object_id;
    }
    // This value, `left`, becomes the result of an operation on it.
    void BecomeResult(const storm::script::Value &left, const storm::script::Value &result)
    {
        pReference = nullptr;
        LeaveNumber(left);
        LeaveNumber(result);
        Data_type = result.type;
    }

    // Cleared, then `value` (not this value's own text).
    void Become(const storm::script::Value &value)
    {
        ClearType();
        LeaveNumber(value);
        sValue.assign(value.text);
        Data_type = value.type;
    }

    bool IntArithmetic(storm::script::Arithmetic operation, int64_t right);
    bool FloatArithmetic(storm::script::Arithmetic operation, const DATA &right);
    // the text + appends for an operand: none for an attribute without a value
    std::optional<std::string> OperandText(DATA &right);
    bool Concatenate(DATA &right);
    bool AttributeArithmetic(storm::script::Arithmetic operation, DATA &right, bool compound);
    void SetThroughReference(int64_t value);
    bool CopyAny(DATA *pV);
    void MakeArray(uint32_t array_size);
    DATA *GetReferencedVar();
};

// DeleteEntity(&object): the entity the object names is erased (erase(id)) and the variable no longer names it.
template <class Erase> void DeleteScriptEntity(DATA &object, Erase &&erase)
{
    entid_t entity = invalid_entity;
    object.Get(entity); // a non-object reports a script error and keeps the entity invalid
    if (entity == invalid_entity)
        return;
    erase(entity);
    object.Set(invalid_entity);
}
