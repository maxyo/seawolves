// The sea's wave spectrum and field (src/libs/sea/src/ocean_*): the physics of a single wave, the settings' spectrum
// and the script waves' heights, the transform's scale, the height query over choppy waves and determinism.
#include "ocean_driver.hpp"
#include "ocean_field.hpp"
#include "ocean_foam.hpp"
#include "ocean_height_field.hpp"
#include "ocean_shore.hpp"
#include "scene_shore.hpp"
#include "sea_lid.hpp"
#include "sea_patterns.hpp"
#include "test_sea.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <cstring>
#include <thread>
#include <vector>

#include <glm/gtc/packing.hpp>
#include <numbers>

using namespace storm::sea::ocean;
using namespace storm::sea::ocean::test;
using storm::sea::SeaPattern;

namespace
{
constexpr float kPi = std::numbers::pi_v<float>;

double FieldVariance(const Field &field)
{
    double variance = 0.0;
    for (size_t c = 0; c < field.Layout().size(); c++)
    {
        double sum = 0.0;
        for (const Displacement &d : field.Samples(c))
            sum += static_cast<double>(d.h) * d.h;
        variance += sum / static_cast<double>(field.Samples(c).size());
    }
    return variance;
}

// A texel's four values.
glm::vec4 Values(const Texel &texel)
{
    return {glm::unpackHalf2x16(texel.dx_h), glm::unpackHalf2x16(texel.dz_foam)};
}
} // namespace

TEST_CASE("a single wave travels along k at the deep-water speed and leans towards its crest")
{
    // One wave of 16 m and amplitude 2 m along +x on a 64 m patch: h = 2 cos(k x - w t), w = sqrt(g k).
    constexpr int n = 64;
    const float k = 2.0f * kPi / 16.0f, omega = std::sqrt(kGravity * k), period = 2.0f * kPi / omega;
    CascadeSpectrum spectrum;
    spectrum.amplitude.assign(n * n, {});
    spectrum.omega.assign(n * n, 0.0f);
    spectrum.amplitude[4] = 1.0f; // a(k) = amplitude / 2: the opposite sample adds the conjugate
    spectrum.omega[4] = spectrum.omega[n - 4] = omega;
    Field field({{n, 64.0f}});
    spectrum.choppiness = 0.5f;
    SetSpectra(field, {spectrum}, 0.0f);

    field.Update(0.0);
    CHECK(field.Offset(0.0f, 3.0f, 1).y == Approx(2.0f).margin(1e-4));
    CHECK(field.Offset(4.0f, 3.0f, 1).y == Approx(0.0f).margin(1e-4));
    // Gerstner's lean: the water just past a crest moves back towards it, by choppiness * amplitude * sin.
    CHECK(field.Offset(2.0f, 0.0f, 1).x == Approx(-0.5f * 2.0f * std::sin(kPi / 4.0f)).margin(1e-4));
    CHECK(field.Offset(2.0f, 0.0f, 1).z == Approx(0.0f).margin(1e-4));

    field.Update(period / 4.0f);
    CHECK(field.Offset(4.0f, 9.0f, 1).y == Approx(2.0f).margin(1e-3));
    CHECK(field.Offset(0.0f, 9.0f, 1).y == Approx(0.0f).margin(1e-3));

    // The normal on the slope halfway down (no lean: the plain height field): its tilt is the slope, 2 k.
    spectrum.choppiness = 0.0f;
    SetSpectra(field, {spectrum}, 0.0f);
    field.Update(0.0);
    glm::vec3 normal;
    field.Height(4.0f, 1.0f, 1, &normal);
    CHECK(normal.x / normal.y == Approx(2.0f * k).epsilon(0.03));
    CHECK(normal.z == Approx(0.0f).margin(1e-4));
    // The pixel shader's slopes: the height's derivative along x there, -2 k sin(k x), by central differences.
    const glm::vec2 slope = glm::unpackHalf2x16(field.SlopeMoments(0)[static_cast<size_t>(1) * n + 4]);
    CHECK(slope.x == Approx(-2.0f * k).epsilon(0.03));
    CHECK(slope.y == Approx(0.0f).margin(1e-4));
}

TEST_CASE("a weather change eases from the old sea to the new one")
{
    const SeaInput calm = Script(6.0f, 1.0f), rough = Script(40.0f, 2.0f, 200.0f, 18.0f);
    const SeaSpectra calm_sea = BuildSea(calm, SeaLayout(calm, 2, 64)),
                     rough_sea = BuildSea(rough, SeaLayout(rough, 2, 64));
    Field easing = Make(calm, 2, 64), old_sea = Make(calm, 2, 64), new_sea = Make(rough, 2, 64);
    easing.EaseTo(std::make_shared<const SeaWaves>(FoldSea(rough_sea, easing.Layout())));
    const auto same = [](const Field &a, const Field &b) {
        return std::memcmp(a.Samples(0).data(), b.Samples(0).data(), a.Samples(0).size() * sizeof(Displacement)) == 0;
    };
    // At the start the sea is the old one, halfway every height lies between, at the end it is the new one.
    easing.Update(12.0);
    old_sea.Update(12.0);
    new_sea.Update(12.0);
    CHECK(same(easing, old_sea));
    CHECK(easing.MeanLevel() == old_sea.MeanLevel());
    easing.Ease(0.5f);
    easing.Update(12.0);
    // Choppiness eases too, so the halfway field is not the plain mean of the two; the still level is.
    CHECK(easing.MeanLevel() == Approx(0.5f * (calm_sea.mean_level + rough_sea.mean_level)));
    double between = 0.0;
    for (size_t i = 0; i < easing.Samples(0).size(); i++)
    {
        const float a = old_sea.Samples(0)[i].h, b = new_sea.Samples(0)[i].h, h = easing.Samples(0)[i].h;
        between += std::abs(h - 0.5f * (a + b)) <= 0.05f * (std::abs(a) + std::abs(b)) + 1e-3f ? 1.0 : 0.0;
    }
    CHECK(between / static_cast<double>(easing.Samples(0).size()) > 0.99);
    easing.Ease(1.0f);
    CHECK(!easing.Easing());
    easing.Update(12.0);
    CHECK(same(easing, new_sea));
}

