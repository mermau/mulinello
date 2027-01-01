#pragma once
#include "Common.h"

// Gli effetti dell'originale, portati dai suoi AudioWorklet con le stesse costanti.
namespace mul
{
// ---------------------------------------------------------------------------
// Intonazione: due letture in un grano di 100 ms, sfasate di mezzo grano.
class PitchShifter
{
public:
    void prepare (double rate)
    {
        grain = std::round (rate * 0.1);
        minDelay = std::round (rate * 0.003);
        size_t cap = 1;
        while (cap < (size_t) (grain + minDelay) + 2) cap <<= 1;
        for (auto& h : history) h.assign (cap, 0.0f);
        mask = cap - 1;
        fadeStep = (float) (1.0 / std::max (1.0, std::round (rate * 0.012)));
        smoothing = 1.0 - std::exp (-1.0 / (rate * 0.005));
        reset();
    }
    void reset()
    {
        for (auto& h : history) std::fill (h.begin(), h.end(), 0.0f);
        cursor = 0; phase = 0.25; ratio = 1.0; wet = 0.0f; target = 1.0; shifting = false;
    }
    void setSemitones (float st)
    {
        target = std::pow (2.0, (double) st / 12.0);
        shifting = st != 0.0f;
    }
    // due bus stereo insieme (testina e sua ottava), con la stessa fase
    void process (Stereo& a, Stereo& b)
    {
        wet = clampT (wet + (shifting ? fadeStep : -fadeStep), 0.0f, 1.0f);
        size_t i0 = 0, i1 = 0;
        float f0 = 0, f1 = 0, blend = 0;
        if (wet > 0.0f)
        {
            ratio += (target - ratio) * smoothing;
            const double other = phase + 0.5 >= 1.0 ? phase - 0.5 : phase + 0.5;
            const double r0 = (double) cursor - minDelay - phase * grain + (double) (mask + 1);
            const double r1 = (double) cursor - minDelay - other * grain + (double) (mask + 1);
            i0 = (size_t) r0; i1 = (size_t) r1;
            f0 = (float) (r0 - (double) i0); f1 = (float) (r1 - (double) i1);
            blend = (float) (0.5 - 0.5 * std::cos (2.0 * pi * phase));
            phase += (1.0 - ratio) / grain;
            phase -= std::floor (phase);
            if (phase >= 1.0) phase = 0.0;
        }
        else { ratio = 1.0; phase = 0.25; }

        float* io[4] { &a.l, &a.r, &b.l, &b.r };
        for (int c = 0; c < 4; ++c)
        {
            auto& ring = history[(size_t) c];
            const float dry = *io[c];
            ring[cursor] = dry;
            if (wet <= 0.0f) continue;
            const float x0 = ring[i0 & mask], x1 = ring[i1 & mask];
            const float tapA = x0 + (ring[(i0 + 1) & mask] - x0) * f0;
            const float tapB = x1 + (ring[(i1 + 1) & mask] - x1) * f1;
            const float pitched = tapB + (tapA - tapB) * blend;
            *io[c] = dry + (pitched - dry) * wet;
        }
        cursor = (cursor + 1) & mask;
    }

private:
    std::array<std::vector<float>, 4> history;
    size_t mask = 0, cursor = 0;
    double grain = 4800, minDelay = 144, phase = 0.25, ratio = 1.0, target = 1.0, smoothing = 1.0;
    float wet = 0.0f, fadeStep = 0.001f;
    bool shifting = false;
};

// ---------------------------------------------------------------------------
// Delay di una testina. Solo il ritorno (bagnato). Al cambio di tempo dissolve tra due letture.
class HeadDelay
{
public:
    static constexpr double maxSeconds = 3.0;

