#pragma once

#include <complex>
#include <vector>

namespace bt
{
// Iterative radix-2 complex FFT. Size must be a power of two.
class Fft
{
public:
    explicit Fft (int size);

    int size() const noexcept { return n; }

    // In-place forward transform; data.size() must equal size().
    void forward (std::vector<std::complex<double>>& data) const;

private:
    int n;
    std::vector<int> bitReversed;
    std::vector<std::complex<double>> twiddles;
};
} // namespace bt
