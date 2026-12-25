// The wave field's inverse transform: many columns at once, each row of them a vector of numbers. README.md.
#pragma once

#include <vector>

namespace storm::sea::ocean
{
// Columns transformed at once.
inline constexpr int kLanes = 16;

// One value of each column.
struct alignas(64) FftRow
{
    float re[kLanes], im[kLanes];
};

// Inverse complex FFTs of `size` values (a power of two) along the columns of `size` rows: row f holds the
// coefficients of frequency f (index i stands for i, or i - size from size / 2 on), row x of the result the sums over
// all frequencies of coefficient * e^(+2 pi i f x / size). Not normalised. One per thread: it works in its own rows.
class InverseFft
{
  public:
    explicit InverseFft(int size);

    int Size() const
    {
        return size_;
    }
    // The result's rows: in `rows`, which are overwritten, or in its own, which hold until the next Run.
    const FftRow *Run(FftRow *rows);

  private:
    // e^(+2 pi i p / length) to the powers 1, 2 and 3.
    struct Turn
    {
        float re[3], im[3];
    };
    int size_;
    std::vector<Turn> turns_; // of every step of four, one after the other
    std::vector<FftRow> work_;
};
} // namespace storm::sea::ocean
