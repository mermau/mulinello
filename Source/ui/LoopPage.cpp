#include "LoopPage.h"

namespace ui
{
namespace
{
    const char* const romans[] { "I", "II", "III", "IV" };
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
}

//==============================================================================
void Platter::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const auto c = area.getCentre();
    const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 2.0f;
    const float outer = radius * 0.89f, hub = outer * 0.42f;
    auto circle = [&] (float r) { return juce::Rectangle<float> (r * 2, r * 2).withCentre (c); };

    if (peaksVersion != proc.getPeaksVersion())
    {
        peaksVersion = proc.getPeaksVersion();
        peaks.clear();
        if (const auto t = proc.getTape())
        {
            peaks.assign (240, 0.0f);
            float high = 0.001f;
            for (size_t i = 0; i < t->size(); ++i)
            {
                auto& v = peaks[i * peaks.size() / t->size()];
                v = juce::jmax (v, std::abs (t->l[i]), std::abs (t->r[i]));
                high = juce::jmax (high, v);
            }
            for (auto& v : peaks) v = std::sqrt (v / high);
        }
        base = {};
    }

    // le parti ferme (dischi, corsie, forma d'onda) si disegnano una volta sola
    const bool recording = proc.isRecording() && ! proc.isRecordingTelaio();
    const float scale = juce::jlimit (0.25f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int w = juce::roundToInt ((float) getWidth() * scale), h = juce::roundToInt ((float) getHeight() * scale);
    if (base.getWidth() != w || base.getHeight() != h || baseRecording != recording)
    {
        baseRecording = recording;
        base = juce::Image (juce::Image::ARGB, juce::jmax (1, w), juce::jmax (1, h), true);
        juce::Graphics ig (base);
        ig.addTransform (juce::AffineTransform::scale (scale));
        paintBase (ig, c, radius);
    }
    {
        juce::Graphics::ScopedSaveState state (g);
        g.setOpacity (1.0f);
        g.drawImage (base, area);
    }

    // testine
    const float needle = proc.needleFraction();
    if (! peaks.empty())
        for (int i = 0; i < mul::numHeads; ++i)
        {
            const float r = outer * (0.71f - 0.065f * (float) i);
            const float a = twoPi * proc.headFraction (i);
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, r, r, 0, a - 0.22f, a, true);
            g.setColour (colour::heads[i].withAlpha (0.45f));
            g.strokePath (arc, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (colour::heads[i]);
            g.fillEllipse (juce::Rectangle<float> (11, 11).withCentre (c.getPointOnCircumference (r, a)));
        }

    // i tre fori girano col nastro
    const float turn = needle >= 0 ? needle * twoPi : 0.0f;
    g.setColour (colour::ink);
    g.fillEllipse (circle (4.5f));
    for (float k : { 0.0f, 0.5f })
        g.fillEllipse (juce::Rectangle<float> (6, 6).withCentre (c.getPointOnCircumference (10.0f, turn - 0.79f + k * twoPi)));

    if (needle >= 0)
    {
        g.setColour (proc.isRecording() ? colour::red : colour::ink);
        g.drawLine ({ c.getPointOnCircumference (hub + 4, turn), c.getPointOnCircumference (outer - 5, turn) }, 2.4f);
    }

    // sorgente e durata
    g.setColour (colour::soft);
    g.setFont (font (13.0f, true));
    const auto name = proc.getSourceName();
    g.drawFittedText (name.isEmpty() ? "Empty" : name, circle (hub * 0.8f).withHeight (18).translated (0, hub * 0.27f).toNearestInt(),
                      juce::Justification::centred, 1);
    g.setFont (mono (12.0f));
    const auto tape = proc.getTape();
    g.drawText (juce::String (tape != nullptr ? tape->seconds() : proc.loopLengthSeconds(), 2) + " s",
                circle (hub * 0.8f).withHeight (16).translated (0, hub * 1.14f).toNearestInt(), juce::Justification::centred);
}

void Platter::paintBase (juce::Graphics& g, juce::Point<float> c, float radius) const
{
    auto circle = [&] (float r) { return juce::Rectangle<float> (r * 2, r * 2).withCentre (c); };

    // tacche attorno
    for (int i = 0; i < 48; ++i)
    {
        const float a = twoPi * (float) i / 48.0f;
        const bool major = i % 12 == 0;
        g.setColour (major ? colour::soft : colour::faint);
        g.drawLine ({ c.getPointOnCircumference (radius * (major ? 0.92f : 0.945f), a), c.getPointOnCircumference (radius, a) }, major ? 2.0f : 1.1f);
    }

    const float outer = radius * 0.89f;
    raised (g, circle (outer), outer, 7.0f, juce::Colour (0xffd9d9d9));
    g.setGradientFill ({ juce::Colour (0xffececec), c.x - outer, c.y - outer, juce::Colour (0xffc6c6c6), c.x + outer, c.y + outer, false });
    g.fillEllipse (circle (outer - 3));
    g.setColour (colour::soft);
    g.drawEllipse (circle (outer - 10), 1.8f);

    // forma d'onda del nastro nel solco esterno
    const float waveR = outer * 0.84f;
    g.setColour (baseRecording ? colour::red.withAlpha (0.8f) : colour::soft.withAlpha (0.75f));
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const float a = twoPi * ((float) i + 0.5f) / (float) peaks.size();
        const float h = 1.0f + peaks[i] * outer * 0.075f;
        g.drawLine ({ c.getPointOnCircumference (waveR - h, a), c.getPointOnCircumference (waveR + h, a) }, 1.6f);
    }

