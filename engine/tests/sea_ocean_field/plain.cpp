// The wave field against the plain formulas its fast transform stands for (README.md "Wave field"), written out here in
// double: the samples, the slope texture, the whitecaps' source and the height over a point.
#include "ocean_field.hpp"
#include "ocean_foam.hpp"
#include "test_sea.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

#include <glm/gtc/packing.hpp>

using namespace storm::sea::ocean;
using namespace storm::sea::ocean::test;

namespace
{
using Complex = std::complex<double>;

struct PlainSample
{
    double dx, h, dz;
};

// The sum over the spectrum's waves k of h(k) = a(k) e^(-i w t) + conj(a(-k) e^(-i w t)) at every sample, with the
// horizontal displacement i choppiness k / |k| h(k) (Tessendorf 2001). During a change the amplitudes and the
// choppiness stand `weight` of the way to `to`'s, at `from`'s frequencies.
std::vector<PlainSample> Plain(const CascadeSpectrum &from, const CascadeSpectrum *to, double weight, int n,
                               double time)
{
    const auto at = [n](int x, int y) { return static_cast<size_t>(y) * n + x; };
    const auto amplitude = [&](size_t i) {
        const Complex a(from.amplitude[i]);
        return to ? a + (Complex(to->amplitude[i]) - a) * weight : a;
    };
    const double choppiness =
        to ? from.choppiness + (static_cast<double>(to->choppiness) - from.choppiness) * weight : from.choppiness;
    std::vector<Complex> waves[3];
    for (std::vector<Complex> &w : waves)
        w.assign(static_cast<size_t>(n) * n, {});
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
        {
            if (x == 0 && y == 0)
                continue;
            const int kx = x < n / 2 ? x : x - n, ky = y < n / 2 ? y : y - n;
            const size_t i = at(x, y), opposite = at((n - x) % n, (n - y) % n);
            const Complex turn = std::polar(1.0, -std::fmod(from.omega[i] * time, 2.0 * std::numbers::pi));
            const Complex h = amplitude(i) * turn + std::conj(amplitude(opposite) * turn);
            const Complex lean = Complex(0.0, choppiness) * h / std::hypot(kx, ky);
            waves[0][i] = lean * static_cast<double>(kx);
            waves[1][i] = h;
            waves[2][i] = lean * static_cast<double>(ky);
        }
    std::vector<Complex> e(n);
    for (int i = 0; i < n; i++)
        e[i] = std::polar(1.0, 2.0 * std::numbers::pi * i / n);
    // The sums themselves, along x and then along y.
    for (std::vector<Complex> &w : waves)
        for (const bool along_y : {false, true})
        {
            std::vector<Complex> sums(w.size());
            for (int line = 0; line < n; line++)
                for (int place = 0; place < n; place++)
                {
                    Complex sum;
                    for (int f = 0; f < n; f++)
                    {
                        const Complex &a = w[along_y ? at(line, f) : at(f, line)], &b = e[(f * place) & (n - 1)];
                        sum += Complex(a.real() * b.real() - a.imag() * b.imag(),
                                       a.real() * b.imag() + a.imag() * b.real());
                    }
                    sums[along_y ? at(line, place) : at(place, line)] = sum;
                }
            w.swap(sums);
        }
    std::vector<PlainSample> out(waves[0].size());
    for (size_t i = 0; i < out.size(); i++)
        out[i] = {waves[0][i].real(), waves[1][i].real(), waves[2][i].real()};
    return out;
}

// The step of the half floats around `value`.
double HalfStep(double value)
{
    return std::ldexp(1.0, std::max(std::ilogb(std::max(std::abs(value), 1e-30)), -14) - 10);
}

// How far `made` is from `plain` beyond the half float's own rounding, in shares of `scale`.
double Beyond(double made, double plain, double scale)
{
    return std::max(std::abs(made - plain) - 0.5 * HalfStep(std::max(std::abs(made), std::abs(plain))), 0.0) / scale;
}

void CheckSamples(const Field &field, size_t c, const std::vector<PlainSample> &plain)
{
    double scale = 0.0, worst = 0.0;
    for (const PlainSample &p : plain)
        scale = std::max({scale, std::abs(p.dx), std::abs(p.h), std::abs(p.dz)});
    for (size_t i = 0; i < plain.size(); i++)
    {
        const Displacement &d = field.Samples(c)[i];
        const Texel &t = field.SampleHalves(c)[i];
        REQUIRE((glm::unpackHalf2x16(t.dx_h) == glm::vec2(d.dx, d.h) && glm::unpackHalf2x16(t.dz_foam).x == d.dz &&
                 t.dz_foam >> 16 == 0));
        if (scale == 0.0)
            REQUIRE((d.dx == 0.0f && d.h == 0.0f && d.dz == 0.0f));
        else
            worst = std::max({worst, Beyond(d.dx, plain[i].dx, scale), Beyond(d.h, plain[i].h, scale),
                              Beyond(d.dz, plain[i].dz, scale)});
    }
    // Beyond the rounding to a half float only the transform's own in float, a few millionths of the highest wave.
    CHECK(worst < 3e-6);
}

// A sea with a game's proportions: a largest cascade that holds only its longest waves, a finest that fades out short
// of its shortest.
SeaInput Banded(float wind)
{
    SeaInput input = Wind(wind);
    input.fft.cascades = {
        {{1000.0f, 0.15f, 2.0f, 10.0f, 1.3f}, {250.0f, 0.6f, 1.2f, 1.9f, 1.8f}, {48.0f, 0.5f, 1.3f, 1.1f, 1.5f}}};
    return input;
}

glm::dvec2 PlainMoved(const Field &field, size_t c, double x, double z)
{
    const Cascade &cascade = field.Layout()[c];
    const int n = cascade.size;
    const double u = x / cascade.patch * n, v = z / cascade.patch * n, tx = u - std::floor(u), tz = v - std::floor(v);
    const auto at = [&](int dx, int dz) {
        const auto sx = static_cast<int64_t>(std::floor(u)) + dx, sz = static_cast<int64_t>(std::floor(v)) + dz;
        const Displacement &d = field.Samples(c)[static_cast<size_t>((sz & (n - 1)) * n + (sx & (n - 1)))];
        return glm::dvec2(d.dx, d.dz);
    };
    return glm::mix(glm::mix(at(0, 0), at(1, 0), tx), glm::mix(at(0, 1), at(1, 1), tx), tz);
}
} // namespace

