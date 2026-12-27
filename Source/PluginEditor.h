#pragma once

#include "PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>

class ChugginatorLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ChugginatorLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool, int, int, int, int, juce::ComboBox&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
};

class MeterBar : public juce::Component, private juce::Timer
{
public:
    explicit MeterBar (std::function<float()> source);
    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;
    std::function<float()> source;
    float shown = 0.0f;
};

class ChugginatorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ChugginatorEditor (ChugginatorProcessor&);
    ~ChugginatorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void addKnob (juce::Slider& slider, juce::Label& label, const juce::String& text, const juce::String& paramId);
    void refreshPresetBox();

    ChugginatorProcessor& proc;
    ChugginatorLookAndFeel lnf;

    juce::Label title, subtitle, presetLabel;
    juce::ComboBox presetBox, tuningBox, pickupBox, modelBox, velBox;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" }, saveButton { "Save" }, loadButton { "Load" };
    juce::TextButton auditionButton { "Audition Riff" };
    juce::ToggleButton chordButton { "Auto Power Chord" };
    juce::ToggleButton gritButton { "Pick Grit" };
    juce::ToggleButton diButton { "Dry DI" };
    juce::ToggleButton limiterButton { "Limiter" };

    juce::Slider palm, pickPos, pickHard, tightness, humanize;
    juce::Slider inputTrim, boost, ampGain, ampMaster, bass, mid, treble, cab, dbl, outputTrim;
    juce::Slider eq[7];
    juce::Label palmL, pickPosL, pickHardL, tightL, humanL;
    juce::Label inTrimL, boostL, gainL, masterL, bassL, midL, trebleL, cabL, dblL, outL;
    juce::Label eqL[7];
    juce::Label tuningL, pickupL, modelL, velL, chainL, eqTitle, keysL;

    MeterBar inputMeter, outputMeter;
    juce::MidiKeyboardComponent keyboard;

    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::vector<std::unique_ptr<Attachment>> sliderAttachments;
    std::unique_ptr<BoxAttachment> tuningAttach, pickupAttach, modelAttach, velAttach;
    std::unique_ptr<ButtonAttachment> chordAttach, gritAttach, diAttach, limAttach;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChugginatorEditor)
};