TEST_CASE("script waves set the long and short waves' heights and the still level; the wind their shape and lean")
{
    // The significant heights and the raised still level of the old height frames' amplitudes, all under the cap.
    const ScriptSea open = MapScriptWaves({30.0f, 1.0f, 200.0f}), harbour = MapScriptWaves({30.0f, 1.0f, 2.0f});
    CHECK(open.hs_long == Approx(0.36f * 30.0f));
    CHECK(open.hs_short == Approx(0.36f * 1.0f));
    CHECK(open.Hs() == Approx(0.36f * std::hypot(30.0f, 1.0f)));
    CHECK(open.mean_level == Approx(0.32f * 31.0f));
    CHECK(harbour.Hs() / open.Hs() == Approx(2.0f / 31.0f));
    CHECK(harbour.mean_level / open.mean_level == Approx(2.0f / 31.0f));
    CHECK(MapScriptWaves({}).Hs() == 0.0f);

    // The long waves on the largest cascade; the next is the chop: the wind's own (a calm keeps its relief), raised to
    // the short waves' height, but no higher than the cap leaves beside the long waves and the finest cascade (a
    // harbour's level holds); the finest the wind's own; under a cap lower than the wind's whole sea both shrink by
    // the share of it the cap leaves (a sheltered place's ripples); one cascade carries both.
    for (const auto &[count, size] : {std::pair{1, 64}, std::pair{2, 64}, std::pair{3, 64}, std::pair{3, 128}})
        for (const SeaInput &input : {Script(6.0f, 1.0f), Script(100.0f, 3.0f), Script(30.0f, 1.0f, 2.0f),
                                      Script(30.0f, 1.0f, 200.0f, 5.0f), Script(6.0f, 30.0f, 200.0f, 5.0f)})
        {
            const auto layout = SeaLayout(input, count, size);
            const SeaSpectra sea = BuildSea(input, layout);
            const ScriptSea script = MapScriptWaves(input.script);
            const auto variance = [&](size_t c) { return HeightVariance({sea.spectra[c]}); };
            if (count == 1)
                CHECK(variance(0) == Approx(script.Hs() * script.Hs() / 16.0).epsilon(1e-4));
            else
            {
                CHECK(variance(0) == Approx(script.hs_long * script.hs_long / 16.0).epsilon(1e-4));
                SeaInput wind = input;
                wind.fft.script_wave_heights = false;
                const SeaSpectra wind_sea = BuildSea(wind, layout);
                const double own = HeightVariance({wind_sea.spectra[1]});
                const double cap = 0.36 * input.script.max_sea_height;
                const double whole = 16.0 * HeightVariance(wind_sea.spectra);
                const double shelter = cap * cap < whole ? cap * cap / whole : 1.0; // on the variances
                double room = cap * cap / 16.0 - script.hs_long * script.hs_long / 16.0;
                if (count == 3)
                    room -= HeightVariance({wind_sea.spectra[2]});
                const double chop = std::max(std::min(own, room), script.hs_short * script.hs_short / 16.0);
                CHECK(variance(1) == Approx(chop * shelter).epsilon(1e-3));
                if (count == 3)
                    CHECK(variance(2) == Approx(HeightVariance({wind_sea.spectra[2]}) * shelter));
            }
            CHECK(sea.mean_level == Approx(script.mean_level));
        }

    // The swell raised over the settings' own keeps their lean per height: it folds no more than the wind's own sea;
    // the chop keeps the settings' lean however high (its folds are the whitecaps), as does the finest cascade.
    const auto layout = SeaLayout(Wind(12.0f), 3, 64);
    const SeaInput storm = Script(100.0f, 30.0f);
    const SeaSpectra own = BuildSea(Wind(12.0f), layout), raised = BuildSea(storm, layout);
    REQUIRE(HeightVariance({raised.spectra[1]}) > 4.0 * HeightVariance({own.spectra[1]}));
    const double gain = std::sqrt(HeightVariance({raised.spectra[0]}) / HeightVariance({own.spectra[0]}));
    REQUIRE(gain > 1.0);
    CHECK(raised.spectra[0].choppiness * gain == Approx(own.spectra[0].choppiness).epsilon(1e-4));
    CHECK(raised.spectra[1].choppiness == own.spectra[1].choppiness);
    CHECK(raised.spectra[2].choppiness == own.spectra[2].choppiness);

    // The script waves matter only to settings that follow them.
    SeaInput a = Wind(12.0f), b = Wind(12.0f);
    b.script = {30.0f, 1.0f, 200.0f};
    CHECK(a == b);
    a.fft.script_wave_heights = b.fft.script_wave_heights = true;
    CHECK_FALSE(a == b);
    CHECK_THROWS_AS(SeaLayout(a, 4, 64), std::invalid_argument);
    CHECK_THROWS_AS(SeaLayout(a, 3, 48), std::invalid_argument);
}