TEST_CASE("the fast transform makes the plain sums of the spectrum's waves, rounded to half floats")
{
    for (const auto &[size, times] :
         {std::pair{64, std::vector{0.0, 1.7, 3600.3, 259200.1}}, std::pair{128, std::vector{41.3, 86399.9}}})
        for (const SeaInput &input : {Wind(9.0f), Wind(18.0f), Banded(14.0f), Script(7.0f, 1.1f),
                                      Script(100.0f, 3.0f, 200.0f, 18.0f), Script(30.0f, 1.0f, 0.5f)})
        {
            Field field = Make(input, 3, size);
            const SeaSpectra sea = BuildSea(input, field.Layout());
            for (const double time : size == 64 ? times : std::vector{times[input.fft.script_wave_heights]})
            {
                field.Update(time);
                for (size_t c = 0; c < 3; c++)
                    CheckSamples(field, c, Plain(sea.spectra[c], nullptr, 0.0, size, time));
            }
        }
}

TEST_CASE("the fast transform makes a weather change's plain sums, and a still cascade's none")
{
    constexpr int n = 64;
    const SeaInput calm = Banded(9.0f), rough = Wind(18.0f);
    Field field = Make(calm, 3, n);
    const SeaSpectra from = BuildSea(calm, field.Layout()), to = BuildSea(rough, SeaLayout(rough, 3, n));
    field.EaseTo(std::make_shared<const SeaWaves>(FoldSea(to, field.Layout())));
    // The change keeps the old waves' frequencies, as a change of weather finds them.
    for (const float weight : {0.0f, 0.3f, 0.8f})
    {
        field.Ease(weight);
        field.Update(77.7);
        for (size_t c = 0; c < 3; c++)
            CheckSamples(field, c, Plain(from.spectra[c], &to.spectra[c], weight, n, 77.7));
    }
    SeaInput harbour = calm;
    harbour.in_location = true;
    const SeaSpectra still = BuildSea(harbour, field.Layout());
    SetSpectra(field, still.spectra, 0.0f); // over what the change left there
    field.Update(5.0);
    for (size_t c = 0; c < 3; c++)
        CheckSamples(field, c, Plain(still.spectra[c], nullptr, 0.0, n, 5.0));
    CHECK(std::ranges::all_of(field.SlopeMoments(0), [](uint32_t s) { return s == 0; }));
}

TEST_CASE("a spectrum the transform cannot carry is refused")
{
    constexpr int n = 16;
    CascadeSpectrum spectrum;
    spectrum.amplitude.assign(n * n, {});
    spectrum.omega.assign(n * n, 1.0f);
    spectrum.amplitude[3] = 1.0f;
    CHECK_NOTHROW(FoldSpectrum(spectrum, n));
    CHECK_THROWS_AS(FoldSpectrum(spectrum, 2 * n), std::invalid_argument);
    spectrum.omega[3] = 2.0f; // its opposite's stays
    spectrum.amplitude[n - 3] = 1.0f;
    CHECK_THROWS_AS(FoldSpectrum(spectrum, n), std::invalid_argument);
    spectrum.omega[3] = 1.0f;
    spectrum.amplitude[n / 2] = 1.0f; // a wave of two samples
    CHECK_THROWS_AS(FoldSpectrum(spectrum, n), std::invalid_argument);
}

