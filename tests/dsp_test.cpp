// Test del motore, senza JUCE: testine, nastro, registrazione, effetti.
#include "dsp/Engine.h"
#include "dsp/Weave.h"
#include "weave_ref.h"
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>

using namespace mul;

static bool allOk = true;
static void check (bool c, const std::string& what)
{
    std::printf ("%-72s %s\n", what.c_str(), c ? "OK" : "ERRORE");
    allOk &= c;
}

static constexpr double sr = 48000.0;

// nastro di prova: rumore deterministico, diverso campione per campione
static std::shared_ptr<Tape> noiseTape (size_t n, bool mono = false)
{
    auto t = std::make_shared<Tape>();
    t->rate = sr;
    t->mono = mono;
    t->l.resize (n);
    t->r.resize (n);
    unsigned s = 12345;
    for (size_t i = 0; i < n; ++i)
    {
        s = s * 1103515245u + 12345u;
        t->l[i] = ((float) ((s >> 16) & 0x7fff) / 32768.0f - 0.5f) * 0.5f;
        t->r[i] = mono ? t->l[i] : -t->l[i] * 0.5f;
    }
    return t;
}

// solo la testina 1, a volume pieno, velocità 1, niente effetti
static Params solo()
{
    Params p = defaultParams();
    p.level = 1.0f;
    for (auto& h : p.heads) { h.muted = true; h.pingPong = false; h.speed = 1.0f; h.volume = 1.0f; }
    p.heads[0].muted = false;
    return p;
}

struct Rig
{
    Engine e;
    std::vector<float> l, r;
    explicit Rig (const Params& p, TapePtr tape = nullptr)
    {
        e.prepare (sr);
        e.outputStageEnabled = false;
        e.setParams (p);
        e.reset();
        if (tape) { e.setTape (tape, false); e.play(); }
    }
    void run (size_t n, float in = 0.0f)
    {
        std::vector<float> il (n, in), ol (n), orr (n);
        e.process (il.data(), il.data(), ol.data(), orr.data(), (int) n);
        l.insert (l.end(), ol.begin(), ol.end());
        r.insert (r.end(), orr.begin(), orr.end());
    }
};

static bool finite (const std::vector<float>& v)
{
    for (float x : v) if (! std::isfinite (x)) return false;
    return true;
}

static float maxDiff (const std::vector<float>& out, size_t from, size_t to, const std::function<float (size_t)>& ref)
{
    float d = 0;
    for (size_t i = from; i < to; ++i) d = std::max (d, std::abs (out[i] - ref (i)));
    return d;
}

