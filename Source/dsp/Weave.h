#pragma once
#include "Common.h"

// Il "Telaio": da due secondi di suono mono fa un loop stereo a tre voci.
// Port riga per riga di weaver/dsp.js (F:Loop 1.17): stessi numeri casuali, stesso ordine
// di estrazione, stessa precisione (conti in double, memoria in float come in JavaScript).
// tests/weave_ref.h controlla che il risultato coincida con l'originale.
namespace mul
{
struct WeavePatch
{
    bool rhythm = false;
    uint32_t seed = 18;
    double amount = 0.42, bpm = 96, drift = 0.54, space = 0.36;
    int cycle = 0;
};

using WeaveLoop = std::array<std::vector<float>, 2>;

namespace weavedetail
{
    struct Random
    {
        uint32_t state;
        explicit Random (uint32_t seed) : state (seed) {}
        double operator()()
        {
            state += 0x9e3779b9u;
            uint32_t x = (state ^ (state >> 16)) * 0x21f0aaadu;
            x = (x ^ (x >> 15)) * 0x735a2d97u;
            return (double) (x ^ (x >> 15)) / 4294967296.0;
        }
    };

    template <size_t N> double choose (Random& r, const double (&values)[N]) { return values[(size_t) std::floor (r() * (double) N)]; }
    inline double jsRound (double x) { return std::floor (x + 0.5); }
    inline double wrap (double x, double period) { return x - std::floor (x / period) * period; }

    class Loom
    {
    public:
        Loom (const std::vector<float>& input, double sampleRate, size_t length)
            : rate (sampleRate), m (input.size()), n (length), left (length, 0.0f), right (length, 0.0f),
              tape (input.size() + 1, 0.0f), bright (input.size() + 1, 0.0f)
        {
            const double pole = std::exp (-2.0 * pi * 18.0 / rate);
            const auto block = (size_t) jsRound (rate * 0.012);
            double last = 0, y = 0, power = 0;
            size_t peak = 0;
            for (size_t i = 0; i < m; ++i)
            {
                y = (double) input[i] - last + pole * y;
                last = input[i];
                const double fade = std::min (1.0, (double) std::min (i, m - 1 - i) / (0.004 * rate));
                tape[i] = (float) (y * fade * fade * (3 - 2 * fade));
                power += (double) tape[i] * tape[i];
                if (i % block == 0 || std::abs (tape[i]) > std::abs (tape[peak])) peak = i;
                if ((i + 1) % block == 0 || i == m - 1)
                {
                    total += std::sqrt (power);
                    energy.push_back (total);
                    peaks.push_back (peak);
                    power = 0;
                }
            }
            for (size_t i = 1; i < m; ++i)
                bright[i] = (float) (0.25 * ((double) tape[i - 1] + 2 * (double) tape[i] + (double) tape[i + 1]));
        }

        // un punto di taglio scelto dove c'è suono (in secondi della sorgente)
        double pick (Random& r) const
        {
            const double key = total * r();
            size_t i = 0;
            while (i + 1 < energy.size() && energy[i] < key) ++i;
            return (double) peaks[i] / rate;
        }

        void grain (double start, double source, double duration, double speed, double gain, double pan,
                    double attack, double release, double bend = 0)
        {
            const auto& data = std::abs (speed) > 1.15 ? bright : tape;
            const double angle = clampT (0.5 + pan * 0.5, 0.0, 1.0) * pi * 0.5;
            const double gl = gain * std::cos (angle), gr = gain * std::sin (angle);
            const double rise = 1 / (attack * rate), fall = 1 / (release * rate);
            const double md = (double) m;
            double head = wrap (source * rate, md);
            auto j = (size_t) wrap (jsRound (start * rate), (double) n);
            const double len = jsRound (duration * rate);
            const double pitchStep = speed * bend / len;
            for (double i = 0; i < len; ++i)
            {
                if (head == md) head = 0;
                const auto base = (size_t) head;
                const double x = (double) data[base] + ((double) data[base + 1] - (double) data[base]) * (head - (double) base);
                const double e = std::min ({ 1.0, i * rise, (len - 1 - i) * fall });
                const double v = x * e * e * (3 - 2 * e);
                left[j] = (float) (left[j] + v * gl);
                right[j] = (float) (right[j] + v * gr);
                head += speed + pitchStep * i;
                if (head >= md) head -= md;
                else if (head < 0) head += md;
                if (++j == n) j = 0;
            }
        }