TEST_CASE("the transformed field carries the spectrum's energy")
{
    const SeaInput input = Script(7.0f, 1.1f);
    Field field = Make(input, 3, 128);
    const double expected = HeightVariance(BuildSea(input, field.Layout()).spectra);
    double mean = 0.0;
    constexpr int kTimes = 16;
    for (int i = 0; i < kTimes; i++)
    {
        field.Update(i * 7.3);
        mean += FieldVariance(field) / kTimes;
    }
    CHECK(mean == Approx(expected).epsilon(0.15));
}

TEST_CASE("the height over a point is that of the displaced water that lands there")
{
    // The strongest wind's lean (the settings' own sea at full strength).
    const SeaInput input = Wind(18.0f);
    Field field = Make(input, 3, 128);
    field.Update(41.0);
    float worst = 0.0f;
    for (int i = 0; i < 200; i++)
    {
        const float x = -3000.0f + 31.7f * i, z = 1200.0f - 17.3f * i;
        const glm::vec3 offset = field.Offset(x, z, 3);
        const float height = field.Height(x + offset.x, z + offset.z, 3);
        worst = std::max(worst, std::abs(height - (offset.y + field.MeanLevel())));
    }
    CHECK(worst < 0.002f);
}

TEST_CASE("equal inputs make the same field")
{
    const SeaInput input = Script(17.0f, 1.0f);
    Field a = Make(input, 3, 64), b = Make(input, 3, 64);
    a.Update(1234.5);
    b.Update(1234.5);
    for (size_t c = 0; c < 3; c++)
        CHECK(std::memcmp(a.Samples(c).data(), b.Samples(c).data(), a.Samples(c).size() * sizeof(Displacement)) == 0);
    b.Update(1234.6);
    CHECK(std::memcmp(a.Samples(0).data(), b.Samples(0).data(), a.Samples(0).size() * sizeof(Displacement)) != 0);

    // No script waves: a single cascade (it carries the whole sea's height) stands still.
    Field calm = Make(Script(0.0f, 0.0f), 1, 64);
    calm.Update(5.0);
    CHECK(calm.Height(10.0f, 20.0f, 1) == 0.0f);
}

TEST_CASE("the vertex texture holds exactly the samples the CPU reads")
{
    Field field = Make(Script(17.0f, 1.0f), 3, 64);
    field.Update(77.7);
    for (size_t c = 0; c < 3; c++)
    {
        const std::vector<Texel> &halves = field.SampleHalves(c);
        REQUIRE(halves.size() == field.Samples(c).size());
        for (size_t i = 0; i < halves.size(); i++)
        {
            const glm::vec4 texel = Values(halves[i]);
            const Displacement &d = field.Samples(c)[i];
            REQUIRE((texel.x == d.dx && texel.y == d.h && texel.z == d.dz));
        }
    }
}

TEST_CASE("a sea deleted while its worker makes the next field waits for the worker")
{
    const SeaInput keys = Script(7.0f, 1.1f);
    for (int i = 0; i < 8; i++)
    {
        Driver driver;
        driver.Frame(3, 128, keys, 0.02, true);  // made at once, the worker starts on the next field
        driver.Frame(3, 128, keys, 0.02, false); // the worker starts again; the driver goes while it may still run
    }
}

TEST_CASE("the field read at a frame depends on the frame times and the weather, never on the worker's timing")
{
    // Two drivers see the same frame times and the same weather change. The first one's game thread comes back at
    // once, while its worker is still making the next field; the second one's gives the worker time to finish.
    const SeaInput calm = Script(7.0f, 1.1f), storm = Script(60.0f, 3.0f);
    const auto run = [&](std::chrono::milliseconds game_work) {
        Driver driver;
        std::vector<std::vector<float>> read;
        driver.Frame(3, 128, calm, 0.02, true);
        for (int frame = 0; frame < 24; frame++)
        {
            std::this_thread::sleep_for(game_work);
            driver.Frame(3, 128, frame < 6 ? calm : storm, 0.01 + 0.002 * (frame % 5), false);
            read.emplace_back();
            for (size_t c = 0; c < driver.Current().Layout().size(); c++)
                for (const Displacement &d : driver.Current().Samples(c))
                    read.back().push_back(d.h);
        }
        return read;
    };
    const std::vector<std::vector<float>> hurried = run(std::chrono::milliseconds(0));
    const std::vector<std::vector<float>> patient = run(std::chrono::milliseconds(30));
    for (size_t frame = 0; frame < hurried.size(); frame++)
        REQUIRE(hurried[frame] == patient[frame]);
    CHECK(hurried.front() != hurried.back());
}

