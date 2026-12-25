// Which widgets of the game's window a screen is given: those its KNOWN list names, with the types it expects.
#pragma once

#include "storm_ui/interface_model.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace storm::ui::screens
{

// One entry of a screen's KNOWN list: a node it draws by design and the widget type it
// expects there. `required` marks the REQUIRED subset. A node ending in '*' matches by prefix.
struct NodeRule
{
    const char *node;
    const char *type;
    bool required = false;
};

// Never shown anywhere: scroll bars, backgrounds, empty and debug nodes.
bool Hidden(const Widget &widget);

// Result of admission.
struct Admission
{
    const InterfaceModel *model = nullptr;
    bool accepted = false; // every REQUIRED node is present with its type
    // REQUIRED nodes that are absent or mistyped: "TABLE_LIST(choice|table; found image), B_OK(button; absent)".
    std::string missing;
    std::vector<const Widget *> known;  // KNOWN node with the expected type
    std::vector<const Widget *> extras; // everything else that is not hidden

    const Widget *One(std::string_view node) const;
    std::vector<const Widget *> All(std::string_view node) const;
    // The rows of a game table. The engine exports a table as its rows, and an empty table as
    // one "table" widget (no rows, the headers), so a screen can require the table either way:
    // NodeRule {"TABLE_LIST", "choice|table", true}.
    std::vector<const Widget *> Rows(std::string_view node) const;
    std::string Label(std::string_view node) const;
};
Admission Admit(const InterfaceModel &model, std::span<const NodeRule> rules);

} // namespace storm::ui::screens
