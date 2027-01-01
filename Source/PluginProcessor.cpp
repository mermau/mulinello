#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BinaryData.h"

const juce::StringArray MulinelloProcessor::sampleNames {
    "Four Strikes", "Glass Bells", "Warm Keys", "Dust Kit", "Soft Bass", "Air Pad",
    "Sub Pulse", "Rain Keys", "Tape Dust", "Orbit Chimes", "Slow Bloom", "Machine Step" };
const juce::StringArray MulinelloProcessor::demoNames { "Giggle Tube", "Forest Birds", "Wind Chimes", "Soft Piano" };

namespace
{
    constexpr const char* demoFiles[] { "tube.wav", "forest.wav", "bells.wav", "keys.wav" };

    float value (const juce::AudioParameterFloat* p) { return p->get(); }

    // WeaverEngine.mono: 2 secondi mono a 44,1 kHz da "start"; per le riprese dall'ingresso
    // alza il livello (senza alzare il silenzio) e arrotonda i picchi
    std::vector<float> loomMono (const mul::Tape& t, double start, bool take)
    {
        std::vector<float> out ((size_t) TelaioPlayer::sourceFrames, 0.0f);
        const double first = std::max (0.0, std::round (start * t.rate));
        const double scale = t.rate / TelaioPlayer::renderRate;
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double pos = first + (double) i * scale;
            const auto j = (size_t) pos;
            if (j >= t.size()) break;
            const float f = (float) (pos - (double) j);
            const float l = t.l[j] + ((j + 1 < t.size() ? t.l[j + 1] : 0.0f) - t.l[j]) * f;
            const float r = t.r[j] + ((j + 1 < t.size() ? t.r[j + 1] : 0.0f) - t.r[j]) * f;
            out[i] = (l + r) * 0.5f;
        }
        if (take)
        {
            double power = 0;
            float peak = 0;
            for (float x : out) { power += (double) x * x; peak = std::max (peak, std::abs (x)); }
            if (peak > 0)
            {
                const double boost = std::min ({ 24.0, 0.155 / std::sqrt (power / (double) out.size()), 2.5 / (double) peak });
                for (auto& x : out) x = (float) std::tanh ((double) x * boost);
            }
        }
        const auto edge = (size_t) std::round (TelaioPlayer::renderRate * 0.004);
        for (size_t i = 0; i < edge; ++i)
        {
            const float g = (float) i / (float) edge;
            out[i] *= g;
            out[out.size() - 1 - i] *= g;
        }
        return out;
    }

    juce::MemoryBlock encodeFlac (const mul::Tape& t)
    {
        juce::MemoryBlock block;
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::MemoryOutputStream> (block, false);
        std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (os.get(), t.rate, 2, 24, {}, 5));
        if (w == nullptr) return {};
        os.release();
        const float* channels[] { t.l.data(), t.r.data() };
        w->writeFromFloatArrays (channels, 2, (int) t.size());
        w.reset();
        return block;
    }

    mul::TapePtr decodeFlac (const juce::MemoryBlock& block, double rate, bool mono)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> r (flac.createReaderFor (new juce::MemoryInputStream (block, false), true));
        if (r == nullptr || r->lengthInSamples <= 0 || r->lengthInSamples > (juce::int64) (200000.0 * mul::maxLoopSeconds)) return nullptr;
        juce::AudioBuffer<float> b (2, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        auto t = std::make_shared<mul::Tape>();
        t->rate = rate > 0 ? rate : r->sampleRate;
        t->mono = mono;
        t->l.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
        t->r.assign (b.getReadPointer (1), b.getReadPointer (1) + b.getNumSamples());
        return t;
    }
}

//==============================================================================
MulinelloProcessor::MulinelloProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout (wrapperType == wrapperType_Standalone))
{
    auto f = [this] (const juce::String& id) { return dynamic_cast<juce::AudioParameterFloat*> (apvts.getParameter (id)); };
    auto b = [this] (const juce::String& id) { return dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter (id)); };
    auto c = [this] (const juce::String& id) { return dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter (id)); };
    level = f (PID::level); reverb = f (PID::reverb); shimmer = f (PID::shimmer); glitch = f (PID::glitch);
    filter = f (PID::filter); drift = f (PID::drift); morph = f (PID::morph);
    tDrift = f (PID::tDrift); tSpace = f (PID::tSpace); tLevel = f (PID::tLevel); tBpm = f (PID::tBpm);
    reverse = b (PID::reverse); freeze = b (PID::freeze); thru = b (PID::thru); followHost = b (PID::followHost);
    length = c (PID::length); tMode = c (PID::tMode);
    for (int i = 0; i < mul::numHeads; ++i)
        headParams[(size_t) i] = { f (PID::head (PID::speed, i)), f (PID::head (PID::volume, i)), f (PID::head (PID::pan, i)),
                                   f (PID::head (PID::pitch, i)), f (PID::head (PID::delayTime, i)), f (PID::head (PID::feedback, i)),
                                   b (PID::head (PID::pingPong, i)), b (PID::head (PID::mute, i)), b (PID::head (PID::delayOn, i)),
                                   c (PID::head (PID::sync, i)) };

    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            targetIds.add (r->getParameterID());
            targetParams.push_back (r);
        }
    for (const auto& id : actions::ids) { targetIds.add (id); targetParams.push_back (nullptr); }
    pending = std::vector<std::atomic<float>> ((size_t) targetIds.size());
    for (auto& v : pending) v.store (-1.0f);

    formats.registerBasicFormats();

    scenes = factoryScenes();

    resetDefaultMappings();
    startTimerHz (30);
    if (wrapperType != wrapperType_Undefined) autoSelectKeyLab();
}

MulinelloProcessor::~MulinelloProcessor()
{
    stopTimer();
    if (midiIn != nullptr) midiIn->stop();
    midiIn.reset();
}

//==============================================================================
bool MulinelloProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return in == out || (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::stereo());
}

void MulinelloProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const juce::ScopedLock pl (prepareLock);
    maxBlock = juce::jmax (32, samplesPerBlock);
    work.setSize (4, maxBlock, false, false, true);
    recordingTarget.store (none);
    hostWasPlaying = false;

    engine.prepare (sampleRate);
    engine.setParams (readParams (hostBpm.load()));
    engine.reset();
    {
        const juce::ScopedLock sl (stateLock);
        if (tape != nullptr) engine.setTape (tape, false);
    }
    loom.prepare (sampleRate);
    prepared = true;
    runCommands ({});
}

