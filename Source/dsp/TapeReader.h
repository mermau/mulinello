#pragma once
#include "Common.h"

// Lettura del nastro a velocità qualsiasi, a banda limitata (sinc finestrata).
// Come su un nastro vero: rallentando non nascono frequenze finte, e accelerando ciò che
// supera l'udibile sparisce invece di ripiegarsi in un fischio.
namespace mul
{
class TapeReader
{
public:
    TapeReader()
    {
        for (int i = 0; i <= zeros * points; ++i)
        {
            const double x = (double) i / points, a = pi * x / zeros;
            const double sinc = i == 0 ? 1.0 : i % points == 0 ? 0.0 : std::sin (pi * x) / (pi * x);
            table[(size_t) i] = (float) (sinc * (0.42 + 0.5 * std::cos (a) + 0.08 * std::cos (2.0 * a)));   // Blackman
        }
        table.back() = 0.0f;
    }

    // phase: posizione in campioni del nastro; step: campioni di nastro per campione d'uscita;
    // period: lunghezza del giro (gli indici si avvolgono); sample(i): il campione i, 0 <= i < period
    template <typename Sample>
    Stereo read (double phase, double step, long period, Sample&& sample) const
    {
        const long at = (long) phase;
        const double frac = phase - (double) at;
        const double speed = std::min (maxStep, std::abs (step));
        if (frac == 0.0 && speed <= 1.0) return sample (wrapped (at, period));

        const double cut = speed > 1.0 ? 1.0 / speed : 1.0;     // oltre 1x si filtra prima di decimare
        const double reach = (double) zeros / cut, scale = cut * points;
        const long first = (long) std::ceil (phase - reach), last = (long) std::floor (phase + reach);
        long i = wrapped (first, period);
        float l = 0.0f, r = 0.0f, total = 0.0f;
        double d = ((double) first - phase) * scale;
        for (long k = first; k <= last; ++k, d += scale)
        {
            const double x = std::abs (d);
            const auto t = std::min ((size_t) x, (size_t) (zeros * points - 1));
            const float w = table[t] + (table[t + 1] - table[t]) * (float) std::min (1.0, x - (double) t);
            const Stereo s = sample (i);
            l += s.l * w;
            r += s.r * w;
            total += w;
            if (++i == period) i = 0;
        }
        return { l / total, r / total };
    }

private:
    static constexpr int zeros = 16, points = 512;
    static constexpr double maxStep = 8.0;

    static long wrapped (long i, long period)
    {
        i %= period;
        return i < 0 ? i + period : i;
    }

    std::array<float, (size_t) zeros * points + 1> table {};
};
} // namespace mul
