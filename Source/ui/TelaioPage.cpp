#include "TelaioPage.h"

namespace ui
{
namespace
{
    constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;

    std::vector<float> peaksOf (const std::vector<float>& data, int n)
    {
        std::vector<float> peaks ((size_t) n, 0.0f);
        if (data.empty()) return peaks;
        float high = 0.001f;
        for (size_t i = 0; i < data.size(); ++i)
        {
            auto& v = peaks[i * (size_t) n / data.size()];
            v = juce::jmax (v, std::abs (data[i]));
            high = juce::jmax (high, v);
        }
        for (auto& v : peaks) v = std::sqrt (v / high);
        return peaks;
    }

    void setParam (MulinelloProcessor& p, const juce::String& id, float value)
    {
        auto* q = p.apvts.getParameter (id);
        q->beginChangeGesture();
        q->setValueNotifyingHost (q->convertTo0to1 (value));
        q->endChangeGesture();
    }
}

//==============================================================================
void Dial::sync()
{
    const auto name = proc.telaio().getSourceName();
    const auto seed = proc.telaio().getSeed();
    if (name != bandsFor || seed != bandsSeed)
    {
        bandsFor = name;
        bandsSeed = seed;
        bands = proc.telaio().hasSource() ? peaksOf (proc.telaio().getSource(), 180) : std::vector<float>();
    }
    if (! proc.telaio().hasSource() && ! proc.isRecordingTelaio() && ! isMouseButtonDown()) value = 0;
    else if (proc.telaio().hasSource() && value == 0) value = 42;
}

// disegno dell'originale su un cerchio di raggio 200
void Dial::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float k = juce::jmin (area.getWidth(), area.getHeight()) / 400.0f;
    g.addTransform (juce::AffineTransform::scale (k).translated (area.getCentreX(), area.getCentreY()));

    auto circle = [] (float r) { return juce::Rectangle<float> (r * 2, r * 2); };
    auto disc = [&] (float r) { return circle (r).withCentre ({}); };
    const juce::Point<float> c;
    // angoli di JUCE: 0 in alto, in senso orario
    const float startA = -140.0f * pi / 180.0f, span = twoPi * 280.0f / 360.0f;
    auto radial = [&] (float a, float r1, float r2, juce::Colour col, float w)
    {
        g.setColour (col);
        g.drawLine ({ c.getPointOnCircumference (r1, a), c.getPointOnCircumference (r2, a) }, w);
    };

    raised (g, disc (164), 164, 8.0f, juce::Colour (0xffd8d8d8));
    g.setColour (colour::line);
    g.drawEllipse (disc (163), 1.4f);
    g.drawEllipse (disc (121), 1.0f);
    for (int i = 0; i <= 80; ++i)
    {
        const float a = startA + (float) i * span / 80.0f;
        const bool major = i % 10 == 0;
        radial (a, 171, major ? 191.0f : i % 5 ? 178.0f : 184.0f, major ? colour::ink : colour::line, major ? 2.4f : 1.15f);
    }

    const bool capturing = proc.isRecordingTelaio();
    const float phase = capturing ? proc.recordProgress() : proc.telaio().position();
    for (int i = 0; i < 180; ++i)
    {
        const float a = startA + span * (float) i / 179.0f;
        const float size = 1.0f + (bands.empty() ? 0.0f : bands[(size_t) i]) * 15.0f;
        const bool passed = (float) i / 180.0f < phase;
        radial (a, 141 - size, 141 + size, passed ? (capturing ? colour::red : colour::ink) : colour::line, 2.15f);
    }
    {
        juce::Path arc;
        arc.addCentredArc (0, 0, 170, 170, 0, startA, startA + span * value / 100.0f, true);
        g.setColour (colour::ink);
        g.strokePath (arc, juce::PathStrokeType (2.2f));
    }
    if (proc.telaio().isPlaying() || proc.telaio().isPreviewing() || capturing)
        radial (startA + span * phase, 121, 162, capturing ? colour::red : colour::ink, 3.0f);

    raised (g, disc (112), 112, 7.0f, juce::Colour (0xffebebeb));
    radial (startA + span * value / 100.0f, 82, 106, colour::ink, 5.0f);

