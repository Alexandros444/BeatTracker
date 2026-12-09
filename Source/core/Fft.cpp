#include "Fft.h"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace bt
{
Fft::Fft (int size) : n (size)
{
    if (size < 2 || (size & (size - 1)) != 0)
        throw std::invalid_argument ("FFT size must be a power of two");

    int bits = 0;
    while ((1 << bits) < n)
        ++bits;

    bitReversed.resize ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b))
                r |= 1 << (bits - 1 - b);
        bitReversed[(size_t) i] = r;
    }

    twiddles.resize ((size_t) n / 2);
    for (int k = 0; k < n / 2; ++k)
    {
        const double angle = -2.0 * M_PI * k / n;
        twiddles[(size_t) k] = { std::cos (angle), std::sin (angle) };
    }
}

void Fft::forward (std::vector<std::complex<double>>& data) const
{
    if ((int) data.size() != n)
        throw std::invalid_argument ("FFT input has the wrong size");

    for (int i = 0; i < n; ++i)
        if (i < bitReversed[(size_t) i])
            std::swap (data[(size_t) i], data[(size_t) bitReversed[(size_t) i]]);

    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len / 2;
        const int step = n / len;
        for (int start = 0; start < n; start += len)
        {
            for (int j = 0; j < half; ++j)
            {
                auto& a = data[(size_t) (start + j)];
                auto& b = data[(size_t) (start + j + half)];
                const auto v = b * twiddles[(size_t) (j * step)];
                b = a - v;
                a += v;
            }
        }
    }
}
} // namespace bt
