// The loose fittings of a ship's deck (boats, lanterns, nets, the name plate). A child node of the ship's model named
// "object" or "..._object", in any case, is a container: it has nothing to draw, and its locators place props of the
// game's object library (location/include/object_library.hpp) on that node. A ship without containers is left as it is.
#pragma once

class MODEL;

namespace storm::ship
{

// Hangs the props of every container of the model; what cannot be placed is reported.
void AttachFittings(MODEL &model);

// The props whose own settings keep them out of the view over the guns ("hide_in_broadside_aim") go or come back.
void HideFittingsInAim(MODEL &model, bool hide);

} // namespace storm::ship
