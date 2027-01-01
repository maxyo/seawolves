#pragma once

#include <cstdint>
#include <unordered_map>

#include <glm/glm.hpp>

namespace storm::location
{

// Which models of a place stand still, so that the lights may keep their shadows (render::kShadowStillModels): one seen
// in the same place twice; one the scripts move every frame never does.
class StillModels
{
  public:
    struct Mark
    {
        bool now = false;
        bool before = false;
    };

    // `signature`: of the models that should stand still and where. False: as at the last look, nothing to do.
    bool begin(uint64_t signature)
    {
        if (signature == signature_)
            return false;
        signature_ = signature;
        changed_ = false;
        now_.clear();
        return true;
    }

    // Each model of the place, `still`: shown and not one that moves by itself.
    Mark see(uint64_t id, const glm::mat4 &at, bool still)
    {
        const auto last = last_.find(id);
        Mark mark{false, last != last_.end() && last->second.marked};
        if (still)
        {
            mark.now = last != last_.end() && last->second.at == at;
            if (!mark.now)
                signature_ = 0; // look again in the next frame
            now_.emplace(id, Seen{at, mark.now});
        }
        changed_ |= mark.now != mark.before;
        return mark;
    }

    // True when what stands still is not what it was: a model has come, gone, moved or stopped. One that has come
    // counts as one that has gone: the camera may not see it, and then only the lights' next drawing of all of them has
    // it.
    bool end()
    {
        for (const auto &[id, seen] : last_)
            changed_ |= seen.marked && !now_.contains(id);
        last_.swap(now_);
        return changed_;
    }

  private:
    struct Seen
    {
        glm::mat4 at;
        bool marked;
    };
    std::unordered_map<uint64_t, Seen> last_, now_;
    uint64_t signature_ = 0;
    bool changed_ = false;
};

} // namespace storm::location