    // una corsia per testina
    for (int i = 0; i < mul::numHeads; ++i)
    {
        const float r = outer * (0.71f - 0.065f * (float) i);
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.drawEllipse (circle (r - 1.2f), 1.0f);
        g.setColour (colour::line.withAlpha (0.65f));
        g.drawEllipse (circle (r), 1.0f);
    }

    const float hub = outer * 0.42f;
    raised (g, circle (hub), hub, 5.0f, juce::Colour (0xffe9e9e9));
}

float Platter::angleOf (const juce::MouseEvent& e) const
{
    const auto d = e.position - getLocalBounds().toFloat().getCentre();
    return std::atan2 (d.x, -d.y);
}

void Platter::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || proc.getTape() == nullptr) return;
    dragging = true;
    turns = 0;
    lastAngle = angleOf (e);
    proc.beginScratch (selectedHead);
}

void Platter::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    const float a = angleOf (e);
    float delta = a - lastAngle;
    if (delta > juce::MathConstants<float>::pi) delta -= twoPi;
    if (delta < -juce::MathConstants<float>::pi) delta += twoPi;
    lastAngle = a;
    turns += delta / twoPi;
    proc.moveScratch (turns);
}

void Platter::mouseUp (const juce::MouseEvent&)
{
    if (dragging) proc.endScratch();
    dragging = false;
}

//==============================================================================
HeadColumn::HeadColumn (MulinelloProcessor& p, int i)
    : index (i),
      pingPong (p.apvts, PID::head (PID::pingPong, i), "Ping-pong", icon::forward),
      mute (p.apvts, PID::head (PID::mute, i), "Mute", icon::speaker),
      delay (p.apvts, PID::head (PID::delayOn, i), "Delay", icon::delay),
      speed (p.apvts, PID::head (PID::speed, i), "Speed"),
      volume (p.apvts, PID::head (PID::volume, i), "Level"),
      pan (p.apvts, PID::head (PID::pan, i), "Pan"),
      pitch (p.apvts, PID::head (PID::pitch, i), "Pitch"),
      time (p.apvts, PID::head (PID::delayTime, i), "Time"),
      feedback (p.apvts, PID::head (PID::feedback, i), "Feedback")
{
    pingPong.iconOn = icon::pingPong;
    pingPong.sinkWhenOn = false;
    mute.iconOn = icon::muted;
    for (auto* c : std::initializer_list<juce::Component*> { &pingPong, &mute, &delay, &speed, &volume, &pan, &pitch, &time, &feedback, &sync, &syncLabel })
        addAndMakeVisible (c);
    const auto id = PID::head (PID::sync, i);
    sync.addItemList (choices::syncs, 1);
    sync.getProperties().set ("learn", id);
    sync.setTooltip ("Delay sync to host tempo");
    syncAttachment = std::make_unique<juce::ComboBoxParameterAttachment> (*p.apvts.getParameter (id), sync);
    syncLabel.setText ("Sync", juce::dontSendNotification);
    syncLabel.setColour (juce::Label::textColourId, colour::soft);
    syncLabel.setFont (font (13.0f));
    // con una figura musicale il tempo in millisecondi non conta
    sync.onChange = [this] { time.setEnabled (sync.getSelectedItemIndex() <= 0); };
    sync.onChange();
}

void HeadColumn::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    g.setColour (juce::Colour (0xffebebeb));
    g.fillRoundedRectangle (r, 10.0f);
    auto top = r.removeFromTop (30.0f);
    g.setColour (colour::heads[index]);
    g.setFont (font (17.0f, true));
    g.drawText (romans[index], top.toNearestInt(), juce::Justification::centred);
    g.fillRoundedRectangle (top.withSizeKeepingCentre (26.0f, 3.0f).withY (top.getBottom() - 3.0f), 1.5f);

    // riquadro del delay
    sunken (g, juce::Rectangle<float> (6.0f, (float) delay.getY() - 2.0f, (float) getWidth() - 12.0f, (float) sync.getBottom() - (float) delay.getY() + 8.0f), 10.0f);
}