mul::Params MulinelloProcessor::readParams (double bpm) const
{
    mul::Params p;
    for (int i = 0; i < mul::numHeads; ++i)
    {
        const auto& q = headParams[(size_t) i];
        auto& h = p.heads[(size_t) i];
        h.speed = value (q.speed); h.volume = value (q.volume); h.pan = value (q.pan); h.pitch = value (q.pitch);
        h.delayFeedback = value (q.feedback);
        const int sync = q.sync->getIndex();
        h.delayTimeMs = sync > 0 ? (float) juce::jlimit (1.0, 3000.0, choices::syncBeats[sync] * 60000.0 / juce::jmax (20.0, bpm))
                                 : value (q.delayTime);
        h.pingPong = q.pingPong->get(); h.muted = q.mute->get(); h.delayOn = q.delayOn->get();
    }
    p.level = value (level); p.reverb = value (reverb); p.shimmer = value (shimmer); p.glitch = value (glitch);
    p.filter = value (filter); p.drift = value (drift);
    p.reverse = reverse->get(); p.freeze = freeze->get();
    return p;
}

//==============================================================================
void MulinelloProcessor::push (Command c)
{
    const juce::ScopedLock sl (producerLock);
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0) queue[(size_t) scope.startIndex1] = std::move (c);
    else if (scope.blockSize2 > 0) queue[(size_t) scope.startIndex2] = std::move (c);
}

void MulinelloProcessor::runCommands (const juce::Optional<juce::AudioPlayHead::PositionInfo>& position)
{
    const int waiting = fifo.getNumReady();
    if (waiting == 0) return;
    const auto scope = fifo.read (waiting);
    scope.forEach ([&] (int index)
    {
        Command c = std::move (queue[(size_t) index]);
        switch (c.type)
        {
            case Command::playNow:          engine.play(); break;
            case Command::playAfterCapture: engine.play (engine.secondsSinceCapture()); break;
            case Command::stopNow:          engine.stop(); break;
            case Command::setTape:          engine.setTape (std::move (c.tape), c.flag); break;
            case Command::startCapture:
            {
                // in battute, con la DAW in movimento, si parte dall'inizio della prossima
                size_t delay = 0;
                if (c.flag && position && position->getIsPlaying())
                    if (const auto ppq = position->getPpqPosition())
                    {
                        const auto sig = position->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature { 4, 4 });
                        const double bar = sig.numerator * 4.0 / juce::jmax (1, sig.denominator);
                        const double start = position->getPpqPositionOfLastBarStart().orFallback (std::floor (*ppq / bar) * bar);
                        double wait = start + bar - *ppq;
                        if (*ppq - start < 0.01) wait = 0;
                        const double bpm = position->getBpm().orFallback (120.0);
                        delay = (size_t) std::llround (wait * 60.0 / bpm * engine.sampleRate());
                    }
                engine.startCapture (c.frames, delay, getTotalNumInputChannels() == 1);
                break;
            }
            case Command::cancelCapture:    engine.cancelCapture(); break;
            case Command::scratchBegin:     engine.beginScratch (c.head, true); break;
            case Command::scratchMove:      engine.moveScratch (c.value); break;
            case Command::scratchEnd:       engine.endScratch(); break;
        }
        if (c.type == Command::playNow || c.type == Command::playAfterCapture || c.type == Command::stopNow) wantPlaying.store (-1);
    });
}

void MulinelloProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    if (! deviceActive.load())
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (m.isController()) handleCC (m.getControllerNumber(), m.getControllerValue());
            else if (m.isMidiClock()) handleClock (juce::Time::getMillisecondCounterHiRes() * 0.001);
        }
    midi.clear();

    const int total = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels(), numOut = juce::jmin (getTotalNumOutputChannels(), buffer.getNumChannels());
    for (int ch = numIn; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, total);
    if (! prepared || total == 0 || numOut == 0) return;

    juce::Optional<juce::AudioPlayHead::PositionInfo> position;
    if (auto* ph = getPlayHead()) position = ph->getPosition();
    TelaioPlayer::Clock clock;
    clock.bpm = hostBpm.load();
    if (position)
    {
        if (const auto bpm = position->getBpm()) clock.bpm = *bpm;
        clock.ppq = position->getPpqPosition().orFallback (0.0);
        clock.playing = position->getIsPlaying();
        if (const auto sig = position->getTimeSignature()) beatsPerBar.store (sig->numerator);
    }
    hostBpm.store (clock.bpm);
    hostRunning.store (clock.playing);

    if (morph->get() != appliedMorph.load()) applyMorph (false);

    engine.setParams (readParams (clock.bpm));
    runCommands (position);

    if (followHost->get() && clock.playing != hostWasPlaying)
    {
        if (clock.playing) engine.play (juce::jmax (0.0, clock.ppq * 60.0 / juce::jmax (20.0, clock.bpm)));
        else engine.stop();
    }
    hostWasPlaying = clock.playing;

    const float* inL = numIn > 0 ? buffer.getReadPointer (0) : nullptr;
    const float* inR = numIn > 1 ? buffer.getReadPointer (1) : inL;
    const bool through = thru->get();
    const float loomLevel = value (tLevel) / 100.0f;

    // l'host può mandare blocchi più lunghi di quello annunciato: si lavora a pezzi
    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - start);
        auto* il = work.getWritePointer (0);
        auto* ir = work.getWritePointer (1);
        auto* ol = work.getWritePointer (2);
        auto* orr = work.getWritePointer (3);
        if (inL != nullptr) { juce::FloatVectorOperations::copy (il, inL + start, n); juce::FloatVectorOperations::copy (ir, inR + start, n); }
        else { juce::FloatVectorOperations::clear (il, n); juce::FloatVectorOperations::clear (ir, n); }

        engine.process (il, ir, ol, orr, n);
        auto piece = clock;
        piece.ppq += start / engine.sampleRate() * clock.bpm / 60.0;
        loom.process (ol, orr, n, loomLevel, piece);
        if (through) { juce::FloatVectorOperations::add (ol, il, n); juce::FloatVectorOperations::add (orr, ir, n); }

        if (numOut > 1)
        {
            buffer.copyFrom (0, start, ol, n);
            buffer.copyFrom (1, start, orr, n);
        }
        else
        {
            auto* out = buffer.getWritePointer (0) + start;
            for (int i = 0; i < n; ++i) out[i] = (ol[i] + orr[i]) * 0.5f;
        }
    }
}

