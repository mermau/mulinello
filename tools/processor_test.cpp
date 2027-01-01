// Test del processore come lo userebbe una DAW: registrazione, sovraincisione, annulla,
// scene, MIDI Learn, stato salvato e ricaricato, bus mono, blocchi di ogni misura, Telaio.
#include "../Source/ui/Theme.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/PluginProcessor.h"
#include <cmath>

using P = MulinelloProcessor;

static bool allOk = true;
static void check (bool c, const char* what)
{
    std::printf ("%-72s %s\n", what, c ? "OK" : "ERRORE");
    allOk &= c;
}

// posizione di un brano nella DAW
struct Head : juce::AudioPlayHead
{
    double bpm = 120, ppq = 0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        i.setPpqPosition (ppq);
        i.setIsPlaying (playing);
        i.setTimeSignature (TimeSignature { 4, 4 });
        i.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        return i;
    }
};

struct Host
{
    std::unique_ptr<P> p = std::make_unique<P>();
    Head head;
    double sr = 48000, phase = 0;
    int ins = 2, block = 512;
    std::vector<float> out;          // canale sinistro di tutto quello che esce

    Host (double rate = 48000, int inputs = 2, int blockSize = 512) : sr (rate), ins (inputs), block (blockSize)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (inputs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        layout.outputBuses.add (juce::AudioChannelSet::stereo());
        p->setBusesLayout (layout);
        p->setPlayHead (&head);
        p->setRateAndBufferSizeDetails (sr, block);
        p->prepareToPlay (sr, block);
        set (PID::thru, 0.0f);
    }

    void set (const juce::String& id, float value)
    {
        auto* q = p->apvts.getParameter (id);
        jassert (q != nullptr);
        q->setValueNotifyingHost (q->convertTo0to1 (value));
    }
    float get (const juce::String& id)
    {
        auto* q = p->apvts.getParameter (id);
        return q->convertFrom0to1 (q->getValue());
    }

    // un blocco; amp = ampiezza di un seno a 220 Hz in ingresso
    float step (int n, float amp = 0.0f, juce::MidiBuffer* midi = nullptr)
    {
        juce::AudioBuffer<float> buf (juce::jmax (ins, 2), n);
        buf.clear();
        for (int i = 0; i < n; ++i)
        {
            const auto s = amp * (float) std::sin (phase);
            phase += 2 * juce::MathConstants<double>::pi * 220.0 / sr;
            for (int c = 0; c < ins; ++c) buf.setSample (c, i, s);
        }
        juce::MidiBuffer none;
        p->processBlock (buf, midi != nullptr ? *midi : none);
        if (head.playing) head.ppq += n / sr * head.bpm / 60.0;
        p->service();
        float peak = 0;
        for (int i = 0; i < n; ++i)
        {
            out.push_back (buf.getSample (0, i));
            for (int c = 0; c < 2; ++c)
            {
                const auto v = buf.getSample (c, i);
                if (! std::isfinite (v)) peak = 1.0e9f;
                peak = juce::jmax (peak, std::abs (v));
            }
        }
        return peak;
    }
    float run (double seconds, float amp = 0.0f)
    {
        float peak = 0;
        for (int left = (int) (seconds * sr); left > 0; left -= block)
            peak = juce::jmax (peak, step (juce::jmin (block, left), amp));
        return peak;
    }
    double loopSeconds() const { auto t = p->getTape(); return t != nullptr ? t->seconds() : 0.0; }
    // picco del nastro in un intorno di "at" secondi
    float tapeAt (double at) const
    {
        auto t = p->getTape();
        float peak = 0;
        if (t == nullptr) return 0;
        for (auto i = (size_t) (at * t->rate); i < (size_t) ((at + 0.05) * t->rate) && i < t->size(); ++i)
            peak = juce::jmax (peak, std::abs (t->l[i]));
        return peak;
    }
};

