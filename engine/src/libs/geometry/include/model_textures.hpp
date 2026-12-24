#pragma once

#include <map>
#include <string>

// Where a model's textures are: the folder of resource\textures its names are of, and other files for some of them
// (a character's skin), by the texture's base name in lower case ("sharle_1_body").
struct ModelTextures
{
    std::string folder;
    std::map<std::string, std::string> replaced;
};
