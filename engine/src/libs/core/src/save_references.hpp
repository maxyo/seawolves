#pragma once

// Where the script references of a save point.
//
// A save stores a `ref` as the global variable (and array element) it names, and an `aref` as the
// object that owns the attribute (a global object variable, or an object of a saved `new` array)
// plus the attribute's path. The script language does not track a `ref`: resizing an array or
// reloading a segment leaves every `ref` to it pointing at freed memory. A save visits every global
// variable, so it meets those pointers even when no script would use them again.
//
// A `ref` is therefore never followed. Before the variables are written, the index records the
// address of every global variable (an array also as a whole) and array element; a `ref` found
// there names the live variable that now occupies that address, which is also what a script
// reading it would get. An `aref` knows whether its attribute still lives
// (DATA::AReferenceDangling); only a live one is followed, up to its root to find the `new` array
// that owns it, and looked for among the attributes the saved objects own. A reference to nothing
// that can be saved is written as empty, with an error line.
//
// Arrays made by `new type[n]` belong to no variable: the ones a saved reference reaches (directly,
// through an `aref` into one of its objects, or through the references in another such array) are
// written after the globals as entries of their own, named so that no script can declare them, and
// their places are numbered from kNewArrayPlace on.
//
// The original engine walked up from the attribute through its parents instead
// (TraceARoot) and relied on Windows structured exceptions for the dangling case. Elsewhere
// that walk is a call through freed memory: the save crashed (Android, SIGSEGV in
// COMPILER::SaveVariable).

#include "attributes.h"
#include "s_vartab.h"

