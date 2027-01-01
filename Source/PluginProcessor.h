#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include "Parameters.h"
#include "TelaioPlayer.h"
#include "dsp/Engine.h"

class MulinelloProcessor : public juce::AudioProcessor, private juce::Timer, private juce::MidiInputCallback
{
public:
    static constexpr int numSamples = 12;
    static constexpr int firstBarChoice = choices::firstBarChoice;
    static const juce::StringArray sampleNames;
    static const juce::StringArray demoNames;              // suoni demo del Telaio

    MulinelloProcessor();
    ~MulinelloProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    //==============================================================================
    // comandi (thread dei messaggi)
    void togglePlay();
    void play();
    void stop();
    void record();                  // avvia; se è già in corso, annulla la ripresa
    void clearLoop();
    void undo();
    void randomize();
    void resetSettings();
    void storeScene (int index);
    void recallScene (int index);
    bool sceneMatches (int index) const;
    bool importFile (const juce::File&);
    double audioDuration (const juce::File&);              // 0 se non si legge
    void loadSample (int index);
    bool saveMemory (const juce::File&);
    void beginScratch (int selectedHead);
    void moveScratch (double turns);
    void endScratch();

    TelaioPlayer& telaio() { return loom; }
    void ensureTelaio();                                   // primo ingresso nella pagina
    void loadTelaioDemo (int index);
    void loadTelaioSample (int index);
    bool importTelaioFile (const juce::File&, double startSeconds = 0);
    void useLoopForTelaio();
    void captureTelaio();                                  // 2 s dall'ingresso
    void sendTelaioToLoop();
    bool saveTelaio (const juce::File&);
    void showPage (bool telaioPage);                       // si ferma l'altra pagina, come nell'originale
    bool isTelaioPage() const { return telaioOpen.load(); }   // la finestra si riapre lì
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

    // applica quello che il thread audio ha preparato (il timer lo fa da sé; i test lo chiamano)
    void service();

    //==============================================================================
    // stato per l'interfaccia
    mul::TapePtr getTape() const;
    juce::String getSourceName() const;
    int getLayers() const;
    bool isPlaying() const;
    bool isRecording() const { return recordingTarget.load() != none; }
    bool isRecordingTelaio() const { return recordingTarget.load() == forTelaio; }
    float recordProgress() const { return engine.captureProgress(); }
    float headFraction (int i) const { return engine.headFraction (i); }
    float needleFraction() const { return engine.needleFraction(); }
    float energy() const { return engine.energy(); }
    bool canUndo() const;
    bool hasMemory() const { return engine.hasMemory(); }
    double loopLengthSeconds() const;                      // durata del prossimo loop
    juce::String getStatus (int& version) const;
    int getPeaksVersion() const { return tapeVersion.load(); }

    //==============================================================================
    // MIDI CC: mappa e MIDI Learn, come in CARTILAGINE
    int getNumTargets() const { return (int) targetIds.size(); }
    int getLearnTarget (const juce::String& id) const { return targetIds.indexOf (id); }
    void startLearn (int target)  { learningTarget.store (target); }
    void cancelLearn()            { learningTarget.store (-1); }
    int  getLearningTarget() const { return learningTarget.load(); }
    int  getCCFor (int target) const;
    void clearMapping (int target);
    void resetDefaultMappings();
    int  getMapVersion() const    { return mapVersion.load(); }

    void setMidiDevice (const juce::String& identifier);
    juce::String getMidiDeviceName() const;
    juce::String getMidiDeviceIdentifier() const { return midiDeviceId; }

private:
    struct Command
    {
        enum Type { playNow, stopNow, setTape, startCapture, cancelCapture, scratchBegin, scratchMove, scratchEnd, playAfterCapture };
        Type type = playNow;
        mul::TapePtr tape;
        bool flag = false;
        size_t frames = 0;
        int head = 0;
        double value = 0;
    };

    struct Scene
    {
        mul::Params params;
        std::array<int, mul::numHeads> sync {};
    };

    struct Undo
    {
        bool isTape = false;
        mul::TapePtr tape;
        juce::String source;
        int layers = 0;
        Scene settings;
        float morph = 0;
    };