TEST_CASE("the script waves' long waves are a swell along the wind of the scripts' length, at deep water's pace")
{
    // Slope variance along and across the wind, the energy's mean wavelength and the frequencies of the long waves'
    // cascade.
    struct Shape
    {
        double along = 0.0, across = 0.0, length = 0.0;
        bool deep = true;
    };
    const auto shape = [](float scale1) {
        const SeaInput input = Script(100.0f, 3.0f, 200.0f, 12.0f, scale1);
        const std::vector<Cascade> layout = SeaLayout(input, 3, 128);
        const CascadeSpectrum swell = BuildSea(input, layout).spectra[0];
        const int n = layout[0].size;
        const double dk = 2.0 * std::numbers::pi / layout[0].patch;
        const double wx = std::cos(input.wind_direction), wz = std::sin(input.wind_direction);
        Shape out;
        double energy = 0.0;
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
            {
                const size_t i = static_cast<size_t>(y) * n + x;
                const double e = std::norm(swell.amplitude[i]);
                if (e == 0.0)
                    continue;
                const double kx = dk * (x < n / 2 ? x : x - n), kz = dk * (y < n / 2 ? y : y - n);
                const double k = std::hypot(kx, kz), along = kx * wx + kz * wz, across = kz * wx - kx * wz;
                out.along += e * along * along;
                out.across += e * across * across;
                out.length += e * 2.0 * std::numbers::pi / k;
                energy += e;
                out.deep = out.deep && std::abs(swell.omega[i] - std::sqrt(kGravity * k)) < 1e-3 * swell.omega[i];
            }
        out.length /= energy;
        return out;
    };
    // Scale1 0.25 and 0.5: peaks of 102 m and 51 m on the invented settings' patch of 288 m.
    const Shape longer = shape(0.25f), shorter = shape(0.5f);
    CHECK(longer.along > 6.0 * longer.across);
    CHECK(longer.length == Approx(2.0 * shorter.length).epsilon(0.15));
    CHECK(longer.length == Approx(102.0).epsilon(0.25));
    CHECK(longer.deep);
    // Without the scripts' scale the long waves keep the wind's shape: as wide as the wind's sea.
    const Shape unscaled = shape(0.0f);
    CHECK(unscaled.along < 4.0 * unscaled.across);
}

TEST_CASE("the field read at a frame was made at the sea clock of kLatency frames before")
{
    const SeaInput keys = Script(7.0f, 1.1f);
    const std::vector<Cascade> layout = SeaLayout(keys, 3, 64);
    const SeaSpectra sea = BuildSea(keys, layout);
    Field reference(layout);
    SetSpectra(reference, sea.spectra, sea.mean_level);
    Driver driver;
    std::vector<double> clock{0.02};
    driver.Frame(3, 64, keys, 0.02, true);
    for (int frame = 1; frame < 12; frame++)
    {
        const double dt = 0.01 + 0.003 * (frame % 4);
        clock.push_back(clock.back() + dt);
        driver.Frame(3, 64, keys, dt, false);
        // Until the worker's first field is due the frames read the one the new layout made at once.
        const double made = clock[std::max(frame - Driver::kLatency, 0)];
        REQUIRE(driver.Current().Time() == made);
        reference.Update(made);
        for (size_t c = 0; c < layout.size(); c++)
            for (size_t i = 0; i < reference.Samples(c).size(); i++)
                REQUIRE(driver.Current().Samples(c)[i].h == reference.Samples(c)[i].h);
    }
}

TEST_CASE("while the clock stands the field made last is read on, and the sea goes on from it as if it had not stood")
{
    const SeaInput calm = Script(7.0f, 1.1f), storm = Script(60.0f, 3.0f);
    const auto heights = [](const Driver &driver) {
        std::vector<float> out;
        for (size_t c = 0; c < driver.Current().Layout().size(); c++)
            for (const Displacement &d : driver.Current().Samples(c))
                out.push_back(d.h);
        return out;
    };
    Driver driver, running;
    driver.Frame(3, 64, calm, 0.02, true);
    running.Frame(3, 64, calm, 0.02, true);
    for (int frame = 0; frame < 6; frame++)
    {
        driver.Frame(3, 64, calm, 0.02, false);
        running.Frame(3, 64, calm, 0.02, false);
    }
    // The frames already begun are read first, then the last one stays: nothing new to upload.
    for (int frame = 0; frame < Driver::kLatency; frame++)
        CHECK(driver.Frame(3, 64, calm, 0.0, false));
    const double stood = driver.Current().Time();
    const std::vector<float> still = heights(driver);
    for (int frame = 0; frame < 5; frame++)
        CHECK_FALSE(driver.Frame(3, 64, calm, 0.0, false));
    CHECK(driver.Current().Time() == stood);
    CHECK(heights(driver) == still);
    for (int frame = 0; frame < 6; frame++)
    {
        driver.Frame(3, 64, calm, 0.02, false);
        running.Frame(3, 64, calm, 0.02, false);
    }
    CHECK(driver.Current().Time() == Approx(running.Current().Time()));
    CHECK(heights(driver) == heights(running));
    // A weather set while it stands is taken: once the clock runs the sea eases into it.
    for (int frame = 0; frame < 6; frame++)
        driver.Frame(3, 64, storm, 0.0, false);
    for (int frame = 0; frame < 20; frame++)
        driver.Frame(3, 64, storm, 0.5, false);
    CHECK(driver.Current().MeanLevel() == Approx(MapScriptWaves(storm.script).mean_level));
}

TEST_CASE("the field's readers are told its own layout after the preset changes it")
{
    Driver driver;
    SeaHeightField told;
    driver.Frame(3, 128, Wind(10.0f), 0.0, true);
    DescribeField(driver.Current(), told);
    CHECK((told.cascades == 3 && told.size == 128));
    // Fewer, smaller cascades, into the same record.
    driver.Frame(2, 64, Wind(10.0f), 0.0, true);
    DescribeField(driver.Current(), told);
    CHECK((told.cascades == 2 && told.size == 64));
    for (int c = 0; c < told.cascades; ++c)
        CHECK(told.patch[c] == driver.Current().Layout()[c].patch);
    CHECK((told.lowest == driver.Current().Lowest() && told.highest == driver.Current().Highest()));
}