//==============================================================================
// thread dei messaggi
void MulinelloProcessor::service()
{
    const juce::ScopedLock pl (prepareLock);

    // CC arrivati dal thread audio o dalla porta MIDI
    for (size_t i = 0; i < pending.size(); ++i)
    {
        const float v = pending[i].exchange (-1.0f);
        if (v < 0.0f) continue;
        if (auto* p = targetParams[i])
        {
            if (std::abs (p->getValue() - v) < 1.0e-6f) continue;
            p->beginChangeGesture();
            p->setValueNotifyingHost (v);
            p->endChangeGesture();
        }
        else
            runAction ((int) i - (targetIds.size() - actions::count));
    }

    if (morph->get() != appliedMorph.load()) applyMorph (true);
    flushParameters();

    loom.setSettings (tMode->getIndex() == 1, value (tDrift) / 100.0, value (tSpace) / 100.0, loomTempo());

    if (prepared && engine.getCaptureState() == mul::Engine::ready) finishCapture();

    const juce::ScopedLock sl (stateLock);
    keepAlive.erase (std::remove_if (keepAlive.begin(), keepAlive.end(),
                                     [] (const mul::TapePtr& t) { return t.use_count() == 1; }), keepAlive.end());
}

void MulinelloProcessor::finishCapture()
{
    auto captured = engine.takeCapture();
    const int target = recordingTarget.exchange (none);
    if (target == none || captured.take.empty()) return;

    if (target == forTelaio)
    {
        loom.setSource (loomMono (captured.take, 0.0, true), "Input");
        loom.start();
        setStatus ("Registrati 2 secondi.");
        return;
    }

    mul::TapePtr previous;
    int previousLayers = 0;
    juce::String name;
    {
        const juce::ScopedLock sl (stateLock);
        previous = tape;
        previousLayers = layers;
        name = sourceName;
    }
    const auto offset = previous != nullptr ? (size_t) std::llround (captured.offsetSeconds * previous->rate) : 0;
    auto mixed = mul::mixOverdub (previous.get(), captured.take, offset);
    pushTapeUndo();
    install (mixed, previous != nullptr ? name : juce::String ("Input"), previousLayers + 1, previous != nullptr);
    if (previous == nullptr)
    {
        wantPlaying.store (1);
        push ({ Command::playAfterCapture });
    }
    setStatus (previous != nullptr ? "Sovraincisione fatta." : "Loop registrato.");
}

void MulinelloProcessor::install (mul::TapePtr next, const juce::String& name, int newLayers, bool keepPhases)
{
    {
        const juce::ScopedLock sl (stateLock);
        tape = next;
        sourceName = next != nullptr ? name : juce::String();
        layers = next != nullptr ? newLayers : 0;
        if (next != nullptr) keepAlive.push_back (next);
        ++tapeVersion;
    }
    Command c { Command::setTape };
    c.tape = std::move (next);
    c.flag = keepPhases;
    push (std::move (c));
}

void MulinelloProcessor::pushTapeUndo()
{
    const juce::ScopedLock sl (stateLock);
    // si annulla solo l'ultima modifica audio
    history.erase (std::remove_if (history.begin(), history.end(), [] (const Undo& u) { return u.isTape; }), history.end());
    Undo u;
    u.isTape = true;
    u.tape = tape;
    u.source = sourceName;
    u.layers = layers;
    history.push_back (std::move (u));
}

void MulinelloProcessor::pushSettingsUndo()
{
    Undo u;
    u.settings = captureScene();
    u.morph = morph->get();
    const juce::ScopedLock sl (stateLock);
    if (history.size() >= 12)
    {
        auto oldest = std::find_if (history.begin(), history.end(), [] (const Undo& x) { return ! x.isTape; });
        if (oldest != history.end()) history.erase (oldest);
    }
    history.push_back (std::move (u));
}

bool MulinelloProcessor::canUndo() const { const juce::ScopedLock sl (stateLock); return ! history.empty(); }

void MulinelloProcessor::stopRecording()
{
    if (recordingTarget.exchange (none) != none) push ({ Command::cancelCapture });
}

void MulinelloProcessor::record()
{
    const juce::ScopedLock pl (prepareLock);
    if (! prepared) return;
    if (recordingTarget.load() != none) { stopRecording(); setStatus ("Registrazione annullata."); return; }
    if (engine.getCaptureState() == mul::Engine::ready) engine.takeCapture();
    endScratch();

    const auto current = getTape();
    const double seconds = current != nullptr ? current->seconds() : loopLengthSeconds();
    if (current != nullptr && ! isPlaying()) play();

    Command c { Command::startCapture };
    c.frames = (size_t) std::llround (seconds * engine.sampleRate());
    c.flag = current == nullptr && length->getIndex() >= firstBarChoice;
    recordingTarget.store (forLoop);
    push (std::move (c));
    setStatus (current != nullptr ? "Sovraincisione..." : "Registrazione...");
}

double MulinelloProcessor::loopLengthSeconds() const
{
    const int i = length->getIndex();
    if (i < firstBarChoice) return choices::lengthSeconds[i];
    const double seconds = choices::lengthBars[i - firstBarChoice] * beatsPerBar.load() * 60.0 / juce::jmax (20.0, hostBpm.load());
    return juce::jmin (mul::maxLoopSeconds, seconds);
}

void MulinelloProcessor::play()
{
    if (getTape() == nullptr) return;
    wantPlaying.store (1);
    push ({ Command::playNow });
}

void MulinelloProcessor::stop()
{
    wantPlaying.store (0);
    push ({ Command::stopNow });
}

bool MulinelloProcessor::isPlaying() const
{
    const int wanted = wantPlaying.load();
    return wanted >= 0 ? wanted == 1 : engine.isPlaying();
}

void MulinelloProcessor::togglePlay() { if (isPlaying()) stop(); else play(); }

