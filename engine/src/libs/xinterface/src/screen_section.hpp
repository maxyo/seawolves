#pragma once

#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace storm::xi
{
// The aspect ratio a "PC_SCREEN_<w>:<h>" section of interfaces.ini is laid out for, none for any other section.
inline std::optional<float> ScreenSectionRatio(std::string_view section)
{
    constexpr std::string_view prefix = "PC_SCREEN_";
    if (section.substr(0, prefix.size()) != prefix)
        return std::nullopt;
    const std::string rest(section.substr(prefix.size()));
    const auto colon = rest.find(':');
    if (colon == std::string::npos)
        return std::nullopt;
    const int w = std::atoi(rest.c_str()), h = std::atoi(rest.c_str() + colon + 1);
    if (w <= 0 || h <= 0)
        return std::nullopt;
    return static_cast<float>(w) / static_cast<float>(h);
}

// Picks among the screen sections the one laid out for the window's ratio: within 3 % of it, the nearest when
// several are (as the newer games' layouts expect; 21:9 and 43:18 overlap so).
class ScreenSectionPick
{
  public:
    explicit ScreenSectionPick(float windowRatio) : windowRatio_(windowRatio)
    {
    }

    void Offer(std::string_view section)
    {
        const auto ratio = ScreenSectionRatio(section);
        if (!ratio || windowRatio_ < *ratio * 0.97f || windowRatio_ > *ratio * 1.03f)
            return;
        const float off = std::abs(windowRatio_ / *ratio - 1.0f);
        if (!best_.empty() && !(off < bestOff_))
            return;
        best_ = section;
        bestOff_ = off;
    }

    // The section chosen, "PC_SCREEN" when none fits.
    std::string Section() const
    {
        return best_.empty() ? "PC_SCREEN" : best_;
    }

  private:
    float windowRatio_;
    std::string best_;
    float bestOff_ = 0.0f;
};
} // namespace storm::xi
