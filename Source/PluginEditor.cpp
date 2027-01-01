#include "PluginEditor.h"

#if defined (JucePlugin_Build_Standalone) && JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

using namespace ui;

MulinelloEditor::MulinelloEditor (MulinelloProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), loopPage (p), telaioPage (p)
{
    setLookAndFeel (&look);
    loopTab.text = "F:Loop";
    telaioTab.text = "Telaio";
    addAndMakeVisible (content);
    content.addAndMakeVisible (loopPage);
    content.addChildComponent (telaioPage);
    for (auto* b : { &loopTab, &telaioTab, &options }) content.addAndMakeVisible (b);
    content.addMouseListener (&content, true);        // tasto destro ovunque: MIDI Learn

    content.setBounds (0, 0, baseW, baseH);
    loopTab.setBounds (398, 8, 130, 34);
    telaioTab.setBounds (532, 8, 130, 34);
    options.setBounds (1004, 4, 42, 42);
    loopPage.setBounds (0, 46, baseW, baseH - 46);
    telaioPage.setBounds (0, 46, baseW, baseH - 46);

    loopTab.onClick = [this] { showPage (false); };
    telaioTab.onClick = [this] { showPage (true); };
    options.onClick = [this] { showOptions(); };
    loopPage.onImport = [this] { chooseFile (false); };
    loopPage.onSaveMemory = [this] { chooseSave (false); };
    telaioPage.onImport = [this] { chooseFile (true); };
    telaioPage.onSave = [this] { chooseSave (true); };

    loopTab.setToggleState (true, juce::dontSendNotification);
    proc.getStatus (statusVersion);
    setWantsKeyboardFocus (false);
    setResizable (true, true);
    setResizeLimits (baseW * 3 / 4, baseH * 3 / 4, baseW * 2, baseH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) baseW / (double) baseH);
    setSize (baseW, baseH);
    if (proc.isTelaioPage()) showPage (true);       // si riapre dov'era
    timerCallback();
    startTimerHz (30);

   #if defined (JucePlugin_Build_Standalone) && JucePlugin_Build_Standalone
    // l'applicazione autonoma di JUCE parte con l'ingresso silenziato: qui serve per registrare,
    // e il Thru è spento di serie, quindi non c'è rischio di fischi
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
            holder->getMuteInputValue().setValue (false);
   #endif
}

MulinelloEditor::~MulinelloEditor()
{
    proc.cancelLearn();
    proc.endScratch();
    content.removeMouseListener (&content);
    setLookAndFeel (nullptr);
}

void MulinelloEditor::showPage (bool telaio)
{
    if (telaio != proc.isTelaioPage()) proc.showPage (telaio);
    telaioShown = telaio;
    loopPage.setVisible (! telaio);
    telaioPage.setVisible (telaio);
    loopTab.setToggleState (! telaio, juce::dontSendNotification);
    telaioTab.setToggleState (telaio, juce::dontSendNotification);
    timerCallback();
}

void MulinelloEditor::timerCallback()
{
    int version = 0;
    const auto text = proc.getStatus (version);
    if (version != statusVersion) { statusVersion = version; status = text; statusTicks = 120; content.repaint (0, 0, baseW, 46); }
    else if (statusTicks > 0 && --statusTicks == 0) { status.clear(); content.repaint (0, 0, baseW, 46); }
    if (proc.getLearningTarget() >= 0) content.repaint (0, 0, baseW, 46);

    if (telaioShown) telaioPage.refresh();
    else loopPage.refresh();
}

void MulinelloEditor::Content::paint (juce::Graphics& g)
{
    g.fillAll (colour::page);
    sunken (g, { 392, 4, 276, 42 }, 12.0f);
    g.setColour (colour::ink);
    g.setFont (font (19.0f, true));
    g.drawText ("MULINELLO", 18, 6, 200, 22, juce::Justification::centredLeft);
    g.setColour (colour::soft);
    g.setFont (font (11.5f));
    g.drawText ("COLLATERAL EFFECTS", 18, 27, 200, 14, juce::Justification::centredLeft);

    const bool learning = editor.proc.getLearningTarget() >= 0;
    g.setColour (learning ? colour::red : colour::soft);
    g.setFont (font (13.0f));
    g.drawFittedText (learning ? "MIDI Learn: muovi un comando del controller (Esc annulla)" : editor.status,
                      680, 6, 314, 38, juce::Justification::centredRight, 2);
}

void MulinelloEditor::Content::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return;
    for (auto* c = e.eventComponent; c != nullptr && c != this; c = c->getParentComponent())
        if (const auto* id = c->getProperties().getVarPointer ("learn"))
        {
            editor.showLearnMenu (id->toString(), c);
            return;
        }
}

void MulinelloEditor::showLearnMenu (const juce::String& id, juce::Component* target)
{
    const int index = proc.getLearnTarget (id);
    if (index < 0) return;
    const int cc = proc.getCCFor (index);
    juce::PopupMenu menu;
    menu.addSectionHeader (cc >= 0 ? "CC " + juce::String (cc) : juce::String ("Nessun CC"));
    menu.addItem (1, "MIDI Learn");
    menu.addItem (2, "Togli il CC", cc >= 0);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                        [safe = juce::Component::SafePointer<MulinelloEditor> (this), index] (int result)
                        {
                            if (safe == nullptr) return;
                            if (result == 1) { safe->proc.startLearn (index); safe->setWantsKeyboardFocus (true); safe->grabKeyboardFocus(); }
                            if (result == 2) safe->proc.clearMapping (index);
                            safe->content.repaint (0, 0, baseW, 46);
                        });
}