TEST_CASE("the wind's long swell stays out of a location: its water holds its level in a storm's wind")
{
    SeaInput open = Wind(17.0f), harbour = open;
    harbour.in_location = true;
    CHECK_FALSE(open == harbour);
    // Four minutes: the swell groups of the open sea pass every half minute.
    const auto highest = [](const SeaInput &keys) {
        Driver driver;
        float high = 0.0f;
        driver.Frame(3, 64, keys, 0.5, true);
        for (int frame = 0; frame < 480; frame++)
        {
            driver.Frame(3, 64, keys, 0.5, false);
            high = std::max({high, driver.Current().Highest(), -driver.Current().Lowest()});
        }
        return high;
    };
    // What the shorter waves alone may add up to (their significant heights, twice over).
    const SeaSpectra sea = BuildSea(harbour, SeaLayout(harbour, 3, 64));
    const double shorter = 2.0 * std::sqrt(16.0 * HeightVariance({sea.spectra[1], sea.spectra[2]}));
    CHECK(highest(harbour) < shorter);
    CHECK(highest(open) > shorter);

    // A sea of script waves keeps them under the scripts' cap, in a location too.
    SeaInput script = Script(30.0f, 1.0f, 2.0f), script_harbour = script;
    script_harbour.in_location = true;
    CHECK(script == script_harbour);
    CHECK(HeightVariance(BuildSea(script_harbour, SeaLayout(script, 3, 64)).spectra) ==
          HeightVariance(BuildSea(script, SeaLayout(script, 3, 64)).spectra));
}

TEST_CASE("a location is sheltered from the open sea's long waves unless it stands in the open sea")
{
    storm::sea::SceneShore place;
    CHECK_FALSE(place.Sheltered());
    place.location = true;
    SeaInput sea = Wind(17.0f);
    sea.in_location = place.Sheltered();
    CHECK_FALSE(sea.LongWaves());
    place.open_sea = true;
    sea.in_location = place.Sheltered();
    CHECK(sea.LongWaves());
}

TEST_CASE("the FFT settings make the sea: their patches, clocks, heights and leans, and the weather's wind")
{
    SeaInput input = Wind(12.0f);
    const std::vector<Cascade> layout = SeaLayout(input, 3, 64);
    REQUIRE(layout.size() == 3);
    CHECK(layout[0].patch == Approx(800.0f * 0.06f * 6.0f)); // settings size x simulation scale x stretch
    CHECK(layout[2].patch == Approx(40.0f * 0.06f * 1.0f));
    const SeaSpectra sea = BuildSea(input, layout);
    CHECK(sea.mean_level == 0.0f); // the script waves do not enter
    CHECK(sea.spectra[1].choppiness == 1.5f);
    // A wave keeps its unstretched frequency, sped by the cascade's clock: sample (1, 0) of the main cascade.
    const double k = 2.0 * kPi / (200.0 * 0.06);
    CHECK(sea.spectra[1].omega[1] == Approx(0.6 * std::sqrt(kGravity * k)));
    // The script waves change nothing; the wind's strength does, and the main cascade only up to its full strength.
    SeaInput other = input;
    other.script = {30.0f, 1.0f, 200.0f};
    CHECK(HeightVariance(BuildSea(other, layout).spectra) == Approx(HeightVariance(sea.spectra)));
    other = input;
    other.wind_speed = 18.0f;
    const double strong = HeightVariance(BuildSea(other, layout).spectra), calm_variance = [&] {
        other.wind_speed = 5.0f;
        return HeightVariance(BuildSea(other, layout).spectra);
    }();
    CHECK(strong > HeightVariance(sea.spectra));
    CHECK(HeightVariance(sea.spectra) > calm_variance);
    CHECK(FftCascadeStrength(1, 12.5f) == Approx(1.3f)); // main: full from half strength (12.5 m/s)
    other = input;
    other.fft.cascades[1].intensity *= 2.0f;
    CHECK(HeightVariance({BuildSea(other, layout).spectra[1]}) == Approx(4.0 * HeightVariance({sea.spectra[1]})));
    CHECK(FftCascadeStrength(0, 7.0f) == Approx(0.33f * 1.3f));
    // Downwind waves stand higher than crosswind ones in the macro cascade (all on the wind's line, none against).
    const auto at = [&](int x, int y) { return std::norm(sea.spectra[0].amplitude[static_cast<size_t>(y) * 64 + x]); };
    double along = 0.0, against = 0.0;
    for (int i = 1; i < 8; i++)
    {
        const double c = std::cos(0.7 - 0.1396), s = std::sin(0.7 - 0.1396);
        const int x = static_cast<int>(std::lround(i * c)), y = static_cast<int>(std::lround(i * s));
        along += at(x, y);
        against += at((64 - x) % 64, (64 - y) % 64);
    }
    CHECK(along > 0.0);
    CHECK(against == 0.0);

    // The driver makes the same field and the settings' layout.
    Driver driver;
    driver.Frame(3, 64, input, 0.02, true);
    CHECK(driver.Current().Layout()[1].patch == Approx(200.0f * 0.06f * 2.0f));
    CHECK(driver.Current().MeanLevel() == 0.0f);
}

