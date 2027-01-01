#pragma once

#include "attributes.h"
#include "mobile_widget.hpp"
#include <charconv>
#include <optional>
#include <string_view>

namespace storm::mobile
{
inline std::optional<uint32_t> InventoryNumber(const char *text)
{
    if (!text || !*text)
        return {};
    uint32_t value = 0;
    const auto end = text + std::char_traits<char>::length(text);
    const auto result = std::from_chars(text, end, value);
    if (result.ec != std::errc() || result.ptr != end)
        return {};
    return value;
}

// Existing table identities (ship/perks/etc.) take precedence. Only inventory
// rows have the legacy index + character-selector fallback.
inline std::string MobileTableRowId(std::string_view node, ATTRIBUTES *row, ATTRIBUTES *characters)
{
    auto *data = row ? row->GetAttributeClass("UserData") : nullptr;
    const char *id = data ? static_cast<const char *>(data->GetAttribute("ID")) : nullptr;
    if (id)
        return id;
    if (node != "TABLE_ITEMS" || !row || !characters)
        return {};
    const auto item = InventoryNumber(row->GetAttribute("index"));
    const auto role = InventoryNumber(characters->GetAttribute("current"));
    if (!item || !role || *role == UINT32_MAX)
        return {};
    auto *entry = characters->GetAttributeClass("pic" + std::to_string(uint64_t(*role) + 1));
    const auto character =
        InventoryNumber(entry ? static_cast<const char *>(entry->GetAttribute("character")) : nullptr);
    if (!character)
        return {};
    return "inventory:" + std::to_string(*item) + ":character:" + std::to_string(*character) +
           ":role:" + std::to_string(*role);
}

// The windows that move one person's items (CHARACTERS_SCROLL), not a ship's goods.
inline bool PersonalItemsScreen(std::string_view screen)
{
    return screen == "itemstrade" || screen == "itemsbox" || screen == "itemsboxd" || screen == "items_exchange";
}

// Stock commerce TABLE_LIST rows identify goods/items through `index`, not
// UserData.ID. The selector is part of identity: the same good on another
// companion or passenger is a different operation. Screen lifetime is carried
// separately by the existing @screenRevision action envelope. A window may show the other side's items in a second
// list (TABLE_LIST2): its rows are the same goods, so they carry the same identity.
inline bool CommerceTable(std::string_view screen, std::string_view node)
{
    return (node == "TABLE_LIST" || node == "TABLE_LIST2") &&
           (PersonalItemsScreen(screen) || screen == "store" || screen == "storage" || screen == "contraband" ||
            screen == "cannons" || screen == "colonycapture");
}

// The ship screen's hold (ship.c FillGoodsTable): a row opens the drop-overboard window of its
// good, so it is the good (`index`) of the ship whose hold it is (SHIPS_SCROLL character).
inline bool ShipHoldTable(std::string_view screen, std::string_view node)
{
    return screen == "ship" && node == "TABLE_LIST";
}

// The towns of the trade book, its own window's and the journal's page of it (questbook.c, tradebook.c): a row is its
// town (UserData.CityID).
inline bool CityTable(std::string_view screen, std::string_view node)
{
    return (screen == "tradebook" || screen == "questbook") && node == "TABLE_CITY";
}

// The exchange with another ship (transfer_main.c FillTable): a row is its good (`index`); the two ships are fixed
// while the window is open.
inline bool TransferTable(std::string_view screen, std::string_view node)
{
    return screen == "transfer_main" && node == "TABLE_LIST";
}

// The atlas (mapview.c FillMapsTable): a row is its map item (`index`).
inline bool MapsTable(std::string_view screen, std::string_view node)
{
    return screen == "mapview" && node == "TABLE_MAPS";
}

inline bool LeasedTableIdentityRequired(std::string_view screen, std::string_view node)
{
    return CommerceTable(screen, node) || ShipHoldTable(screen, node) || CityTable(screen, node) ||
           TransferTable(screen, node) || MapsTable(screen, node) ||
           (screen == "shipyard" && (node == "TABLE_SHIPYARD" || node == "TABLE_OTHER"));
}

inline std::string InterfaceTableRowId(std::string_view screen, std::string_view node, ATTRIBUTES *row,
                                       ATTRIBUTES *interfaceRoot)
{
    if (screen == "shipyard" && node == "TABLE_SHIPYARD")
    {
        const char *id = row ? static_cast<const char *>(row->GetAttribute("sShipId")) : nullptr;
        if (!id || !*id || std::string_view(id).size() > 128)
            return {};
        for (const unsigned char c : std::string_view(id))
            if (c <= 32 || c == 127 || c == '|')
                return {};
        return "shipyard:offer:" + std::string(id);
    }
    if (CityTable(screen, node))
    {
        auto *data = row ? row->GetAttributeClass("UserData") : nullptr;
        const char *city = data ? static_cast<const char *>(data->GetAttribute("CityID")) : nullptr;
        if (!city || !*city)
            return {};
        const std::string id(city);
        if (id.size() > 128)
            return {};
        for (const unsigned char c : id)
            if (c <= 32 || c == 127 || c == '|')
                return {};
        return "tradebook:city:" + id;
    }
    if (ShipHoldTable(screen, node))
    {
        auto *ships = interfaceRoot ? interfaceRoot->GetAttributeClass("SHIPS_SCROLL") : nullptr;
        const auto good = InventoryNumber(row ? static_cast<const char *>(row->GetAttribute("index")) : nullptr);
        const auto current =
            InventoryNumber(ships ? static_cast<const char *>(ships->GetAttribute("current")) : nullptr);
        if (!good || !current || *current == UINT32_MAX)
            return {};
        auto *entry = ships->GetAttributeClass("pic" + std::to_string(uint64_t(*current) + 1));
        const auto owner =
            InventoryNumber(entry ? static_cast<const char *>(entry->GetAttribute("character")) : nullptr);
        if (!owner)
            return {};
        return "ship:good:" + std::to_string(*good) + ":owner:" + std::to_string(*owner);
    }
    if (TransferTable(screen, node))
    {
        const auto good = InventoryNumber(row ? static_cast<const char *>(row->GetAttribute("index")) : nullptr);
        return good ? "transfer:good:" + std::to_string(*good) : std::string();
    }
    if (MapsTable(screen, node))
    {
        const auto item = InventoryNumber(row ? static_cast<const char *>(row->GetAttribute("index")) : nullptr);
        return item ? "mapview:item:" + std::to_string(*item) : std::string();
    }
    if (!CommerceTable(screen, node))
        return MobileTableRowId(node, row,
                                interfaceRoot ? interfaceRoot->GetAttributeClass("CHARACTERS_SCROLL") : nullptr);
    if (!row || !interfaceRoot)
        return {};
    const bool personal = PersonalItemsScreen(screen);
    const auto item = InventoryNumber(row->GetAttribute("index"));
    auto *selector = interfaceRoot->GetAttributeClass(personal ? "CHARACTERS_SCROLL" : "SHIPS_SCROLL");
    const auto role =
        InventoryNumber(selector ? static_cast<const char *>(selector->GetAttribute("current")) : nullptr);
    if (!item || !role || *role == UINT32_MAX)
        return {};
    auto *entry = selector->GetAttributeClass("pic" + std::to_string(uint64_t(*role) + 1));
    const auto owner = InventoryNumber(
        entry ? static_cast<const char *>(entry->GetAttribute(personal ? "character" : "companionIndex")) : nullptr);
    if (!owner)
        return {};
    return "commerce:" + std::string(screen) + ":item:" + std::to_string(*item) + ":owner:" + std::to_string(*owner) +
           ":role:" + std::to_string(*role);
}

inline bool CommerceQuantityNode(std::string_view node)
{
    return node.rfind("QTY_", 0) == 0 || node == "qty_edit" || node == "ADD_BUTTON" || node == "ADD_ALL_BUTTON" ||
           node == "REMOVE_BUTTON" || node == "REMOVE_ALL_BUTTON";
}

// A quantity action guarded by `guard`, the row it was made for: true while that row is still the selected one, in
// either list of a window with two (Caribbean Legend may leave a row selected in both).
inline bool CommerceQuantityGuard(std::string_view screen, std::string_view node, ATTRIBUTES *interfaceRoot,
                                  const std::string &guard)
{
    if (!CommerceTable(screen, "TABLE_LIST") || !CommerceQuantityNode(node) || !interfaceRoot)
        return false;
    for (const char *list : {"TABLE_LIST", "TABLE_LIST2"})
    {
        auto *table = interfaceRoot->GetAttributeClass(list);
        const auto selected =
            InventoryNumber(table ? static_cast<const char *>(table->GetAttribute("select")) : nullptr);
        if (!selected || !*selected)
            continue;
        const auto id = InterfaceTableRowId(screen, list, table->GetAttributeClass("tr" + std::to_string(*selected)),
                                            interfaceRoot);
        if (!id.empty() && guard == id)
            return true;
    }
    return false;
}

inline std::string InventorySelectedRowId(ATTRIBUTES *table, ATTRIBUTES *characters)
{
    const auto selected = InventoryNumber(table ? static_cast<const char *>(table->GetAttribute("select")) : nullptr);
    if (!selected || !*selected)
        return {};
    return MobileTableRowId("TABLE_ITEMS", table->GetAttributeClass("tr" + std::to_string(*selected)), characters);
}

// A selection callback must reach a real widget publication before equip is
// authorized. Consuming a capability also prevents duplicate queued presses.
class InventoryEquipCapability
{
  public:
    void invalidate()
    {
        row_.clear();
        epoch_ = 0;
    }

    void published(uint64_t epoch, std::vector<MobileWidget> &widgets)
    {
        invalidate();
        for (const auto &widget : widgets)
            if (widget.node == "TABLE_ITEMS" && widget.type == "choice" && widget.enabled && widget.value == "1")
                row_ = widget.rowId;
        for (auto &widget : widgets)
            if (widget.node == "EQUIP_BUTTON" && widget.type == "button")
            {
                if (widget.enabled && !row_.empty())
                {
                    epoch_ = epoch;
                    widget.rowId = row_;
                    widget.actions.push_back("press");
                    return;
                }
                break;
            }
        invalidate();
    }

    // A press made for the equip offer of row `row` in opening `epoch`.
    bool consume(const std::string &row, uint64_t epoch, const std::string &liveRow, bool liveEnabled = true)
    {
        if (!liveEnabled || !epoch_ || epoch != epoch_ || row_.empty() || liveRow != row_ || row != row_)
            return false;
        invalidate();
        return true;
    }

  private:
    uint64_t epoch_ = 0;
    std::string row_;
};
} // namespace storm::mobile