static void looperTests()
{
    const size_t n = 12000;
    auto tape = noiseTape (n);
    {
        Rig rig (solo(), tape);
        rig.run (3 * n);
        check (maxDiff (rig.l, 1000, 3 * n, [&] (size_t i) { return tape->l[i % n]; }) < 1.0e-5f, "testina a 1x: ripete il nastro identico");
        check (maxDiff (rig.r, 1000, 3 * n, [&] (size_t i) { return tape->r[i % n]; }) < 1.0e-5f, "nastro stereo al centro: canali inalterati");
    }
    {
        auto p = solo(); p.reverse = true;
        Rig rig (p, tape);
        rig.run (3 * n);
        check (maxDiff (rig.l, 1000, 3 * n, [&] (size_t i) { return tape->l[n - 1 - (i % n)]; }) < 1.0e-5f, "reverse: legge il nastro al contrario");
    }
    {
        auto p = solo(); p.heads[0].pingPong = true;
        Rig rig (p, tape);
        rig.run (4 * n);
        check (maxDiff (rig.l, 1000, 4 * n, [&] (size_t i) { const auto k = i % (2 * n); return tape->l[k < n ? k : 2 * n - 1 - k]; }) < 1.0e-5f,
               "ping-pong: avanti e indietro, periodo doppio");
    }
    {
        auto p = solo(); p.heads[0].speed = 0.5f;
        Rig rig (p, tape);
        rig.run (3 * n);
        // un campione su due cade esattamente sul nastro (la qualità di quelli in mezzo: tapeTests)
        check (maxDiff (rig.l, 1000, 2 * n, [&] (size_t i) { return i % 2 ? rig.l[i] : tape->l[(i / 2) % n]; }) < 1.0e-4f,
               "speed 0,5: passo dimezzato");
    }
    {
        auto mono = noiseTape (n, true);
        Rig rig (solo(), mono);
        rig.run (n);
        const float g = (float) std::sqrt (0.5);
        check (maxDiff (rig.l, 1000, n, [&] (size_t i) { return mono->l[i] * g; }) < 1.0e-5f
               && maxDiff (rig.r, 1000, n, [&] (size_t i) { return mono->l[i] * g; }) < 1.0e-5f, "sorgente mono al centro: potenza costante (-3 dB)");
    }
    {
        Tape previous = *noiseTape (1000), take = *noiseTape (1000);
        for (auto& v : previous.l) v = 0.75f;
        for (auto& v : take.l) v = 0.75f;
        auto mixed = mixOverdub (&previous, take, 500);
        check (std::abs (mixed->l[100] - 1.0f) < 1.0e-4f && mixed->l.size() == 1000, "overdub: somma sul loop e normalizza oltre il fondo scala");
        Tape shortTake = *noiseTape (480);
        for (auto& v : shortTake.l) v = 0.25f;
        Tape silent = previous;
        std::fill (silent.l.begin(), silent.l.end(), 0.0f);
        auto at = mixOverdub (&silent, shortTake, 700);
        // su una ripresa così corta le dissolvenze di 240 campioni si toccano a metà
        check (std::abs (at->l[940] - 0.25f * 239.0f / 240.0f) < 1.0e-4f && at->l[600] == 0.0f
               && std::abs (at->l[60] - 0.25f * 119.0f / 240.0f) < 1.0e-4f,
               "overdub: la ripresa entra dalla posizione della lancetta, in circolo");
    }
    {
        auto one = noiseTape (1);
        auto p = defaultParams(); p.reverse = true; p.heads[0].pitch = 7; p.heads[1].delayOn = true;
        Rig rig (p, one);
        rig.run (20000);
        rig.e.beginScratch (0, true); rig.e.moveScratch (3.0); rig.run (2000); rig.e.endScratch(); rig.run (30000);
        check (finite (rig.l) && finite (rig.r), "nastro di 1 campione: uscita finita");
    }
    {
        Rig rig (solo(), tape);
        rig.e.startCapture (48000);
        rig.run (1000, 0.5f);
        rig.e.cancelCapture();
        rig.e.setTape (nullptr, false);
        rig.run (60000, 0.5f);
        check (rig.e.getCaptureState() == Engine::idle && ! rig.e.tapePtr() && ! rig.e.isPlaying() && std::abs (rig.l.back()) < 1.0e-6f,
               "clear durante la registrazione lascia il nastro vuoto");
    }
    {
        Rig rig (solo());
        rig.e.startCapture (4800, 1000, true);
        rig.run (1000, 0.1f);
        rig.run (4800, 0.3f);
        const bool ready = rig.e.getCaptureState() == Engine::ready;
        auto c = rig.e.takeCapture();
        check (ready && c.take.size() == 4800 && c.take.mono && c.take.l.front() == 0.3f && c.take.r.back() == 0.3f,
               "registrazione: parte dopo l'attesa e dura quanto richiesto");
    }
    {
        Rig rig (solo(), tape);
        rig.run (n + 3000);
        check (std::abs (rig.e.needleFraction() - 0.25f) < 0.01f && std::abs (rig.e.headFraction (0) - 0.25f) < 0.01f, "lancetta e testina seguono il nastro");
        rig.e.startCapture (1000);
        rig.run (1000, 0.0f);
        check (std::abs (rig.e.takeCapture().offsetSeconds - 3000.0 / sr) < 2.0 / sr, "overdub: ricorda dove cadeva la lancetta");
    }
    {
        Rig rig (solo());
        rig.e.setTape (noiseTape (48000), false);
        check (rig.e.beginScratch (0, false), "scratch da fermo: accettato");
        float peak = 0;
        for (int i = 1; i <= 50; ++i) { rig.e.moveScratch (i * 0.02); rig.run (480); }
        for (float v : rig.l) peak = std::max (peak, std::abs (v));
        rig.e.endScratch();
        rig.run (48000);
        check (peak > 0.05f && std::abs (rig.l.back()) < 1.0e-6f, "scratch: suona mentre si gira, poi tace");
        rig.e.play();
        rig.run (2000);
        check (rig.e.headFraction (0) > 0.9f || rig.e.headFraction (0) < 0.2f, "dopo lo scratch la testina riparte da dove è stata lasciata");
    }
    {
        Rig rig (solo(), tape);
        rig.run (5000);
        rig.e.stop();
        rig.run (5000);
        check (! rig.e.isPlaying() && std::abs (rig.l.back()) < 1.0e-6f, "stop: silenzio dopo la dissolvenza");
    }
}

