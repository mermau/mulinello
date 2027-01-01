#pragma once
#include "../PluginProcessor.h"
#include "Widgets.h"

namespace ui
{
// La grande manopola: ogni giro è un nuovo intreccio; tutta a sinistra cancella,
// uscendo dallo zero registra.
class Dial : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Dial (MulinelloProcessor& p) : proc (p) { setTooltip ("Turn to reweave; fully left clears"); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void sync();                              // allinea la manopola allo stato

private:
    void turn (float newValue);
    MulinelloProcessor& proc;
    float value = 42.0f, lastAngle = 0;
    bool circular = true, moved = false;
    juce::Point<float> last;
    juce::uint32 lastRoll = 0;
    std::vector<float> bands;
    juce::String bandsFor;
    uint32_t bandsSeed = 0;
};

class TelaioPage : public juce::Component
{
public:
    explicit TelaioPage (MulinelloProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void setImported (const juce::File&);     // per scegliere il tratto di 2 s

    std::function<void()> onImport, onSave;

private:
    void showSources();

    MulinelloProcessor& proc;
    Dial dial;
    IconButton dice { "New weave", icon::dice, IconButton::round },
        erase { "Clear the source", icon::reset, IconButton::round },
        texture { "Texture" , icon::drift, IconButton::flat }, rhythm { "Rhythm", icon::glitch, IconButton::flat },
        play { "Play / Stop", icon::play, IconButton::flat },
        record { "Record 2 s from input", icon::record, IconButton::flat },
        importButton { "Import audio", icon::importFile, IconButton::flat },
        samples { "Sounds and samples", icon::samples, IconButton::flat },
        save { "Save one loop (WAV)", icon::save, IconButton::flat },
        listen { "Listen to the source", icon::headphones, IconButton::round },
        defaults { "Reset sound settings", icon::reset, IconButton::round },
        send { "Send to F:Loop", icon::samples, IconButton::box };
    ParamSlider drift, space, level, tempo;
    juce::Slider start;
    juce::File imported;
    juce::String shown;
    int ticks = 0;
    juce::Rectangle<float> deck, transport, modes, sourcePanel, wave, sound;
};
} // namespace ui