static void transportTests()
{
    Host h;
    check (h.run (0.2, 0.5f) == 0.0f, "senza loop e con Thru spento: silenzio");
    h.set (PID::thru, 1.0f);
    check (h.run (0.2, 0.5f) > 0.45f, "Thru acceso: l'ingresso passa");
    h.set (PID::thru, 0.0f);

    h.p->record();
    h.run (1.0, 0.4f);
    check (h.p->isRecording() && h.p->recordProgress() > 0.25f, "record: in corso, con avanzamento");
    h.run (2.3, 0.4f);
    check (! h.p->isRecording() && std::abs (h.loopSeconds() - 3.0) < 0.001, "record di 3 s: nasce il loop");
    check (h.p->isPlaying() && h.run (1.0) > 0.05f, "a fine registrazione il loop suona");

    const float before = h.tapeAt (1.0);
    h.p->record();
    h.run (3.4, 0.3f);
    check (std::abs (h.loopSeconds() - 3.0) < 0.001 && h.tapeAt (1.0) > before + 0.05f && h.p->getLayers() == 2,
           "sovraincisione: stessa durata, livello sommato");
    h.p->undo();
    h.run (0.1);
    check (std::abs (h.tapeAt (1.0) - before) < 1.0e-4f && h.p->getLayers() == 1, "annulla: torna il nastro di prima");

    h.p->togglePlay();
    h.run (0.3);
    check (! h.p->isPlaying() && h.run (0.3) < 1.0e-4f, "stop: silenzio");
    h.p->togglePlay();
    check (h.run (0.5) > 0.05f, "play: riparte");

    h.p->clearLoop();
    h.run (0.3);
    check (h.p->getTape() == nullptr && ! h.p->isPlaying(), "clear: via il loop");
    h.p->undo();
    h.run (0.1);
    check (std::abs (h.loopSeconds() - 3.0) < 0.001, "annulla dopo clear: il loop ritorna");

    h.p->record();
    h.run (0.5, 0.4f);
    h.p->clearLoop();
    h.run (3.5, 0.4f);
    check (h.p->getTape() == nullptr && ! h.p->isRecording(), "clear durante la registrazione: resta vuoto");

    h.p->record();
    h.run (0.5, 0.4f);
    h.p->record();
    h.run (3.5, 0.4f);
    check (h.p->getTape() == nullptr, "record premuto di nuovo: annulla la ripresa");
}

static void sampleAndFileTests()
{
    Host h;
    h.p->loadSample (0);
    check (std::abs (h.loopSeconds() - 4.0) < 0.01 && h.p->getSourceName() == "Four Strikes", "campione interno caricato");
    h.p->togglePlay();
    check (h.run (1.0) > 0.05f, "il campione suona");
    for (int i = 1; i < P::numSamples; ++i) h.p->loadSample (i);
    h.run (0.5);
    check (h.p->getSourceName() == "Machine Step", "tutti i 12 campioni si aprono");

    const auto dir = juce::File::createTempFile ("mulinello");
    dir.createDirectory();
    const auto junk = dir.getChildFile ("rotto.wav");
    junk.replaceWithText ("non sono un file audio");
    const auto name = h.p->getSourceName();
    check (! h.p->importFile (junk) && ! h.p->importFile (dir.getChildFile ("manca.wav")) && h.p->getSourceName() == name,
           "file non valido rifiutato, il loop resta");

    h.run (0.5);
    const auto wav = dir.getChildFile ("memoria.wav");
    check (h.p->saveMemory (wav) && wav.getSize() > 48000, "memoria: salva gli ultimi secondi in WAV");
    check (h.p->importFile (wav) && h.p->getSourceName() == "memoria", "il WAV salvato si reimporta");
    h.run (0.2);
    dir.deleteRecursively();

    Host fresh;
    const auto none = juce::File::createTempFile ("wav");
    check (! fresh.p->saveMemory (none), "memoria vuota: niente file");
}

