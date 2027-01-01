#pragma once
#include "Common.h"
#include "Tape.h"
#include "TapeReader.h"
#include "Effects.h"
#include "Convolver.h"
#include <atomic>

// Il motore di F:Loop: quattro testine sul nastro, scratch, drift, catena master,
// registrazione dall'ingresso e memoria degli ultimi 30 secondi.
// Tutti i metodi sono per il thread audio, tranne quelli indicati "altro thread".
// prepare() è l'unico che alloca.
namespace mul
{
class Engine
{
public:
    static constexpr double memorySeconds = 30.0;

    void prepare (double rate)
    {
        sr = rate;
        for (auto& h : heads)
        {
            h.delay.prepare (sr);
            h.gain.prepare (sr, 0.012);
            h.pan.prepare (sr, 0.015);
        }
        reverb.prepare (sr, 3.5, 0x51a7);
        shimmer.prepare (sr, 2.4, 0x2c9f);
        filter.prepare (sr);
        freeze.prepare (sr);
        glitch.prepare (sr);
        output.prepare (sr);
        level.prepare (sr, 0.015);
        bus.prepare (sr, 0.004);
        envStep = (float) (1.0 / (0.012 * sr));
        inertia = 1.0 - std::exp (-1.0 / (sr * 0.06));
        seek = 1.0 - std::exp (-1.0 / (sr * 0.009));
        scratchFade = (float) (1.0 - std::exp (-1.0 / (sr * 0.004)));

        const auto cap = (size_t) (maxLoopSeconds * sr) + 1;
        capL.assign (cap, 0.0f);
        capR.assign (cap, 0.0f);
        memL.assign ((size_t) (memorySeconds * sr), 0.0f);
        memR.assign (memL.size(), 0.0f);
        memWritten.store (0);
        captureState.store (idle);
        reset();
    }

    void reset()
    {
        for (auto& h : heads)
        {
            h.cur = {}; h.old = {};
            h.delay.reset();
            h.snapRate = true;
        }
        reverb.reset(); shimmer.reset(); filter.reset(); freeze.reset(); glitch.reset(); output.reset();
        level.snap (params.level);
        bus.snap (1.0f);
        for (int i = 0; i < numHeads; ++i)
        {
            heads[(size_t) i].gain.snap (headGain (i));
            heads[(size_t) i].pan.snap (params.heads[(size_t) i].pan);
        }
        playing.store (false);
        scratching = false;
        scratchRelease = 0;
        needle = 0.0;
        spin = 1.0;
        resume.valid = false;
        driftTime = 0.0;
    }

    double sampleRate() const { return sr; }

    bool outputStageEnabled = true;     // i test la spengono per leggere il nastro pulito

    //==============================================================================
    const TapePtr& tapePtr() const { return tape; }

    // keepPhases: sovraincisione o annulla a nastro della stessa lunghezza, le testine proseguono
    void setTape (TapePtr next, bool keepPhases)
    {
        const bool keep = keepPhases && playing.load() && next && tape && ! next->empty()
                          && std::abs (next->seconds() - tape->seconds()) < 0.001;
        endScratch (true);
        freeze.reset();
        resume.valid = false;
        if (keep)
        {
            tape = std::move (next);
            for (auto& h : heads)
                restart (h, h.cur.phase, h.cur.octPhase);
        }
        else
        {
            stop();
            tape = std::move (next);
        }
    }

    // elapsedSeconds: da quanto il loop "sta già girando" (per restare allineati alla battuta)
    void play (double elapsedSeconds = 0.0)
    {
        if (! tape || tape->empty()) return;
        endScratch (true);
        const double n = (double) tape->size();
        for (int i = 0; i < numHeads; ++i)
        {
            auto& h = heads[(size_t) i];
            const auto& p = params.heads[(size_t) i];
            h.pingPong = p.pingPong;
            double phase;
            if (resume.valid)
                phase = startingPhase (h, resume.position[(size_t) i] * tape->rate,
                                       scratchBackwards (i));
            else
                phase = wrap (elapsedSeconds * tape->rate * rateOf (p), p.pingPong ? 2.0 * n : n);
            restart (h, phase, phase);
            h.snapRate = true;                  // chi parte è già a regime
        }
        needle = resume.valid ? resume.needle : elapsedSeconds;
        resume.valid = false;
        spin = 1.0;
        playing.store (true);
    }