static void effectTests()
{
    {
        HeadDelay d;
        d.prepare (sr);
        d.set (true, 0.1, 0.5f);
        std::vector<float> out;
        for (int i = 0; i < 20000; ++i) out.push_back (d.process ({ i == 1000 ? 1.0f : 0.0f, 0.0f }).l);
        check (std::abs (out[1000 + 4800] - 1.0f) < 0.01f && std::abs (out[1000 + 9600] - 0.5f) < 0.01f, "delay: ritorno dopo il tempo, poi per il feedback");
    }
    {
        std::vector<float> h (700);
        for (size_t i = 0; i < h.size(); ++i) h[i] = (float) std::sin (0.37 * (double) i) * (1.0f - (float) i / 700.0f) * 0.1f;
        Convolver c;
        c.prepare (h, 128);
        auto tape = noiseTape (3000);
        std::vector<float> out;
        for (size_t i = 0; i < 3000; ++i) out.push_back (c.process (tape->l[i]));
        float err = 0;
        for (size_t i = 128; i < 3000; ++i)
        {
            double y = 0;
            const size_t j = i - 128;
            for (size_t k = 0; k <= j && k < h.size(); ++k) y += (double) h[k] * tape->l[j - k];
            err = std::max (err, (float) std::abs (y - out[i]));
        }
        check (err < 1.0e-5f, "convoluzione a partizioni = convoluzione diretta");
    }
    {
        const auto ir = reverbImpulse (sr, 3.5, 1);
        double power = 0;
        for (auto& ch : ir) for (float v : ch) power += (double) v * v;
        const double rms = std::sqrt (power / (double) (2 * ir[0].size()));
        check (std::abs (rms - 0.00125 * 44100.0 / sr) < 1.0e-5, "risposta del riverbero normalizzata come nel browser");
    }
    {
        Glitch g;
        g.prepare (sr);
        bool same = true;
        for (int i = 0; i < 50000; ++i) { const float x = std::sin (0.01f * (float) i); same &= g.process ({ x, x }).l == x; }
        check (same, "glitch a zero: trasparente");
    }
    {
        MasterFilter f;
        f.prepare (sr);
        f.set (-100);
        float peak = 0;
        for (int i = 0; i < 96000; ++i)
        {
            const float x = (float) std::sin (2 * pi * 5000.0 * i / sr);
            const float y = f.process ({ x, x }).l;
            if (i > 48000) peak = std::max (peak, std::abs (y));
        }
        check (peak < 0.01f, "filtro a -100: 5 kHz attenuati di oltre 40 dB");
    }
    {
        Freeze f;
        f.prepare (sr);
        for (int i = 0; i < 48000; ++i) { const float x = (float) std::sin (0.05 * i) * 0.5f; f.process ({ x, x }, true); }
        f.setHeld (true);
        float peak = 0;
        for (int i = 0; i < 96000; ++i) { const auto y = f.process ({ 0, 0 }, true); if (i > 48000) peak = std::max (peak, std::abs (y.l)); }
        f.setHeld (false);
        float tail = 0;
        for (int i = 0; i < 20000; ++i) { const auto y = f.process ({ 0, 0 }, true); if (i > 10000) tail = std::max (tail, std::abs (y.l)); }
        check (peak > 0.2f && tail == 0.0f, "freeze: tiene il suono finché premuto, poi lo lascia");
    }
    {
        OutputStage o;
        o.prepare (sr);
        float peak = 0;
        for (int i = 0; i < 48000; ++i) peak = std::max (peak, std::abs (o.process ({ (i % 200 < 100 ? 8.0f : -8.0f), 0 }).l));
        check (peak <= 0.9801f, "uscita sempre entro 0,98");
    }
    {
        auto tape = noiseTape (24000);
        auto p = solo();
        Rig a (p, tape), b (p, tape);
        p.drift = 80;
        Rig c (p, tape);
        a.run (96000); b.run (96000); c.run (96000);
        check (a.l == b.l && a.l != c.l && finite (c.l), "drift: fermo a zero, muove le testine quando si alza");
    }
    {
        // un colpo netto al secondo: col Drift alzato deve uscire sempre una volta sola
        auto tape = noiseTape (4 * 48000, true);
        std::fill (tape->l.begin(), tape->l.end(), 0.0f);
        for (size_t at = 1000; at < tape->l.size(); at += 48000)
            for (size_t i = 0; i < 48; ++i) tape->l[at + i] = 0.5f * (1.0f - (float) i / 48.0f);
        tape->r = tape->l;
        int doubled = 0;
        const std::pair<float, float> settings[] { { 30.0f, 0.0f }, { 100.0f, 0.0f }, { 0.0f, 7.0f }, { 0.0f, -5.0f }, { 0.0f, 1.0f } };
        for (auto [drift, pitch] : settings)
        {
            auto p = solo();
            p.drift = drift;
            p.heads[0].pitch = pitch;
            Rig rig (p, tape);
            rig.run (60 * 48000);
            size_t last = 0;
            for (size_t i = 0; i < rig.l.size(); ++i)
                if (std::abs (rig.l[i]) + std::abs (rig.r[i]) > 0.08f)
                {
                    if (last != 0 && i - last > 960 && i - last < 9600) ++doubled;   // due attacchi fra 20 e 200 ms
                    last = i;
                }
        }
        check (doubled == 0, "drift: nessun colpo doppio (" + std::to_string (doubled) + ")");
    }
    {
        auto p = defaultParams();
        p.reverb = 0.7f; p.shimmer = 0.6f; p.glitch = 0.4f; p.filter = 30; p.drift = 60;
        for (auto& h : p.heads) { h.delayOn = true; h.pitch = 5; }
        Rig rig (p, noiseTape (144000));
        rig.e.outputStageEnabled = true;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 10; ++i) { p.freeze = i % 3 == 0; p.reverse = i % 4 >= 2; p.heads[1].pingPong = i % 2; rig.e.setParams (p); rig.run (48000); }
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        float peak = 0;
        for (float v : rig.l) peak = std::max (peak, std::abs (v));
        std::printf ("  tutto acceso: %.1f%% di un core, picco %.2f\n", secs * 10.0, peak);
        check (finite (rig.l) && finite (rig.r) && peak > 0.05f && peak <= 0.9801f, "tutto acceso: suono finito e limitato");
        check (rig.e.copyMemory().size() > (size_t) (9 * sr), "memoria: conserva l'uscita suonata");
    }
}

