#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace chug
{

namespace Param
{
inline constexpr const char* tuning = "tuning";
inline constexpr const char* pickup = "pickup";
inline constexpr const char* guitarModel = "guitarModel";
inline constexpr const char* velMode = "velMode";
inline constexpr const char* palmMute = "palmMute";
inline constexpr const char* pickPos = "pickPos";
inline constexpr const char* pickHard = "pickHard";
inline constexpr const char* tightness = "tightness";
inline constexpr const char* humanize = "humanize";
inline constexpr const char* pickGrit = "pickGrit";
inline constexpr const char* autoChord = "autoChord";
inline constexpr const char* inputTrim = "inputTrim";
inline constexpr const char* boost = "boost";
inline constexpr const char* ampGain = "ampGain";
inline constexpr const char* ampMaster = "ampMaster";
inline constexpr const char* bass = "bass";
inline constexpr const char* mid = "mid";
inline constexpr const char* treble = "treble";
inline constexpr const char* cab = "cab";
inline constexpr const char* diMode = "diMode";
inline constexpr const char* doubleTrack = "doubleTrack";
inline constexpr const char* limiter = "limiter";
inline constexpr const char* outputTrim = "outputTrim";
inline constexpr const char* eqPrefix = "eq";
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
juce::String eqParamId (int index);

} // namespace chug
