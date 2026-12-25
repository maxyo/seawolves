#pragma once

#include <algorithm>
#include <string>
#include <vector>

// A game's queue of passing lines (the oldest first): what it holds now and what of it was not there at the last look.
// Lines leave at the front and come at the back; one text may stand in it twice.
class PassingLines
{
  public:
    std::vector<std::string> Update(std::vector<std::string> now)
    {
        size_t gone = 0;
        while (gone < lines_.size() && !Continues(now, gone))
            ++gone;
        std::vector<std::string> fresh(now.begin() + static_cast<std::ptrdiff_t>(lines_.size() - gone), now.end());
        lines_ = std::move(now);
        return fresh;
    }

  private:
    // Whether the last look's lines without the first `gone` begin `now`.
    bool Continues(const std::vector<std::string> &now, size_t gone) const
    {
        return lines_.size() - gone <= now.size() &&
               std::equal(lines_.begin() + static_cast<std::ptrdiff_t>(gone), lines_.end(), now.begin());
    }

    std::vector<std::string> lines_;
};