void MulinelloProcessor::clearLoop()
{
    stopRecording();
    if (getTape() == nullptr) return;
    pushTapeUndo();
    install (nullptr, {}, 0, false);
    wantPlaying.store (-1);
    setStatus ("Loop cancellato.");
}

void MulinelloProcessor::undo()
{
    stopRecording();
    Undo u;
    {
        const juce::ScopedLock sl (stateLock);
        if (history.empty()) return;
        u = std::move (history.back());
        history.pop_back();
    }
    if (u.isTape)
    {
        const bool resume = isPlaying();
        install (u.tape, u.source, u.layers, true);
        if (resume && u.tape != nullptr) play();        // se la durata è cambiata il nastro si era fermato
        setStatus ("Audio ripristinato.");
    }
    else
    {
        appliedMorph.store (u.morph);
        morph->setValueNotifyingHost (morph->convertTo0to1 (u.morph));
        applyScene (u.settings, true);
        setStatus ("Impostazioni ripristinate.");
    }
}

//==============================================================================
// A = i valori predefiniti; B, subito udibile, come nell'originale
std::array<MulinelloProcessor::Scene, 2> MulinelloProcessor::factoryScenes()
{
    std::array<Scene, 2> f;
    f[0].params = mul::defaultParams();
    f[1] = f[0];
    auto& b = f[1].params;
    b.reverb = 0.55f; b.shimmer = 0.33f; b.glitch = 0.09f; b.filter = -18; b.drift = 34;
    const float speed[] { 0.5f, 0.4f, 0.625f, 1.0f }, pan[] { -0.6f, 0.58f, -0.25f, 0.26f }, pitch[] { 0, -12, 7, 0 };
    for (int i = 0; i < mul::numHeads; ++i)
    {
        auto& h = b.heads[(size_t) i];
        h.speed = speed[i]; h.pan = pan[i]; h.pitch = pitch[i]; h.pingPong = i == 1 || i == 3;
    }
    return f;
}

MulinelloProcessor::Scene MulinelloProcessor::captureScene() const
{
    Scene s;
    s.params = readParams (hostBpm.load());
    for (int i = 0; i < mul::numHeads; ++i)
    {
        s.params.heads[(size_t) i].delayTimeMs = value (headParams[(size_t) i].delayTime);
        s.sync[(size_t) i] = headParams[(size_t) i].sync->getIndex();
    }
    return s;
}

// notify = false: solo i valori (va bene anche sul thread audio); host e interfaccia dopo
void MulinelloProcessor::applyScene (const Scene& s, bool notify)
{
    auto set = [notify] (juce::RangedAudioParameter* p, float v)
    {
        const float n = p->convertTo0to1 (v);
        if (std::abs (p->getValue() - n) < 1.0e-6f) return;
        auto* base = static_cast<juce::AudioProcessorParameter*> (p);
        if (notify) base->setValueNotifyingHost (n);
        else base->setValue (n);
    };
    const auto& m = s.params;
    set (level, m.level); set (reverb, m.reverb); set (shimmer, m.shimmer); set (glitch, m.glitch);
    set (filter, m.filter); set (drift, m.drift);
    set (reverse, m.reverse ? 1.0f : 0.0f);
    for (int i = 0; i < mul::numHeads; ++i)
    {
        const auto& h = m.heads[(size_t) i];
        const auto& q = headParams[(size_t) i];
        set (q.speed, h.speed); set (q.volume, h.volume); set (q.pan, h.pan); set (q.pitch, h.pitch);
        set (q.delayTime, h.delayTimeMs); set (q.feedback, h.delayFeedback);
        set (q.pingPong, h.pingPong ? 1.0f : 0.0f); set (q.mute, h.muted ? 1.0f : 0.0f); set (q.delayOn, h.delayOn ? 1.0f : 0.0f);
        set (q.sync, (float) s.sync[(size_t) i]);
    }
}

MulinelloProcessor::Scene MulinelloProcessor::blend (const Scene& a, const Scene& b, float position)
{
    if (position <= 0) return a;
    if (position >= 100) return b;
    const float t = position / 100.0f;
    auto mix = [t] (float x, float y) { return x + (y - x) * t; };
    Scene s = t < 0.5f ? a : b;          // interruttori e figure scattano a metà
    s.params.level = mix (a.params.level, b.params.level);
    s.params.reverb = mix (a.params.reverb, b.params.reverb);
    s.params.shimmer = mix (a.params.shimmer, b.params.shimmer);
    s.params.glitch = mix (a.params.glitch, b.params.glitch);
    s.params.filter = mix (a.params.filter, b.params.filter);
    s.params.drift = std::round (mix (a.params.drift, b.params.drift));
    for (size_t i = 0; i < (size_t) mul::numHeads; ++i)
    {
        auto& h = s.params.heads[i];
        const auto& x = a.params.heads[i];
        const auto& y = b.params.heads[i];
        h.speed = mix (x.speed, y.speed); h.volume = mix (x.volume, y.volume);
        h.pan = mix (x.pan, y.pan); h.pitch = mix (x.pitch, y.pitch);
        h.delayTimeMs = mix (x.delayTimeMs, y.delayTimeMs); h.delayFeedback = mix (x.delayFeedback, y.delayFeedback);
    }
    return s;
}

void MulinelloProcessor::applyMorph (bool notify)
{
    const juce::SpinLock::ScopedTryLockType sl (sceneLock);
    if (! sl.isLocked()) return;
    const float position = morph->get();
    if (appliedMorph.exchange (position) == position) return;
    applyScene (blend (scenes[0], scenes[1], position), notify);
    if (! notify) parametersDirty.store (true);
}

// dopo un morph fatto sul thread audio, avvisa host e interfaccia
void MulinelloProcessor::flushParameters()
{
    if (! parametersDirty.exchange (false)) return;
    for (auto* p : targetParams)
        if (p != nullptr) p->sendValueChangedMessageToListeners (static_cast<juce::AudioProcessorParameter*> (p)->getValue());
}

void MulinelloProcessor::storeScene (int index)
{
    if (! juce::isPositiveAndBelow (index, 2)) return;
    const auto now = captureScene();
    {
        const juce::SpinLock::ScopedLockType sl (sceneLock);
        scenes[(size_t) index] = now;
    }
    appliedMorph.store (index * 100.0f);
    morph->setValueNotifyingHost (morph->convertTo0to1 (index * 100.0f));
    setStatus (index == 0 ? "Scena A salvata." : "Scena B salvata.");
}

