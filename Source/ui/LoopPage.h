#pragma once
#include "../PluginProcessor.h"
#include "Widgets.h"

namespace ui
{
// Il piatto: nastro, lancetta e testine. Trascinandolo in tondo si fa scratch.
class Platter : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Platter (MulinelloProcessor& p) : proc (p) { setTooltip ("Drag to scratch"); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    int selectedHead = 0;

private:
    float angleOf (const juce::MouseEvent&) const;
    void paintBase (juce::Graphics&, juce::Point<float> centre, float radius) const;
    MulinelloProcessor& proc;
    bool dragging = false;
    float lastAngle = 0;
    double turns = 0;
    std::vector<float> peaks;
    int peaksVersion = -1;
    juce::Image base;
    bool baseRecording = false;
};

class HeadColumn : public juce::Component
{
public:
    HeadColumn (MulinelloProcessor&, int index);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    int index;
    ParamToggle pingPong, mute, delay;
    ParamSlider speed, volume, pan, pitch, time, feedback;
    juce::ComboBox sync;
    std::unique_ptr<juce::ComboBoxParameterAttachment> syncAttachment;
    juce::Label syncLabel;
};

class LoopPage : public juce::Component
{
public:
    explicit LoopPage (MulinelloProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();                         // 30 volte al secondo

    std::function<void()> onImport, onSaveMemory;

private:
    void showSamples();

    MulinelloProcessor& proc;
    Platter platter;
    IconButton memory { "Save last 30 seconds (WAV)", icon::memory, IconButton::round },
        undo { "Undo", icon::undo, IconButton::round },
        freeze { "Freeze (hold)", icon::freeze, IconButton::round },
        sceneA { "Scene A: tap to recall, hold to store", nullptr, IconButton::round },
        sceneB { "Scene B: tap to recall, hold to store", nullptr, IconButton::round },
        play { "Play / Stop", icon::play, IconButton::flat },
        record { "Record / Overdub", icon::record, IconButton::flat },
        importButton { "Import audio", icon::importFile, IconButton::flat },
        samples { "Samples", icon::samples, IconButton::flat },
        clear { "Clear loop", icon::clear, IconButton::flat },
        reset { "Reset all settings", icon::reset, IconButton::round },
        random { "Shuffle all playheads", icon::cards, IconButton::box };
    LearnSlider drift, morph;
    std::unique_ptr<juce::SliderParameterAttachment> driftAttachment, morphAttachment;
    juce::ComboBox length;
    std::unique_ptr<juce::ComboBoxParameterAttachment> lengthAttachment;
    ParamSlider level, reverb, shimmer, glitch, filter;
    ParamToggle reverse;
    std::array<std::unique_ptr<HeadColumn>, mul::numHeads> heads;
    juce::Rectangle<float> deck, transport, master, playheads;
    bool freezeHeld = false, barShown = false;
};
} // namespace ui