    void prepare (double rate)
    {
        sampleRate = rate;
        left.assign ((size_t) std::round (rate * maxSeconds) + 1, 0.0f);
        right = left;
        fadeFrames = (int) std::round (rate * 0.01);
        follow = (float) (1.0 - std::pow (0.996, 48000.0 / rate));
        gate.prepare (rate, 0.005);
        reset();
    }
    void reset()
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        write = 0; tap = 0; nextTap = 0; crossfade = 0; feedback = 0; gate.snap (0.0f); dirty = false;
    }
    void set (bool active, double seconds, float fb)
    {
        gate.target = active ? 1.0f : 0.0f;
        targetTap = (size_t) clampT (std::round (seconds * sampleRate), 1.0, (double) (left.size() - 1));
        targetFeedback = clampT (fb, 0.0f, 0.85f);
    }
    Stereo process (Stereo in)
    {
        if (gate.target <= 0.0f && gate.value <= 0.0f)
        {
            if (dirty) reset();          // un nuovo avvio riparte da una storia vuota
            return {};
        }
        dirty = true;
        if (tap == 0) { tap = targetTap; feedback = targetFeedback; }
        if (crossfade == 0 && tap != targetTap) { nextTap = targetTap; crossfade = fadeFrames; }
        const size_t n = left.size();
        const size_t read = (write + n - tap) % n;
        float l = left[read], r = right[read];
        if (crossfade > 0)
        {
            const size_t nr = (write + n - nextTap) % n;
            const float blend = 1.0f - (float) --crossfade / (float) fadeFrames;
            l += (left[nr] - l) * blend;
            r += (right[nr] - r) * blend;
            if (crossfade == 0) tap = nextTap;
        }
        feedback += (targetFeedback - feedback) * follow;
        left[write] = in.l + l * feedback;
        right[write] = in.r + r * feedback;
        if (++write == n) write = 0;
        const float g = gate.next();
        return { l * g, r * g };
    }

private:
    std::vector<float> left, right;
    double sampleRate = 48000;
    size_t write = 0, tap = 0, nextTap = 0, targetTap = 1;
    int crossfade = 0, fadeFrames = 480;
    float feedback = 0, targetFeedback = 0, follow = 0.004f;
    Ramp gate;
    bool dirty = false;
};

// ---------------------------------------------------------------------------
// Freeze: 0,42 s di storia, grani di 124 ms ogni 62, posizioni con la sezione aurea.
class Freeze
{
public:
    void prepare (double rate)
    {
        historyLength = (size_t) std::round (rate * 0.42);
        hop = (size_t) std::round (rate * 0.062);
        grainLength = hop * 2;
        for (int c = 0; c < 2; ++c) { history[c].assign (historyLength, 0.0f); frozen[c].assign (historyLength, 0.0f); }
        window.resize (grainLength);
        for (size_t i = 0; i < grainLength; ++i)
            window[i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) grainLength));
        attack = (float) (1.0 / (rate * 0.036));
        release = (float) (1.0 / (rate * 0.18));
        reset();
    }
    void reset() { writeAt = 0; historyFrames = 0; held = false; hasGrains = false; mix = 0; }

    void setHeld (bool h)
    {
        if (h && ! held && mix == 0.0f) capture();
        held = h;
    }
    bool isSounding() const { return held || mix > 0.0f; }

    Stereo process (Stereo in, bool active)
    {
        if (held && ! hasGrains) capture();
        mix = (held && hasGrains) ? std::min (1.0f, mix + attack) : std::max (0.0f, mix - release);
        Stereo out = in;
        if (mix > 0.0f)
        {
            const size_t second = phase + hop;
            const float l = frozen[0][grainStart + phase] * window[phase] + frozen[0][previousStart + second] * window[second];
            const float r = frozen[1][grainStart + phase] * window[phase] + frozen[1][previousStart + second] * window[second];
            out.l = in.l + (l - in.l) * mix;
            out.r = in.r + (r - in.r) * mix;
        }
        if (active)
        {
            history[0][writeAt] = in.l;
            history[1][writeAt] = in.r;
            writeAt = (writeAt + 1) % historyLength;
            historyFrames = std::min (historyLength, historyFrames + 1);
        }
        if (mix == 0.0f && ! held) hasGrains = false;
        if (hasGrains && ++phase == hop)
        {
            phase = 0;
            previousStart = grainStart;
            const double x = (double) ++grainIndex * 0.61803398875;
            grainStart = (size_t) ((x - std::floor (x)) * (double) lastStart);
        }
        return out;
    }

