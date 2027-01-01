#pragma once
#include "Common.h"

namespace mul
{
// Il "nastro": un loop immutabile una volta consegnato al thread audio.
struct Tape
{
    std::vector<float> l, r;
    double rate = 48000.0;
    bool mono = false;         // sorgente mono: cambia la legge del pan, come nel browser

    size_t size() const { return l.size(); }
    bool empty() const { return l.empty(); }
    double seconds() const { return rate > 0 ? (double) size() / rate : 0.0; }
};

using TapePtr = std::shared_ptr<const Tape>;

inline float peakOf (const Tape& t)
{
    float p = 0.0f;
    for (float v : t.l) p = std::max (p, std::abs (v));
    for (float v : t.r) p = std::max (p, std::abs (v));
    return p;
}

inline void normaliseIfOver (Tape& t)
{
    const float p = peakOf (t);
    if (p <= 1.0f) return;
    for (auto& v : t.l) v /= p;
    for (auto& v : t.r) v /= p;
}

// dissolvenze di 5 ms ai capi di una ripresa
inline void fadeEdges (Tape& t)
{
    const auto n = t.size();
    if (n == 0) return;
    const double len = std::max (1.0, std::round (t.rate * 0.005));
    for (size_t i = 0; i < n; ++i)
    {
        const float f = (float) std::min ({ 1.0, (double) i / len, (double) (n - 1 - i) / len });
        t.l[i] *= f;
        t.r[i] *= f;
    }
}

inline Tape resampled (const Tape& in, double rate)
{
    if (in.rate == rate || in.empty()) { Tape c = in; c.rate = rate; return c; }
    Tape out;
    out.rate = rate;
    out.mono = in.mono;
    const auto n = (size_t) std::max (1.0, std::round ((double) in.size() * rate / in.rate));
    out.l.resize (n);
    out.r.resize (n);
    const double step = in.rate / rate;
    for (size_t i = 0; i < n; ++i)
    {
        const double pos = (double) i * step;
        const auto a = std::min (in.size() - 1, (size_t) pos);
        const auto b = std::min (in.size() - 1, a + 1);
        const float f = (float) (pos - (double) (size_t) pos);
        out.l[i] = in.l[a] + (in.l[b] - in.l[a]) * f;
        out.r[i] = in.r[a] + (in.r[b] - in.r[a]) * f;
    }
    return out;
}

// Prima ripresa: sfumata ai capi. Sovraincisione: sommata al loop a partire da "offset".
inline std::shared_ptr<Tape> mixOverdub (const Tape* previous, const Tape& take, size_t offset)
{
    if (previous == nullptr || previous->empty())
    {
        auto t = std::make_shared<Tape> (take);
        fadeEdges (*t);
        normaliseIfOver (*t);
        return t;
    }
    Tape in = resampled (take, previous->rate);
    const auto n = previous->size();
    if (in.size() > n) { in.l.resize (n); in.r.resize (n); }
    fadeEdges (in);
    auto out = std::make_shared<Tape> (*previous);
    out->mono = previous->mono && take.mono;
    for (size_t i = 0; i < in.size(); ++i)
    {
        const auto j = (i + offset) % n;
        out->l[j] += in.l[i];
        out->r[j] += in.r[i];
    }
    normaliseIfOver (*out);
    return out;
}
} // namespace mul