    // l'intreccio al centro cambia con il seme
    const bool has = proc.telaio().hasSource();
    const uint32_t seedFull = proc.telaio().getSeed();
    const int seed = (int) (seedFull % 97u);
    const float base = (float) seed / 97.0f * twoPi;
    const float weights[] { 5, 6, 7, 8, 9, 11 };
    const float petals = weights[seed % 6];
    const bool textureMode = proc.apvts.getParameter (PID::tMode)->getValue() < 0.5f;
    const float R = 112.0f;
    if (has)
        for (int layer = 0; layer < 3; ++layer)
        {
            const float alpha[] { 0.85f, 0.65f, 0.44f };
            g.setColour (juce::Colour (0xff303030).withAlpha (alpha[layer]));
            for (int q = 0; q < 4; ++q)
            {
                juce::Path p;
                for (int j = 0; j <= 240; ++j)
                {
                    const float a = twoPi * (float) j / 240.0f;
                    const float t = a * petals + (float) layer * twoPi / 3.0f + phase * twoPi + base;
                    const float depth = 0.26f + 0.047f * std::sin (phase * twoPi + (float) q * 0.18f) + 0.017f * (float) q;
                    const float bend = textureMode ? std::cos (t) : std::asin (std::cos (t)) * 2.0f / pi;
                    const float d = 0.57f + depth * bend + 0.048f * std::cos (2 * a + base) - (float) q * 0.019f;
                    const float b = a + (textureMode ? 0.145f : 0.045f) * std::sin (t) + 0.017f * (float) q;
                    const juce::Point<float> pt (d * std::cos (b) * R * 0.86f, d * std::sin (b) * R * 0.86f);
                    if (j == 0) p.startNewSubPath (pt); else p.lineTo (pt);
                }
                p.closeSubPath();
                g.strokePath (p, juce::PathStrokeType (1.3f));
            }
        }
    g.setColour (has ? colour::ink : colour::faint);
    g.drawEllipse (disc (7.6f), 1.5f);
    g.fillEllipse (disc (2.7f));

    g.setColour (colour::ink);
    g.setFont (mono (17.0f));
    const auto text = capturing ? juce::String (phase * 2.0f, 2) + " s" : has ? juce::String ("2.00 s") : juce::String ("RESET");
    g.drawText (text, juce::Rectangle<float> (-60, 124, 120, 24).toNearestInt(), juce::Justification::centred);
}

void Dial::turn (float n)
{
    n = juce::jlimit (0.0f, 100.0f, n);
    if (n == value || proc.isRecordingTelaio()) return;
    if (n == 0)
    {
        value = 0;
        proc.telaio().clear();
        return;
    }
    value = n;
    if (! proc.telaio().hasSource()) { proc.captureTelaio(); return; }
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastRoll >= 110) { lastRoll = now; proc.telaio().reroll(); }
}

void Dial::mouseDown (const juce::MouseEvent& e)
{
    const auto d = e.position - getLocalBounds().toFloat().getCentre();
    circular = d.getDistanceFromOrigin() >= (float) getWidth() * 0.25f;
    lastAngle = std::atan2 (d.x, -d.y) * 180.0f / pi;
    last = e.position;
    moved = false;
}

void Dial::mouseDrag (const juce::MouseEvent& e)
{
    const auto d = e.position - getLocalBounds().toFloat().getCentre();
    const float angle = std::atan2 (d.x, -d.y) * 180.0f / pi;
    const float delta = circular ? (std::fmod (angle - lastAngle + 540.0f, 360.0f) - 180.0f) / 2.8f
                                 : (last.y - e.position.y + e.position.x - last.x) / 2.2f;
    if (std::abs (delta) < 0.45f) return;
    last = e.position;
    lastAngle = angle;
    moved = true;
    turn (value + delta);
    repaint();
}

void Dial::mouseUp (const juce::MouseEvent& e)
{
    if (! moved)
    {
        if (proc.telaio().hasSource()) proc.telaio().reroll();
        else if (! proc.isRecordingTelaio()) { value = 42; proc.captureTelaio(); }
    }
    juce::ignoreUnused (e);
    repaint();
}

