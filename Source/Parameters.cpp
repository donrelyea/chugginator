#include "Parameters.h"
#include "dsp/GuitarEngine.h"

namespace chug
{

juce::String eqParamId (int index)
{
    return juce::String (Param::eqPrefix) + juce::String (index);
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    juce::StringArray tunings;
    for (int i = 0; i < static_cast<int> (TuningId::Count); ++i)
        tunings.add (GuitarEngine::tuningName (static_cast<TuningId> (i)));

    p.push_back (std::make_unique<juce::AudioParameterChoice> (Param::tuning, "Tuning", tunings, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        Param::pickup, "Pickup", juce::StringArray { "Tight Active Bridge", "High-Output Passive Bridge" }, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        Param::guitarModel, "Guitar", juce::StringArray { "Thick Humbucker", "Bright Humbucker" }, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        Param::velMode, "Velocity Mode", juce::StringArray { "Normal", "Riffinator" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::palmMute, "Palm Mute", 0.0f, 1.0f, 0.18f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::pickPos, "Pick Position", 0.0f, 1.0f, 0.28f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::pickHard, "Pick Hardness", 0.0f, 1.0f, 0.74f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::tightness, "Tightness", 0.0f, 1.0f, 0.62f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::humanize, "Humanize", 0.0f, 1.0f, 0.22f));
    p.push_back (std::make_unique<juce::AudioParameterBool> (Param::pickGrit, "Pick Grit", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> (Param::autoChord, "Auto Power Chord", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        Param::inputTrim, "Input Trim", juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::boost, "Tight Boost", 0.0f, 1.0f, 0.42f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::ampGain, "Amp Gain", 0.0f, 1.0f, 0.68f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::ampMaster, "Amp Master", 0.0f, 1.0f, 0.52f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::bass, "Bass", 0.0f, 1.0f, 0.46f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::mid, "Mid", 0.0f, 1.0f, 0.40f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::treble, "Treble", 0.0f, 1.0f, 0.58f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::cab, "Cabinet", 0.0f, 1.0f, 1.0f));
    p.push_back (std::make_unique<juce::AudioParameterBool> (Param::diMode, "Dry DI", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (Param::doubleTrack, "Double Track", 0.0f, 1.0f, 0.0f));
    const char* eqNames[7] = { "EQ 80", "EQ 160", "EQ 320", "EQ 640", "EQ 1.6k", "EQ 3.2k", "EQ 6.4k" };
    for (int i = 0; i < 7; ++i)
        p.push_back (std::make_unique<juce::AudioParameterFloat> (
            eqParamId (i), eqNames[i], juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterBool> (Param::limiter, "Limiter", true));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        Param::outputTrim, "Output Trim", juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));
    return { p.begin(), p.end() };
}

} // namespace chug
