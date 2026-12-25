// The town on a sea island, where the island's own model carries none: a game marks the place with a locator of the
// model (group "island_town") and ships the houses as an object container beside it (island_town_object.gm,
// object_container/include/object_container.hpp). They are seen, not hit: nothing of them enters the island's traces
// or its depth map. All of them are one composed model: hundreds of small props drawn one by one do not fit a frame.
#pragma once

#include "model.h"
#include "storm_glm.h"
#include "vma.hpp"

#include <string>

namespace storm::island
{

class Town
{
  public:
    Town() = default;
    ~Town();
    Town(const Town &) = delete;
    Town &operator=(const Town &) = delete;

    // The town of `island`, whose models lie in resource\models\<folder>; none without the locator.
    void Load(MODEL &island, const std::string &folder);
    void Clear();

    // Draws the houses on the island standing at `island`.
    void Draw(const glm::mat4 &island, uint32_t delta) const;
    void SetMaxViewDistance(float distance) const;

  private:
    std::string name_; // of the houses' composed model (VGEOMETRY::ComposeModel); empty: no town
    entid_t model_{};
};

} // namespace storm::island