//==============================================================================
TelaioPage::TelaioPage (MulinelloProcessor& p)
    : proc (p), dial (p),
      drift (p.apvts, PID::tDrift, "Drift", icon::drift, true),
      space (p.apvts, PID::tSpace, "Space", icon::reverb, true),
      level (p.apvts, PID::tLevel, "Level", icon::speaker, true),
      tempo (p.apvts, PID::tBpm, "Tempo", icon::glitch, true)
{
    texture.text = "Texture";
    rhythm.text = "Rhythm";
    send.text = "Send to F:Loop";
    play.filled = record.filled = true;
    record.tint = colour::red;
    for (auto* s : { &drift, &space, &level, &tempo }) { s->labelWidth = 92; s->valueWidth = 66; }

    for (auto* c : std::initializer_list<juce::Component*> { &dial, &dice, &erase, &texture, &rhythm, &play, &record, &importButton, &samples,
             &save, &listen, &defaults, &send, &drift, &space, &level, &tempo })
        addAndMakeVisible (c);
    addChildComponent (start);
    start.setSliderStyle (juce::Slider::LinearHorizontal);
    start.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
    start.setColour (juce::Slider::textBoxTextColourId, colour::ink);
    start.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    start.setTextValueSuffix (" s");
    start.setTooltip ("Which 2 seconds of the file to use");
    start.onDragEnd = [this] { if (imported.existsAsFile()) proc.importTelaioFile (imported, start.getValue()); };

    dice.onClick = [this] { proc.telaio().reroll(); };
    erase.onClick = [this] { proc.telaio().clear(); start.setVisible (false); };
    texture.onClick = [this] { setParam (proc, PID::tMode, 0); };
    rhythm.onClick = [this] { setParam (proc, PID::tMode, 1); };
    play.onClick = [this] { if (proc.telaio().isPlaying()) proc.telaio().stop(); else proc.telaio().start(); };
    record.onClick = [this] { start.setVisible (false); proc.captureTelaio(); };
    importButton.onClick = [this] { if (onImport != nullptr) onImport(); };
    samples.onClick = [this] { showSources(); };
    save.onClick = [this] { if (onSave != nullptr) onSave(); };
    listen.onClick = [this] { proc.telaio().preview (! proc.telaio().isPreviewing()); };
    defaults.onClick = [this]
    {
        setParam (proc, PID::tDrift, 54);
        setParam (proc, PID::tSpace, 36);
        setParam (proc, PID::tLevel, 75);
        setParam (proc, PID::tBpm, 96);
    };
    send.onClick = [this] { proc.sendTelaioToLoop(); };
    dice.getProperties().set ("learn", "actReweave");
}

void TelaioPage::setImported (const juce::File& file)
{
    imported = file;
    const double duration = proc.audioDuration (file);
    start.setVisible (duration > 2.001);
    if (duration > 2.001)
    {
        start.setRange (0, duration - 2.0, 0.001);
        start.setValue (0, juce::dontSendNotification);
    }
}

void TelaioPage::showSources()
{
    juce::PopupMenu menu;
    if (proc.getTape() != nullptr) menu.addItem (100, "Current F:Loop");
    menu.addSectionHeader ("Sounds");
    for (int i = 0; i < MulinelloProcessor::demoNames.size(); ++i) menu.addItem (200 + i, MulinelloProcessor::demoNames[i]);
    menu.addSectionHeader ("Samples");
    for (int i = 0; i < MulinelloProcessor::numSamples; ++i) menu.addItem (300 + i, MulinelloProcessor::sampleNames[i]);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (samples),
                        [safe = juce::Component::SafePointer<TelaioPage> (this)] (int result)
                        {
                            if (safe == nullptr || result == 0) return;
                            safe->start.setVisible (false);
                            if (result == 100) safe->proc.useLoopForTelaio();
                            else if (result >= 300) safe->proc.loadTelaioSample (result - 300);
                            else safe->proc.loadTelaioDemo (result - 200);
                        });
}

void TelaioPage::refresh()
{
    const bool has = proc.telaio().hasSource();
    const bool rhythmic = proc.apvts.getParameter (PID::tMode)->getValue() > 0.5f;
    dial.sync();
    texture.setToggleState (! rhythmic, juce::dontSendNotification);
    rhythm.setToggleState (rhythmic, juce::dontSendNotification);
    tempo.setVisible (rhythmic);
    if (const auto* wanted = proc.telaio().isPlaying() ? icon::stop : icon::play; play.iconPath != wanted)
    {
        play.iconPath = wanted;
        play.repaint();
    }
    play.setEnabled (has);
    for (auto* b : { &dice, &erase, &listen }) b->setEnabled (has);
    save.setEnabled (proc.telaio().hasLoop());
    send.setEnabled (proc.telaio().hasLoop());
    listen.setToggleState (proc.telaio().isPreviewing(), juce::dontSendNotification);
    record.setToggleState (proc.isRecordingTelaio(), juce::dontSendNotification);
    // la manopola si muove a 15 fotogrammi al secondo, e da ferma non si ridisegna
    const bool moving = proc.telaio().isPlaying() || proc.telaio().isPreviewing() || proc.isRecordingTelaio();
    if (moving && (++ticks & 1) == 0) dial.repaint();

    const auto now = proc.telaio().getSourceName() + "|" + juce::String ((juce::int64) proc.telaio().getSeed())
                     + (proc.telaio().isPlaying() ? "p" : "") + (rhythmic ? "r" : "") + (proc.isRecordingTelaio() ? "c" : "")
                     + (has ? "s" : "") + (proc.telaio().isPreviewing() ? "v" : "");
    if (now != shown) { shown = now; repaint(); dial.repaint(); }
    else if (proc.telaio().isPreviewing()) repaint (wave.getSmallestIntegerContainer());
}