void MulinelloProcessor::recallScene (int index)
{
    if (! juce::isPositiveAndBelow (index, 2)) return;
    appliedMorph.store (index * 100.0f);
    morph->setValueNotifyingHost (morph->convertTo0to1 (index * 100.0f));
    applyScene (scenes[(size_t) index], true);
}

bool MulinelloProcessor::sceneMatches (int index) const
{
    const auto now = captureScene();
    const auto& s = scenes[(size_t) index];
    auto same = [] (float a, float b) { return std::abs (a - b) < 0.006f; };
    if (! (same (now.params.level, s.params.level) && same (now.params.reverb, s.params.reverb) && same (now.params.shimmer, s.params.shimmer)
           && same (now.params.glitch, s.params.glitch) && same (now.params.filter, s.params.filter) && same (now.params.drift, s.params.drift)
           && now.params.reverse == s.params.reverse)) return false;
    for (size_t i = 0; i < (size_t) mul::numHeads; ++i)
    {
        const auto& a = now.params.heads[i];
        const auto& b = s.params.heads[i];
        if (! (same (a.speed, b.speed) && same (a.volume, b.volume) && same (a.pan, b.pan) && same (a.pitch, b.pitch)
               && a.pingPong == b.pingPong && a.muted == b.muted && a.delayOn == b.delayOn)) return false;
    }
    return true;
}

void MulinelloProcessor::randomize()
{
    pushSettingsUndo();
    auto& r = juce::Random::getSystemRandom();
    auto other = [&r] (std::initializer_list<float> values, float current)
    {
        std::vector<float> v;
        for (float x : values) if (std::abs (x - current) > 0.004f) v.push_back (x);
        return v[(size_t) r.nextInt ((int) v.size())];
    };
    auto s = captureScene();
    bool directions[mul::numHeads];
    bool same = true;
    for (int i = 0; i < mul::numHeads; ++i)
    {
        directions[i] = r.nextBool();
        same &= directions[i] == s.params.heads[(size_t) i].pingPong;
    }
    if (same) { const int i = r.nextInt (mul::numHeads); directions[i] = ! directions[i]; }
    for (int i = 0; i < mul::numHeads; ++i)
    {
        auto& h = s.params.heads[(size_t) i];
        h.speed = other ({ 0.35f, 0.4f, 0.5f, 0.625f, 0.75f, 0.875f, 1.0f }, h.speed);
        h.volume = other ({ 0.36f, 0.44f, 0.53f, 0.63f, 0.72f, 0.79f }, h.volume);
        h.pan = other ({ -0.82f, -0.6f, -0.38f, -0.16f, 0.16f, 0.38f, 0.6f, 0.82f }, h.pan);
        h.pitch = other ({ -12, -7, -5, -2, 0, 2, 5, 7, 12 }, h.pitch);
        h.pingPong = directions[i];
    }
    s.params.reverb = other ({ 0.15f, 0.28f, 0.42f, 0.55f, 0.7f, 0.84f }, s.params.reverb);
    s.params.glitch = other ({ 0.0f, 0.11f, 0.2f, 0.29f, 0.41f, 0.54f }, s.params.glitch);
    s.params.shimmer = other ({ 0.0f, 0.13f, 0.25f, 0.38f, 0.52f, 0.65f }, s.params.shimmer);
    applyScene (s, true);
}

void MulinelloProcessor::resetSettings()
{
    endScratch();
    const auto factory = factoryScenes();
    {
        const juce::SpinLock::ScopedLockType sl (sceneLock);
        scenes = factory;
    }
    appliedMorph.store (0);
    morph->setValueNotifyingHost (0.0f);
    applyScene (factory[0], true);
    length->setValueNotifyingHost (0.0f);
    freeze->setValueNotifyingHost (0.0f);
    setStatus ("Impostazioni azzerate.");
}

//==============================================================================
mul::TapePtr MulinelloProcessor::readAudio (std::unique_ptr<juce::InputStream> in, double maxSeconds)
{
    if (in == nullptr) return nullptr;
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (std::move (in)));
    if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate < 8000 || r->sampleRate > 400000 || r->numChannels < 1) return nullptr;
    const auto frames = (int) juce::jmin (r->lengthInSamples, (juce::int64) (maxSeconds * r->sampleRate));
    juce::AudioBuffer<float> b (2, frames);
    b.clear();
    if (! r->read (&b, 0, frames, 0, true, true)) return nullptr;
    auto t = std::make_shared<mul::Tape>();
    t->rate = r->sampleRate;
    t->mono = r->numChannels == 1;
    t->l.assign (b.getReadPointer (0), b.getReadPointer (0) + frames);
    t->r.assign (b.getReadPointer (t->mono ? 0 : 1), b.getReadPointer (t->mono ? 0 : 1) + frames);
    for (auto* ch : { &t->l, &t->r })
        for (auto& v : *ch)
            if (! std::isfinite (v)) v = 0;
    mul::normaliseIfOver (*t);
    return t;
}

double MulinelloProcessor::audioDuration (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (file));
    return r != nullptr && r->sampleRate > 0 ? (double) r->lengthInSamples / r->sampleRate : 0.0;
}

bool MulinelloProcessor::importFile (const juce::File& file)
{
    auto t = readAudio (file.createInputStream(), mul::maxLoopSeconds);
    if (t == nullptr) { setStatus ("File non leggibile: prova un WAV o un MP3."); return false; }
    const bool resume = isPlaying();
    stopRecording();
    pushTapeUndo();
    install (t, file.getFileNameWithoutExtension(), 1, false);
    if (resume) play();
    setStatus ("Caricato: " + file.getFileName());
    return true;
}

mul::TapePtr MulinelloProcessor::sampleTape (const juce::String& fileName)
{
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (fileName == BinaryData::originalFilenames[i])
        {
            int size = 0;
            const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            return readAudio (std::make_unique<juce::MemoryInputStream> (data, (size_t) size, false), mul::maxLoopSeconds);
        }
    return nullptr;
}