TEST_CASE("whitecaps: foam where the main cascade's surface is squeezed, built up and fading as the settings say")
{
    const Whitecaps caps{0.26f, 0.3f, 0.42f, 1.74f, 6.75f, 1.16f};
    // One steep wave leaning hard towards its crest (16 m, amplitude 2 m, choppiness 1.5): the water bunches at the
    // crest (J = 1 - lambda k a there, below 0) and spreads in the trough (above 1).
    constexpr int n = 64;
    const float k = 2.0f * kPi / 16.0f;
    CascadeSpectrum wave;
    wave.amplitude.assign(n * n, {});
    wave.omega.assign(n * n, 0.0f);
    wave.amplitude[4] = 1.0f;
    wave.choppiness = 1.5f;
    CascadeSpectrum flat = wave;
    flat.amplitude[4] = 0.0f;
    Field field({{n, 64.0f}, {n, 64.0f}});
    SetSpectra(field, {flat, wave}, 0.0f);
    field.Update(0.0);
    std::vector<float> source;
    FoamWork work;
    WhitecapSource(field, 0, caps, work, source); // the main cascade flat, the finer one carries the wave
    const float crest = source[static_cast<size_t>(5) * n + 0], trough = source[static_cast<size_t>(5) * n + 8];
    CHECK(crest == Approx(caps.strength)); // J far below the threshold: all of the strength
    CHECK(trough == 0.0f);
    REQUIRE(1.0f - 1.5f * k * 2.0f < caps.threshold);

    // Built up from none over 0.1 s, then left 1 s without a source.
    std::vector<float> foam;
    AccumulateWhitecaps(source, caps, 0.1, foam);
    const float made = std::min(caps.strength * caps.source, 1.0f) * (1.0f - std::exp(-caps.generation * 0.1f));
    CHECK(foam[static_cast<size_t>(5) * n] == Approx(made));
    AccumulateWhitecaps(std::vector<float>(source.size(), 0.0f), caps, 1.0, foam);
    CHECK(foam[static_cast<size_t>(5) * n] == Approx(made * std::exp(-caps.decay)));
    CHECK(foam[static_cast<size_t>(5) * n + 8] == 0.0f);

    // The driver carries the foam into the main cascade's samples and the half floats the shader reads.
    SeaInput input = Wind(18.0f);
    input.fft.whitecaps = caps;
    Driver driver;
    driver.Frame(3, 64, input, 0.02, true);
    float most = 0.0f;
    for (int frame = 0; frame < 40; frame++)
    {
        driver.Frame(3, 64, input, 0.05, false);
        for (const Texel &t : driver.Current().SampleHalves(kFftMainCascade))
            most = std::max(most, Values(t).w);
    }
    CHECK(most > 0.0f);
}

TEST_CASE("a storm of script waves raises the whitecaps to the settings' storm whitecaps")
{
    const Whitecaps caps{0.3f, 0.3f, 0.4f, 1.5f, 6.0f, 1.2f, 0.35f};
    const auto with = [&](SeaInput input, bool storm_keys) {
        input.fft.whitecaps = caps;
        if (storm_keys)
            input.fft.script_storm_whitecaps = StormWhitecaps{10.0f, 30.0f, 0.6f, 0.9f};
        return input;
    };
    // Calm script waves (a significant height of 2.6 m) keep the settings' whitecaps; a storm's (36 m) takes the
    // storm's threshold and strength.
    CHECK(*ScriptWhitecaps(with(Script(7.0f, 1.1f), true)) == caps);
    const Whitecaps storm = *ScriptWhitecaps(with(Script(100.0f, 3.0f), true));
    CHECK(storm.threshold == Approx(0.6f));
    CHECK(storm.strength == Approx(0.9f));
    CHECK(storm.decay == caps.decay);
    // The driver makes the foam with them: the storm's sea shows more of it on the main cascade.
    const auto shown = [&](const SeaInput &input) {
        Driver driver;
        driver.Frame(3, 64, input, 0.02, true);
        for (int frame = 0; frame < 30; frame++)
            driver.Frame(3, 64, input, 0.05, false);
        size_t count = 0;
        for (const Texel &t : driver.Current().SampleHalves(kFftMainCascade))
            count += Values(t).w > caps.cutoff ? 1 : 0;
        return count;
    };
    const size_t plain = shown(with(Script(100.0f, 3.0f), false)), raised = shown(with(Script(100.0f, 3.0f), true));
    CHECK(raised > plain + plain / 2);
}

TEST_CASE("crest foam rides the wind's long waves, not the scripts' swell")
{
    const Whitecaps caps{0.26f, 0.3f, 0.42f, 1.74f, 6.75f, 1.16f};
    const auto crest_foam = [&](SeaInput input) {
        input.fft.whitecaps = caps;
        Driver driver;
        driver.Frame(3, 64, input, 0.02, true);
        float most = 0.0f;
        for (int frame = 0; frame < 20; frame++)
        {
            driver.Frame(3, 64, input, 0.05, false);
            for (const Texel &t : driver.Current().SampleHalves(kFftMainCascade - 1))
                most = std::max(most, Values(t).w);
        }
        return most;
    };
    // A storm's wind: the long waves of the settings break at their crests.
    CHECK(crest_foam(Wind(25.0f)) > 0.0f);
    // The same wind over the scripts' storm swell: the long cascade is a swell and stays clear.
    CHECK(crest_foam(Script(60.0f, 3.0f, 200.0f, 25.0f)) == 0.0f);
}