static void scenesAndRandomTests()
{
    Host h;
    h.p->recallScene (1);
    h.run (0.1);
    check (std::abs (h.get (PID::reverb) - 0.55f) < 0.01f && std::abs (h.get (PID::head (PID::speed, 0)) - 0.5f) < 0.003f
           && h.get (PID::head (PID::pingPong, 1)) > 0.5f && std::abs (h.get (PID::morph) - 100.0f) < 0.5f, "scena B iniziale");
    h.set (PID::morph, 0.0f);
    h.run (0.1);
    check (h.get (PID::reverb) < 0.01f && std::abs (h.get (PID::head (PID::speed, 0)) - 0.75f) < 0.003f, "morph a 0: scena A");
    h.set (PID::morph, 25.0f);
    h.run (0.1);
    check (std::abs (h.get (PID::reverb) - 0.1375f) < 0.01f && h.get (PID::head (PID::pingPong, 1)) < 0.5f, "morph a 25: valori interpolati, interruttori di A");

    h.set (PID::level, 0.3f);
    h.p->storeScene (0);
    h.p->recallScene (1);
    h.p->recallScene (0);
    h.run (0.1);
    check (std::abs (h.get (PID::level) - 0.3f) < 0.01f, "scena salvata e richiamata");

    const float speed = h.get (PID::head (PID::speed, 0)), reverb = h.get (PID::reverb);
    h.p->randomize();
    h.run (0.1);
    check (std::abs (h.get (PID::head (PID::speed, 0)) - speed) > 0.001f && std::abs (h.get (PID::reverb) - reverb) > 0.001f, "random: cambia i valori");
    h.p->undo();
    h.run (0.1);
    check (std::abs (h.get (PID::head (PID::speed, 0)) - speed) < 0.003f && std::abs (h.get (PID::reverb) - reverb) < 0.01f, "annulla il random");
    h.p->randomize();
    h.p->resetSettings();
    h.run (0.1);
    check (std::abs (h.get (PID::level) - 0.75f) < 0.01f && std::abs (h.get (PID::head (PID::volume, 0)) - 0.72f) < 0.01f, "reset: valori di fabbrica");
}

static void midiTests()
{
    Host h;
    auto cc = [&] (int number, int value)
    {
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::controllerEvent (1, number, value), 0);
        h.step (512, 0.0f, &m);
        h.step (512);
    };
    h.p->startLearn (h.p->getLearnTarget (PID::reverb));
    cc (20, 10);
    check (h.p->getLearningTarget() < 0 && h.p->getCCFor (h.p->getLearnTarget (PID::reverb)) == 20, "MIDI Learn: assegna il CC");
    cc (20, 127);
    check (h.get (PID::reverb) > 0.99f, "il CC appreso comanda il parametro");

    h.p->loadSample (0);
    h.p->startLearn (h.p->getLearnTarget ("actPlay"));
    cc (21, 127);
    cc (21, 0);
    cc (21, 127);
    check (h.p->isPlaying(), "il CC appreso comanda Play");
    cc (21, 0);
    cc (21, 127);
    h.run (0.1);
    check (! h.p->isPlaying(), "seconda pressione: Stop");

    cc (64, 127);
    check (h.get (PID::freeze) > 0.5f, "pedale sustain: freeze finché è premuto");
    cc (64, 0);
    check (h.get (PID::freeze) < 0.5f, "pedale rilasciato: freeze spento");
}

