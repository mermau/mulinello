#include "TelaioPlayer.h"

void TelaioPlayer::setSource (std::vector<float> mono, const juce::String& name, bool roll)
{
    mono.resize ((size_t) sourceFrames, 0.0f);
    auto data = std::make_shared<const std::vector<float>> (std::move (mono));
    {
        const juce::ScopedLock sl (lock);
        source = data;
        sourceName = name;
        if (roll)
        {
            auto& r = juce::Random::getSystemRandom();
            const auto oldSeed = patch.seed;
            do { patch.seed = (uint32_t) r.nextInt(); } while (patch.seed == oldSeed);
            patch.amount = 0.14 + r.nextDouble() * 0.77;
        }
    }
    {
        const juce::SpinLock::ScopedLockType sl (mailbox);
        previewSource = data;
    }
    previewing.store (false);
    changed();
}

void TelaioPlayer::clear()
{
    stop();
    {
        const juce::ScopedLock sl (lock);
        source.reset();
        sourceName.clear();
        patch.seed = 0;
    }
    changed();
}

void TelaioPlayer::reroll()
{
    {
        const juce::ScopedLock sl (lock);
        if (source == nullptr) return;
        auto& r = juce::Random::getSystemRandom();
        const auto oldSeed = patch.seed;
        do { patch.seed = (uint32_t) r.nextInt(); } while (patch.seed == oldSeed);
        patch.amount = 0.14 + r.nextDouble() * 0.77;
    }
    changed();
}

void TelaioPlayer::setSeed (uint32_t newSeed, double newAmount)
{
    {
        const juce::ScopedLock sl (lock);
        patch.seed = newSeed;
        patch.amount = juce::jlimit (0.0, 1.0, newAmount);
    }
    changed();
}

void TelaioPlayer::setSettings (bool rhythm, double drift, double space, double bpm)
{
    {
        const juce::ScopedLock sl (lock);
        // il tempo conta solo in Rhythm
        if (patch.rhythm == rhythm && patch.drift == drift && patch.space == space && (! rhythm || patch.bpm == bpm))
        {
            patch.bpm = bpm;
            return;
        }
        patch.rhythm = rhythm;
        patch.drift = drift;
        patch.space = space;
        patch.bpm = bpm;
    }
    changed();
}

void TelaioPlayer::changed()
{
    bool wanted = false;
    {
        const juce::ScopedLock sl (lock);
        liveGeneration.store (++generation);
        wantedCycle.store (0);
        history.clear();
        wanted = source != nullptr;
    }
    if (wanted && ! isThreadRunning()) startThread();
    notify();
}

void TelaioPlayer::preview (bool on)
{
    if (on && ! hasSource()) return;
    if (on) { running.store (false); restartPreview.store (true); }
    previewing.store (on);
}

bool TelaioPlayer::hasSource() const { const juce::ScopedLock sl (lock); return source != nullptr; }
std::vector<float> TelaioPlayer::getSource() const { const juce::ScopedLock sl (lock); return source != nullptr ? *source : std::vector<float>(); }
juce::String TelaioPlayer::getSourceName() const { const juce::ScopedLock sl (lock); return sourceName; }
uint32_t TelaioPlayer::getSeed() const { const juce::ScopedLock sl (lock); return patch.seed; }
double TelaioPlayer::getAmount() const { const juce::ScopedLock sl (lock); return patch.amount; }

mul::TapePtr TelaioPlayer::currentLoop() const
{
    const juce::ScopedLock sl (lock);
    const int cycle = audioCycle.load();
    for (const auto& r : history)
        if (r.cycle == cycle) return r.tape;
    return history.empty() ? nullptr : history.back().tape;
}

int TelaioPlayer::getLoopMode() const
{
    const juce::ScopedLock sl (lock);
    return history.empty() ? -1 : (history.back().rhythm ? 1 : 0);
}

//==============================================================================
void TelaioPlayer::run()
{
    while (! threadShouldExit())
    {
        std::shared_ptr<const std::vector<float>> data;
        mul::WeavePatch p;
        int gen = 0, cycle = -1;
        {
            const juce::ScopedLock sl (lock);
            if (source != nullptr)
            {
                if (renderedGeneration != generation) cycle = 0;
                else if (wantedCycle.load() > renderedCycle) cycle = wantedCycle.load();
                if (cycle >= 0) { data = source; p = patch; p.cycle = cycle; gen = generation; }
            }
        }
        if (cycle < 0) { wait (15); continue; }

        auto loop = mul::weave (*data, renderRate, p);
        auto tape = std::make_shared<mul::Tape>();
        tape->rate = renderRate;
        tape->l = std::move (loop[0]);
        tape->r = std::move (loop[1]);

        const juce::ScopedLock sl (lock);
        if (gen != generation) continue;         // superato mentre si intrecciava
        renderedGeneration = gen;
        renderedCycle = cycle;
        const Rendered result { tape, gen, cycle, p.rhythm, p.bpm };
        history.push_back (result);
        while (history.size() > 2) history.erase (history.begin());
        keepAlive.push_back (tape);
        {
            const juce::SpinLock::ScopedLockType ml (mailbox);
            if (cycle == 0) { ready = result; readyFresh = true; }
            else            { upcoming = result; upcomingFresh = true; }
        }
        keepAlive.erase (std::remove_if (keepAlive.begin(), keepAlive.end(),
                                         [] (const mul::TapePtr& t) { return t.use_count() == 1; }), keepAlive.end());
    }
}