// quanto di un suono NON è la sinusoide attesa (dB rispetto a un tono a piena ampiezza di prova)
static double residualDb (const std::vector<float>& out, size_t from, size_t n, double hz, double reference)
{
    double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 2.0 * pi * hz * (double) i / sr, a = std::sin (w), b = std::cos (w), y = out[from + i];
        ss += a * a; cc += b * b; sc += a * b; ys += y * a; yc += y * b;
    }
    const double det = ss * cc - sc * sc;
    const double ka = (ys * cc - yc * sc) / det, kb = (yc * ss - ys * sc) / det;
    double e = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 2.0 * pi * hz * (double) i / sr;
        const double d = out[from + i] - (hz > 0 ? ka * std::sin (w) + kb * std::cos (w) : 0.0);
        e += d * d;
    }
    return 10.0 * std::log10 (e / (double) n / (reference * reference * 0.5) + 1e-20);
}

static std::shared_ptr<Tape> sineTape (double hz)
{
    auto t = noiseTape (48000, true);
    for (size_t i = 0; i < t->l.size(); ++i) t->l[i] = t->r[i] = (float) (0.5 * std::sin (2.0 * pi * hz * (double) i / sr));
    return t;
}

// il nastro: niente frequenze inventate, e la velocità cambia con l'inerzia di un motore
static void tapeTests()
{
    const double reference = 0.5 * std::sqrt (0.5);     // sinusoide 0,5 con pan al centro
    {
        auto p = solo(); p.heads[0].speed = 0.375f;
        Rig rig (p, sineTape (6000.0));
        rig.run (48000);
        const double db = residualDb (rig.l, 2400, 36000, 2250.0, reference);
        check (db < -60.0, "nastro lento: nessuna frequenza finta (" + std::to_string ((int) db) + " dB)");
    }
    {
        auto p = solo(); p.heads[0].speed = 2.0f;
        Rig rig (p, sineTape (15000.0));
        rig.run (48000);
        const double db = residualDb (rig.l, 2400, 36000, 0.0, reference);
        check (db < -50.0, "nastro veloce: gli ultrasuoni non tornano indietro (" + std::to_string ((int) db) + " dB)");
    }
    {
        auto p = solo(); p.heads[0].pitch = 12.0f;
        Rig rig (p, sineTape (1000.0));
        rig.run (48000);
        const double db = residualDb (rig.l, 2400, 36000, 2000.0, reference);
        check (db < -60.0, "pitch +12: nastro al doppio, un'ottava sopra e pulita (" + std::to_string ((int) db) + " dB)");
    }
    {
        auto p = solo();
        Rig rig (p, sineTape (1000.0));
        rig.run (24000);
        p.heads[0].speed = 2.0f;
        rig.e.setParams (p);
        rig.run (48000);
        auto hz = [&] (size_t from)
        {
            int crossings = 0;
            for (size_t i = from + 1; i < from + 960; ++i) crossings += rig.l[i - 1] < 0 && rig.l[i] >= 0;
            return crossings * 50;
        };
        const int early = hz (24000 + 100), late = hz (24000 + 24000);
        check (early > 1000 && early < 1700 && std::abs (late - 2000) <= 50,
               "cambio di velocità con inerzia (" + std::to_string (early) + " → " + std::to_string (late) + " Hz)");
    }
}