    void stop()
    {
        endScratch (true);
        playing.store (false);
        needle = 0.0;
        spin = 1.0;
        for (auto& h : heads)
        {
            h.old = std::move (h.cur);
            h.cur = {};
        }
    }

    bool isPlaying() const { return playing.load(); }

    //==============================================================================
    void setParams (const Params& p)
    {
        const bool reverseChanged = p.reverse != params.reverse;
        const bool wasReversed = params.reverse;
        params.reverse = p.reverse;
        for (int i = 0; i < numHeads; ++i)
        {
            auto& h = heads[(size_t) i];
            const bool pp = p.heads[(size_t) i].pingPong;
            if (playing.load() && tape && h.cur.tape && (reverseChanged || pp != h.pingPong))
            {
                const double n = (double) tape->size();
                const double position = positionOf (h, h.cur.phase, wasReversed);
                bool backwards = pp ? ! params.reverse : params.reverse;
                if (pp == h.pingPong)     // solo reverse: stessa posizione, verso opposto
                    backwards = ! (h.pingPong ? h.cur.phase >= n : wasReversed);
                h.pingPong = pp;
                const double phase = startingPhase (h, position, backwards);
                restart (h, phase, phase);
            }
            h.pingPong = pp;
        }
        params = p;
        level.target = p.level;
        filter.set (p.filter);
        glitch.setAmount (p.glitch);
    }

    //==============================================================================
    // Registrazione. Pronta, la si ritira da un altro thread con takeCapture().
    enum CaptureState { idle = 0, waiting, capturing, ready };

    bool startCapture (size_t frames, size_t delaySamples = 0, bool monoInput = false)
    {
        if (captureState.load() == ready) return false;
        endScratch (true);
        capLength = clampT<size_t> (frames, 1, capL.size());
        capPos = 0;
        capDelay = delaySamples;
        capMono = monoInput;
        captureState.store (delaySamples > 0 ? waiting : capturing);
        if (delaySamples == 0) markCaptureStart();
        return true;
    }
    void cancelCapture() { if (captureState.load() != ready) captureState.store (idle); }
    int getCaptureState() const { return captureState.load(); }                       // altro thread
    float captureProgress() const { return progress.load(); }                         // altro thread
    // quanto tempo è passato dall'ultimo campione registrato
    double secondsSinceCapture() const { return (double) (clockSamples - capturedAt) / sr; }

    struct Capture
    {
        Tape take;
        double offsetSeconds = 0;      // dove cadeva la lancetta all'inizio
    };
    Capture takeCapture()                                                             // altro thread
    {
        Capture c;
        if (captureState.load() != ready) return c;
        c.take.rate = sr;
        c.take.mono = capMono;
        c.take.l.assign (capL.begin(), capL.begin() + (long) capLength);
        c.take.r.assign (capR.begin(), capR.begin() + (long) capLength);
        c.offsetSeconds = capOffset;
        captureState.store (idle);
        return c;
    }

    //==============================================================================
    // Scratch: "turns" è la rotazione del piatto dall'inizio del gesto, in giri.
    bool beginScratch (int selectedHead, bool hasNeedle)
    {
        if (scratching || ! tape || tape->empty() || captureState.load() != idle) return false;
        const double n = (double) tape->size(), dur = tape->seconds();
        Resume t;
        t.valid = true;
        t.reversed = params.reverse;
        for (int i = 0; i < numHeads; ++i)
        {
            auto& h = heads[(size_t) i];
            if (playing.load())
            {
                t.position[(size_t) i] = positionOf (h, h.cur.phase, params.reverse) / tape->rate;
                t.backwards[(size_t) i] = h.pingPong ? h.cur.phase >= n : params.reverse;
            }
            else if (resume.valid)
            {
                t.position[(size_t) i] = resume.position[(size_t) i];
                t.backwards[(size_t) i] = resume.backwards[(size_t) i];
            }
            else
            {
                t.position[(size_t) i] = 0.0;
                t.backwards[(size_t) i] = params.reverse;
            }
            t.pingPong[(size_t) i] = h.pingPong;
        }
        const bool needleKnown = hasNeedle && (playing.load() || resume.valid);
        t.needle = needleKnown ? wrap (playing.load() ? needle : resume.needle, dur) : 0.0;
        t.hasNeedle = needleKnown;
        transport = t;
        scratching = true;
        scratchRelease = 0;
        scratchBase = needleKnown ? t.needle : t.position[(size_t) clampT (selectedHead, 0, numHeads - 1)];
        scratchOffset = scratchCoastSum = 0.0;
        sinceMove = 0.0;
        scratchPos = scratchBase * tape->rate;
        scratchGain = 0.0f;
        spin = 1.0;
        return true;
    }