static void stateTests()
{
    Host a;
    a.p->record();
    a.run (3.2, 0.4f);
    a.set (PID::reverb, 0.4f);
    a.set (PID::head (PID::pitch, 2), -5.0f);
    a.p->startLearn (a.p->getLearnTarget (PID::glitch));
    juce::MidiBuffer m;
    m.addEvent (juce::MidiMessage::controllerEvent (1, 30, 5), 0);
    a.step (512, 0.0f, &m);
    a.set (PID::morph, 0.0f);
    a.run (0.1);
    a.set (PID::reverb, 0.4f);
    a.set (PID::head (PID::pitch, 2), -5.0f);
    a.run (0.1);
    juce::MemoryBlock state;
    a.p->getStateInformation (state);

    Host b (96000);
    b.p->setStateInformation (state.getData(), (int) state.getSize());
    b.run (0.2);
    check (std::abs (b.loopSeconds() - 3.0) < 0.001, "stato: loop a 48k ricaricato a 96k, stessa durata");
    check (std::abs (b.get (PID::reverb) - 0.4f) < 0.01f && std::abs (b.get (PID::head (PID::pitch, 2)) + 5.0f) < 0.01f, "stato: parametri ricaricati");
    check (b.p->getCCFor (b.p->getLearnTarget (PID::glitch)) == 30, "stato: mappa MIDI ricaricata");
    check (! b.p->isPlaying() && b.p->getLayers() == 1, "stato: loop fermo, pronto a suonare");
    b.p->togglePlay();
    check (b.run (1.0) > 0.05f, "stato: il loop ricaricato suona");
    check (std::abs (b.tapeAt (1.0) - a.tapeAt (1.0)) < 1.0e-4f, "stato: stesso audio, senza perdite");

    Host c;
    c.p->setStateInformation ("spazzatura", 10);
    check (c.p->getTape() == nullptr, "stato non valido: ignorato");

    // prepare di nuovo (cambio di frequenza) con il loop in memoria
    a.p->prepareToPlay (44100, 256);
    a.sr = 44100; a.block = 256;
    a.p->togglePlay();
    check (a.run (1.0) > 0.05f && std::abs (a.loopSeconds() - 3.0) < 0.001, "cambio di frequenza: il loop resta e suona");
}

static void hostTests()
{
    {
        Host h (48000, 1);
        h.p->record();
        h.run (3.2, 0.5f);
        check (h.p->getTape() != nullptr && h.p->getTape()->mono && h.run (1.0) > 0.05f, "bus mono->stereo registra e suona");
    }
    {
        Host h (48000, 2, 512);
        h.p->loadSample (0);
        h.p->togglePlay();
        float peak = h.step (512);
        for (int i = 0; i < 20; ++i)
        {
            peak = juce::jmax (peak, h.step (0));
            peak = juce::jmax (peak, h.step (1));
            peak = juce::jmax (peak, h.step (4096));
        }
        check (peak > 0.05f && peak < 1.2f, "blocchi 0, 1, 4096 dopo prepare(512)");
    }
    {
        // in battute la registrazione parte sulla battuta
        Host h;
        h.set (PID::length, (float) P::firstBarChoice);      // 1 battuta = 2 s a 120 BPM
        h.head.playing = true;
        h.head.ppq = 2.0;                                    // a metà della prima battuta
        h.p->record();
        h.run (0.5, 0.0f);
        check (h.p->isRecording() && h.p->recordProgress() == 0.0f, "in battute: aspetta la battuta");
        h.run (0.5, 0.0f);
        h.run (2.2, 0.5f);
        check (std::abs (h.loopSeconds() - 2.0) < 0.001 && h.tapeAt (0.02) > 0.4f, "in battute: 2 s registrati dall'inizio della battuta");
    }
    {
        Host h;
        h.p->loadSample (0);
        h.set (PID::followHost, 1.0f);
        h.run (0.2);
        h.head.playing = true;
        const float playing = h.run (0.5);
        h.head.playing = false;
        h.run (0.2);
        check (playing > 0.05f && ! h.p->isPlaying(), "segue Play e Stop della DAW");
    }
    {
        Host h;
        h.p->loadSample (0);
        h.p->togglePlay();
        h.run (0.2);
        h.p->beginScratch (0);
        h.p->moveScratch (0.1);
        h.run (0.05);
        h.p->moveScratch (0.3);
        const float peak = h.run (0.05);
        h.p->endScratch();
        h.run (1.0);
        check (peak > 0.02f && h.p->isPlaying(), "scratch dal processore");
    }
}

