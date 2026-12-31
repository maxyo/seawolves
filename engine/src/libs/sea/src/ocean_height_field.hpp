// What the wave field's other readers are told of it (SeaHeightField), from the field alone: its layout can change from
// one frame to the next (the graphics preset), so nothing here may come from what was made for an earlier one.
#pragma once

#include "ocean_field.hpp"
#include "sea_height_field.hpp"

#include <cstddef>
#include <iterator>
#include <stdexcept>

namespace storm::sea::ocean
{
inline void DescribeField(const Field &field, SeaHeightField &out)
{
    const auto &layout = field.Layout();
    if (layout.size() > std::size(out.patch))
        throw std::length_error("sea: more cascades than SeaHeightField holds");
    out.size = layout[0].size;
    out.cascades = static_cast<int32_t>(layout.size());
    for (std::size_t c = 0; c < layout.size(); ++c)
        out.patch[c] = layout[c].patch;
    out.mean_level = field.MeanLevel();
    out.lowest = field.Lowest();
    out.highest = field.Highest();
}
} // namespace storm::sea::ocean