private:
    void capture()
    {
        if (historyFrames < grainLength) return;
        const size_t start = (writeAt + historyLength - historyFrames) % historyLength;
        for (int c = 0; c < 2; ++c)
            for (size_t i = 0; i < historyFrames; ++i)
                frozen[c][i] = history[c][(start + i) % historyLength];
        lastStart = historyFrames - grainLength;
        grainStart = previousStart = lastStart;
        phase = 0; grainIndex = 0; hasGrains = true;
    }

    std::vector<float> history[2], frozen[2], window;
    size_t historyLength = 1, hop = 1, grainLength = 2, writeAt = 0, historyFrames = 0;
    size_t lastStart = 0, grainStart = 0, previousStart = 0, phase = 0, grainIndex = 0;
    float mix = 0, attack = 0.001f, release = 0.001f;
    bool held = false, hasGrains = false;
};

// ---------------------------------------------------------------------------
// Glitch: grani di 62,5 ms a gruppi di 8; gli ultimi ripetono l'ultimo grano "pulito".
class Glitch
{
public:
    void prepare (double rate)
    {
        grain = (size_t) std::round (rate * 0.0625);
        edge = (size_t) std::max (1.0, std::round (rate * 0.004));
        history[0].assign (grain, 0.0f);
        history[1].assign (grain, 0.0f);
        amount.prepare (rate, 0.012);
        reset();
    }
    void reset() { write = 0; phase = 0; }
    void setAmount (float a) { amount.target = clampT (a, 0.0f, 1.0f); }

    Stereo process (Stereo in)
    {
        const float a = amount.next();
        const size_t repeats = 1 + (size_t) (a * 5.0f);
        const bool repeating = a > 0.0f && phase >= (8 - repeats) * grain;
        const size_t within = phase % grain;
        const float fade = std::min ({ 1.0f, (float) within / (float) edge, (float) (grain - 1 - within) / (float) edge });
        const float mix = repeating ? a * fade : 0.0f;
        const size_t read = (write + within) % grain;
        const Stereo out { in.l + (history[0][read] - in.l) * mix, in.r + (history[1][read] - in.r) * mix };
        if (! repeating)
        {
            history[0][write] = in.l;
            history[1][write] = in.r;
            write = (write + 1) % grain;
        }
        phase = (phase + 1) % (8 * grain);
        return out;
    }

private:
    std::vector<float> history[2];
    size_t grain = 3000, edge = 192, write = 0, phase = 0;
    Smooth amount;
};

// ---------------------------------------------------------------------------
// Biquad come il BiquadFilterNode (formule RBJ, Q = 0 dB).
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1[2] {}, z2[2] {};

    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
    void set (bool highpass, double hz, double rate)
    {
        const double w = 2.0 * pi * clampT (hz, 10.0, rate * 0.499) / rate;
        const double c = std::cos (w), alpha = std::sin (w) * 0.5;
        const double a0 = 1.0 + alpha;
        const double k = highpass ? (1.0 + c) : (1.0 - c);
        b0 = (float) (k * 0.5 / a0);
        b1 = (float) ((highpass ? -k : k) / a0);
        b2 = b0;
        a1 = (float) (-2.0 * c / a0);
        a2 = (float) ((1.0 - alpha) / a0);
    }
    float process (float x, int ch)
    {
        const float y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }
};