void HeadColumn::resized()
{
    auto r = getLocalBounds().reduced (8, 0);
    r.removeFromTop (38);
    auto buttons = r.removeFromTop (38);
    pingPong.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2));
    mute.setBounds (buttons);
    r.removeFromTop (6);
    for (auto* s : { &speed, &volume, &pan, &pitch })
    {
        s->setBounds (r.removeFromTop (40));
        r.removeFromTop (4);
    }
    r.removeFromTop (10);
    delay.setBounds (r.removeFromTop (34).withSizeKeepingCentre (60, 34));
    time.setBounds (r.removeFromTop (40));
    feedback.setBounds (r.removeFromTop (40));
    r.removeFromTop (4);
    auto row = r.removeFromTop (24).reduced (2, 0);
    syncLabel.setBounds (row.removeFromLeft (42));
    sync.setBounds (row);
}

//==============================================================================
LoopPage::LoopPage (MulinelloProcessor& p)
    : proc (p), platter (p),
      level (p.apvts, PID::level, "Level", icon::speaker),
      reverb (p.apvts, PID::reverb, "Reverb", icon::reverb),
      shimmer (p.apvts, PID::shimmer, "Shimmer", icon::shimmer),
      glitch (p.apvts, PID::glitch, "Glitch", icon::glitch),
      filter (p.apvts, PID::filter, "Filter"),
      reverse (p.apvts, PID::reverse, "Reverse", icon::forward)
{
    reverse.iconOn = icon::reverse;
    reverse.sinkWhenOn = false;
    reverse.text = "Reverse";
    sceneA.text = "A";
    sceneB.text = "B";
    play.filled = record.filled = true;
    record.tint = colour::red;

    for (auto* c : std::initializer_list<juce::Component*> { &platter, &memory, &undo, &freeze, &sceneA, &sceneB, &play, &record, &importButton,
             &samples, &clear, &reset, &random, &drift, &morph, &length, &level, &reverb, &shimmer, &glitch, &filter, &reverse })
        addAndMakeVisible (c);
    for (int i = 0; i < mul::numHeads; ++i)
    {
        heads[(size_t) i] = std::make_unique<HeadColumn> (p, i);
        addAndMakeVisible (*heads[(size_t) i]);
    }

    drift.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    drift.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    drift.setPopupDisplayEnabled (true, false, this);      // dentro la finestra, anche nelle DAW
    drift.setTooltip ("Drift");
    drift.getProperties().set ("learn", PID::drift);
    driftAttachment = std::make_unique<juce::SliderParameterAttachment> (*p.apvts.getParameter (PID::drift), drift);
    morph.setSliderStyle (juce::Slider::LinearHorizontal);
    morph.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    morph.setTooltip ("Morph from scene A to scene B");
    morph.getProperties().set ("learn", PID::morph);
    morphAttachment = std::make_unique<juce::SliderParameterAttachment> (*p.apvts.getParameter (PID::morph), morph);
    length.addItemList (choices::lengths, 1);
    length.setTooltip ("Length of the next recording");
    length.getProperties().set ("learn", PID::length);
    lengthAttachment = std::make_unique<juce::ComboBoxParameterAttachment> (*p.apvts.getParameter (PID::length), length);

    memory.onClick = [this] { if (onSaveMemory != nullptr) onSaveMemory(); };
    undo.onClick = [this] { proc.undo(); };
    play.onClick = [this] { proc.togglePlay(); };
    record.onClick = [this] { proc.record(); };
    importButton.onClick = [this] { if (onImport != nullptr) onImport(); };
    samples.onClick = [this] { showSamples(); };
    clear.onClick = [this] { proc.clearLoop(); };
    reset.onClick = [this] { proc.resetSettings(); };
    random.onClick = [this] { proc.randomize(); };
    sceneA.onTap = [this] { proc.recallScene (0); };
    sceneB.onTap = [this] { proc.recallScene (1); };
    sceneA.onHold = [this] { proc.storeScene (0); };
    sceneB.onHold = [this] { proc.storeScene (1); };
    freeze.onStateChange = [this]
    {
        auto* param = proc.apvts.getParameter (PID::freeze);
        const bool wanted = freeze.isDown();
        if (wanted != freezeHeld)
        {
            freezeHeld = wanted;
            if (wanted) param->beginChangeGesture();
            param->setValueNotifyingHost (wanted ? 1.0f : 0.0f);
            if (! wanted) param->endChangeGesture();
        }
    };

    play.getProperties().set ("learn", "actPlay");
    record.getProperties().set ("learn", "actRecord");
    undo.getProperties().set ("learn", "actUndo");
    clear.getProperties().set ("learn", "actClear");
    random.getProperties().set ("learn", "actRandom");
    sceneA.getProperties().set ("learn", "actSceneA");
    sceneB.getProperties().set ("learn", "actSceneB");
    freeze.getProperties().set ("learn", PID::freeze);
}

