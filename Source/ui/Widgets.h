#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"

namespace ui
{
// Pulsante a rilievo con icona e/o testo. Acceso = incavato. "onHold": pressione lunga.
class IconButton : public juce::Button, private juce::Timer
{
public:
    enum Shape { round, box, flat };

    IconButton (const juce::String& name, const char* svg = nullptr, Shape s = box)
        : juce::Button (name), iconPath (svg), shape (s) { setTooltip (name); }

    const char* iconPath = nullptr;
    const char* iconOn = nullptr;            // icona diversa quando è acceso
    juce::String text;
    juce::Colour tint = colour::ink;
    bool filled = false, sinkWhenOn = true;
    std::function<void()> onHold;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (shape == flat ? 1.0f : 4.0f);
        const bool on = getToggleState() && sinkWhenOn;
        const float radius = shape == round ? juce::jmin (r.getWidth(), r.getHeight()) * 0.5f : 8.0f;
        if (shape == round) r = r.withSizeKeepingCentre (radius * 2, radius * 2);
        if (down || on) sunken (g, r, radius);
        else if (shape != flat) raised (g, r, radius, 3.0f, over ? juce::Colour (0xfff6f6f6) : colour::panel);

        const auto c = (isEnabled() ? tint : colour::faint.withAlpha (0.7f));
        const char* which = getToggleState() && iconOn != nullptr ? iconOn : iconPath;
        auto content = r.reduced (2.0f);
        if (which != nullptr && text.isNotEmpty())
        {
            const float size = juce::jmin (18.0f, content.getHeight() * 0.7f);
            const float width = size + 7.0f + juce::GlyphArrangement::getStringWidth (font (14.0f, true), text);
            auto row = content.withSizeKeepingCentre (juce::jmin (width, content.getWidth()), content.getHeight());
            drawIcon (g, which, row.removeFromLeft (size), c, filled);
            row.removeFromLeft (7.0f);
            g.setColour (c);
            g.setFont (font (14.0f, true));
            g.drawFittedText (text, row.toNearestInt(), juce::Justification::centredLeft, 1);
        }
        else if (which != nullptr)
        {
            const float size = juce::jmin (content.getWidth(), content.getHeight()) * 0.58f;
            drawIcon (g, which, content.withSizeKeepingCentre (size, size), c, filled);
        }
        else
        {
            g.setColour (c);
            g.setFont (font (juce::jmin (16.0f, content.getHeight() * 0.55f), true));
            g.drawFittedText (text, content.toNearestInt(), juce::Justification::centred, 1);
        }
    }

    // il tasto destro serve al MIDI Learn, non preme il pulsante
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        held = false;
        if (onHold != nullptr) startTimer (550);
        juce::Button::mouseDown (e);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        stopTimer();
        if (! e.mods.isPopupMenu()) juce::Button::mouseUp (e);
    }
    void clicked() override { if (! held && onTap != nullptr) onTap(); }
    std::function<void()> onTap;             // come onClick, ma non dopo una pressione lunga

private:
    void timerCallback() override
    {
        stopTimer();
        if (isDown() && onHold != nullptr) { held = true; onHold(); }
    }
    Shape shape;
    bool held = false;
};

struct LearnSlider : juce::Slider
{
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
};

// etichetta (o icona), valore e cursore collegati a un parametro
class ParamSlider : public juce::Component
{
public:
    ParamSlider (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& labelText,
                 const char* labelIcon = nullptr, bool oneRow = false)
        : label (labelText), iconPath (labelIcon), row (oneRow), param (*apvts.getParameter (id))
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setScrollWheelEnabled (true);
        addAndMakeVisible (slider);
        attachment = std::make_unique<juce::SliderParameterAttachment> (param, slider);
        slider.onValueChange = [this] { repaint(); };
        slider.getProperties().set ("learn", id);
        getProperties().set ("learn", id);
        slider.setTitle (param.getName (64));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (4.0f, 0);
        auto head = row ? r : r.removeFromTop (17.0f);
        auto name = head.removeFromLeft (row ? labelWidth : head.getWidth() * 0.6f);
        g.setColour (isEnabled() ? colour::soft : colour::faint);
        g.setFont (font (13.0f));
        if (iconPath != nullptr)
        {
            drawIcon (g, iconPath, name.removeFromLeft (18.0f).withSizeKeepingCentre (17.0f, 17.0f), colour::soft);
            name.removeFromLeft (5.0f);
        }
        g.drawText (label, name.toNearestInt(), juce::Justification::centredLeft);
        g.setColour (isEnabled() ? colour::ink : colour::faint);
        g.setFont (mono (12.5f));
        g.drawText (param.getCurrentValueAsText().replace (" %", "%").replace (" st", ""),
                    (row ? head.removeFromRight (valueWidth) : head).toNearestInt(), juce::Justification::centredRight);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (row) slider.setBounds (r.withTrimmedLeft ((int) labelWidth + 6).withTrimmedRight ((int) valueWidth + 8));
        else slider.setBounds (r.withTrimmedTop (16).reduced (2, 0));
    }

    float labelWidth = 74.0f, valueWidth = 50.0f;
    LearnSlider slider;

private:
    juce::String label;
    const char* iconPath;
    bool row;
    juce::RangedAudioParameter& param;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

// interruttore collegato a un parametro sì/no
class ParamToggle : public IconButton
{
public:
    ParamToggle (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& name, const char* svg, Shape s = box)
        : IconButton (name, svg, s), attachment (*apvts.getParameter (id), *this)
    {
        setClickingTogglesState (true);
        getProperties().set ("learn", id);
    }

private:
    juce::ButtonParameterAttachment attachment;
};
} // namespace ui