static void weaveTests()
{
    // stesso ingresso di tools/make_refs.js
    std::vector<float> input (88200);
    uint32_t s = 12345;
    for (size_t i = 0; i < input.size(); ++i)
    {
        s = s * 1103515245u + 12345u;
        const auto k = (double) (i % 11025);
        input[i] = (float) (((double) ((s >> 16) & 0x7fff) / 32768.0 - 0.5) * (k < 6000 ? 1 - k / 6000 : 0));
    }
    int index = 0;
    for (const auto& ref : weaveRefs)
    {
        const WeavePatch p { ref.rhythm, ref.seed, ref.amount, ref.bpm, ref.drift, ref.space, ref.cycle };
        const auto out = weave (input, 44100, p);
        float worst = out[0].size() == ref.length ? 0.0f : 1.0f;
        if (out[0].size() == ref.length)
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 64; ++i)
                    worst = std::max (worst, std::abs (out[(size_t) c][(size_t) std::floor ((i + 0.37) * (double) ref.length / 64)] - ref.v[c][i]));
        check (worst < 2.0e-4f, "Telaio " + std::string (ref.rhythm ? "rhythm" : "texture") + " #" + std::to_string (++index)
                                + " uguale all'originale (scarto " + std::to_string (worst) + ")");
    }
    const auto silent = weave (std::vector<float> (88200, 0.0f), 44100, {});
    check (finite (silent[0]) && silent[0].size() == 352800, "Telaio su silenzio: uscita finita");
    check (weave ({}, 44100, {})[0].empty(), "Telaio senza sorgente: niente uscita");
}

int main()
{
    looperTests();
    effectTests();
    tapeTests();
    weaveTests();
    std::printf (allOk ? "\nTutto a posto.\n" : "\nCi sono errori.\n");
    return allOk ? 0 : 1;
}
