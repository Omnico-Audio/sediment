#pragma once
#include <cmath>
#include <utility>
#include <vector>

namespace sediment
{
/** Small radix-2 complex FFT, power-of-two sizes. Tables are built once; run() never allocates. */
class Fft
{
public:
    explicit Fft (int size) : n (size), re ((size_t) size), im ((size_t) size), c ((size_t) size / 2), s ((size_t) size / 2), rev ((size_t) size)
    {
        for (int i = 0; i < n / 2; ++i)
        {
            c[(size_t) i] = (float) std::cos (2.0 * 3.14159265358979323846 * i / n);
            s[(size_t) i] = (float) -std::sin (2.0 * 3.14159265358979323846 * i / n);
        }
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
    }

    /** Fill re/im first. */
    void run()
    {
        for (int i = 0; i < n; ++i)
        {
            const int r = rev[(size_t) i];
            if (r > i) { std::swap (re[(size_t) i], re[(size_t) r]); std::swap (im[(size_t) i], im[(size_t) r]); }
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < half; ++k)
                {
                    const auto a = (size_t) (i + k), b = a + (size_t) half, t = (size_t) (k * step);
                    const float xr = re[b] * c[t] - im[b] * s[t], xi = re[b] * s[t] + im[b] * c[t];
                    re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi;
                }
        }
    }

    int n;
    std::vector<float> re, im;

private:
    std::vector<float> c, s;
    std::vector<int> rev;
};
} // namespace sediment