void MulinelloProcessor::loadSample (int index)
{
    if (! juce::isPositiveAndBelow (index, numSamples)) return;
    auto t = sampleTape (juce::String (index + 1).paddedLeft ('0', 2) + ".wav");
    if (t == nullptr) return;
    const bool resume = isPlaying();
    stopRecording();
    pushTapeUndo();
    install (t, sampleNames[index], 1, false);
    if (resume) play();
}

bool MulinelloProcessor::writeWav (const juce::File& file, const mul::Tape& t, float gain) const
{
    if (t.empty()) return false;
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> os (file.createOutputStream());
    if (os == nullptr) return false;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), t.rate, 2, 24, {}, 0));
    if (w == nullptr) return false;
    os.release();
    juce::AudioBuffer<float> b (2, (int) t.size());
    b.copyFrom (0, 0, t.l.data(), (int) t.size());
    b.copyFrom (1, 0, t.r.data(), (int) t.size());
    b.applyGain (gain);
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

bool MulinelloProcessor::saveMemory (const juce::File& file)
{
    mul::Tape copy;
    {
        const juce::ScopedLock pl (prepareLock);
        copy = engine.copyMemory();
    }
    if (! writeWav (file, copy, 1.0f)) { setStatus ("Suona qualcosa prima di salvare."); return false; }
    setStatus ("Salvati gli ultimi " + juce::String (juce::roundToInt (copy.seconds())) + " secondi.");
    return true;
}

void MulinelloProcessor::beginScratch (int selectedHead)
{
    if (isRecording()) return;
    Command c { Command::scratchBegin };
    c.head = selectedHead;
    push (std::move (c));
}
void MulinelloProcessor::moveScratch (double turns)
{
    Command c { Command::scratchMove };
    c.value = turns;
    push (std::move (c));
}
void MulinelloProcessor::endScratch() { push ({ Command::scratchEnd }); }

//==============================================================================
void MulinelloProcessor::ensureTelaio()
{
    if (loom.hasSource()) return;
    auto t = sampleTape (demoFiles[0]);
    if (t != nullptr) loom.setSource (loomMono (*t, 0, false), demoNames[0], false);
}

void MulinelloProcessor::loadTelaioDemo (int index)
{
    if (! juce::isPositiveAndBelow (index, demoNames.size())) return;
    if (auto t = sampleTape (demoFiles[index])) loom.setSource (loomMono (*t, 0, false), demoNames[index]);
}

void MulinelloProcessor::loadTelaioSample (int index)
{
    if (! juce::isPositiveAndBelow (index, numSamples)) return;
    if (auto t = sampleTape (juce::String (index + 1).paddedLeft ('0', 2) + ".wav"))
        loom.setSource (loomMono (*t, 0, false), sampleNames[index]);
}

bool MulinelloProcessor::importTelaioFile (const juce::File& file, double startSeconds)
{
    auto t = readAudio (file.createInputStream(), mul::maxLoopSeconds);
    if (t == nullptr) { setStatus ("File non leggibile: prova un WAV o un MP3."); return false; }
    loom.setSource (loomMono (*t, startSeconds, false), file.getFileNameWithoutExtension());
    return true;
}

void MulinelloProcessor::useLoopForTelaio()
{
    if (auto t = getTape()) loom.setSource (loomMono (*t, 0, false), "F:Loop");
}

void MulinelloProcessor::captureTelaio()
{
    const juce::ScopedLock pl (prepareLock);
    if (! prepared || recordingTarget.load() != none) return;
    if (engine.getCaptureState() == mul::Engine::ready) engine.takeCapture();
    loom.stop();
    Command c { Command::startCapture };
    c.frames = (size_t) std::llround (2.0 * engine.sampleRate());
    recordingTarget.store (forTelaio);
    push (std::move (c));
    setStatus ("Registrazione di 2 secondi...");
}

void MulinelloProcessor::sendTelaioToLoop()
{
    auto loop = loom.currentLoop();
    if (loop == nullptr) return;
    auto t = std::make_shared<mul::Tape> (*loop);
    const float gain = value (tLevel) / 100.0f;
    for (auto& v : t->l) v *= gain;
    for (auto& v : t->r) v *= gain;
    stopRecording();
    pushTapeUndo();
    install (t, "Telaio - " + loom.getSourceName(), 1, false);
    setStatus ("Giro del Telaio inviato al looper.");
}

bool MulinelloProcessor::saveTelaio (const juce::File& file)
{
    auto loop = loom.currentLoop();
    return loop != nullptr && writeWav (file, *loop, value (tLevel) / 100.0f);
}

void MulinelloProcessor::showPage (bool telaioPage)
{
    telaioOpen.store (telaioPage);
    if (telaioPage)
    {
        endScratch();
        stop();
        ensureTelaio();
    }
    else loom.stop();
}

//==============================================================================
mul::TapePtr MulinelloProcessor::getTape() const { const juce::ScopedLock sl (stateLock); return tape; }
juce::String MulinelloProcessor::getSourceName() const { const juce::ScopedLock sl (stateLock); return sourceName; }
int MulinelloProcessor::getLayers() const { const juce::ScopedLock sl (stateLock); return layers; }

void MulinelloProcessor::setStatus (const juce::String& text)
{
    const juce::ScopedLock sl (stateLock);
    status = text;
    ++statusVersion;
}
juce::String MulinelloProcessor::getStatus (int& version) const
{
    const juce::ScopedLock sl (stateLock);
    version = statusVersion;
    return status;
}

//==============================================================================
// MIDI
void MulinelloProcessor::autoSelectKeyLab()
{
    juce::String best;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (d.name.containsIgnoreCase ("keylab"))
            if (best.isEmpty() || (d.name.containsIgnoreCase ("midi") && ! d.name.containsIgnoreCase ("daw")))
                best = d.identifier;
    if (best.isNotEmpty()) setMidiDevice (best);
}

void MulinelloProcessor::setMidiDevice (const juce::String& identifier)
{
    if (midiIn != nullptr) { midiIn->stop(); midiIn.reset(); }
    deviceActive.store (false);
    midiDeviceId = identifier;
    midiDeviceName = {};
    if (identifier.isNotEmpty())
    {
        for (const auto& d : juce::MidiInput::getAvailableDevices())
            if (d.identifier == identifier) midiDeviceName = d.name;
        midiIn = juce::MidiInput::openDevice (identifier, this);
        if (midiIn != nullptr) { midiIn->start(); deviceActive.store (true); }
    }
    ++mapVersion;
}

