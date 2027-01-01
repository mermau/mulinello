#pragma once
#include "PluginProcessor.h"
#include "ui/LoopPage.h"
#include "ui/TelaioPage.h"

class MulinelloEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    static constexpr int baseW = 1060, baseH = 690;

    explicit MulinelloEditor (MulinelloProcessor&);
    ~MulinelloEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    void showPage (bool telaio);
    static juce::Image createAppIcon (int size);

private:
    // tutto è disegnato alla misura base e poi scalato insieme
    struct Content : juce::Component
    {
        explicit Content (MulinelloEditor& e) : editor (e) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        MulinelloEditor& editor;
    };

    void timerCallback() override;
    void showLearnMenu (const juce::String& id, juce::Component*);
    void showOptions();
    void chooseFile (bool forTelaio);
    void chooseSave (bool telaio);

    MulinelloProcessor& proc;
    ui::Look look;
    Content content { *this };
    ui::LoopPage loopPage;
    ui::TelaioPage telaioPage;
    ui::IconButton loopTab { "F:Loop", ui::icon::record, ui::IconButton::flat },
        telaioTab { "Telaio", ui::icon::shimmer, ui::IconButton::flat },
        options { "Options: input thru, host sync, MIDI", ui::icon::gear, ui::IconButton::round };
    juce::TooltipWindow tooltips { this, 700 };
    std::unique_ptr<juce::FileChooser> chooser;
    bool telaioShown = false;
    int statusVersion = 0, statusTicks = 0;
    juce::String status;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MulinelloEditor)
};
