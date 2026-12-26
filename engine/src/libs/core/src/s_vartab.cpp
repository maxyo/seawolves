#include "s_vartab.h"

VarInfo::VarInfo() : name(), type(TVOID), value(), elements(0), segment_id(INVALID_SEGMENT_ID)
{
}

VarInfo::VarInfo(const VarInfo &other)
    : name(other.name), type(other.type), value(), elements(other.elements), array(other.array),
      segment_id(other.segment_id)
{
}

VarInfo &VarInfo::operator=(const VarInfo &other)
{
    if (this != &other)
    {
        name = other.name;
        type = other.type;
        value = {};
        elements = other.elements;
        array = other.array;
        segment_id = other.segment_id;
    }

    return *this;
}

VarTable::~VarTable()
{
    Release();
}

size_t VarTable::AddVar(const VarInfo &vi)
{
    if (vi.name.empty())
    {
        return INVALID_VAR_CODE;
    }

    auto result = hash_table_.try_emplace(vi.name, vars_.size()); // find or create index
    auto var_index = result.first->second;
    bool is_new = result.second;

    if (is_new) // newly created var, add to table
    {
        vars_.push_back(vi);
        values_.push_back(nullptr);
    }

    auto &var = vars_[var_index];

    if (!is_new)
    {
        if (var.segment_id != INVALID_SEGMENT_ID) // variable already loaded
        {
            return INVALID_VAR_CODE;
        }

        var = vi; // variable exists, but was unloaded, copy data
    }

    var.value = std::make_unique<DATA>();
    var.value->SetVCompiler(vc_);
    if (var.elements == 0 || (var.array && var.elements == 1))
    {
        var.value->SetType(var.type); // "type name[]": an array sized at run time
        var.value->SetArraySize(static_cast<uint32_t>(var.elements));
    }
    else
        var.value->SetType(var.type, var.elements);
    var.value->SetGlobalVarTableIndex(var_index); // todo change to size_t
    // a declaration may name no segment: not loaded, as GetVar has it
    values_[var_index] = var.segment_id == INVALID_SEGMENT_ID ? nullptr : var.value.get();

    return var_index;
}

const VarInfo *VarTable::GetVar(size_t var_index) const
{
    if (var_index >= vars_.size())
    {
        return nullptr;
    }

    if (vars_[var_index].segment_id == INVALID_SEGMENT_ID)
    {
        return nullptr;
    }

    return &vars_[var_index];
}

const VarInfo *VarTable::GetVarX(size_t var_index) const
{
    if (var_index >= vars_.size())
    {
        return nullptr;
    }

    return &vars_[var_index];
}

void VarTable::InvalidateBySegmentID(uint32_t segment_id)
{
    for (size_t n = 0; n < vars_.size(); n++)
    {
        if (vars_[n].segment_id == segment_id)
        {
            vars_[n].segment_id = INVALID_SEGMENT_ID; // hash is not deleted from table
            values_[n] = nullptr;
        }
    }
}

size_t VarTable::FindVar(std::string_view var_name) const
{
    auto result = hash_table_.find(var_name);

    if (result == hash_table_.end())
    {
        return INVALID_VAR_CODE;
    }

    return result->second;
}

bool VarTable::SetElementsNum(size_t var_index, size_t elements_num)
{
    if (var_index >= vars_.size())
    {
        return false;
    }

    if (!vars_[var_index].value->IsArray())
    {
        return false;
    }

    vars_[var_index].elements = elements_num;
    return true;
}

void VarTable::Release()
{
    vars_.clear();
    values_.clear();
    hash_table_.clear();
}