TEST_CASE("crest foam: made only at the share of the long waves' samples squeezed most")
{
    // One steep wave along x (16 m over 64 m): every column of samples has its own Jacobian, lowest at the crest.
    constexpr int n = 64;
    CascadeSpectrum wave;
    wave.amplitude.assign(n * n, {});
    wave.omega.assign(n * n, 0.0f);
    wave.amplitude[4] = 1.0f;
    wave.choppiness = 1.5f;
    Field field({{n, 64.0f}});
    SetSpectra(field, {wave}, 0.0f);
    field.Update(0.0);
    std::vector<float> source;
    // One column's share: foam in the crest's columns (one per wave, four waves), none beside them.
    FoamWork work;
    CrestSource(field, 0, 4.0f / n, work, source);
    float made = 0.0f;
    for (float s : source)
        made += s;
    CHECK(made == Approx(4.0f * n).margin(0.5f));
    CHECK(source[static_cast<size_t>(5) * n + 0] == 1.0f); // the crest
    CHECK(source[static_cast<size_t>(5) * n + 1] == 0.0f);
    CHECK(source[static_cast<size_t>(5) * n + 8] == 0.0f); // the trough

    CrestSource(field, 0, 0.0f, work, source);
    CHECK(std::all_of(source.begin(), source.end(), [](float s) { return s == 0.0f; }));
}

TEST_CASE("the sea's own patterns repeat without a seam and carry every mip level")
{
    for (const SeaPattern kind : {SeaPattern::Foam, SeaPattern::Lace, SeaPattern::Caustics})
    {
        constexpr int n = 256;
        const std::vector<std::vector<uint8_t>> levels = storm::sea::MakeSeaPattern(kind, n);
        REQUIRE(levels.size() == 9);
        CHECK(levels.back().size() == 1);
        const std::vector<uint8_t> &tile = levels[0];
        const auto at = [&](int x, int y) { return static_cast<int>(tile[static_cast<size_t>(y) * n + x]); };
        // Across the tile's edge the pattern steps on average no more than between any two neighbouring lines inside
        // it (a seam steps more than all of them).
        const auto step = [&](int from, int to, bool rows) {
            double sum = 0.0;
            for (int i = 0; i < n; i++)
                sum += rows ? std::abs(at(i, to) - at(i, from)) : std::abs(at(to, i) - at(from, i));
            return sum / n;
        };
        int lit = 0;
        for (int i = 0; i < n * n; i++)
            lit += tile[static_cast<size_t>(i)] > 64;
        for (const bool rows : {false, true})
        {
            double inside = 0.0;
            for (int j = 0; j + 1 < n; j++)
                inside = std::max(inside, step(j, j + 1, rows));
            CHECK(step(n - 1, 0, rows) <= inside);
        }
        CHECK(lit > n * n / 20); // a pattern, not a blank
        CHECK(lit < n * n * 19 / 20);
    }
    CHECK_THROWS_AS(storm::sea::MakeSeaPattern(SeaPattern::Foam, 48), std::invalid_argument);
}

TEST_CASE("under a land place's cap the chop loses its long waves and the ripples calm: the level holds")
{
    // A beach's weather (the scripts' first wave 10, second 1, a land place's cap 0.5) at a fresh wind: the wind's
    // own chop is several times what the cap allows.
    const SeaInput beach = Script(10.0f, 1.0f, 0.5f, 12.0f, 0.3f);
    SeaInput open = beach;
    open.script.max_sea_height = 200.0f;
    const std::vector<Cascade> layout = SeaLayout(beach, 3, 128);
    const SeaSpectra sheltered = BuildSea(beach, layout), free = BuildSea(open, layout);
    const double cap = 0.36 * 0.5;
    REQUIRE(std::sqrt(16.0 * HeightVariance({free.spectra[1]})) > 3.0 * cap);
    CHECK(std::sqrt(16.0 * HeightVariance(sheltered.spectra)) <= cap * 1.001);
    // The ripples (the finest cascade) by the share of the wind's whole sea the cap leaves: a harbour's mirror stays
    // readable through them.
    SeaInput calm = open;
    calm.fft.script_wave_heights = false;
    const SeaSpectra wind_sea = BuildSea(calm, layout);
    const double share = cap * cap / (16.0 * HeightVariance(wind_sea.spectra));
    REQUIRE(share < 0.1);
    CHECK(HeightVariance({sheltered.spectra[2]}) == Approx(HeightVariance({wind_sea.spectra[2]}) * share));

    // Over a minute at a point the level moves as little as the cap's sea lets it.
    Field field(layout);
    SetSpectra(field, sheltered.spectra, sheltered.mean_level);
    float low = 1e9f, high = -1e9f;
    for (int i = 0; i < 240; i++)
    {
        field.Update(0.25 * i);
        const float h = field.Height(3.0f, 5.0f, 3);
        low = std::min(low, h);
        high = std::max(high, h);
    }
    CHECK(high - low < 2.0 * cap);

    // The chop's slopes (its relief) fall less than its height: its short waves are kept, its long ones go.
    const auto moments = [](const CascadeSpectrum &s) {
        double height = 0.0, slope = 0.0;
        for (size_t i = 0; i < s.amplitude.size(); i++)
        {
            const double e = std::norm(std::complex<double>(s.amplitude[i]));
            const double k = static_cast<double>(s.omega[i]) * s.omega[i] / kGravity;
            height += e;
            slope += e * k * k;
        }
        return std::pair{height, slope};
    };
    const auto [h_free, s_free] = moments(free.spectra[1]);
    const auto [h_kept, s_kept] = moments(sheltered.spectra[1]);
    CHECK(s_kept / s_free > 4.0 * (h_kept / h_free));
    // The open sea's chop is the wind's own.
    SeaInput wind = open;
    wind.fft.script_wave_heights = false;
    CHECK(HeightVariance({free.spectra[1]}) == Approx(HeightVariance({BuildSea(wind, layout).spectra[1]})));
}