    void moveScratch (double turns)
    {
        if (! scratching || ! std::isfinite (turns)) return;
        scratchCoastSum += coastNow();
        sinceMove = 0.0;
        scratchOffset = turns * tape->seconds();
    }

    void endScratch (bool immediate = false)
    {
        if (! scratching) { if (immediate) scratchRelease = 0; return; }
        scratching = false;
        const double dur = tape ? tape->seconds() : 0.0;
        const double fade = immediate ? 0.01 : playing.load() ? 0.03 : 0.5;
        scratchRelease = scratchReleaseTotal = (size_t) (fade * sr);
        scratchReleaseGain = scratchGain;
        if (dur <= 0.0) return;

        const double moved = scratchOffset + scratchCoastSum + coastNow();
        Resume r = transport;
        for (int i = 0; i < numHeads; ++i)
        {
            r.position[(size_t) i] = wrap (transport.position[(size_t) i] + moved, dur);
            r.pingPong[(size_t) i] = heads[(size_t) i].pingPong;
        }
        r.needle = wrap (transport.needle + moved, dur);
        resume = r;
        if (! playing.load()) return;

        for (int i = 0; i < numHeads; ++i)
        {
            auto& h = heads[(size_t) i];
            const double phase = startingPhase (h, resume.position[(size_t) i] * tape->rate, scratchBackwards (i));
            restart (h, phase, phase);
        }
        if (transport.hasNeedle) needle = resume.needle;
        resume.valid = false;
        if (! immediate) { spin = 0.0; spinTime = 0.0; }   // il piatto riprende velocità in 0,5 s
    }

    bool isScratching() const { return scratching; }

    //==============================================================================
    void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const Stereo in { inL != nullptr ? inL[i] : 0.0f, inR != nullptr ? inR[i] : (inL != nullptr ? inL[i] : 0.0f) };
            const bool isPlayingNow = playing.load (std::memory_order_relaxed);
            if (controlCounter == 0) updateControls();
            controlCounter = (controlCounter + 1) % controlBlock;

            capture (in);
            ++clockSamples;

            Stereo dry, octave;
            const double spinRate = spinFactor();
            for (int h = 0; h < numHeads; ++h)
                renderHead (h, spinRate, dry, octave);

            if (isPlayingNow || captureState.load (std::memory_order_relaxed) == capturing)
                needle += spinRate / sr;

            const float busGain = bus.next();
            dry = dry * busGain;
            octave = octave * busGain;

            const Stereo scratch = renderScratch();
            dry += scratch;

            Stereo mix = dry;
            mix += reverb.process (dry);
            mix += shimmer.process (octave);
            mix = filter.process (mix);

            freeze.setHeld (params.freeze && (isPlayingNow || scratching));
            mix = freeze.process (mix, isPlayingNow || scratching);
            mix = mix * level.next();
            mix = glitch.process (mix);
            if (outputStageEnabled) mix = output.process (mix);

            if (isPlayingNow || freeze.isSounding()) remember (mix);
            meter (mix);

            outL[i] = mix.l;
            outR[i] = mix.r;
        }
        publish();
    }

    //==============================================================================
    // Per l'interfaccia (altro thread).
    float headFraction (int i) const { return uiHead[(size_t) i].load(); }
    float needleFraction() const { return uiNeedle.load(); }         // < 0: nessuna lancetta
    float energy() const { return uiEnergy.load(); }
    bool hasMemory() const { return memWritten.load() > 0; }

    // copia degli ultimi 30 s dell'uscita (altro thread)
    Tape copyMemory() const
    {
        Tape t;
        t.rate = sr;
        const size_t cap = memL.size();
        const size_t written = memWritten.load (std::memory_order_acquire);
        if (cap == 0 || written == 0) return t;
        size_t count = std::min (written, cap);
        // il thread audio continua a scrivere sui campioni più vecchi: se ne scarta un decimo di secondo
        if (count == cap) count -= std::min (count, (size_t) (sr * 0.1));
        t.l.resize (count);
        t.r.resize (count);
        const size_t start = written - count;
        for (size_t i = 0; i < count; ++i)
        {
            t.l[i] = memL[(start + i) % cap];
            t.r[i] = memR[(start + i) % cap];
        }
        return t;
    }

