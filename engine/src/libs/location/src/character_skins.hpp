// The skins of characters (resource\skins, Caribbean Legend): folders of textures that stand for some of those of a
// character's model. A skin belongs to its owner, a character's folder:
//   characters\<owner>\basic_clothes_skins\<skin>           of the owner's own clothes;
//   characters\<owner>\costume_skins\<item>\<skin>          of an item worn over them (the owner's outfits.json);
//   items\<item>\<skin>                                     of a hat.
// A character keeps its choice in its attributes: `skin`, and `costumeSkins.<item>`.
#pragma once

#include <storm/scene_data/scene_data.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace storm::location
{

class CharacterSkins
{
  public:
    struct Files
    {
        std::function<bool(const std::string &path)> exists; // a file or a folder
        std::function<std::string(const std::string &path)> read;
    };
    explicit CharacterSkins(Files files) : files_(std::move(files))
    {
    }

    // Whose skins a character wears: its own, by its id; without any, those of the first of its models ("Sharle_1"),
    // as the hero, whose id is the same whoever he is. Empty: it has none.
    std::string Owner(std::string_view id, std::string_view heroModels) const;
    // `item` when it has skins of its own for this owner, else empty: the owner's clothes are the ones to paint.
    std::string CostumeItem(const std::string &owner, std::string_view item) const;
    // The folder of the skins to choose from, with its last separator; empty: none.
    std::string Catalogue(bool ofItem, std::string_view owner, std::string_view costumeItem) const;
    // The skin's name in a language; empty when it does not fit the model ("": any model).
    std::string Name(const std::string &catalogue, std::string_view skin, std::string_view model,
                     const std::string &language) const;
    // The textures of the model that the skin replaces (ModelTextures::replaced); nullopt: it does not fit this
    // model, or, reported, cannot be read.
    std::optional<std::map<std::string, std::string>> Textures(const std::string &catalogue, std::string_view skin,
                                                               std::string_view model) const;

    // What a character with this owner paints while it wears `item` over its clothes ("": nothing): the skins to choose
    // from, and its attribute that keeps the choice.
    struct Wardrobe
    {
        std::string catalogue;
        std::string attribute;
    };
    Wardrobe Wearing(const std::string &owner, std::string_view item) const;

  private:
    std::optional<scene_data::SkinScheme> Scheme(const std::string &catalogue, std::string_view skin) const;

    Files files_;
};

// Over the game's files.
const CharacterSkins &GameSkins();

} // namespace storm::location
