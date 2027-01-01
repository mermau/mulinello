#pragma once
#include "Common.h"
#include <random>

// Riverbero a convoluzione (FFT a partizioni uniformi), come il ConvolverNode del browser.
// La latenza di una partizione (circa 5 ms) finisce nell'attacco della risposta.
namespace mul
{
// rumore bianco con attacco di 40 ms e coda (1 - t/T)^3, scalato come fa il ConvolverNode
// quando "normalize" è attivo
inline std::array<std::vector<float>, 2> reverbImpulse (double rate, double seconds, uint32_t seed)
{
    const auto n = (size_t) std::round (rate * seconds);
    std::array<std::vector<float>, 2> ir { std::vector<float> (n), std::vector<float> (n) };
    std::minstd_rand gen (seed);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
    double power = 0;
    for (auto& ch : ir)
        for (size_t i = 0; i < n; ++i)
        {
            const double t = (double) i / rate;
            const double env = std::min (1.0, t * 25.0) * std::pow (1.0 - (double) i / (double) n, 3.0);
            ch[i] = (float) (noise (gen) * env);
            power += (double) ch[i] * ch[i];
        }
    power = std::max (0.000125, std::sqrt (power / (double) (2 * n)));
    const float scale = (float) (1.0 / power * 0.00125 * 44100.0 / rate);
    for (auto& ch : ir)
        for (auto& v : ch) v *= scale;
    return ir;
}

class Convolver
{
public:
    // "block" deve essere una potenza di due
    void prepare (const std::vector<float>& impulse, size_t block)
    {
        n = block;
        m = 2 * block;
        bins = block + 1;
        parts = std::max<size_t> (1, (impulse.size() + block - 1) / block);
        twRe.resize (m / 2);
        twIm.resize (m / 2);
        for (size_t i = 0; i < m / 2; ++i)
        {
            twRe[i] = (float) std::cos (-2.0 * pi * (double) i / (double) m);
            twIm[i] = (float) std::sin (-2.0 * pi * (double) i / (double) m);
        }
        hRe.assign (parts * bins, 0.0f);
        hIm.assign (parts * bins, 0.0f);
        std::vector<float> re (m), im (m);
        for (size_t p = 0; p < parts; ++p)
        {
            std::fill (re.begin(), re.end(), 0.0f);
            std::fill (im.begin(), im.end(), 0.0f);
            for (size_t i = 0; i < block && p * block + i < impulse.size(); ++i) re[i] = impulse[p * block + i];
            fft (re, im, false);
            for (size_t k = 0; k < bins; ++k) { hRe[p * bins + k] = re[k]; hIm[p * bins + k] = im[k]; }
        }
        xRe.assign (parts * bins, 0.0f);
        xIm.assign (parts * bins, 0.0f);
        workRe.assign (m, 0.0f);
        workIm.assign (m, 0.0f);
        accRe.assign (bins, 0.0f);
        accIm.assign (bins, 0.0f);
        input.assign (m, 0.0f);
        output.assign (n, 0.0f);
        reset();
    }
    void reset()
    {
        std::fill (xRe.begin(), xRe.end(), 0.0f);
        std::fill (xIm.begin(), xIm.end(), 0.0f);
        std::fill (input.begin(), input.end(), 0.0f);
        std::fill (output.begin(), output.end(), 0.0f);
        pos = 0;
        head = 0;
    }
    size_t latency() const { return n; }

    float process (float x)
    {
        const float y = output[pos];
        input[n + pos] = x;
        if (++pos == n) { runBlock(); pos = 0; }
        return y;
    }

private:
    void runBlock()
    {
        std::copy (input.begin(), input.end(), workRe.begin());
        std::fill (workIm.begin(), workIm.end(), 0.0f);
        fft (workRe, workIm, false);
        head = (head + parts - 1) % parts;
        std::copy (workRe.begin(), workRe.begin() + (long) bins, xRe.begin() + (long) (head * bins));
        std::copy (workIm.begin(), workIm.begin() + (long) bins, xIm.begin() + (long) (head * bins));
        std::fill (accRe.begin(), accRe.end(), 0.0f);
        std::fill (accIm.begin(), accIm.end(), 0.0f);
        for (size_t p = 0; p < parts; ++p)
        {
            const size_t x = ((head + p) % parts) * bins, h = p * bins;
            const float* ar = xRe.data() + x; const float* ai = xIm.data() + x;
            const float* br = hRe.data() + h; const float* bi = hIm.data() + h;
            float* cr = accRe.data(); float* ci = accIm.data();
            for (size_t k = 0; k < bins; ++k)
            {
                cr[k] += ar[k] * br[k] - ai[k] * bi[k];
                ci[k] += ar[k] * bi[k] + ai[k] * br[k];
            }
        }
        for (size_t k = 0; k < bins; ++k) { workRe[k] = accRe[k]; workIm[k] = accIm[k]; }
        for (size_t k = bins; k < m; ++k) { workRe[k] = accRe[m - k]; workIm[k] = -accIm[m - k]; }
        fft (workRe, workIm, true);
        for (size_t i = 0; i < n; ++i) output[i] = workRe[n + i];      // overlap-save
        std::copy (input.begin() + (long) n, input.end(), input.begin());
    }

    void fft (std::vector<float>& re, std::vector<float>& im, bool inverse) const
    {
        for (size_t i = 1, j = 0; i < m; ++i)
        {
            size_t bit = m >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
        }
        for (size_t len = 2; len <= m; len <<= 1)
        {
            const size_t step = m / len;
            for (size_t i = 0; i < m; i += len)
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const float wr = twRe[k * step], wi = inverse ? -twIm[k * step] : twIm[k * step];
                    const size_t a = i + k, b = a + len / 2;
                    const float vr = re[b] * wr - im[b] * wi, vi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - vr; im[b] = im[a] - vi;
                    re[a] += vr; im[a] += vi;
                }
        }
        if (inverse)
            for (size_t i = 0; i < m; ++i) { re[i] /= (float) m; im[i] /= (float) m; }
    }

    size_t n = 256, m = 512, bins = 257, parts = 1, pos = 0, head = 0;
    std::vector<float> twRe, twIm, hRe, hIm, xRe, xIm, workRe, workIm, accRe, accIm, input, output;
};

// riverbero stereo -> stereo, che si ferma (senza consumare CPU) quando è a zero
class Reverb
{
public:
    void prepare (double rate, double seconds, uint32_t seed)
    {
        const auto ir = reverbImpulse (rate, seconds, seed);
        size_t block = 256;
        while ((double) block < 256.0 * rate / 48000.0 * 0.9) block <<= 1;
        for (int c = 0; c < 2; ++c) conv[c].prepare (ir[(size_t) c], block);
        gain.prepare (rate, 0.025);
        reset();
    }
    void reset() { conv[0].reset(); conv[1].reset(); gain.snap (0); running = false; }
    void setGain (float g) { gain.target = g; }

    Stereo process (Stereo in)
    {
        const float g = gain.next();
        if (gain.target <= 0.0f && g < 1.0e-4f)
        {
            if (running) { conv[0].reset(); conv[1].reset(); running = false; }
            return {};
        }
        running = true;
        return { conv[0].process (in.l) * g, conv[1].process (in.r) * g };
    }

private:
    Convolver conv[2];
    Smooth gain;
    bool running = false;
};
} // namespace mul