TEST_CASE("the shore's ground holds the highest triangle over each texel, none where no triangle is")
{
    // A 3 m roof over the middle quarter of a ramp 0..1 m along x over [0, 40] x [0, 40], the roof listed first.
    const std::vector<glm::vec3> ground = {
        {15.0f, 3.0f, 15.0f}, {25.0f, 3.0f, 15.0f}, {25.0f, 3.0f, 25.0f}, {15.0f, 3.0f, 15.0f},
        {25.0f, 3.0f, 25.0f}, {15.0f, 3.0f, 25.0f}, {0.0f, 0.0f, 0.0f},   {40.0f, 1.0f, 0.0f},
        {40.0f, 1.0f, 40.0f}, {0.0f, 0.0f, 0.0f},   {40.0f, 1.0f, 40.0f}, {0.0f, 0.0f, 40.0f},
    };
    const Shore shore(nullptr, nullptr, nullptr, 0.0f, std::nullopt, &ground);
    REQUIRE(shore.HasGround());
    const auto &grid = shore.Ground();
    constexpr int n = Shore::kGrid;
    CHECK(grid.side == Approx(42.0f)); // the extent plus 2 m (more than 2.5 % of 40 m)
    CHECK(grid.origin.x == Approx(-1.0));
    const auto at = [&](double x, double z) {
        const int tx = int((x - grid.origin.x) / grid.side * n), tz = int((z - grid.origin.y) / grid.side * n);
        return grid.heights[size_t(tz) * n + size_t(tx)];
    };
    CHECK(at(-0.95, 5.0) == Shore::GroundGrid::kNoGround); // outside the triangles
    CHECK(at(10.0, 5.0) == Approx(0.25f).margin(0.01f));
    CHECK(at(20.0, 20.0) == Approx(3.0f)); // the roof over the ramp
    // Where the water may meet it: the ramp's low side near (0, 5), not its high side nor the roof 30 m on.
    CHECK(shore.GroundWithin({2.0, 5.0}, 5.0f, -0.5f, 0.05f));
    CHECK_FALSE(shore.GroundWithin({35.0, 5.0}, 5.0f, -0.5f, 0.05f));
    CHECK(shore.GroundWithin({35.0, 5.0}, 40.0f, -0.5f, 0.05f));       // within a longer reach
    CHECK_FALSE(shore.GroundWithin({20.0, 20.0}, 100.0f, 3.5f, 9.0f)); // over the whole of it
    CHECK_FALSE(shore.GroundWithin({500.0, 5.0}, 40.0f, -9.0f, 9.0f)); // far from it
    const Shore without(nullptr, nullptr, nullptr, 0.0f, std::nullopt);
    CHECK_FALSE(without.HasGround());
    CHECK_FALSE(without.GroundWithin({2.0, 5.0}, 100.0f, -9.0f, 9.0f));
}

// The renderer cuts the picture behind the water off at the lid: water over it would show a hole.
TEST_CASE("no water in view rises over the lid, which lies near the water under a camera over it")
{
    for (const float wind : {3.0f, 9.0f, 15.0f})
    {
        Field field = Make(Wind(wind), 3, 64);
        field.Update(20.0);
        for (const float height : {2.0f, 7.0f, 30.0f})
            for (const float yaw : {0.0f, 2.1f, -1.3f})
                for (const float pitch : {0.0f, -0.4f, -1.4f})
                {
                    const glm::vec3 eye(31.0f, field.Highest() + field.MeanLevel() + height, -12.0f);
                    const glm::vec3 look(std::cos(pitch) * std::cos(yaw), std::sin(pitch),
                                         std::cos(pitch) * std::sin(yaw));
                    constexpr float kHalfWidth = 0.9f;
                    const auto made = storm::sea::SeaLid(field, eye, look, kHalfWidth);
                    CAPTURE(wind, height, yaw, pitch);
                    REQUIRE(made);
                    const glm::vec4 *const lid = &made->plane;
                    CHECK(glm::length(glm::vec3(*lid)) == Approx(1.0f));
                    CHECK(glm::dot(*lid, glm::vec4(eye, 1.0f)) < 0.0f);
                    float over = 0.0f; // the water's greatest height over the lid
                    float highest = field.MeanLevel();
                    for (float r = 1.0f; r < 590.0f; r *= 1.03f)
                        for (float a = -kHalfWidth; a <= kHalfWidth; a += 0.03f)
                        {
                            const float x = eye.x + r * std::cos(yaw + a), z = eye.z + r * std::sin(yaw + a);
                            const glm::vec3 offset = field.Offset(x, z, field.Layout().size());
                            const glm::vec3 water(x + offset.x, field.MeanLevel() + offset.y, z + offset.z);
                            over = std::max(over, -glm::dot(*lid, glm::vec4(water, 1.0f)));
                            highest = std::max(highest, water.y);
                        }
                    CHECK(over <= 0.0f);
                    CHECK(highest <= made->crest);
                    CHECK(made->crest < highest + 3.0f);
                    // Under it only what stands near the water: at the camera's side no higher than the waves reach.
                    const float at = (-lid->w - lid->x * eye.x - lid->z * eye.z) / lid->y;
                    CHECK(at < eye.y);
                }
        // A camera among the waves has none.
        CHECK_FALSE(
            storm::sea::SeaLid(field, glm::vec3(0.0f, field.MeanLevel() - 1.0f, 0.0f), glm::vec3(1, 0, 0), 0.9f));
    }
}
