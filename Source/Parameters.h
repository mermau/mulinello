#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/Common.h"

// Identificatori dei parametri. Quelli delle testine sono "h1speed" ... "h4fb".
namespace PID
{
    inline const juce::String level { "level" }, reverb { "reverb" }, shimmer { "shimmer" }, glitch { "glitch" },
        filter { "filter" }, drift { "drift" }, morph { "morph" }, reverse { "reverse" }, freeze { "freeze" },
        thru { "thru" }, followHost { "followHost" }, length { "length" },
        tMode { "tMode" }, tDrift { "tDrift" }, tSpace { "tSpace" }, tLevel { "tLevel" }, tBpm { "tBpm" };

    inline const char* const speed = "speed", * const volume = "volume", * const pan = "pan", * const pitch = "pitch",
        * const pingPong = "pingpong", * const mute = "mute", * const delayOn = "delay", * const delayTime = "time",
        * const feedback = "fb", * const sync = "sync";

    inline juce::String head (const char* what, int index) { return "h" + juce::String (index + 1) + what; }
}

namespace choices
{
    inline const juce::StringArray lengths { "3 s", "6 s", "9 s", "15 s", "30 s", "60 s", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" };
    inline constexpr double lengthSeconds[] { 3, 6, 9, 15, 30, 60 };
    inline constexpr int lengthBars[] { 1, 2, 4, 8, 16 };
    inline constexpr int firstBarChoice = 6;

    // figure musicali del delay, in quarti (la prima è il tempo libero in millisecondi)
    inline const juce::StringArray syncs { "Free", "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2" };
    inline constexpr double syncBeats[] { 0, 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0 };
}

// comandi a pulsante, assegnabili con MIDI Learn come i parametri
namespace actions
{
    inline const juce::StringArray ids { "actPlay", "actRecord", "actUndo", "actClear", "actRandom", "actSceneA", "actSceneB", "actReweave" };
    enum { play = 0, record, undo, clear, random, sceneA, sceneB, reweave, count };
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout (bool standalone)
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const auto defaults = mul::defaultParams();

    auto percent = [] (float scale)
    {
        return AudioParameterFloatAttributes()
            .withStringFromValueFunction ([scale] (float v, int) { return String (roundToInt (v * scale)) + " %"; })
            .withValueFromStringFunction ([scale] (const String& s) { return s.getFloatValue() / scale; });
    };
    auto addFloat = [&] (const String& id, const String& name, NormalisableRange<float> range, float def, AudioParameterFloatAttributes a = {})
    { layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def, a)); };
    auto addBool = [&] (const String& id, const String& name, bool def)
    { layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto addChoice = [&] (const String& id, const String& name, const StringArray& c, int def)
    { layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, c, def)); };

    addFloat (PID::level,   "Level",   { 0, 1, 0.01f }, 0.75f, percent (100));
    addFloat (PID::reverb,  "Reverb",  { 0, 1, 0.01f }, 0.0f, percent (100));
    addFloat (PID::shimmer, "Shimmer", { 0, 1, 0.01f }, 0.0f, percent (100));
    addFloat (PID::glitch,  "Glitch",  { 0, 1, 0.01f }, 0.0f, percent (100));
    addFloat (PID::filter,  "Filter",  { -100, 100, 1 }, 0.0f, AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { const int n = roundToInt (v); return n == 0 ? String ("Off") : (n < 0 ? "LP " : "HP ") + String (std::abs (n)); }));
    addFloat (PID::drift,   "Drift",   { 0, 100, 1 }, 0.0f, percent (1));
    addFloat (PID::morph,   "Morph A-B", { 0, 100, 1 }, 0.0f, percent (1));
    addBool (PID::reverse, "Reverse", false);
    addBool (PID::freeze, "Freeze", false);
    addBool (PID::thru, "Input Thru", ! standalone);
    addBool (PID::followHost, "Follow Host Transport", false);
    addChoice (PID::length, "Loop Length", choices::lengths, 0);

    for (int i = 0; i < mul::numHeads; ++i)
    {
        const auto& d = defaults.heads[(size_t) i];
        const auto n = "Head " + String (i + 1) + " ";
        addFloat (PID::head (PID::speed, i), n + "Speed", { 0.125f, 3.0f, 0.005f }, d.speed, AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return String (v, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + "x"; }));
        addFloat (PID::head (PID::volume, i), n + "Level", { 0, 1, 0.01f }, d.volume, percent (100));
        addFloat (PID::head (PID::pan, i), n + "Pan", { -1, 1, 0.01f }, 0.0f, AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { const int c = roundToInt (v * 100); return c == 0 ? String ("C") : (c < 0 ? "L" : "R") + String (std::abs (c)); }));
        addFloat (PID::head (PID::pitch, i), n + "Pitch", { -12, 12, 1 }, 0.0f, AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { const int s = roundToInt (v); return (s > 0 ? "+" : "") + String (s) + " st"; }));
        addBool (PID::head (PID::pingPong, i), n + "Ping-Pong", d.pingPong);
        addBool (PID::head (PID::mute, i), n + "Mute", false);
        addBool (PID::head (PID::delayOn, i), n + "Delay", false);
        addFloat (PID::head (PID::delayTime, i), n + "Delay Time", { 20, 1500, 5 }, 375, AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " ms"; }));
        addFloat (PID::head (PID::feedback, i), n + "Feedback", { 0, 0.85f, 0.01f }, 0.35f, percent (100));
        addChoice (PID::head (PID::sync, i), n + "Delay Sync", choices::syncs, 0);
    }

    addChoice (PID::tMode, "Loom Mode", { "Texture", "Rhythm" }, 0);
    addFloat (PID::tDrift, "Loom Drift", { 0, 100, 1 }, 54, percent (1));
    addFloat (PID::tSpace, "Loom Space", { 0, 100, 1 }, 36, percent (1));
    addFloat (PID::tLevel, "Loom Level", { 0, 100, 1 }, 75, percent (1));
    addFloat (PID::tBpm,   "Loom Tempo", { 60, 180, 1 }, 96, AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " BPM"; }));
    return layout;
}
