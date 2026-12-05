#include "ocean_driver.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace storm::sea::ocean
{
void Driver::Layout(int cascades, int size, const SeaInput &keys)
{
    worker_.Wait();
    const std::vector<Cascade> layout = SeaLayout(keys, cascades, size);
    const SeaSpectra sea = BuildSea(keys, layout);
    for (auto &field : fields_)
    {
        field = std::make_unique<Field>(layout);
        field->SetSpectra(sea.spectra, sea.mean_level);
        if (keys.fft.main_warp_cell > 0.0f && layout.size() > kFftMainCascade)
            field->SetMainSampling(kFftMainCascade, keys.fft.main_warp_strength, keys.fft.main_warp_cell);
        field->SetShore(shore_);
    }
    transforms_.clear();
    for (const Cascade &cascade : layout)
        transforms_.push_back(std::make_unique<InverseFft2d>(cascade.size));
    cascades_ = cascades;
    size_ = size;
    keys_ = keys;
    ease_ = 1.0;
    built_.reset();
    foam_.clear();
    crest_.clear();
    foam_time_ = clock_;
    for (auto &moments : moments_)
        moments.assign(layout.size(), {});
    // The first frame reads a field made now.
    fields_[current_]->Update(clock_);
    for (size_t c = 0; c < layout.size(); c++)
        PackSlopeMoments(fields_[current_]->Slopes(c), layout[c].size, moments_[current_][c]);
}

void Driver::SetShore(std::shared_ptr<const Shore> shore)
{
    worker_.Wait();
    shore_ = std::move(shore);
    for (auto &field : fields_)
        if (field)
            field->SetShore(shore_);
}

void Driver::Run(std::optional<SeaInput> build)
{
    Field &next = *fields_[1 - current_];
    std::vector<std::vector<uint32_t>> &moments = moments_[1 - current_];
    const double time = clock_;
    const std::optional<Whitecaps> caps = next.Layout().size() > kFftMainCascade ? keys_.fft.whitecaps : std::nullopt;
    const double foam_dt = std::max(time - foam_time_, 0.0);
    foam_time_ = time;
    // The long waves' crests break for the whitecap cover the main cascade's waves, grown full, cannot make. Not where
    // the long cascade carries the scripts' long wave (script_wave_heights): that is a swell, smooth at any height, and
    // a share of its samples would cap whole swells in foam.
    const float cover =
        keys_.fft.script_wave_heights
            ? 0.0f
            : std::max(WhitecapCover(keys_.wind_speed) - WhitecapCover(FftCascadeFullWind(kFftMainCascade)), 0.0f);
    worker_.Start([this, &next, &moments, time, caps, foam_dt, cover, build = std::move(build)] {
        const auto start = std::chrono::steady_clock::now();
        try
        {
            worker_.Parallel(transforms_.size(), [&](size_t c) {
                next.UpdateCascade(c, time, *transforms_[c]);
                PackSlopeMoments(next.Slopes(c), next.Layout()[c].size, moments[c]);
            });
            if (caps)
            {
                WhitecapSource(next, kFftMainCascade, *caps, foam_source_);
                AccumulateWhitecaps(foam_source_, *caps, foam_dt, foam_);
                next.SetFoam(kFftMainCascade, foam_);
                CrestSource(next, kFftMainCascade - 1, cover, crest_source_);
                AccumulateWhitecaps(crest_source_, *caps, foam_dt, crest_);
                next.SetFoam(kFftMainCascade - 1, crest_);
                crest_shown_[1 - current_] = ShownOnCrests(foam_, caps->cutoff);
            }
            if (build)
                built_ = BuildSea(*build, next.Layout());
        }
        catch (...)
        {
            failure_ = std::current_exception();
        }
        job_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    });
}

void Driver::Frame(int cascades, int size, const SeaInput &keys, double dt, bool snap)
{
    const auto wait = std::chrono::steady_clock::now();
    const auto waited = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wait).count();
    };
    if (!fields_[0] || cascades != cascades_ || size != size_ || (snap && keys != keys_) || keys.fft != keys_.fft)
    {
        clock_ += dt;
        Layout(cascades, size, keys);
        Run(std::nullopt);
        worker_ms_ = 0.0;
        wait_ms_ = waited();
        return;
    }
    worker_.Wait();
    wait_ms_ = waited();
    if (failure_)
        std::rethrow_exception(std::exchange(failure_, nullptr));
    worker_ms_ = job_ms_;
    current_ = 1 - current_;
    if (built_)
    {
        // Both fields ease alike: the one read now and the one the worker makes next.
        for (auto &field : fields_)
            field->EaseTo(built_->spectra, built_->mean_level);
        built_.reset();
        ease_ = 0.0;
    }
    std::optional<SeaInput> build;
    if (keys != keys_)
    {
        keys_ = keys;
        build = keys;
    }
    if (ease_ < 1.0)
    {
        ease_ = std::min(1.0, ease_ + dt / kEaseSeconds);
        for (auto &field : fields_)
            field->Ease(static_cast<float>(ease_));
    }
    clock_ += dt;
    Run(std::move(build));
}
} // namespace storm::sea::ocean
