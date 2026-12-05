// The sea's wave field over time: the field read this frame and the ones the worker makes for the next. README.md.
#pragma once

#include "ocean_field.hpp"
#include "ocean_foam.hpp"
#include "ocean_worker.hpp"

#include <deque>
#include <exception>
#include <memory>
#include <optional>

namespace storm::sea::ocean
{
class Driver
{
  public:
    // A weather change eases over this long: the old spectrum fades into the new one.
    static constexpr double kEaseSeconds = 8.0;
    // The field read at a frame is the one the worker started this many frames before (at that frame's sea clock):
    // the worker has as many frames to make it, so the game thread waits only when it falls that far behind.
    static constexpr int kLatency = 2;

    // The worker's jobs use the fields and transforms below: a sea deleted while they run (a scene change) waits.
    ~Driver()
    {
        worker_.Wait();
    }

    // Once per sea frame, game thread. Advances the sea's clock by `dt` seconds. The field the worker started
    // kLatency frames before becomes the one drawn and read (Current), waiting for the worker only when it has not
    // finished: what is read at a frame depends on the frame times and the keys, never on the worker's timing. The
    // weather's `keys` are taken (a change eases in unless `snap`: then, and at a new layout `cascades` x `size`, the
    // field is made here at once and read until the worker's first one is due) and the worker starts on the field
    // at the clock's time.
    void Frame(int cascades, int size, const SeaInput &keys, double dt, bool snap);

    // The place's shore on every field (Field::SetShore); waits for the worker. A scene's change, not a frame's.
    void SetShore(std::shared_ptr<const Shore> shore);

    // The field drawn and queried this frame (empty layout before the first Frame).
    const Field &Current() const
    {
        return *fields_[current_];
    }
    // The current field's slope texture of `cascade` with all its levels (PackSlopeMoments), made by the worker.
    const std::vector<uint32_t> &SlopeMoments(size_t cascade) const
    {
        return moments_[current_][cascade];
    }
    // The share of a breaking crest the current field's whitecaps show on (ShownOnCrests; 0 without whitecaps).
    float CrestShown() const
    {
        return crest_shown_[current_];
    }
    bool Ready() const
    {
        return fields_[current_] != nullptr;
    }
    // Milliseconds the worker spent on the field read this frame (its transforms and any spectrum it built).
    double WorkerMs() const
    {
        return worker_ms_;
    }
    // Milliseconds the game thread waited this frame for the worker (a field the worker had not finished within
    // kLatency frames, a new layout or a snapped weather).
    double WaitMs() const
    {
        return wait_ms_;
    }

  private:
    static constexpr int kFields = kLatency + 1; // the one read and the ones being made

    void Layout(int cascades, int size, const SeaInput &keys);
    // Starts the worker on a free field at the clock's time, eased on by `dt`; `build` a new spectrum for the keys.
    void Run(std::optional<SeaInput> build, double dt);

    Worker worker_;
    std::unique_ptr<Field> fields_[kFields];
    std::vector<std::vector<uint32_t>> moments_[kFields];   // per field, per cascade
    std::vector<std::unique_ptr<InverseFft2d>> transforms_; // per cascade: one per helper thread
    int current_ = 0, newest_ = 0;                          // the field read; the one started last
    // The fields started and not yet read, oldest first, with their worker job's number.
    std::deque<std::pair<int, uint64_t>> pending_;
    int cascades_ = 0, size_ = 0;
    SeaInput keys_{};
    std::shared_ptr<const Shore> shore_;
    double clock_ = 0.0, ease_ = 1.0;
    // A spectrum built by a field's job, taken when that field is read (so at a frame fixed by the frame times).
    std::optional<SeaSpectra> built_[kFields];
    std::optional<SeaSpectra> easing_to_; // taken, not yet given to a started field
    // The whitecaps' foam on the water (FFT settings' seas), carried from field to field; the worker's.
    std::vector<float> foam_source_, foam_;
    // The long waves' crest foam (the cascade before the main one), carried likewise.
    std::vector<float> crest_source_, crest_;
    float crest_shown_[kFields] = {};
    double foam_time_ = 0.0;
    std::exception_ptr failure_[kFields];
    double job_ms_[kFields] = {}, worker_ms_ = 0.0, wait_ms_ = 0.0;
};
} // namespace storm::sea::ocean
