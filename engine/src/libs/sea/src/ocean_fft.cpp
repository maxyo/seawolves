#include "ocean_fft.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

// Stockham's autosort transform (radix 4, a last step of 2 where the size asks for it): every step reads one set of
// rows and writes the other in the order the next one reads, so nothing is put in order afterwards.
namespace storm::sea::ocean
{
namespace
{
using In = const FftRow &__restrict;
using Out = FftRow &__restrict;

void Four(In a, In b, In c, In d, Out s0, Out s1, Out s2, Out s3)
{
    for (int i = 0; i < kLanes; i++)
    {
        const float ac_re = a.re[i] + c.re[i], ac_im = a.im[i] + c.im[i], bd_re = b.re[i] + d.re[i],
                    bd_im = b.im[i] + d.im[i];
        const float a_c_re = a.re[i] - c.re[i], a_c_im = a.im[i] - c.im[i], b_d_re = b.re[i] - d.re[i],
                    b_d_im = b.im[i] - d.im[i];
        s0.re[i] = ac_re + bd_re;
        s0.im[i] = ac_im + bd_im;
        s1.re[i] = a_c_re - b_d_im;
        s1.im[i] = a_c_im + b_d_re;
        s2.re[i] = ac_re - bd_re;
        s2.im[i] = ac_im - bd_im;
        s3.re[i] = a_c_re + b_d_im;
        s3.im[i] = a_c_im - b_d_re;
    }
}

// Four, its last three sums turned.
void FourTurned(In a, In b, In c, In d, const float *re, const float *im, Out s0, Out s1, Out s2, Out s3)
{
    const float re1 = re[0], re2 = re[1], re3 = re[2], im1 = im[0], im2 = im[1], im3 = im[2];
    for (int i = 0; i < kLanes; i++)
    {
        const float ac_re = a.re[i] + c.re[i], ac_im = a.im[i] + c.im[i], bd_re = b.re[i] + d.re[i],
                    bd_im = b.im[i] + d.im[i];
        const float a_c_re = a.re[i] - c.re[i], a_c_im = a.im[i] - c.im[i], b_d_re = b.re[i] - d.re[i],
                    b_d_im = b.im[i] - d.im[i];
        const float x1 = a_c_re - b_d_im, y1 = a_c_im + b_d_re, x2 = ac_re - bd_re, y2 = ac_im - bd_im,
                    x3 = a_c_re + b_d_im, y3 = a_c_im - b_d_re;
        s0.re[i] = ac_re + bd_re;
        s0.im[i] = ac_im + bd_im;
        s1.re[i] = x1 * re1 - y1 * im1;
        s1.im[i] = x1 * im1 + y1 * re1;
        s2.re[i] = x2 * re2 - y2 * im2;
        s2.im[i] = x2 * im2 + y2 * re2;
        s3.re[i] = x3 * re3 - y3 * im3;
        s3.im[i] = x3 * im3 + y3 * re3;
    }
}

void Two(In a, In b, Out s0, Out s1)
{
    for (int i = 0; i < kLanes; i++)
    {
        s0.re[i] = a.re[i] + b.re[i];
        s0.im[i] = a.im[i] + b.im[i];
        s1.re[i] = a.re[i] - b.re[i];
        s1.im[i] = a.im[i] - b.im[i];
    }
}
} // namespace

InverseFft::InverseFft(int size) : size_(size), work_(static_cast<size_t>(std::max(size, 0)))
{
    if (size < 4 || (size & (size - 1)) != 0)
        throw std::invalid_argument("sea: no FFT of size " + std::to_string(size));
    for (int length = size; length >= 4; length /= 4)
        for (int p = 0; p < length / 4; p++)
        {
            Turn turn;
            for (int power = 1; power <= 3; power++)
            {
                const double angle = 2.0 * std::numbers::pi * p * power / length;
                turn.re[power - 1] = static_cast<float>(std::cos(angle));
                turn.im[power - 1] = static_cast<float>(std::sin(angle));
            }
            turns_.push_back(turn);
        }
}

const FftRow *InverseFft::Run(FftRow *rows)
{
    FftRow *from = rows, *to = work_.data();
    const Turn *turn = turns_.data();
    int length = size_, stride = 1;
    for (; length >= 4; length /= 4, stride *= 4)
    {
        const int quarter = length / 4, apart = quarter * stride;
        for (int p = 0; p < quarter; p++, turn++)
            for (int q = 0; q < stride; q++)
            {
                const FftRow *a = &from[p * stride + q];
                FftRow *s = &to[4 * p * stride + q];
                if (p == 0)
                    Four(a[0], a[apart], a[2 * apart], a[3 * apart], s[0], s[stride], s[2 * stride], s[3 * stride]);
                else
                    FourTurned(a[0], a[apart], a[2 * apart], a[3 * apart], turn->re, turn->im, s[0], s[stride],
                               s[2 * stride], s[3 * stride]);
            }
        std::swap(from, to);
    }
    if (length == 2)
    {
        for (int q = 0; q < stride; q++)
            Two(from[q], from[q + stride], to[q], to[q + stride]);
        std::swap(from, to);
    }
    return from;
}
} // namespace storm::sea::ocean