        void texture (const WeavePatch& p, double amount, double drift, double space)
        {
            Random rand (p.seed);
            const double span = 0.25 + 0.7 * drift;

            // voce 1: una testina lenta suona tutta la ripresa, di solito una o due ottave sotto
            const double roots[] { 0.25, 0.25, 0.25, 0.5, 0.5, 1.0 };
            const double root = choose (rand, roots);
            const double period = 2 / root;
            const bool backwards = rand() < 0.22;
            const double offset = rand() * period;
            const double side = (rand() - 0.5) * span;

            // voce 3, stampata per prima: solo questi tagli finiscono nel ping-pong
            Random accent (p.seed ^ 0x7bc0663fu ^ ((uint32_t) p.cycle * 0x9e3779b9u));
            const double gaps[] { 0.085, 0.119, 0.121, 0.124, 0.17, 0.236 };
            const double gap = choose (rand, gaps);
            const int events = 2 + (int) std::floor (5 * amount);
            for (int j = 0; j < events; ++j)
            {
                Random& r = (j % 2) ? accent : rand;
                const double t = (j + 0.16 + r() * 0.69) * 8 / events;
                const bool reverse = r() < 0.42;
                const double length = reverse ? 0.3 + r() * 0.58 : 0.031 + 0.16 * r();
                const double speeds[] { 0.25, 0.5, 0.5, 1, 1, 2 };
                const double speed = choose (r, speeds) * (reverse ? -1 : 1);
                const double where = pick (r);
                const double head = where - speed * std::min (0.006, length * 0.07);
                const double pan = (r() - 0.5) * 1.5;
                const double g = (0.69 + r() * 0.57);
                const double gain = g * ((j % 2) ? 0.41 : 0.87);
                grain (t, head - (reverse ? length * 0.88 * speed : 0), length, speed, gain, span * pan,
                       reverse ? length * 0.88 : 0.0016, length * (reverse ? 0.12 : 0.85));
            }
            pingPong (space, gap);

            for (double t = 0; t < 8; t += period)
                grain (t - offset, 0, period, backwards ? -root : root, 1, side * std::cos (pi * 2 * t / 8), 0.007, 0.018);

            // voce 2: onde di grani lunghi e sovrapposti, a rapporti di ottava
            Random cloud (p.seed ^ 0x9166bd09u);
            const int count = 2 + (int) std::floor (amount * 3 + cloud());
            const double direction = cloud() < 0.5 ? 1 : -1;
            const double shift = cloud();
            for (int j = 0; j < count; ++j)
            {
                const double start = (j + shift + cloud() * 0.33) * 8 / count;
                const double centre = pick (cloud);
                const double speeds[] { 0.125, 0.25, 0.5, 0.5, 1 };
                const double base = choose (cloud, speeds);
                const double speed = base * (cloud() < 0.58 ? -1 : 1);
                const double stretch = 0.04 + 0.25 * cloud();
                const double length = 0.66 + 0.72 * cloud() + 0.55 * amount;
                const double pan = direction * ((j % 2) ? -1 : 1) * (0.4 + 0.45 * cloud());
                const double g = 0.48 + 0.42 * cloud();
                const double gain = g * (1.24 - amount * 0.3);
                const int grains = 4 + (int) std::floor (5 * amount);
                for (int k = 0; k < grains; ++k)
                {
                    const double u = (double) k / (grains - 1);
                    const double width = (0.45 + 0.42 * cloud()) * length;
                    const double ratio = speed * (1 + drift * 0.012 * (cloud() - 0.5));
                    const double head = centre + speed * stretch * (u - 0.5) - ratio * width * 0.5;
                    grain (start + u * length - width * 0.5, head, width, ratio,
                           gain * (0.24 + 0.76 * std::sin (pi * u)) * 1.32 / std::sqrt ((double) grains),
                           span * (pan + (u - 0.5) * 0.72), width * 0.51, width * 0.49);
                }
            }
        }