juce::String MulinelloProcessor::getMidiDeviceName() const
{
    if (midiDeviceId.isEmpty()) return {};
    return midiDeviceName.isNotEmpty() ? midiDeviceName : midiDeviceId;
}

void MulinelloProcessor::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (m.isController()) handleCC (m.getControllerNumber(), m.getControllerValue());
    else if (m.isMidiClock()) handleClock (m.getTimeStamp());
    else if (m.isMidiStart() || m.isMidiStop()) tickCount = 0;
}

// tempo dal clock MIDI: media sull'ultimo quarto (24 impulsi), almeno mezzo quarto per fidarsi
void MulinelloProcessor::handleClock (double seconds)
{
    const size_t size = ticks.size();
    if (tickCount > 0 && seconds - ticks[(tickCount - 1) % size] > 0.5) tickCount = 0;
    ticks[tickCount % size] = seconds;
    ++tickCount;
    clockSeen.store (juce::Time::getMillisecondCounterHiRes() * 0.001);
    if (tickCount < 13) return;
    const size_t span = juce::jmin (tickCount, size) - 1;
    const double elapsed = seconds - ticks[(tickCount - 1 - span) % size];
    if (elapsed > 0) clockBpm.store (60.0 * (double) span / 24.0 / elapsed);
}

double MulinelloProcessor::loomTempo() const
{
    // prima il tempo della DAW in movimento, poi un clock MIDI vivo, altrimenti il cursore
    if (hostRunning.load()) return juce::jlimit (60.0, 180.0, std::round (hostBpm.load()));
    const bool clockAlive = juce::Time::getMillisecondCounterHiRes() * 0.001 - clockSeen.load() < 2.0;
    if (clockAlive && clockBpm.load() > 0) return juce::jlimit (60.0, 180.0, std::round (clockBpm.load()));
    return (double) value (tBpm);
}

void MulinelloProcessor::resetDefaultMappings()
{
    for (auto& m : ccToTarget) m.store (-1);
    // KeyLab mkII in modalità User: encoder 1-8; pedale sustain = freeze finché è premuto
    const std::pair<int, juce::String> defaults[] {
        { 74, PID::head (PID::volume, 0) }, { 71, PID::head (PID::volume, 1) }, { 76, PID::head (PID::volume, 2) },
        { 77, PID::head (PID::volume, 3) }, { 93, PID::reverb }, { 18, PID::shimmer }, { 19, PID::filter },
        { 16, PID::drift }, { 64, PID::freeze } };
    for (const auto& [cc, id] : defaults) ccToTarget[(size_t) cc].store (getLearnTarget (id));
    ++mapVersion;
}

int MulinelloProcessor::getCCFor (int target) const
{
    for (int cc = 0; cc < 128; ++cc)
        if (ccToTarget[(size_t) cc].load() == target) return cc;
    return -1;
}

void MulinelloProcessor::clearMapping (int target)
{
    for (auto& m : ccToTarget)
        if (m.load() == target) m.store (-1);
    ++mapVersion;
}

// thread audio o MIDI: solo atomici
void MulinelloProcessor::handleCC (int cc, int v)
{
    if (! juce::isPositiveAndBelow (cc, 128)) return;
    int learn = learningTarget.load();
    if (learn >= 0 && learningTarget.compare_exchange_strong (learn, -1))
    {
        for (auto& m : ccToTarget)
            if (m.load() == learn) m.store (-1);
        ccToTarget[(size_t) cc].store (learn);
        ccHigh[(size_t) cc].store (v >= 64);
        ++mapVersion;
        return;
    }

    const int target = ccToTarget[(size_t) cc].load();
    if (target < 0) return;
    auto* p = targetParams[(size_t) target];
    auto& slot = pending[(size_t) target];
    const bool high = v >= 64;

    if (p == nullptr)                              // comando: scatta alla pressione
    {
        if (high && ! ccHigh[(size_t) cc].exchange (true)) slot.store (1.0f);
        if (! high) ccHigh[(size_t) cc].store (false);
    }
    else if (p == freeze)                          // freeze: finché è premuto
        slot.store (high ? 1.0f : 0.0f);
    else if (p->isBoolean())                       // interruttori: commutano alla pressione
    {
        if (high && ! ccHigh[(size_t) cc].exchange (true))
        {
            const float now = slot.load() >= 0.0f ? slot.load() : static_cast<juce::AudioProcessorParameter*> (p)->getValue();
            slot.store (now > 0.5f ? 0.0f : 1.0f);
        }
        if (! high) ccHigh[(size_t) cc].store (false);
    }
    else
        slot.store ((float) v / 127.0f);
}

void MulinelloProcessor::runAction (int action)
{
    switch (action)
    {
        case actions::play:    togglePlay(); break;
        case actions::record:  record(); break;
        case actions::undo:    undo(); break;
        case actions::clear:   clearLoop(); break;
        case actions::random:  randomize(); break;
        case actions::sceneA:  recallScene (0); break;
        case actions::sceneB:  recallScene (1); break;
        case actions::reweave: loom.reroll(); break;
        default: break;
    }
}

