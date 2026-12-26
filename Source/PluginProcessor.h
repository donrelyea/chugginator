#pragma once

#include "Parameters.h"
#include "Presets.h"
#include "dsp/AmpChain.h"
#include "dsp/GuitarEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

class ChugginatorProcessor : public juce::AudioProcessor
{
public:
    ChugginatorProcessor();
    ~ChugginatorProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Chugginator"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.5; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState& getKeyboardState() noexcept { return keyboardState; }

    void startAudition();
    void stopAudition();
    bool isAuditioning() const noexcept { return auditioning.load(); }

    void noteOnFromUi (int midi, int velocity);
    void noteOffFromUi (int midi);

    float getInputPeak() const noexcept { return inputPeak.load(); }
    float getOutputPeak() const noexcept { return outputPeak.load(); }

    bool saveUserPresetFile (const juce::File& file);
    bool loadUserPresetFile (const juce::File& file);

private:
    void pullParams();
    void handleMidi (const juce::MidiMessage& msg);
    void renderAudition (int numSamples, juce::MidiBuffer& generated);

    chug::GuitarEngine guitar;
    chug::AmpChain amp;
    juce::AudioBuffer<float> mono;
    double sampleRate = 48000.0;
    int currentProgram = 1;

    juce::MidiKeyboardState keyboardState;
    juce::MidiBuffer uiMidi;

    std::atomic<bool> auditioning { false };
    std::atomic<int> auditionSample { 0 };
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<float> modWheel { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChugginatorProcessor)
};