static void telaioTests()
{
    Host h;
    h.p->ensureTelaio();
    check (h.p->telaio().getSourceName() == "Giggle Tube", "Telaio: parte con un suono demo");
    h.p->telaio().start();
    auto waitFor = [&] (auto cond)
    {
        for (int i = 0; i < 600 && ! cond(); ++i) { juce::Thread::sleep (5); h.run (0.02); }
        return cond();
    };
    check (waitFor ([&] { return h.p->telaio().hasLoop(); }) && h.run (1.0) > 0.02f, "Telaio: intreccia e suona");
    check (waitFor ([&] { h.run (1.0); return h.p->telaio().getCycle() >= 1; }), "Telaio: il loop evolve al giro successivo");

    h.p->sendTelaioToLoop();
    check (std::abs (h.loopSeconds() - 8.0) < 0.01 && h.p->getSourceName().startsWith ("Telaio"), "Telaio: un giro inviato al looper");

    h.set (PID::tMode, 1.0f);
    h.set (PID::tBpm, 120.0f);
    h.run (0.1);
    check (waitFor ([&] { return std::abs (h.p->telaio().loopSeconds() - 8.0) < 0.01 && h.p->telaio().getLoopMode() == 1; }), "Telaio: Rhythm, 4 battute a 120 BPM");

    // Standalone: senza tempo dall'host, il Telaio segue il clock MIDI (24 impulsi per quarto)
    {
        Host s;
        s.p->setPlayHead (nullptr);
        s.set (PID::tMode, 1.0f);
        s.p->showPage (true);
        check (s.p->isTelaioPage(), "la pagina aperta si ricorda");
        s.p->telaio().start();
        const double t0 = juce::Time::getMillisecondCounterHiRes() * 0.001;
        for (int i = 0; i < 48; ++i)                       // 150 BPM: un impulso ogni 1/60 s
        {
            auto m = juce::MidiMessage::midiClock();
            m.setTimeStamp (t0 - (47 - i) / 60.0);
            s.p->handleIncomingMidiMessage (nullptr, m);
        }
        s.p->service();
        bool follows = false;                              // 4 battute a 150 BPM = 6,4 s
        for (int i = 0; i < 300 && ! follows; ++i)
        {
            juce::Thread::sleep (5);
            follows = std::abs (s.p->telaio().loopSeconds() - 6.4) < 0.05;
        }
        check (follows, "Telaio: segue il clock MIDI");
        s.p->showPage (false);
        check (! s.p->isTelaioPage(), "tornando a F:Loop si ricorda quella");
    }

    const auto seed = h.p->telaio().getSeed();
    h.p->telaio().reroll();
    check (h.p->telaio().getSeed() != seed, "Telaio: nuovo intreccio");

    h.p->telaio().stop();
    h.p->telaio().clear();
    h.run (0.3);
    check (h.run (0.3) < 1.0e-4f && ! h.p->telaio().hasSource(), "Telaio: fermo e vuoto");
    h.p->captureTelaio();
    h.run (2.3, 0.3f);
    check (h.p->telaio().getSourceName() == "Input" && h.p->telaio().isPlaying(), "Telaio: registra 2 s dall'ingresso e parte");

    juce::MemoryBlock state;
    h.p->getStateInformation (state);
    Host b;
    b.p->setStateInformation (state.getData(), (int) state.getSize());
    check (b.p->telaio().getSourceName() == "Input" && b.p->telaio().getSeed() == h.p->telaio().getSeed(), "stato: sorgente e seme di Telaio");
}

void interfaceTests()
{
    // il fumetto col valore (Drift) deve leggersi: testo e fondo ben distinti
    ui::Look look;
    const auto back = look.findColour (juce::BubbleComponent::backgroundColourId);
    const auto text = look.findColour (juce::TooltipWindow::textColourId);
    check (std::abs (back.getPerceivedBrightness() - text.getPerceivedBrightness()) > 0.5f, "il valore del Drift si legge nel fumetto");
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    interfaceTests();
    transportTests();
    sampleAndFileTests();
    scenesAndRandomTests();
    midiTests();
    stateTests();
    hostTests();
    telaioTests();
    std::printf (allOk ? "\nTutto a posto.\n" : "\nCi sono errori.\n");
    return allOk ? 0 : 1;
}
