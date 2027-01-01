// Genera resources/icon.png e gli screenshot dell'interfaccia (uso: mul_snapshot <cartella>)
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    dir.createDirectory();
    auto save = [&] (const juce::Image& img, const char* name)
    {
        juce::File f = dir.getChildFile (name);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::printf ("%s\n", f.getFullPathName().toRawUTF8());
    };
    save (MulinelloEditor::createAppIcon (1024), "icon.png");

    MulinelloProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000, 512);
    proc.prepareToPlay (48000, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer none;
    auto run = [&] (int blocks)
    {
        for (int b = 0; b < blocks; ++b) { buf.clear(); proc.processBlock (buf, none); proc.service(); }
    };
    // un loop che suona, per avere piatto e testine in movimento
    proc.loadSample (0);
    proc.play();
    run (300);

    std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditor());
    auto* ed = static_cast<MulinelloEditor*> (base.get());
    ed->setSize (MulinelloEditor::baseW, MulinelloEditor::baseH);
    ed->showPage (false);
    save (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), "screenshot.png");

    ed->showPage (true);
    proc.telaio().start();
    for (int i = 0; i < 200 && ! proc.telaio().hasLoop(); ++i) { juce::Thread::sleep (10); run (1); }
    run (200);
    ed->showPage (true);
    save (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), "screenshot_telaio.png");
    proc.apvts.getParameter (PID::tMode)->setValueNotifyingHost (1.0f);
    for (int i = 0; i < 40; ++i) { juce::Thread::sleep (10); run (2); }
    ed->showPage (true);
    save (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), "screenshot_rhythm.png");
    return 0;
}
