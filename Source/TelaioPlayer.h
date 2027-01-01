#pragma once
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "dsp/Tape.h"
#include "dsp/Weave.h"
#include <atomic>

// Il suonatore del Telaio (come weaver/engine.js): intreccia in un thread a parte,
// passa al giro successivo quando il loop ricomincia, dissolve tra un intreccio e l'altro.
class TelaioPlayer : private juce::Thread
{
public:
    static constexpr double renderRate = 44100.0;
    static constexpr int sourceFrames = 88200;      // 2 secondi

    TelaioPlayer() : juce::Thread ("telaio") {}
    ~TelaioPlayer() override { stopThread (4000); }

    //==============================================================================
    // thread dei messaggi
    void setSource (std::vector<float> mono44100, const juce::String& name, bool roll = true);
    void clear();
    void reroll();
    void setSettings (bool rhythm, double drift, double space, double bpm);
    void setSeed (uint32_t newSeed, double newAmount);

    void start() { if (hasSource()) running.store (true); }
    void stop() { running.store (false); previewing.store (false); }
    bool isPlaying() const { return running.load(); }
    void preview (bool on);                                     // riascolta la sorgente
    bool isPreviewing() const { return previewing.load(); }

    bool hasSource() const;
    std::vector<float> getSource() const;
    juce::String getSourceName() const;
    uint32_t getSeed() const;
    double getAmount() const;

    // il giro che si sta sentendo (vuoto se non ancora pronto)
    mul::TapePtr currentLoop() const;
    bool hasLoop() const { return currentLoop() != nullptr; }
    double loopSeconds() const { auto t = currentLoop(); return t != nullptr ? t->seconds() : 0.0; }
    int getLoopMode() const;
    int getCycle() const { return audioCycle.load(); }
    float position() const { return uiPosition.load(); }

    //==============================================================================
    // thread audio
    struct Clock { bool playing = false; double ppq = 0, bpm = 120; };
    void prepare (double sampleRate);
    void process (float* left, float* right, int numSamples, float level, const Clock& clock);

private:
    struct Rendered
    {
        mul::TapePtr tape;
        int generation = 0, cycle = 0;
        bool rhythm = false;
        double bpm = 96;
    };
    struct Voice
    {
        mul::TapePtr tape;
        double pos = 0, speed = 1;
        float gain = 0, step = 0;
    };

    void run() override;
    void changed();                       // nuova generazione: si ricomincia dal giro 0
    void install (const Rendered&, double phase, bool nextCycle);
    static float sampleAt (const std::vector<float>&, double pos);
    void release (float seconds);

    mutable juce::CriticalSection lock;   // richiesta e sorgente (mai preso dal thread audio)
    std::shared_ptr<const std::vector<float>> source;
    mul::WeavePatch patch;
    juce::String sourceName;
    int generation = 0, renderedGeneration = -1, renderedCycle = -1;
    std::vector<mul::TapePtr> keepAlive;  // il thread audio non deve mai liberare memoria
    std::vector<Rendered> history;

    mutable juce::SpinLock mailbox;       // risultati: il thread audio prova soltanto
    Rendered ready, upcoming;
    std::shared_ptr<const std::vector<float>> previewSource;
    bool readyFresh = false, upcomingFresh = false;

    std::atomic<bool> running { false }, previewing { false }, restartPreview { false };
    std::atomic<int> liveGeneration { 0 }, audioCycle { 0 }, wantedCycle { 0 };
    std::atomic<float> uiPosition { 0.0f };

    // solo thread audio
    double sr = 48000.0;
    Rendered current, next;
    Voice voice, old;
    std::shared_ptr<const std::vector<float>> previewPlaying;
    double previewPos = 0;
    float previewGain = 0;
};
