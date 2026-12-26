#include "admission.h"

#include <algorithm>
#include <cstddef>

namespace storm::ui::screens
{

namespace
{

// The names of the game's nodes are ASCII (SameNode).
std::string UpperName(std::string name)
{
    for (char &c : name)
        if (c >= 'a' && c <= 'z')
            c = char(c - 'a' + 'A');
    return name;
}

bool Contains(const std::string &text, const char *part)
{
    return text.find(part) != std::string::npos;
}

bool Matches(const NodeRule &rule, const Widget &widget)
{
    const std::string_view pattern = rule.node;
    const bool prefix = !pattern.empty() && pattern.back() == '*';
    const std::string_view name = prefix ? pattern.substr(0, pattern.size() - 1) : pattern;
    if (prefix ? !(widget.node.size() >= name.size() &&
                   SameNode(std::string_view(widget.node).substr(0, name.size()), name))
               : !SameNode(widget.node, name))
        return false;
    return true;
}

// Any list may be empty: a rule that takes a table's rows ("choice") takes the "table" widget of one without rows.
bool TypeFits(const NodeRule &rule, const Widget &widget)
{
    std::string_view types = rule.type;
    while (!types.empty())
    {
        const size_t bar = types.find('|');
        const std::string_view one = types.substr(0, bar);
        if (one == "*" || one == widget.type || (one == "choice" && widget.type == "table"))
            return true;
        types = bar == std::string_view::npos ? std::string_view() : types.substr(bar + 1);
    }
    return false;
}

} // namespace

bool Hidden(const Widget &widget)
{
    const std::string node = UpperName(widget.node);
    const bool has_verbs = !widget.actions.empty();
    if (node.rfind("DEBUG", 0) == 0 || (node.size() > 4 && node.compare(node.size() - 4, 4, "_DBG") == 0))
        return true;
    if (Contains(node, "SCROLL") && !has_verbs && widget.type != "choice" && widget.type != "text")
        return true;
    if (widget.type == "image")
        return widget.label.empty() || !widget.Offers("press"); // pictures are drawn only by screens that know them
    if (widget.type == "edit" || widget.type == "slider" || widget.type == "stepper")
        return false;
    if (widget.type == "choice" && (!widget.cells.empty() || !widget.images.empty()))
        return false;
    if (widget.label.empty() && widget.images.empty())
        return true;
    if (widget.type == "button" && !widget.enabled && widget.unavailable_reason.empty() && !has_verbs &&
        widget.label.empty())
        return true;
    // Form-specific types mean something only to their form; elsewhere they need a verb.
    if (widget.type == "save" || widget.type.rfind("nation_help", 0) == 0)
        return !has_verbs;
    return false;
}

const Widget *Admission::One(std::string_view node) const
{
    for (const Widget *widget : known)
        if (SameNode(widget->node, node))
            return widget;
    return nullptr;
}

std::vector<const Widget *> Admission::All(std::string_view node) const
{
    std::vector<const Widget *> out;
    for (const Widget *widget : known)
        if (SameNode(widget->node, node))
            out.push_back(widget);
    return out;
}

std::vector<const Widget *> Admission::Rows(std::string_view node) const
{
    std::vector<const Widget *> out;
    for (const Widget *widget : known)
        if (SameNode(widget->node, node) && widget->type == "choice")
            out.push_back(widget);
    return out;
}

std::string Admission::Label(std::string_view node) const
{
    const Widget *widget = One(node);
    return widget ? widget->label : std::string();
}

Admission Admit(const InterfaceModel &model, std::span<const NodeRule> rules)
{
    Admission out;
    out.model = &model;
    std::vector<bool> met(rules.size(), false);
    for (const Widget &widget : model.widgets)
    {
        bool known = false, named = false;
        for (size_t i = 0; i < rules.size(); ++i)
        {
            if (!Matches(rules[i], widget))
                continue;
            named = true;
            if (TypeFits(rules[i], widget))
            {
                known = true;
                met[i] = true;
                break;
            }
        }
        if (known)
            out.known.push_back(&widget);
        else if (!Hidden(widget))
        {
            // An alias ("NAME_2") of a node the screen draws is not an extra.
            const std::string node = UpperName(widget.node);
            const bool alias =
                named || (node.size() > 2 && node.compare(node.size() - 2, 2, "_2") == 0 &&
                          std::any_of(rules.begin(), rules.end(), [&](const NodeRule &rule) {
                              return SameNode(rule.node, std::string_view(node).substr(0, node.size() - 2));
                          }));
            if (!alias || named)
                out.extras.push_back(&widget);
        }
    }
    out.accepted = true;
    for (size_t i = 0; i < rules.size(); ++i)
        if (rules[i].required && !met[i])
        {
            out.accepted = false;
            const auto named = std::find_if(model.widgets.begin(), model.widgets.end(),
                                            [&](const Widget &widget) { return Matches(rules[i], widget); });
            out.missing += (out.missing.empty() ? "" : ", ") + std::string(rules[i].node) + "(" + rules[i].type +
                           (named == model.widgets.end() ? "; absent" : "; found " + named->type) + ")";
        }
    return out;
}

} // namespace storm::ui::screens