//==============================================================================
void MulinelloProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    flushParameters();
    juce::ValueTree root ("MulinelloState");
    root.setProperty ("version", 1, nullptr);
    root.appendChild (apvts.copyState(), nullptr);

    juce::ValueTree midi ("MIDI");
    midi.setProperty ("id", midiDeviceId, nullptr);
    midi.setProperty ("name", midiDeviceName, nullptr);
    for (int cc = 0; cc < 128; ++cc)
        if (const int t = ccToTarget[(size_t) cc].load(); t >= 0)
            midi.appendChild (juce::ValueTree ("CC", { { "num", cc }, { "param", targetIds[t] } }), nullptr);
    root.appendChild (midi, nullptr);

    for (int i = 0; i < 2; ++i)
    {
        Scene s;
        {
            const juce::SpinLock::ScopedLockType sl (sceneLock);
            s = scenes[(size_t) i];
        }
        juce::ValueTree tree ("SCENE", { { "index", i }, { "level", s.params.level }, { "reverb", s.params.reverb },
                                         { "shimmer", s.params.shimmer }, { "glitch", s.params.glitch }, { "filter", s.params.filter },
                                         { "drift", s.params.drift }, { "reverse", s.params.reverse } });
        for (int h = 0; h < mul::numHeads; ++h)
        {
            const auto& q = s.params.heads[(size_t) h];
            tree.appendChild (juce::ValueTree ("HEAD", { { "speed", q.speed }, { "volume", q.volume }, { "pan", q.pan },
                                                         { "pitch", q.pitch }, { "time", q.delayTimeMs }, { "fb", q.delayFeedback },
                                                         { "pingpong", q.pingPong }, { "mute", q.muted }, { "delay", q.delayOn },
                                                         { "sync", s.sync[(size_t) h] } }), nullptr);
        }
        root.appendChild (tree, nullptr);
    }

    if (const auto t = getTape())
        root.appendChild (juce::ValueTree ("TAPE", { { "rate", t->rate }, { "mono", t->mono }, { "name", getSourceName() },
                                                     { "layers", getLayers() }, { "audio", encodeFlac (*t) } }), nullptr);
    if (loom.hasSource())
    {
        mul::Tape source;
        source.rate = TelaioPlayer::renderRate;
        source.l = loom.getSource();
        source.r = source.l;
        root.appendChild (juce::ValueTree ("TELAIO", { { "name", loom.getSourceName() }, { "seed", (juce::int64) loom.getSeed() },
                                                       { "amount", loom.getAmount() }, { "audio", encodeFlac (source) } }), nullptr);
    }

    juce::MemoryOutputStream os (dest, false);
    os.writeString ("MULINELLO");
    root.writeToStream (os);
}

void MulinelloProcessor::setStateInformation (const void* data, int size)
{
    if (data == nullptr || size <= 0) return;
    juce::MemoryInputStream in (data, (size_t) size, false);
    if (in.readString() != "MULINELLO") return;
    const auto root = juce::ValueTree::readFromStream (in);
    if (! root.hasType ("MulinelloState")) return;

    stopRecording();
    if (const auto params = root.getChildWithName (apvts.state.getType()); params.isValid())
    {
        // il morph salvato è già nei parametri: non va riapplicato
        const auto saved = params.getChildWithProperty ("id", PID::morph);
        appliedMorph.store (saved.isValid() ? (float) saved.getProperty ("value") : 0.0f);
        apvts.replaceState (params.createCopy());
        appliedMorph.store (morph->get());
    }

    for (const auto& tree : root)
    {
        if (! tree.hasType ("SCENE")) continue;
        const int index = tree.getProperty ("index", -1);
        if (! juce::isPositiveAndBelow (index, 2) || tree.getNumChildren() < mul::numHeads) continue;
        Scene s;
        auto num = [] (const juce::ValueTree& t, const char* name) { return (float) t.getProperty (name, 0.0); };
        s.params.level = num (tree, "level"); s.params.reverb = num (tree, "reverb"); s.params.shimmer = num (tree, "shimmer");
        s.params.glitch = num (tree, "glitch"); s.params.filter = num (tree, "filter"); s.params.drift = num (tree, "drift");
        s.params.reverse = (bool) tree.getProperty ("reverse");
        for (int h = 0; h < mul::numHeads; ++h)
        {
            const auto q = tree.getChild (h);
            auto& p = s.params.heads[(size_t) h];
            p.speed = num (q, "speed"); p.volume = num (q, "volume"); p.pan = num (q, "pan"); p.pitch = num (q, "pitch");
            p.delayTimeMs = num (q, "time"); p.delayFeedback = num (q, "fb");
            p.pingPong = (bool) q.getProperty ("pingpong"); p.muted = (bool) q.getProperty ("mute"); p.delayOn = (bool) q.getProperty ("delay");
            s.sync[(size_t) h] = juce::jlimit (0, choices::syncs.size() - 1, (int) q.getProperty ("sync", 0));
        }
        const juce::SpinLock::ScopedLockType sl (sceneLock);
        scenes[(size_t) index] = s;
    }

    mul::TapePtr loaded;
    juce::String name;
    int loadedLayers = 0;
    if (const auto t = root.getChildWithName ("TAPE"); t.isValid())
        if (const auto* block = t.getProperty ("audio").getBinaryData())
        {
            loaded = decodeFlac (*block, t.getProperty ("rate"), (bool) t.getProperty ("mono"));
            name = t.getProperty ("name").toString();
            loadedLayers = t.getProperty ("layers", 1);
        }
    {
        const juce::ScopedLock sl (stateLock);
        history.clear();
    }
    install (loaded, name, loadedLayers, false);

    if (const auto t = root.getChildWithName ("TELAIO"); t.isValid())
        if (const auto* block = t.getProperty ("audio").getBinaryData())
            if (const auto source = decodeFlac (*block, TelaioPlayer::renderRate, true))
            {
                loom.setSource (source->l, t.getProperty ("name").toString(), false);
                loom.setSeed ((uint32_t) (juce::int64) t.getProperty ("seed"), t.getProperty ("amount", 0.42));
            }

    if (const auto midi = root.getChildWithName ("MIDI"); midi.isValid())
    {
        for (auto& m : ccToTarget) m.store (-1);
        for (const auto& e : midi)
        {
            const int cc = e.getProperty ("num", -1);
            const int target = getLearnTarget (e.getProperty ("param").toString());
            if (juce::isPositiveAndBelow (cc, 128) && target >= 0) ccToTarget[(size_t) cc].store (target);
        }
        ++mapVersion;

        auto id = midi.getProperty ("id").toString();
        const auto deviceName = midi.getProperty ("name").toString();
        if (id.isNotEmpty())
        {
            // l'identificatore cambia da un computer all'altro: si cerca anche per nome
            bool found = false;
            for (const auto& d : juce::MidiInput::getAvailableDevices())
            {
                if (d.identifier == id) { found = true; break; }
                if (deviceName.isNotEmpty() && d.name == deviceName) { id = d.identifier; found = true; break; }
            }
            juce::MessageManager::callAsync ([id, found, safe = juce::WeakReference<MulinelloProcessor> (this)]
            {
                if (safe != nullptr) safe->setMidiDevice (found ? id : juce::String());
            });
        }
    }
}

juce::AudioProcessorEditor* MulinelloProcessor::createEditor() { return new MulinelloEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MulinelloProcessor(); }