        void pingPong (double space, double gap)
        {
            if (space == 0) return;
            const auto len = (size_t) jsRound (gap * rate);
            std::vector<float> a (len, 0.0f), b (len, 0.0f);
            const double cutoff = 1 - std::exp (-2 * pi * 6100 / rate);
            const double wet = std::min (0.91, 1.7 * space);
            const double feedback = 0.68 + space * 0.16;
            const auto total_ = (long) n;
            double x = 0, y = 0;
            size_t k = 0;
            for (long i = -std::min (total_, (long) len * 44); i < total_; ++i)
            {
                const auto j = (size_t) (i < 0 ? i + total_ : i);
                x += (a[k] - x) * cutoff;
                y += (b[k] - y) * cutoff;
                a[k] = (float) (right[j] + y * feedback);
                b[k] = (float) (left[j] + x * feedback);
                if (++k == len) k = 0;
                if (i >= 0)
                {
                    left[j] = (float) (left[j] + wet * x);
                    right[j] = (float) (right[j] + wet * y);
                }
            }
        }

        void rhythm (const WeavePatch& p, double amount, double bpm, double drift, double space)
        {
            struct Note { int i; bool strong; double speed, head, gain, width, pan; };
            const double step = 15 / bpm;
            const double swing = Random (p.seed)() * 0.19;
            auto time = [&] (int tick) { return (tick + (tick % 2) * swing) * step; };
            const uint32_t salts[] { 0x9ca2e94bu, 0x3a55eff9u, 0x13cdc044u };
            const double tones[] { 0.23, 0.62, 1.01 }, gains[] { 1.14, 0.8, 0.49 }, widths[] { 0.118, 0.079, 0.046 };

            for (int voice = 0; voice < 3; ++voice)
            {
                Random rand (p.seed ^ salts[voice]);
                Random fill (p.seed ^ ((uint32_t) (p.cycle + voice * 3) * 0x7acd6ae3u));
                double heads[4];
                for (auto& h : heads) h = pick (rand);
                const double pan = (rand() - 0.5) * drift;
                const double tone = tones[voice] + rand() * 0.15;
                std::vector<Note> pattern;
                for (int i = 0; i < 16; ++i)
                {
                    const bool down = i % 8 == 0, back = i % 8 == 4;
                    const double weights[] {
                        down ? 1 : (i % 2 == 0 ? 0.17 : 0.035) + amount * 0.15,
                        back ? 1 : (i % 2 == 1 ? 0.07 : 0.15) + amount * 0.22,
                        i == 2 ? 1 : i % 4 == 2 ? 0.86 : 0.09 + amount * 0.42
                    };
                    if (rand() > weights[voice]) continue;
                    const bool strong = (down && voice == 0) || (back && voice == 1);
                    Note note { i, strong, tone, 0, 0, 0, 0 };
                    if (! strong)
                    {
                        const double e = rand() * 2.2 - 0.89;
                        const double sign = rand() < 0.33 ? -1 : 1;
                        note.speed = tone * std::pow (2.0, e) * sign;
                    }
                    note.head = strong ? heads[0] : choose (rand, heads);
                    note.gain = gains[voice] * (strong ? 1 : 0.47 + 0.57 * rand());
                    note.width = widths[voice] * (0.47 + 0.68 * rand());
                    note.pan = voice ? pan + (rand() - 0.5) * 1.3 * drift : pan * 0.27;
                    pattern.push_back (note);
                }
                for (int bar = 0; bar < 4; ++bar)
                    for (const auto& note : pattern)
                    {
                        const bool vary = fill() < (note.strong ? 0.13 : voice == 2 ? 0.7 : 0.39);
                        if (vary && ! note.strong && fill() < 0.2) continue;
                        int reps = 1;
                        if (vary && fill() < amount * 0.55) reps = 2 + (bar == 3 ? 2 : 0);
                        const double ratio = note.speed * (vary ? 0.59 + 1.02 * fill() : 1);
                        const double stretch = vary ? 0.6 + 2.5 * fill() : 1;
                        const double width = std::min (note.width * stretch, step * (vary ? 1.64 : 0.96) / reps);
                        double bend = 0;
                        if (vary && fill() < 0.48) bend = -0.87 + fill() * 1.75;
                        const double pos = (vary ? choose (fill, heads) : note.head) - ratio * 0.008;
                        for (int k = 0; k < reps; ++k)
                        {
                            const double t = time (bar * 16 + note.i) + step * k / reps;
                            const double gain = note.gain * (1 - k * 0.15);
                            grain (t, pos, width, ratio, gain, note.pan, 0.00082, width * 0.92, bend);
                            if (voice && k == 0 && space > 0.01)
                                grain (t + 3 * step, pos, width, ratio, gain * space * 0.41, -note.pan, 0.002, width * 0.9);
                        }
                    }
            }
        }

