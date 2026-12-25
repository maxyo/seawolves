// The skin a character of the location wears (character_skins.hpp), by its attributes.
#include "character.h"
#include "character_skins.hpp"

#include "core.h"
#include "v_file_service.h"

#include <memory>

namespace storm::location
{
namespace
{
std::string Text(ATTRIBUTES &attributes, const std::string &path)
{
    const ATTRIBUTES *const found = attributes.FindAClass(&attributes, path.c_str());
    return found ? found->GetValue() : std::string();
}

CharacterSkins::Wardrobe WardrobeOf(ATTRIBUTES &character)
{
    // A copy of a character names whose skins it wears.
    const std::string copied = Text(character, "skinCatalogueOwner");
    const std::string owner = copied.empty() ? GameSkins().Owner(Text(character, "id"), Text(character, "HeroModel"))
                                             : GameSkins().Owner(copied, "");
    if (owner.empty())
        return {};
    return GameSkins().Wearing(owner, Text(character, "equip.cirass"));
}

} // namespace

const CharacterSkins &GameSkins()
{
    static const CharacterSkins skins(
        {[](const std::string &path) { return fio->_FileOrDirectoryExists(path.c_str()); },
         [](const std::string &path) {
             char *data = nullptr;
             uint32_t size = 0;
             const bool read = fio->LoadFile(path.c_str(), &data, &size);
             const std::unique_ptr<char[]> owned(data);
             return read ? std::string(data, size) : std::string();
         }});
    return skins;
}
} // namespace storm::location

using storm::location::GameSkins;

ModelTextures Character::WornTextures(const std::string &model) const
{
    ModelTextures textures{"characters\\", {}};
    if (!AttributesPointer)
        return textures;
    const auto wardrobe = storm::location::WardrobeOf(*AttributesPointer);
    if (wardrobe.catalogue.empty())
        return textures;
    if (const std::string skin = storm::location::Text(*AttributesPointer, wardrobe.attribute); !skin.empty())
        if (auto replaced = GameSkins().Textures(wardrobe.catalogue, skin, model))
            textures.replaced = std::move(*replaced);
    return textures;
}

bool Character::RefreshSkin(const std::optional<std::string> &skin)
{
    MODEL *const model = Model();
    if (!AttributesPointer || !model || !model->GetNode(0))
        return false;
    const auto wardrobe = storm::location::WardrobeOf(*AttributesPointer);
    if (wardrobe.catalogue.empty())
        return !skin || skin->empty(); // nothing to paint: its own look is what it has
    const std::string worn = skin ? *skin : storm::location::Text(*AttributesPointer, wardrobe.attribute);
    ModelTextures textures{"characters\\", {}};
    if (!worn.empty())
    {
        auto replaced =
            GameSkins().Textures(wardrobe.catalogue, worn, storm::location::Text(*AttributesPointer, "model"));
        if (replaced)
            textures.replaced = std::move(*replaced);
        else if (skin)
            return false; // asked for by the player: the screen says that it does not fit
    }
    NODE &node = *model->GetNode(0);
    if (node.Textures().replaced != textures.replaced && !node.Repaint(std::move(textures), node.TexturePath(), {}))
        return false;
    if (skin)
    {
        ATTRIBUTES *const kept = AttributesPointer->CreateSubAClass(AttributesPointer, wardrobe.attribute.c_str());
        if (skin->empty())
            AttributesPointer->DeleteAttributeClassX(kept);
        else
            kept->SetValue(*skin);
    }
    // Posted: the screen has yet to note that it asked.
    core.PostEvent("CharacterSkinUpdated", 0, "sl", storm::location::Text(*AttributesPointer, "id").c_str(), 1);
    return true;
}
