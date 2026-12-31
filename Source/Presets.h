#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace chug
{

struct FactoryPreset
{
    const char* name;
    const char* category;
};

const std::vector<FactoryPreset>& factoryPresets();
void applyFactoryPreset (juce::AudioProcessorValueTreeState& state, int index);

juce::File userPresetDirectory();
void setUserPresetDirectoryOverride (const juce::File& dir);
juce::Array<juce::File> scanUserPresets();
bool saveUserPreset (juce::AudioProcessorValueTreeState& state, const juce::File& file);
bool loadUserPreset (juce::AudioProcessorValueTreeState& state, const juce::File& file);

} // namespace chug