        // quattro linee in retroazione con smorzamento: la stanza
        void room (double space, bool rhythmic)
        {
            if (space == 0) return;
            const double seconds[] { 0.0377, 0.0479, 0.0617, 0.0793 };
            std::vector<float> line[4];
            for (int c = 0; c < 4; ++c) line[c].assign ((size_t) jsRound (seconds[c] * rate), 0.0f);
            auto &a = line[0], &b = line[1], &c = line[2], &d = line[3];
            const double delay = (rhythmic ? 0.42 : 0.61) + space * 0.26;
            const double wet = space * (rhythmic ? 0.48 : 0.83);
            const double cutoff = 1 - std::exp (-2 * pi * 4600 / rate);
            size_t ia = 0, ib = 0, ic = 0, id = 0;
            double x = 0, y = 0, z = 0, w = 0;
            const auto total_ = (long) n;
            for (long i = -std::min (total_, (long) std::floor (rate * (0.65 + space * 2.45))); i < total_; ++i)
            {
                const auto j = (size_t) (i < 0 ? i + total_ : i);
                const double l = left[j], r = right[j];
                x += (a[ia] - x) * cutoff;
                y += (b[ib] - y) * cutoff;
                z += (c[ic] - z) * cutoff;
                w += (d[id] - w) * cutoff;
                const double h = (x + y + z + w) * 0.5;
                a[ia] = (float) (l * 0.5 + (y - h) * delay);
                b[ib] = (float) (r * 0.5 + (z - h) * delay);
                c[ic] = (float) (-l * 0.5 + (w - h) * delay);
                d[id] = (float) (-r * 0.5 + (x - h) * delay);
                if (++ia == a.size()) ia = 0;
                if (++ib == b.size()) ib = 0;
                if (++ic == c.size()) ic = 0;
                if (++id == d.size()) id = 0;
                if (i >= 0)
                {
                    left[j] = (float) (left[j] + (x - y) * wet);
                    right[j] = (float) (right[j] + (z - w) * wet);
                }
            }
        }

        void motion (uint32_t seed, double drift)
        {
            const double phi = (double) (seed % 251u) * pi * 2 / 251;
            for (size_t i = 0; i < n; i += 64)
            {
                const double t = (double) i * 2 * pi / (double) n;
                const double move = (0.29 * std::sin (t + phi) + 0.15 * std::sin (3 * t - phi)) * drift;
                for (size_t j = i; j < std::min (i + 64, n); ++j)
                {
                    left[j] = (float) (left[j] * (1 - move));
                    right[j] = (float) (right[j] * (1 + move));
                }
            }
        }

        void master()
        {
            double sum = 0;
            for (size_t i = 0; i < n; ++i) sum += (double) left[i] * left[i] + (double) right[i] * right[i];
            const double gain = std::min (18.0, 0.124 / std::sqrt (sum / (double) (2 * n)));
            for (auto* ch : { &left, &right })
                for (auto& s : *ch)
                {
                    const double x = s * gain;
                    const double excess = std::abs (x) - 0.66;
                    s = (float) (excess > 0 ? (x < 0 ? -1.0 : 1.0) * (0.66 + excess / (1 + excess / 0.30)) : x);
                }
        }

        double rate;
        size_t m, n;
        std::vector<float> left, right;

    private:
        std::vector<float> tape, bright;
        std::vector<double> energy;
        std::vector<size_t> peaks;
        double total = 0;
    };
} // namespace weavedetail

inline WeaveLoop weave (const std::vector<float>& input, double rate, const WeavePatch& p)
{
    if (input.empty() || rate <= 0) return {};
    const double bpm = clampT (p.bpm, 60.0, 180.0);
    const double amount = clampT (p.amount, 0.0, 1.0), drift = clampT (p.drift, 0.0, 1.0), space = clampT (p.space, 0.0, 1.0);
    const auto n = (size_t) weavedetail::jsRound (rate * (p.rhythm ? 960 / bpm : 8));
    weavedetail::Loom loom (input, rate, n);
    if (p.rhythm) loom.rhythm (p, amount, bpm, drift, space);
    else loom.texture (p, amount, drift, space);
    loom.room (space, p.rhythm);
    if (! p.rhythm && drift > 0) loom.motion (p.seed, drift);
    loom.master();
    return { std::move (loom.left), std::move (loom.right) };
}
} // namespace mul