bool MulinelloEditor::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey || proc.getLearningTarget() < 0) return false;
    proc.cancelLearn();
    setWantsKeyboardFocus (false);
    content.repaint (0, 0, baseW, 46);
    return true;
}

void MulinelloEditor::showOptions()
{
    auto* thru = proc.apvts.getParameter (PID::thru);
    auto* follow = proc.apvts.getParameter (PID::followHost);
    juce::PopupMenu menu, midi;
    menu.addItem (1, "Ingresso in uscita (Thru)", true, thru->getValue() > 0.5f);
    menu.addItem (2, "Segui Play e Stop della DAW", true, follow->getValue() > 0.5f);
    const auto devices = juce::MidiInput::getAvailableDevices();
    midi.addItem (100, "Dalla DAW", true, proc.getMidiDeviceIdentifier().isEmpty());
    for (int i = 0; i < devices.size(); ++i)
        midi.addItem (101 + i, devices[i].name, true, devices[i].identifier == proc.getMidiDeviceIdentifier());
    menu.addSubMenu ("Ingresso MIDI", midi);
    menu.addItem (3, "Ripristina i CC di fabbrica");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (options),
                        [safe = juce::Component::SafePointer<MulinelloEditor> (this), devices, thru, follow] (int result)
                        {
                            if (safe == nullptr || result == 0) return;
                            auto flip = [] (juce::RangedAudioParameter* q)
                            {
                                q->beginChangeGesture();
                                q->setValueNotifyingHost (q->getValue() > 0.5f ? 0.0f : 1.0f);
                                q->endChangeGesture();
                            };
                            if (result == 1) flip (thru);
                            if (result == 2) flip (follow);
                            if (result == 3) safe->proc.resetDefaultMappings();
                            if (result == 100) safe->proc.setMidiDevice ({});
                            if (result > 100) safe->proc.setMidiDevice (devices[result - 101].identifier);
                        });
}

void MulinelloEditor::chooseFile (bool forTelaio)
{
    chooser = std::make_unique<juce::FileChooser> ("Importa audio", juce::File(), "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg;*.m4a");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, forTelaio] (const juce::FileChooser& c)
                          {
                              const auto file = c.getResult();
                              if (file == juce::File()) return;
                              if (forTelaio) { if (proc.importTelaioFile (file)) telaioPage.setImported (file); }
                              else proc.importFile (file);
                          });
}

void MulinelloEditor::chooseSave (bool telaio)
{
    const auto name = telaio ? juce::String ("Telaio.wav") : "Mulinello " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S") + ".wav";
    chooser = std::make_unique<juce::FileChooser> ("Salva WAV",
        juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (name), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, telaio] (const juce::FileChooser& c)
                          {
                              const auto file = c.getResult();
                              if (file == juce::File()) return;
                              if (telaio) proc.saveTelaio (file.withFileExtension ("wav"));
                              else proc.saveMemory (file.withFileExtension ("wav"));
                          });
}

bool MulinelloEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;mp3;flac;ogg;m4a");
}

void MulinelloEditor::filesDropped (const juce::StringArray& files, int, int)
{
    const juce::File file (files[0]);
    if (telaioShown) { if (proc.importTelaioFile (file)) telaioPage.setImported (file); }
    else proc.importFile (file);
}

void MulinelloEditor::paint (juce::Graphics& g) { g.fillAll (colour::page); }

void MulinelloEditor::resized()
{
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) baseW));
}

// il mulinello: quattro scie che girano attorno al perno
juce::Image MulinelloEditor::createAppIcon (int size)
{
    juce::Image image (juce::Image::ARGB, size, size, true);
    juce::Graphics g (image);
    const float s = (float) size;
    const juce::Point<float> c (s * 0.5f, s * 0.5f);
    raised (g, { s * 0.06f, s * 0.06f, s * 0.88f, s * 0.88f }, s * 0.2f, s * 0.025f);
    auto circle = [&] (float r) { return juce::Rectangle<float> (r * 2, r * 2).withCentre (c); };
    raised (g, circle (s * 0.34f), s * 0.34f, s * 0.03f, juce::Colour (0xffd6d6d6));
    for (int i = 0; i < 4; ++i)
    {
        const float r = s * (0.29f - 0.043f * (float) i);
        const float a = juce::MathConstants<float>::halfPi * (float) i + 0.6f;
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, r, r, 0, a - 3.4f, a, true);
        g.setColour (colour::heads[i]);
        g.strokePath (arc, juce::PathStrokeType (s * 0.026f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillEllipse (juce::Rectangle<float> (s * 0.062f, s * 0.062f).withCentre (c.getPointOnCircumference (r, a)));
    }
    raised (g, circle (s * 0.085f), s * 0.085f, s * 0.018f);
    g.setColour (colour::red);
    g.fillEllipse (circle (s * 0.032f));
    return image;
}