// Filtro master bipolare: a sinistra passa-basso 20 kHz -> 120 Hz, a destra passa-alto 30 Hz -> 6,5 kHz.
class MasterFilter
{
public:
    static double cutoffFor (float value)
    {
        const double a = std::abs ((double) value) / 100.0;
        return value < 0 ? 20000.0 * std::pow (120.0 / 20000.0, a) : 30.0 * std::pow (6500.0 / 30.0, a);
    }
    void prepare (double r)
    {
        rate = r;
        for (auto* g : { &off, &lp, &hp }) g->prepare (r, 0.01);
        lpHz.prepare (r / 16.0, 0.015);
        hpHz.prepare (r / 16.0, 0.015);
        reset();
    }
    void reset()
    {
        low.reset(); high.reset();
        off.snap (1); lp.snap (0); hp.snap (0);
        lpHz.snap (20000); hpHz.snap (30);
        low.set (false, 20000, rate); high.set (true, 30, rate);
        counter = 0;
    }
    void set (float value)
    {
        off.target = value == 0.0f ? 1.0f : 0.0f;
        lp.target = value < 0.0f ? 1.0f : 0.0f;
        hp.target = value > 0.0f ? 1.0f : 0.0f;
        if (value < 0.0f) lpHz.target = (float) cutoffFor (value);
        if (value > 0.0f) hpHz.target = (float) cutoffFor (value);
    }
    Stereo process (Stereo in)
    {
        if ((counter++ & 15) == 0)
        {
            low.set (false, lpHz.next(), rate);
            high.set (true, hpHz.next(), rate);
        }
        const float o = off.next(), l = lp.next(), h = hp.next();
        return { in.l * o + low.process (in.l, 0) * l + high.process (in.l, 0) * h,
                 in.r * o + low.process (in.r, 1) * l + high.process (in.r, 1) * h };
    }

private:
    double rate = 48000;
    Biquad low, high;
    Smooth off, lp, hp, lpHz, hpHz;
    unsigned counter = 0;
};

// ---------------------------------------------------------------------------
// Uscita: compressore (come il DynamicsCompressorNode predefinito, senza anticipo),
// poi +3 dB con ginocchio morbido e tetto a 0,98.
class OutputStage
{
public:
    void prepare (double rate)
    {
        attack = (float) (1.0 - std::exp (-1.0 / (rate * 0.003)));
        release = (float) (1.0 - std::exp (-1.0 / (rate * 0.25)));
        makeup = std::pow (10.0f, -0.6f * curveDb (0.0f) / 20.0f);
        reset();
    }
    void reset() { reduction = 0.0f; }

    static float curveDb (float inDb)        // guadagno (<= 0 dB) della curva statica
    {
        constexpr float threshold = -24.0f, knee = 30.0f, ratio = 12.0f;
        const float over = inDb - threshold;
        if (over <= 0.0f) return 0.0f;
        const float slope = 1.0f / ratio - 1.0f;
        if (over < knee) return slope * over * over / (2.0f * knee);
        return slope * (over - knee * 0.5f);
    }
    static float softClip (float x)
    {
        constexpr float knee = 0.85f, ceiling = 0.98f, width = 2.0f * (ceiling - knee);
        const float level = std::abs (x) * 1.41253754f;           // +3 dB
        const float excess = clampT (level - knee, 0.0f, width);
        const float y = std::min (knee, level) + excess * (1.0f - excess / (2.0f * width));
        return x < 0 ? -y : y;
    }
    Stereo process (Stereo in)
    {
        const float peak = std::max (std::abs (in.l), std::abs (in.r));
        const float target = peak > 1.0e-6f ? curveDb (20.0f * std::log10 (peak)) : 0.0f;
        reduction += (target - reduction) * (target < reduction ? attack : release);
        const float g = std::pow (10.0f, reduction / 20.0f) * makeup;
        return { softClip (in.l * g), softClip (in.r * g) };
    }

private:
    float attack = 0.01f, release = 0.0001f, reduction = 0.0f, makeup = 1.0f;
};
} // namespace mul