void LoopPage::showSamples()
{
    juce::PopupMenu menu;
    for (int i = 0; i < MulinelloProcessor::numSamples; ++i) menu.addItem (i + 1, MulinelloProcessor::sampleNames[i]);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (samples),
                        [safe = juce::Component::SafePointer<LoopPage> (this)] (int result)
                        { if (safe != nullptr && result > 0) safe->proc.loadSample (result - 1); });
}

void LoopPage::refresh()
{
    const bool hasTape = proc.getTape() != nullptr;
    const bool recording = proc.isRecording() && ! proc.isRecordingTelaio();
    if (const auto* wanted = proc.isPlaying() ? icon::stop : icon::play; play.iconPath != wanted)
    {
        play.iconPath = wanted;
        play.repaint();
    }
    play.setEnabled (hasTape);
    record.setToggleState (recording, juce::dontSendNotification);
    clear.setEnabled (hasTape || recording);
    undo.setEnabled (proc.canUndo());
    memory.setEnabled (proc.hasMemory());
    sceneA.setToggleState (proc.sceneMatches (0), juce::dontSendNotification);
    sceneB.setToggleState (proc.sceneMatches (1), juce::dontSendNotification);
    freeze.setToggleState (proc.apvts.getParameter (PID::freeze)->getValue() > 0.5f, juce::dontSendNotification);
    length.setEnabled (! hasTape);
    platter.repaint();
    if (recording || barShown) repaint (transport.getSmallestIntegerContainer());
    barShown = recording;
}

void LoopPage::paint (juce::Graphics& g)
{
    raised (g, deck, 22.0f, 7.0f);
    raised (g, master, 18.0f, 6.0f);
    raised (g, playheads, 18.0f, 6.0f);
    sunken (g, transport, 14.0f);

    g.setColour (colour::soft);
    g.setFont (mono (13.0f));
    g.drawText ("MASTER", master.withTrimmedLeft (16).withHeight (34).toNearestInt(), juce::Justification::centredLeft);
    g.drawText ("PLAYHEADS", playheads.withTrimmedLeft (16).withHeight (38).toNearestInt(), juce::Justification::centredLeft);
    if (! morph.getBounds().isEmpty())
        for (int i = 0; i <= 20; ++i)
        {
            const float x = (float) morph.getX() + 6.0f + (float) (morph.getWidth() - 12) * (float) i / 20.0f;
            g.setColour (colour::faint);
            g.fillRect (x, (float) morph.getY() - 3.0f, 1.0f, i % 5 == 0 ? 7.0f : 4.0f);
        }

    if (proc.isRecording() && ! proc.isRecordingTelaio())
    {
        const auto bar = juce::Rectangle<float> (transport.getX() + 14, transport.getBottom() - 6, (transport.getWidth() - 28) * proc.recordProgress(), 3);
        g.setColour (colour::red);
        g.fillRoundedRectangle (bar, 1.5f);
    }
}

// disegnata su 1060 x 640 (l'editor scala tutto insieme)
void LoopPage::resized()
{
    deck = { 14, 8, 392, 618 };
    master = { 420, 8, 626, 112 };
    playheads = { 420, 134, 626, 492 };

    memory.setBounds (26, 20, 54, 54);
    undo.setBounds (340, 20, 54, 54);
    platter.setBounds (40, 40, 340, 340);
    freeze.setBounds (26, 372, 62, 62);
    length.setBounds (160, 392, 100, 26);
    drift.setBounds (330, 368, 66, 66);
    sceneA.setBounds (24, 442, 46, 46);
    morph.setBounds (74, 452, 272, 26);
    sceneB.setBounds (350, 442, 46, 46);

    transport = { 28, 498, 364, 66 };
    juce::Rectangle<int> row (34, 502, 352, 58);
    const int w = row.getWidth() / 5;
    for (auto* b : { &play, &record, &importButton, &samples }) b->setBounds (row.removeFromLeft (w).reduced (6, 3));
    clear.setBounds (row.reduced (6, 3));

    // master
    level.setBounds (432, 40, 150, 40);
    reverb.setBounds (592, 40, 150, 40);
    shimmer.setBounds (752, 40, 140, 40);
    glitch.setBounds (900, 40, 136, 40);
    filter.setBounds (432, 78, 390, 38);
    reverse.setBounds (836, 80, 100, 36);
    reset.setBounds (960, 78, 40, 40);

    random.setBounds (992, 140, 44, 32);
    for (int i = 0; i < mul::numHeads; ++i)
        heads[(size_t) i]->setBounds (428 + i * 153, 170, 151, 452);
}
} // namespace ui