TEST_CASE("the slope texture holds the samples' slopes over their stretch and every level's means")
{
    for (const int n : {32, 64, 128})
    {
        SeaInput folding = Wind(18.0f); // leans so far that its crests fold
        for (FftCascade &cascade : folding.fft.cascades)
            cascade.choppiness *= 4.0f;
        Field field = Make(folding, 3, n);
        field.Update(12.5);
        double least_stretch = 1.0;
        for (size_t c = 0; c < 3; c++)
        {
            const std::vector<Displacement> &d = field.Samples(c);
            const double per_metre = 0.5 * n / field.Layout()[c].patch;
            const auto at = [&](int x, int y) { return d[static_cast<size_t>(y & (n - 1)) * n + (x & (n - 1))]; };
            std::vector<glm::dvec2> level(d.size());
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++)
                {
                    const Displacement r = at(x + 1, y), l = at(x - 1, y), u = at(x, y + 1), o = at(x, y - 1);
                    least_stretch = std::min(least_stretch, 1.0 + (static_cast<double>(r.dx) - l.dx) * per_metre);
                    level[static_cast<size_t>(y) * n + x] = {
                        (static_cast<double>(r.h) - l.h) * per_metre /
                            std::max(1.0 + (static_cast<double>(r.dx) - l.dx) * per_metre, 0.25),
                        (static_cast<double>(u.h) - o.h) * per_metre /
                            std::max(1.0 + (static_cast<double>(u.dz) - o.dz) * per_metre, 0.25)};
                }
            REQUIRE(field.SlopeMoments(c).size() == SlopeLevelOffset(n, SlopeLevels(n)));
            double worst = 0.0;
            for (int l = 0, side = n; side > 0; l++, side /= 2)
            {
                for (size_t i = 0; i < level.size(); i++)
                {
                    const glm::vec2 texel = glm::unpackHalf2x16(field.SlopeMoments(c)[SlopeLevelOffset(n, l) + i]);
                    worst = std::max({worst, Beyond(texel.x, level[i].x, 1.0), Beyond(texel.y, level[i].y, 1.0)});
                }
                std::vector<glm::dvec2> means(level.size() / 4);
                for (int y = 0; y < side / 2; y++)
                    for (int x = 0; x < side / 2; x++)
                    {
                        const size_t i = static_cast<size_t>(2 * y) * side + 2 * x;
                        means[static_cast<size_t>(y) * (side / 2) + x] =
                            0.25 * (level[i] + level[i + 1] + level[i + side] + level[i + side + 1]);
                    }
                level.swap(means);
            }
            CHECK(worst < 1e-5);
        }
        CHECK(least_stretch < 0.25); // the stretch's bound is reached
    }
}

TEST_CASE("the whitecaps' source is the plain Jacobian of the main cascade with the finer one's displacement")
{
    const Whitecaps caps{0.6f, 0.3f, 0.7f, 1.5f, 6.0f, 1.2f, 0.35f};
    FoamWork work;
    // Patches that are a whole number of the finer one's (every sample on a finer sample) and that are not.
    for (const SeaInput &input : {Wind(18.0f), Banded(18.0f)})
    {
        constexpr int n = 128;
        Field field = Make(input, 3, n);
        field.Update(33.3);
        std::vector<float> source;
        WhitecapSource(field, 1, caps, work, source);
        const double step = static_cast<double>(field.Layout()[1].patch) / n;
        const auto moved = [&](int x, int y) {
            x &= n - 1;
            y &= n - 1;
            return PlainMoved(field, 1, x * step, y * step) + PlainMoved(field, 2, x * step, y * step);
        };
        double worst = 0.0, most = 0.0;
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
            {
                const glm::dvec2 along_x = (moved(x + 1, y) - moved(x - 1, y)) * (0.5 / step),
                                 along_z = (moved(x, y + 1) - moved(x, y - 1)) * (0.5 / step);
                const double j = std::max((1.0 + along_x.x) * (1.0 + along_z.y) - along_z.x * along_x.y, -0.25);
                const double t = std::clamp((j - caps.threshold) / caps.softness, 0.0, 1.0);
                const double made = std::clamp((1.0 - t * t * (3.0 - 2.0 * t)) * caps.strength, 0.0, 1.0);
                worst = std::max(worst, std::abs(made - source[static_cast<size_t>(y) * n + x]));
                most = std::max(most, made);
            }
        CHECK(worst < 2e-4); // the step of the half floats that carry it at a quarter
        CHECK(most > 0.5);
    }
}