//==============================================================================
void TelaioPlayer::prepare (double sampleRate)
{
    sr = sampleRate;
    voice = {};
    old = {};
    previewGain = 0;
}

float TelaioPlayer::sampleAt (const std::vector<float>& d, double pos)
{
    const auto n = d.size();
    const auto a = std::min (n - 1, (size_t) pos);
    const auto b = a + 1 == n ? 0 : a + 1;
    return d[a] + (d[b] - d[a]) * (float) (pos - (double) a);
}

void TelaioPlayer::release (float seconds)
{
    if (voice.tape == nullptr) return;
    old = std::move (voice);
    old.step = -old.gain / (float) (seconds * sr);
    voice = {};
}

void TelaioPlayer::install (const Rendered& r, double phase, bool nextCycle)
{
    const float fade = voice.tape == nullptr ? 0.012f : nextCycle ? 0.075f : r.rhythm ? 0.035f : 0.19f;
    release (fade);
    voice.tape = r.tape;
    voice.pos = (phase - std::floor (phase)) * (double) r.tape->size();
    voice.gain = 0;
    voice.step = 1.0f / (float) (fade * sr);
    audioCycle.store (r.cycle);
    if (next.tape == nullptr) wantedCycle.store (r.cycle + 1);
}

void TelaioPlayer::process (float* left, float* right, int numSamples, float level, const Clock& clock)
{
    {
        const juce::SpinLock::ScopedTryLockType ml (mailbox);
        if (ml.isLocked())
        {
            if (previewSource != previewPlaying) previewPlaying = previewSource;
            if (readyFresh)
            {
                readyFresh = false;
                if (ready.generation == liveGeneration.load())
                {
                    const bool keepTime = voice.tape != nullptr && current.rhythm == ready.rhythm;
                    const double phase = keepTime ? voice.pos / (double) voice.tape->size() : 0.0;
                    current = ready;
                    next = {};
                    audioCycle.store (0);
                    if (running.load()) install (current, phase, false);
                    else wantedCycle.store (1);
                }
            }
            if (upcomingFresh)
            {
                upcomingFresh = false;
                if (upcoming.generation == liveGeneration.load()) next = upcoming;
            }
        }
    }

    const bool play = running.load();
    if (current.tape != nullptr && current.generation != liveGeneration.load())
        next = {};                                   // l'intreccio vecchio suona finché arriva il nuovo
    if (! play) release (0.045f);
    else if (voice.tape == nullptr && current.tape != nullptr) install (current, 0.0, false);

    // in Rhythm, con la DAW in movimento, il loop segue il suo tempo e la sua posizione
    if (voice.tape != nullptr)
    {
        voice.speed = 1.0;
        if (clock.playing && current.rhythm && clock.bpm > 0)
        {
            const double length = (double) voice.tape->size() / renderRate;
            const double target = clock.ppq / 16.0 - std::floor (clock.ppq / 16.0);
            const double pos = voice.pos / (double) voice.tape->size();
            const double skew = (std::fmod (target - pos + 1.5, 1.0) - 0.5) * length;
            if (std::abs (skew) > 0.04) install (current, target, false);
            voice.speed = clock.bpm / current.bpm * (1.0 + juce::jlimit (-0.015, 0.015, skew * 0.6));
        }
    }

    if (restartPreview.exchange (false)) { previewPos = 0; previewGain = 0; }

    for (int i = 0; i < numSamples; ++i)
    {
        float l = 0, r = 0;
        for (auto* v : { &old, &voice })
        {
            if (v->tape == nullptr) continue;
            v->gain = juce::jlimit (0.0f, 1.0f, v->gain + v->step);
            if (v == &old && v->gain <= 0.0f) { old = {}; continue; }
            l += sampleAt (v->tape->l, v->pos) * v->gain;
            r += sampleAt (v->tape->r, v->pos) * v->gain;
            const double n = (double) v->tape->size();
            const double before = v->pos / n;
            v->pos += v->speed * renderRate / sr;
            if (v->pos >= n)
            {
                v->pos -= n;
                // il loop ricomincia: si passa al giro nuovo, se è pronto
                if (v == &voice && before > 0.75 && next.tape != nullptr && next.generation == liveGeneration.load())
                {
                    current = next;
                    next = {};
                    install (current, v->pos / (double) current.tape->size(), true);
                    break;
                }
            }
        }

        const bool auditioning = previewing.load (std::memory_order_relaxed) && previewPlaying != nullptr;
        previewGain = juce::jlimit (0.0f, 1.0f, previewGain + (auditioning ? 1.0f : -1.0f) / (float) (0.012 * sr));
        if (previewGain > 0 && previewPlaying != nullptr)
        {
            const double n = (double) previewPlaying->size();
            if (previewPos < n)
            {
                const float s = sampleAt (*previewPlaying, previewPos) * previewGain;
                l += s;
                r += s;
                previewPos += renderRate / sr;
            }
            else { previewing.store (false); previewGain = 0; }
        }

        left[i] += l * level;
        right[i] += r * level;
    }
    uiPosition.store (voice.tape != nullptr ? (float) (voice.pos / (double) voice.tape->size())
                      : previewGain > 0 && previewPlaying != nullptr ? (float) (previewPos / (double) previewPlaying->size()) : 0.0f);
}
