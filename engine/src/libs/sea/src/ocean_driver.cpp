#include "ocean_driver.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace storm::sea::ocean
{
void Driver::Layout(int cascades, int size, const SeaInput &keys)
{
    worker_.Wait();
    pending_.clear();
    for (std::exception_ptr &failure : failure_)
        if (failure)
            std::rethrow_exception(std::exchange(failure, nullptr));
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
    for (std::optional<SeaSpectra> &built : built_)
        built.reset();
    easing_to_.reset();
    current_ = newest_ = 0;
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

void Driver::Run(std::optional<SeaInput> build, double dt)
{
    int free = 0;
    while (free == current_ || std::ranges::any_of(pending_, [free](const auto &p) { return p.first == free; }))
        free++;
    Field &next = *fields_[free];
    // The new field starts from the newest one's spectra and change; a change taken at this frame starts here.
    if (free != newest_)
        next.ShareSpectra(*fields_[newest_]);
    if (easing_to_)
    {
        next.EaseTo(std::move(easing_to_->spectra), easing_to_->mean_level);
        easing_to_.reset();
        ease_ = 0.0;
    }
    if (ease_ < 1.0)
    {
        ease_ = std::min(1.0, ease_ + dt / kEaseSeconds);
        next.Ease(static_cast<float>(ease_));
    }
    std::vector<std::vector<uint32_t>> &moments = moments_[free];
    const double time = clock_;
    const std::optional<Whitecaps> caps =
        next.Layout().size() > kFftMainCascade ? ScriptWhitecaps(keys_) : std::nullopt;
    const double foam_dt = std::max(time - foam_time_, 0.0);
    foam_time_ = time;
    // The long waves' crests break for the whitecap cover the main cascade's waves, grown full, cannot make. Not where
    // the long cascade carries the scripts' long wave (script_wave_heights): that is a swell, smooth at any height, and
    // a share of its samples would cap whole swells in foam. Nor in a location, where no long wave stands.
    const float cover =
        keys_.fft.script_wave_heights || !keys_.LongWaves()
            ? 0.0f
            : std::max(WhitecapCover(keys_.wind_speed) - WhitecapCover(FftCascadeFullWind(kFftMainCascade)), 0.0f);
    const uint64_t job =
        worker_.Start([this, &next, &moments, free, time, caps, foam_dt, cover, build = std::move(build)] {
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
                    crest_shown_[free] = ShownOnCrests(foam_, caps->cutoff);
                }
                if (build)
                    built_[free] = BuildSea(*build, next.Layout());
            }
            catch (...)
            {
                failure_[free] = std::current_exception();
            }
            job_ms_[free] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        });
    pending_.emplace_back(free, job);
    newest_ = free;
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
        Run(std::nullopt, dt);
        worker_ms_ = 0.0;
        wait_ms_ = waited();
        return;
    }
    worker_ms_ = wait_ms_ = 0.0;
    if (pending_.size() >= static_cast<size_t>(kLatency))
    {
        const auto [field, job] = pending_.front();
        pending_.pop_front();
        worker_.Wait(job);
        wait_ms_ = waited();
        if (failure_[field])
            std::rethrow_exception(std::exchange(failure_[field], nullptr));
        worker_ms_ = job_ms_[field];
        current_ = field;
        if (built_[field])
        {
            easing_to_ = std::move(built_[field]);
            built_[field].reset();
        }
    }
    std::optional<SeaInput> build;
    if (keys != keys_)
    {
        keys_ = keys;
        build = keys;
    }
    clock_ += dt;
    Run(std::move(build), dt);
}
} // namespace storm::sea::ocean