private:
    struct Voice
    {
        TapePtr tape;               // la voce che sfuma tiene vivo il nastro vecchio
        double phase = 0, octPhase = 0;
        bool pingPong = false, reverse = false;
        float env = 0;
    };

    struct Head
    {
        Voice cur, old;
        bool pingPong = false;
        HeadDelay delay;
        Smooth gain, pan;
        double speed = 1.0, rate = 1.0;     // voluta (velocità, Pitch, Drift) e attuale
        bool snapRate = true;
    };

    struct Resume
    {
        bool valid = false, reversed = false, hasNeedle = false;
        std::array<double, numHeads> position {};
        std::array<bool, numHeads> backwards {}, pingPong {};
        double needle = 0;
    };

    static constexpr int controlBlock = 64;
    static constexpr double coastSpeed = 0.22, holdDelay = 0.031;

    static double wrap (double x, double period)
    {
        if (period <= 0) return 0;
        x = std::fmod (x, period);
        return x < 0 ? x + period : x;
    }

    float headGain (int i) const
    {
        const auto& p = params.heads[(size_t) i];
        return p.muted ? 0.0f : p.volume;
    }

    double positionOf (const Head& h, double phase, bool reversed) const
    {
        const double n = (double) tape->size();
        if (h.pingPong) return phase >= n ? 2.0 * n - phase : phase;
        return reversed ? n - phase : phase;
    }

    double startingPhase (const Head& h, double position, bool backwards) const
    {
        const double n = (double) tape->size();
        if (backwards) return std::min ((h.pingPong ? 2.0 * n : n) - 1.0, (h.pingPong ? 2.0 * n : n) - position);
        return std::max (0.0, std::min (n - 1.0, position));
    }

    bool scratchBackwards (int i) const
    {
        if (! heads[(size_t) i].pingPong) return params.reverse;
        if (resume.pingPong[(size_t) i])
            return resume.backwards[(size_t) i] != (resume.reversed != params.reverse);
        return ! params.reverse;
    }

    void restart (Head& h, double phase, double octPhase)
    {
        h.old = std::move (h.cur);
        h.cur = {};
        h.cur.tape = tape;
        h.cur.pingPong = h.pingPong;
        h.cur.reverse = params.reverse;
        const double period = h.pingPong ? 2.0 * (double) tape->size() : (double) tape->size();
        h.cur.phase = wrap (phase, period);
        h.cur.octPhase = wrap (octPhase, period);
    }

    static float readAt (const std::vector<float>& s, const Voice& v, size_t i)
    {
        const size_t n = s.size();
        if (v.pingPong) return i < n ? s[i] : s[2 * n - 1 - i];
        return v.reverse ? s[n - 1 - i] : s[i];
    }

    // Il Pitch di una testina è la velocità del suo nastro, in semitoni: come il vari-speed
    static double rateOf (const HeadParams& p) { return (double) p.speed * std::pow (2.0, (double) p.pitch / 12.0); }

    Stereo read (const Voice& v, double phase, double step) const
    {
        const auto& t = *v.tape;
        const long period = (long) (v.pingPong ? 2 * t.size() : t.size());
        return reader.read (phase, step, period, [&] (long i) { return Stereo { readAt (t.l, v, (size_t) i), readAt (t.r, v, (size_t) i) }; });
    }

    // pan come lo StereoPannerNode (potenza costante; legge diversa per sorgenti mono e stereo)
    struct PanLaw { float ll, rl, lr, rr; };
    static PanLaw panLaw (float pan, bool mono)
    {
        const float half = (float) (pi * 0.5);
        if (mono)
        {
            const float x = (pan + 1.0f) * 0.5f;
            return { std::cos (x * half), 0.0f, 0.0f, std::sin (x * half) };     // ingresso solo a sinistra
        }
        if (pan <= 0)
        {
            const float x = pan + 1.0f;
            return { 1.0f, std::cos (x * half), 0.0f, std::sin (x * half) };
        }
        return { std::cos (pan * half), 0.0f, std::sin (pan * half), 1.0f };
    }

    void advance (Voice& v, double step)
    {
        const double period = v.pingPong ? 2.0 * (double) v.tape->size() : (double) v.tape->size();
        v.phase = wrap (v.phase + step, period);
        v.octPhase = wrap (v.octPhase + 2.0 * step, period);
    }

    void renderHead (int index, double spinRate, Stereo& dry, Stereo& octave)
    {
        auto& h = heads[(size_t) index];
        Stereo a, b;
        bool mono = false;

        // la velocità raggiunge quella voluta con l'inerzia di un motore
        if (h.snapRate || std::abs (h.speed - h.rate) < 1.0e-6) { h.rate = h.speed; h.snapRate = false; }
        else h.rate += (h.speed - h.rate) * inertia;

        const bool shimmering = params.shimmer > 0.0f;
        auto add = [&] (Voice& v)
        {
            const double step = h.rate * spinRate * v.tape->rate / sr;
            a += read (v, v.phase, step) * v.env;
            if (shimmering) b += read (v, v.octPhase, 2.0 * step) * v.env;
            mono = v.tape->mono;
            advance (v, step);
        };

        if (h.old.tape)
        {
            add (h.old);
            h.old.env -= envStep;
            if (h.old.env <= 0.0f) h.old = {};
        }
        if (h.cur.tape)
        {
            h.cur.env = std::min (1.0f, h.cur.env + envStep);
            add (h.cur);
        }

        const float pan = h.pan.next(), gain = h.gain.next();
        const auto law = panLaw (pan, mono);
        // con sorgente mono i due canali del nastro sono uguali: conta solo il primo
        Stereo pa { a.l * law.ll + a.r * law.rl, a.l * law.lr + a.r * law.rr };
        Stereo pb { b.l * law.ll + b.r * law.rl, b.l * law.lr + b.r * law.rr };
        if (mono) { pa.r = a.l * law.rr; pb.r = b.l * law.rr; }

        Stereo out = pa;
        const Stereo echo = h.delay.process (pa);
        out += echo * 0.4f;
        dry += out * gain;
        octave += pb * gain;
    }

    void updateControls()
    {
        const bool active = (playing.load() || scratching) && params.drift > 0.0f;
        if (active) driftTime += (double) controlBlock / sr;
        const double d = active ? params.drift / 100.0 : 0.0, t = driftTime;

        for (int i = 0; i < numHeads; ++i)
        {
            auto& h = heads[(size_t) i];
            const auto& p = params.heads[(size_t) i];
            const double phase = i * 1.85;
            const double slow = std::sin (t * (0.31 + i * 0.037) + phase);
            const double wide = std::sin (t * (0.49 - i * 0.043) + phase + 1.2);
            const double wobbled = d > 0 ? clampT (p.speed * (1.0 + 0.037 * slow * d), 0.125, 3.0) : (double) p.speed;
            h.speed = wobbled * std::pow (2.0, (double) p.pitch / 12.0);
            h.pan.target = d > 0 ? (float) clampT (p.pan + 0.42 * wide * d, -1.0, 1.0) : p.pan;
            h.gain.target = headGain (i);
            const bool echo = p.delayOn && ! p.muted && p.volume > 0 && playing.load() && ! scratching;
            h.delay.set (echo, p.delayTimeMs / 1000.0, p.delayFeedback);
        }
        const float wet = (float) clampT (params.reverb + d * 0.16 * std::sin (t * 0.28 + 0.85), 0.0, 1.0);
        reverb.setGain (wet * 1.35f);
        shimmer.setGain (params.shimmer * 0.65f);
        bus.target = scratching ? 0.0f : 1.0f;
    }

    double spinFactor()
    {
        if (spin >= 1.0) return 1.0;
        spinTime += 1.0 / sr;
        const double x = std::min (1.0, spinTime / 0.5);
        if (x >= 1.0) spin = 1.0;
        return coastSpeed + (1.0 - coastSpeed) * x * x * (3.0 - 2.0 * x);
    }

    double coastNow() const { return std::max (0.0, sinceMove - holdDelay) * coastSpeed; }

    Stereo renderScratch()
    {
        if (! tape || tape->empty() || (! scratching && scratchRelease == 0)) return {};
        const double ratio = tape->rate / sr;
        double destination = scratchPos;
        if (scratching)
        {
            sinceMove += 1.0 / sr;
            destination = (scratchBase + scratchOffset + scratchCoastSum + coastNow()) * tape->rate;
        }
        else
            destination = scratchPos + coastSpeed * ratio / seek;        // il disco rilasciato striscia ancora

        const double step = (destination - scratchPos) * seek;
        if (scratching)
        {
            const float volume = 0.8f * (float) std::min (1.0, std::abs (step) / (ratio * 0.2));
            scratchGain += (volume - scratchGain) * scratchFade;
        }
        else
        {
            scratchGain = scratchReleaseGain * (float) scratchRelease / (float) scratchReleaseTotal;
            --scratchRelease;
        }
        const auto& t = *tape;
        const Stereo out = reader.read (wrap (scratchPos, (double) t.size()), step, (long) t.size(),
                                        [&] (long i) { return Stereo { t.l[(size_t) i], t.r[(size_t) i] }; }) * scratchGain;
        scratchPos += step;
        return out;
    }

    void markCaptureStart()
    {
        capOffset = (tape && ! tape->empty() && playing.load()) ? wrap (needle, tape->seconds()) : 0.0;
        if (! playing.load()) needle = 0.0;
    }

    void capture (Stereo in)
    {
        const int state = captureState.load (std::memory_order_relaxed);
        if (state == waiting)
        {
            if (capDelay > 0) { --capDelay; return; }
            captureState.store (capturing);
            markCaptureStart();
        }
        else if (state != capturing) return;

        capL[capPos] = in.l;
        capR[capPos] = capMono ? in.l : in.r;
        if (++capPos >= capLength)
        {
            capturedAt = clockSamples + 1;
            captureState.store (ready, std::memory_order_release);
        }
    }

    void remember (Stereo x)
    {
        if (memL.empty()) return;
        const size_t w = memWritten.load (std::memory_order_relaxed);
        memL[w % memL.size()] = x.l;
        memR[w % memL.size()] = x.r;
        memWritten.store (w + 1, std::memory_order_release);
    }

    void meter (Stereo x)
    {
        squareSum += 0.5f * (x.l * x.l + x.r * x.r);
        if (++meterFrames >= (int) (sr * 0.075))
        {
            const float e = std::min (1.0f, std::sqrt (squareSum / (float) meterFrames) * 2.8f);
            const float cur = uiEnergy.load();
            uiEnergy.store (cur + (e - cur) * (e > cur ? 0.6f : 0.28f));
            squareSum = 0;
            meterFrames = 0;
        }
    }

    void publish()
    {
        const bool has = tape && ! tape->empty();
        const double dur = has ? tape->seconds() : 0.0;
        for (int i = 0; i < numHeads; ++i)
        {
            const auto& h = heads[(size_t) i];
            float f = 0.0f;
            if (has && playing.load() && h.cur.tape)
                f = (float) (positionOf (h, h.cur.phase, params.reverse) / (double) tape->size());
            else if (has && resume.valid)
                f = (float) (resume.position[(size_t) i] / dur);
            uiHead[(size_t) i].store (f);
        }
        const int state = captureState.load();
        progress.store (state == capturing ? (float) capPos / (float) capLength : 0.0f);

        float n = -1.0f;
        if (scratching)
            n = (float) (wrap (scratchPos / tape->rate, dur) / dur);
        else if (state == capturing && ! has)
            n = (float) capPos / (float) capLength;
        else if (has && (playing.load() || state == capturing))
            n = (float) (wrap (needle, dur) / dur);
        else if (has && resume.valid && resume.hasNeedle)
            n = (float) (resume.needle / dur);
        uiNeedle.store (n);
    }

    double sr = 48000.0;
    Params params = defaultParams();
    TapePtr tape;
    std::array<Head, numHeads> heads;
    TapeReader reader;
    double inertia = 0.0003;
    std::atomic<bool> playing { false };

    Reverb reverb, shimmer;
    MasterFilter filter;
    Freeze freeze;
    Glitch glitch;
    OutputStage output;
    Smooth level, bus;

    float envStep = 0.002f, scratchFade = 0.005f;
    double seek = 0.002, needle = 0.0, spin = 1.0, spinTime = 0.0, driftTime = 0.0;
    int controlCounter = 0;

    bool scratching = false;
    Resume transport, resume;
    double scratchBase = 0, scratchOffset = 0, scratchCoastSum = 0, sinceMove = 0, scratchPos = 0;
    float scratchGain = 0, scratchReleaseGain = 0;
    size_t scratchRelease = 0, scratchReleaseTotal = 1;

    std::vector<float> capL, capR, memL, memR;
    size_t capLength = 1, capPos = 0, capDelay = 0;
    double capOffset = 0;
    unsigned long long clockSamples = 0, capturedAt = 0;
    bool capMono = false;
    std::atomic<int> captureState { idle };
    std::atomic<float> progress { 0.0f };
    std::atomic<size_t> memWritten { 0 };

    std::array<std::atomic<float>, numHeads> uiHead {};
    std::atomic<float> uiNeedle { -1.0f }, uiEnergy { 0.0f };
    float squareSum = 0;
    int meterFrames = 0;
};
} // namespace mul
