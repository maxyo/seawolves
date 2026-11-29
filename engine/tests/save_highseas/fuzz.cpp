// The reader of the newer game's save format on mutated fixtures, built with the sanitizers: whatever it is given,
// it parses or refuses without touching memory it does not own. Usage: save_highseas.fuzz [cases] [seed]
#include "writer.hpp"

#include "storm/save_highseas/save_file.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace fixture;

namespace
{
// 1 to 4 edits: a flipped bit, a random byte, a run of 00 / ff / fe, an inserted, erased or repeated range, a cut.
void Mutate(Bytes &bytes, std::mt19937_64 &random)
{
    const auto pick = [&](size_t n) { return n == 0 ? size_t{0} : static_cast<size_t>(random() % n); };
    const int edits = 1 + static_cast<int>(random() % 4);
    for (int edit = 0; edit < edits && !bytes.empty(); ++edit)
    {
        const size_t at = pick(bytes.size());
        switch (random() % 8)
        {
        case 0:
            bytes[at] = static_cast<char>(bytes[at] ^ (1 << (random() % 8)));
            break;
        case 1:
            bytes[at] = static_cast<char>(random());
            break;
        case 2: {
            static constexpr char fills[] = {'\0', '\xff', '\xfe'};
            const char fill = fills[random() % 3];
            for (size_t i = at, end = std::min(bytes.size(), at + 1 + pick(8)); i < end; ++i)
                bytes[i] = fill;
            break;
        }
        case 3:
            bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(at), 1 + pick(8), static_cast<char>(random()));
            break;
        case 4:
            bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(at),
                        bytes.begin() + static_cast<std::ptrdiff_t>(std::min(bytes.size(), at + 1 + pick(16))));
            break;
        case 5: {
            const size_t size = std::min(bytes.size() - at, 1 + pick(32));
            const Bytes range(bytes.begin() + static_cast<std::ptrdiff_t>(at),
                              bytes.begin() + static_cast<std::ptrdiff_t>(at + size));
            bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(pick(bytes.size())), range.begin(), range.end());
            break;
        }
        case 6:
            bytes.resize(at);
            break;
        default: {
            const uint32_t value = static_cast<uint32_t>(random());
            for (size_t i = 0; i < 4 && at + i < bytes.size(); ++i)
                bytes[at + i] = static_cast<char>(value >> (8 * i));
            break;
        }
        }
    }
}
} // namespace

int main(int argc, char **argv)
{
    const long cases = argc > 1 ? std::atol(argv[1]) : 20000;
    const auto seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
    std::mt19937_64 random(seed);
    const Bytes state = EveryKind();
    const Bytes description = Description("savever=150\rlocname=Port\r", JpegPicture());
    const Bytes file = File(state, description);
    long parsed = 0;
    const auto start = std::chrono::steady_clock::now();
    for (long n = 0; n < cases; ++n)
    {
        // A third each: the file's bytes (its zstd frame stores the state as it is), the state's bytes and the
        // description's bytes, re-packed with sizes that match.
        Bytes input;
        switch (n % 3)
        {
        case 0:
            input = file;
            Mutate(input, random);
            break;
        case 1: {
            Bytes mutated = state;
            Mutate(mutated, random);
            input = mutated.empty() ? Bytes{} : File(mutated, description, n % 2 ? Pack::Zstd : Pack::Zlib);
            break;
        }
        default: {
            Bytes mutated = description;
            Mutate(mutated, random);
            input = mutated.empty() ? Bytes{} : File(state, mutated);
            break;
        }
        }
        storm::save_highseas::SaveFile save;
        storm::save_highseas::Error error;
        if (storm::save_highseas::parse(input, save, error))
            ++parsed;
        else if (error.text.empty())
        {
            std::printf("case %ld: refused without a reason\n", n);
            return 1;
        }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%ld mutated files (seed %llu): %ld parsed, %ld refused, %.1f s\n", cases,
                static_cast<unsigned long long>(seed), parsed, cases - parsed, seconds);
    return 0;
}