    enum RecordTarget { none, forLoop, forTelaio };

    void push (Command);
    void runCommands (const juce::Optional<juce::AudioPlayHead::PositionInfo>&);
    mul::Params readParams (double bpm) const;
    static std::array<Scene, 2> factoryScenes();
    Scene captureScene() const;
    void applyScene (const Scene&, bool notify);
    static Scene blend (const Scene&, const Scene&, float position);
    void applyMorph (bool notify);
    void flushParameters();
    void install (mul::TapePtr, const juce::String& name, int layers, bool keepPhases);
    void pushTapeUndo();
    void pushSettingsUndo();
    void stopRecording();
    void finishCapture();
    void setStatus (const juce::String&);
    void handleClock (double seconds);
    double loomTempo() const;
    void handleCC (int cc, int value);
    void runAction (int action);
    void timerCallback() override { service(); }
    void autoSelectKeyLab();
    mul::TapePtr readAudio (std::unique_ptr<juce::InputStream>, double maxSeconds);
    mul::TapePtr sampleTape (const juce::String& fileName);
    bool writeWav (const juce::File&, const mul::Tape&, float gain) const;

    // parametri
    struct HeadPtrs
    {
        juce::AudioParameterFloat* speed, * volume, * pan, * pitch, * delayTime, * feedback;
        juce::AudioParameterBool* pingPong, * mute, * delayOn;
        juce::AudioParameterChoice* sync;
    };
    std::array<HeadPtrs, mul::numHeads> headParams {};
    juce::AudioParameterFloat* level, * reverb, * shimmer, * glitch, * filter, * drift, * morph,
        * tDrift, * tSpace, * tLevel, * tBpm;
    juce::AudioParameterBool* reverse, * freeze, * thru, * followHost;
    juce::AudioParameterChoice* length, * tMode;

    mul::Engine engine;
    TelaioPlayer loom;

    juce::CriticalSection prepareLock;      // prepare contro il timer (mai il thread audio)
    mutable juce::CriticalSection stateLock;// nastro, annulla, testi (mai il thread audio)
    juce::CriticalSection producerLock;
    static constexpr int queueSize = 128;
    juce::AbstractFifo fifo { queueSize };
    std::array<Command, queueSize> queue;
    bool prepared = false;

    mul::TapePtr tape;
    std::vector<mul::TapePtr> keepAlive;    // l'ultimo riferimento non deve cadere sul thread audio
    juce::String sourceName, status;
    int layers = 0, statusVersion = 0;
    std::vector<Undo> history;
    std::atomic<int> tapeVersion { 0 };

    std::array<Scene, 2> scenes;
    mutable juce::SpinLock sceneLock;
    std::atomic<float> appliedMorph { 0.0f };
    std::atomic<bool> parametersDirty { false };

    std::atomic<int> recordingTarget { none };
    std::atomic<int> wantPlaying { -1 };    // comando Play/Stop non ancora eseguito
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<bool> hostRunning { false };
    std::atomic<int> beatsPerBar { 4 };
    bool hostWasPlaying = false;            // solo thread audio

    juce::AudioBuffer<float> work;
    int maxBlock = 512;

    juce::StringArray targetIds;
    std::vector<juce::RangedAudioParameter*> targetParams;
    std::vector<std::atomic<float>> pending;
    std::array<std::atomic<int>, 128> ccToTarget;
    std::array<std::atomic<bool>, 128> ccHigh {};
    std::unique_ptr<juce::MidiInput> midiIn;
    juce::String midiDeviceId, midiDeviceName;
    std::atomic<bool> telaioOpen { false };
    // clock MIDI: gli ultimi impulsi (li tocca solo il thread che li riceve)
    std::array<double, 25> ticks {};
    size_t tickCount = 0;
    std::atomic<double> clockBpm { 0.0 }, clockSeen { 0.0 };
    std::atomic<bool> deviceActive { false };
    std::atomic<int> learningTarget { -1 }, mapVersion { 0 };

    juce::AudioFormatManager formats;

    JUCE_DECLARE_WEAK_REFERENCEABLE (MulinelloProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MulinelloProcessor)
};