#include <algorithm>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace storm::save
{
inline constexpr uint32_t kNoElement = 0xffffffff;
// The place of the first saved `new` array; a program has fewer global variables.
inline constexpr uint32_t kNewArrayPlace = 0x40000000;
// The saved name of the `new` array at place kNewArrayPlace + n.
inline std::string NewArrayName(uint32_t n)
{
    return "#new " + std::to_string(n);
}

// A global variable, or one element of a global array.
struct VariablePlace
{
    uint32_t variable = 0;
    uint32_t element = kNoElement;
};

// An attribute of a saved object: a global object variable, or an object of a saved `new` array.
struct AttributePlace
{
    VariablePlace owner;
    std::string path; // "a.b.c" below the object's root attribute; empty for the root itself
    // An attribute on the way has name code 0. The save format has always written such a
    // reference as empty (TraceARoot, "fix crash at NewGame start"); files stay compatible.
    bool nameless = false;
};

class ReferenceIndex
{
  public:
    // `saved`: whether a variable enters the save; a reference to one that does not is saved empty.
    // `pool`: the arrays made by `new type[n]` (COMPILER::newArrays_).
    explicit ReferenceIndex(const VarTable &variables, const std::function<bool(const VarInfo &)> &saved = {},
                            std::deque<DATA> *pool = nullptr)
    {
        const auto count = static_cast<uint32_t>(variables.GetVarNum());
        for (uint32_t n = 0; n < count; ++n)
        {
            const VarInfo *info = variables.GetVarX(n);
            if (info == nullptr || info->value == nullptr || (saved && !saved(*info)))
                continue;
            DATA *value = info->value.get();
            Add(value, VariablePlace{n, kNoElement}); // a single value, or the whole array (makeref(r, array))
            if (!value->IsArray())
                continue;
            // The array as it is now: `@a = n` resizes it without its declaration.
            for (uint32_t i = 0; i < value->GetArraySize(); ++i)
                Add(value->GetArrayElement(i), VariablePlace{n, i});
        }
        if (pool != nullptr)
            IndexNewArrays(variables, saved, *pool);

        // Only attributes of saved objects can be saved as a reference target.
        unresolved_ = attributes_.size();
        for (uint32_t n = 0; n < count && unresolved_ != 0; ++n)
        {
            const VarInfo *info = variables.GetVarX(n);
            if (info == nullptr || info->value == nullptr || info->type != VAR_OBJECT || (saved && !saved(*info)))
                continue;
            VisitObjects(info->value.get(), n);
        }
        for (uint32_t n = 0; n < new_arrays_.size() && unresolved_ != 0; ++n)
            if (new_arrays_[n]->GetType() == VAR_OBJECT)
                VisitObjects(new_arrays_[n], kNewArrayPlace + n);

        // The objects' roots, for Locate.
        for (uint32_t n = 0; n < count; ++n)
            if (const VarInfo *info = variables.GetVarX(n);
                info != nullptr && info->value != nullptr && info->type == VAR_OBJECT && (!saved || saved(*info)))
                AddRoots(info->value.get(), n);
        for (uint32_t n = 0; n < new_arrays_.size(); ++n)
            if (new_arrays_[n]->GetType() == VAR_OBJECT)
                AddRoots(new_arrays_[n], kNewArrayPlace + n);
    }

    // Where any attribute of a saved object is (an attribute holding an aref, a posted event's attribute argument):
    // found from the attribute up, not indexed ahead as the targets of `aref` values are. Nothing for an attribute of
    // no saved object.
    std::optional<AttributePlace> Locate(const ATTRIBUTES *target) const
    {
        std::vector<const ATTRIBUTES *> steps;
        const ATTRIBUTES *root = target;
        for (; root->GetParent() != nullptr; root = root->GetParent())
            steps.push_back(root);
        const auto owner = roots_.find(root);
        if (owner == roots_.end())
            return {};
        AttributePlace place{owner->second, {}, false};
        for (auto step = steps.rbegin(); step != steps.rend(); ++step)
        {
            const std::string_view name = (*step)->GetThisName() ? (*step)->GetThisName() : "";
            // a step a path cannot name again: empty, holding a dot, or the codec's empty name
            place.nameless = place.nameless || (*step)->GetThisNameCode() == 0 || name.empty() ||
                             name.find('.') != std::string_view::npos;
            if (!place.path.empty())
                place.path += '.';
            place.path += (*step)->GetThisName();
        }
        return place;
    }

    // The variable the reference chain starting at the `ref` variable `reference` ends in;
    // nothing when the chain is empty or leaves the global variables (a ghost reference).
    // `reference` itself must be alive; a chain never loops (DATA::SetReference).
    std::optional<VariablePlace> Variable(DATA *reference) const
    {
        for (DATA *current = reference;;)
        {
            DATA *next = current->GetReference();
            if (next == nullptr)
                return {};
            const auto found = variables_.find(next);
            if (found == variables_.end())
                return {};
            if (next->GetType() != VAR_REFERENCE || next->IsArray())
                return found->second;
            current = next;
        }
    }

    // Which global variable or element `value` is; nothing for any other value.
    std::optional<VariablePlace> Place(const DATA *value) const
    {
        const auto found = variables_.find(value);
        return found == variables_.end() ? std::nullopt : std::optional(found->second);
    }

    // Where the target of an `aref` is; nullptr when no saved object owns it.
    const AttributePlace *Attribute(const ATTRIBUTES *target) const
    {
        const auto found = attributes_.find(target);
        return found == attributes_.end() || !found->second ? nullptr : &*found->second;
    }

    // The `new` arrays to save, in the order of their places.
    const std::vector<DATA *> &NewArrays() const
    {
        return new_arrays_;
    }

  private:
    // The `new` arrays the saved references reach, breadth first from the global `ref` variables.
    void IndexNewArrays(const VarTable &variables, const std::function<bool(const VarInfo &)> &saved,
                        std::deque<DATA> &pool)
    {
        std::unordered_map<const DATA *, std::pair<DATA *, uint32_t>> in_pool; // element or array -> array, element
        std::unordered_map<const ATTRIBUTES *, DATA *> object_roots;           // an object element's root -> element
        for (DATA &array : pool)
        {
            in_pool.try_emplace(&array, &array, kNoElement);
            for (uint32_t i = 0; array.IsArray() && i < array.GetArraySize(); ++i)
            {
                DATA *element = array.GetArrayElement(i);
                in_pool.try_emplace(element, &array, i);
                if (array.GetType() == VAR_OBJECT && element->AttributesClass != nullptr)
                    object_roots.try_emplace(element->AttributesClass, element);
            }
        }
        // The targets of the references to follow: of `ref` values, and of attributes that hold a script reference.
        std::vector<DATA *> targets;
        const std::function<void(const ATTRIBUTES *)> attributes = [&](const ATTRIBUTES *node) {
            if (node == nullptr)
                return;
            if (DATA *target = node->GetReference())
                targets.push_back(target);
            for (uint32_t n = 0; n < node->GetAttributesNum(); ++n)
                attributes(node->GetAttributeClass(n));
        };
        const auto collect = [&](DATA *value) {
            const auto type = value->GetType();
            if (type != VAR_REFERENCE && type != VAR_OBJECT && type != VAR_AREFERENCE)
                return;
            const uint32_t count = value->IsArray() ? value->GetArraySize() : 1;
            for (uint32_t i = 0; i < count; ++i)
            {
                DATA *element = value->IsArray() ? value->GetArrayElement(i) : value;
                if (type == VAR_REFERENCE)
                    targets.push_back(element->GetReference());
                else if (type == VAR_OBJECT)
                    attributes(element->AttributesClass);
                else if (element->AttributesClass != nullptr && !element->AReferenceDangling())
                {
                    // an aref into an object of a `new` array reaches that array
                    const ATTRIBUTES *root = element->AttributesClass;
                    while (root->GetParent() != nullptr)
                        root = root->GetParent();
                    if (const auto found = object_roots.find(root); found != object_roots.end())
                        targets.push_back(found->second);
                }
            }
        };
        for (uint32_t n = 0; n < static_cast<uint32_t>(variables.GetVarNum()); ++n)
            if (const VarInfo *info = variables.GetVarX(n); info && info->value && (!saved || saved(*info)))
                collect(info->value.get());
        for (size_t next = 0; next < targets.size(); ++next)
        {
            const auto found = in_pool.find(targets[next]);
            if (found == in_pool.end())
                continue;
            DATA *array = found->second.first;
            if (variables_.contains(array))
                continue;
            const auto place = kNewArrayPlace + static_cast<uint32_t>(new_arrays_.size());
            new_arrays_.push_back(array);
            variables_.try_emplace(array, VariablePlace{place, kNoElement});
            for (uint32_t i = 0; array->IsArray() && i < array->GetArraySize(); ++i)
                Add(array->GetArrayElement(i), VariablePlace{place, i});
            collect(array);
        }
    }

    void Add(DATA *value, VariablePlace place)
    {
        variables_.try_emplace(value, place);
        if (value->GetType() == VAR_AREFERENCE && value->AttributesClass != nullptr && !value->AReferenceDangling())
            attributes_.try_emplace(value->AttributesClass, std::nullopt);
    }

    void AddRoots(DATA *value, uint32_t variable)
    {
        if (!value->IsArray())
        {
            if (value->AttributesClass != nullptr)
                roots_.try_emplace(value->AttributesClass, VariablePlace{variable, kNoElement});
            return;
        }
        for (uint32_t i = 0; i < value->GetArraySize(); ++i)
            if (const ATTRIBUTES *root = value->GetArrayElement(i)->AttributesClass)
                roots_.try_emplace(root, VariablePlace{variable, i});
    }

    void VisitObjects(DATA *value, uint32_t variable)
    {
        if (!value->IsArray())
        {
            Visit(value->AttributesClass, VariablePlace{variable, kNoElement});
            return;
        }
        for (uint32_t i = 0; i < value->GetArraySize() && unresolved_ != 0; ++i)
            Visit(value->GetArrayElement(i)->AttributesClass, VariablePlace{variable, i});
    }

    void Visit(const ATTRIBUTES *root, VariablePlace owner)
    {
        if (root == nullptr)
            return;
        std::string path;
        Visit(root, owner, path, false, true);
    }

    void Visit(const ATTRIBUTES *node, VariablePlace owner, std::string &path, bool nameless, bool is_root)
    {
        const size_t length = path.size();
        if (!is_root)
        {
            nameless = nameless || node->GetThisNameCode() == 0;
            if (!path.empty())
                path += '.';
            path += node->GetThisName();
        }
        if (const auto found = attributes_.find(node); found != attributes_.end() && !found->second)
        {
            found->second = AttributePlace{owner, path, nameless};
            --unresolved_;
        }
        const auto children = static_cast<uint32_t>(node->GetAttributesNum());
        for (uint32_t n = 0; n < children && unresolved_ != 0; ++n)
            Visit(node->GetAttributeClass(n), owner, path, nameless, false);
        path.resize(length);
    }

    std::unordered_map<const DATA *, VariablePlace> variables_;
    std::vector<DATA *> new_arrays_;
    // The targets of the saved `aref` values; a value once a saved object owns the address.
    std::unordered_map<const ATTRIBUTES *, std::optional<AttributePlace>> attributes_;
    size_t unresolved_ = 0;
    std::unordered_map<const ATTRIBUTES *, VariablePlace> roots_; // the saved objects' root attributes
};
} // namespace storm::save