TEST_CASE("the height over a point is where Newton's steps on the surface land")
{
    for (const SeaInput &input : {Wind(9.0f), Wind(18.0f), Script(30.0f, 1.0f, 2.0f), Script(100.0f, 3.0f)})
    {
        Field field = Make(input, 3, 128);
        field.SetMainSampling(kFftMainCascade, 8.0f, 60.0f);
        field.Update(41.0);
        double worst = 0.0;
        int tilted = 0, landed = 0;
        for (int i = 0; i < 4000; i++)
        {
            const float x = -3000.0f + 3.17f * i, z = 1200.0f - 1.73f * i;
            glm::vec2 p(x, z), miss(0.0f);
            for (int step = 0; step < 8; step++)
            {
                const SurfacePoint s = field.Point(p.x, p.y, 3);
                miss = p + glm::vec2(s.offset.x, s.offset.z) - glm::vec2(x, z);
                const glm::mat2 jacobian(1.0f + s.along_x.x, s.along_x.z, s.along_z.x, 1.0f + s.along_z.z);
                p -= glm::determinant(jacobian) > 0.1f ? glm::inverse(jacobian) * miss : miss;
            }
            if (glm::length(miss) > 1e-4f || glm::distance(p, glm::vec2(x, z)) > 5.0f)
                continue; // the plain steps went astray
            ++landed;
            const SurfacePoint s = field.Point(p.x, p.y, 3);
            glm::vec3 normal;
            const double height = field.Height(x, z, 3, &normal);
            worst = std::max(worst, std::abs(height - (s.offset.y + field.MeanLevel())));
            tilted += glm::length(normal - s.Normal()) > 0.01f;
        }
        CHECK(landed > 3000);
        CHECK(worst < 1.5e-3); // the places themselves are rounded by a quarter of a millimetre
        CHECK(tilted < 40);    // at the edges of the samples' cells, where the slope has two values
    }
}

TEST_CASE("the height over a steep sea has no lone spikes")
{
    // Waves that lean so far that crests come near to folding, where a Newton step jumps to another wave: a height
    // read there stood alone, metres over the water a hand's breadth to either side.
    SeaInput steep = Wind(12.0f);
    steep.fft.cascades = {
        {{1000.0f, 0.25f, 3.5f, 9.0f, 2.0f}, {250.0f, 0.7f, 1.4f, 2.0f, 1.6f}, {50.0f, 0.5f, 1.5f, 1.0f, 1.4f}}};
    steep.fft.wind_speed = 20.0f;
    Field field = Make(steep, 3, 128);
    field.SetMainSampling(kFftMainCascade, 12.0f, 80.0f);
    field.Update(41.0);
    int spikes = 0;
    for (int i = 0; i < 40000; i++)
    {
        const float x = -900.0f + 9.07f * static_cast<float>(i % 200), z = 700.0f - 7.13f * static_cast<float>(i / 200);
        const float here = field.Height(x, z, 3), left = here - field.Height(x - 0.05f, z, 3),
                    right = here - field.Height(x + 0.05f, z, 3);
        spikes += left * right > 0.0f && std::min(std::abs(left), std::abs(right)) > 0.7f;
    }
    CHECK(spikes == 0);
}

TEST_CASE("no point of the surface goes past the field's bounds, up, down or across")
{
    for (const bool main : {false, true})
        for (const SeaInput &input : {Wind(18.0f), Banded(14.0f)})
        {
            // A main cascade alone: where its two samples' crests meet it goes past either's highest.
            const size_t cascades = main ? 1 : 3;
            Field field = Make(input, static_cast<int>(cascades), 64);
            if (main)
                field.SetMainSampling(0, 6.0f, 90.0f);
            field.Update(41.3);
            float lowest = field.MeanLevel(), highest = lowest, across = 0.0f;
            for (int i = 0; i < 160000; i++)
            {
                const glm::vec3 d = field.Offset(2.37f * static_cast<float>(i % 400) - 900.0f,
                                                 3.13f * static_cast<float>(i / 400) + 300.0f, cascades);
                lowest = std::min(lowest, field.MeanLevel() + d.y);
                highest = std::max(highest, field.MeanLevel() + d.y);
                across = std::max({across, std::abs(d.x), std::abs(d.z)});
            }
            INFO("main " << main << ": " << lowest << " .. " << highest << ", across " << across << " of "
                         << field.Across());
            CHECK(lowest >= field.Lowest());
            CHECK(highest <= field.Highest());
            CHECK(across <= field.Across());
            CHECK(across > 0.3f * field.Across());
        }
}