void TelaioPage::paint (juce::Graphics& g)
{
    raised (g, deck, 22.0f, 7.0f);
    raised (g, sourcePanel, 18.0f, 6.0f);
    raised (g, sound, 18.0f, 6.0f);
    sunken (g, modes, 14.0f);
    sunken (g, transport, 14.0f);
    sunken (g, wave, 12.0f);

    g.setColour (colour::soft);
    g.setFont (mono (14.0f));
    g.drawText ("SOURCE", sourcePanel.withTrimmedLeft (22).withHeight (44).toNearestInt(), juce::Justification::centredLeft);
    g.drawText ("SOUND", sound.withTrimmedLeft (22).withHeight (46).toNearestInt(), juce::Justification::centredLeft);
    g.setColour (colour::ink);
    g.setFont (font (17.0f, true));
    const auto name = proc.telaio().getSourceName();
    g.drawText (name.isEmpty() ? "Turn the dial to record" : name,
                sourcePanel.withTrimmedRight (22).withTrimmedLeft (140).withHeight (44).toNearestInt(), juce::Justification::centredRight);

    // forma d'onda della sorgente
    const auto data = proc.telaio().getSource();
    auto area = wave.reduced (16, 12).withTrimmedRight (60);
    const auto peaks = peaksOf (data, 160);
    const float progress = proc.telaio().isPreviewing() ? proc.telaio().position() : 0.0f;
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const float x = area.getX() + ((float) i + 0.5f) * area.getWidth() / (float) peaks.size();
        const float h = juce::jmax (1.0f, peaks[i] * area.getHeight() * 0.5f);
        g.setColour ((float) i / (float) peaks.size() < progress ? colour::red : colour::soft);
        g.fillRect (x - 1.2f, area.getCentreY() - h, 2.4f, h * 2);
    }
    g.setColour (colour::soft);
    g.setFont (mono (12.0f));
    for (int i = 0; i <= 4; ++i)
        g.drawText (juce::String (i * 0.5f, 1) + (i == 4 ? " s" : ""),
                    juce::Rectangle<float> (area.getX() + area.getWidth() * (float) i / 4.0f - 24, wave.getBottom() + 4, 48, 14).toNearestInt(),
                    juce::Justification::centred);

    // spia: il colore cambia a ogni intreccio
    const juce::Colour lamps[] { colour::green, juce::Colour (0xffebb042), juce::Colour (0xffdc6549) };
    const auto led = juce::Rectangle<float> (364, 420, 14, 14);
    g.setColour (colour::faint);
    g.fillEllipse (led.expanded (3));
    g.setColour (proc.isRecordingTelaio() ? juce::Colour (0xffef4529) : proc.telaio().hasSource()
                     ? lamps[proc.telaio().getSeed() % 3].withAlpha (proc.telaio().isPlaying() ? 1.0f : 0.45f) : colour::faint);
    g.fillEllipse (led);

    g.setColour (colour::soft);
    g.setFont (font (14.0f));
    int version = 0;
    const auto status = proc.getStatus (version);
    g.drawText (proc.telaio().isPlaying() ? (proc.apvts.getParameter (PID::tMode)->getValue() < 0.5f ? "Texture - free" : "Rhythm - 4 bars")
                                          : "Drag the dial to reweave",
                sound.withTrimmedLeft (22).withTrimmedTop (sound.getHeight() - 54).withHeight (36).toNearestInt(), juce::Justification::centredLeft);
}

void TelaioPage::resized()
{
    deck = { 14, 8, 392, 618 };
    sourcePanel = { 420, 8, 626, 246 };
    sound = { 420, 270, 626, 356 };

    dice.setBounds (24, 18, 50, 50);
    erase.setBounds (346, 18, 50, 50);
    dial.setBounds (32, 46, 356, 356);
    modes = { 28, 444, 364, 54 };
    texture.setBounds (32, 448, 178, 46);
    rhythm.setBounds (210, 448, 178, 46);
    transport = { 28, 510, 364, 66 };
    juce::Rectangle<int> row (34, 514, 352, 58);
    const int w = row.getWidth() / 5;
    for (auto* b : { &play, &record, &importButton, &samples }) b->setBounds (row.removeFromLeft (w).reduced (6, 3));
    save.setBounds (row.reduced (6, 3));

    wave = { 440, 56, 586, 122 };
    listen.setBounds (962, 92, 50, 50);
    start.setBounds (440, 208, 586, 30);

    defaults.setBounds (992, 276, 42, 42);
    drift.setBounds (438, 328, 590, 40);
    space.setBounds (438, 380, 590, 40);
    level.setBounds (438, 432, 590, 40);
    tempo.setBounds (438, 484, 590, 40);
    send.setBounds (836, 566, 190, 48);
}
} // namespace ui
