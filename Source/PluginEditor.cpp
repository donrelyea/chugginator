#include "PluginEditor.h"
#include "Parameters.h"

namespace
{
const juce::Colour kBg { 0xff161412 };
const juce::Colour kPanel { 0xff221e1b };
const juce::Colour kLine { 0xff3a332c };
const juce::Colour kText { 0xfff3ece4 };
const juce::Colour kDim { 0xffb7aa9c };
const juce::Colour kAccent { 0xffd2642a };
const juce::Colour kAccentHot { 0xfff0a15a };
}

ChugginatorLookAndFeel::ChugginatorLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, kText);
    setColour (juce::ComboBox::textColourId, kText);
    setColour (juce::ComboBox::backgroundColourId, kPanel);
    setColour (juce::ComboBox::outlineColourId, kLine);
    setColour (juce::PopupMenu::backgroundColourId, kPanel);
    setColour (juce::PopupMenu::textColourId, kText);
    setColour (juce::TextButton::textColourOffId, kText);
    setColour (juce::ToggleButton::textColourId, kText);
    setColour (juce::ToggleButton::tickColourId, kAccentHot);
}

void ChugginatorLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                               float sliderPos, float startAngle, float endAngle, juce::Slider&)
{
    const auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                                static_cast<float> (width), static_cast<float> (height)).reduced (6.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + sliderPos * (endAngle - startAngle);

    g.setColour (juce::Colour (0xff2c2723));
    g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    g.setColour (kLine);
    g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.4f);

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius - 3.0f, radius - 3.0f, 0.0f, startAngle, angle, true);
    g.setColour (kAccent);
    g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float kx = centre.x + std::sin (angle) * (radius - 10.0f);
    const float ky = centre.y - std::cos (angle) * (radius - 10.0f);
    g.setColour (kAccentHot);
    g.drawLine (centre.x, centre.y, kx, ky, 2.0f);
}

void ChugginatorLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                           int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, static_cast<float> (width), static_cast<float> (height));
    g.setColour (kPanel);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (box.hasKeyboardFocus (true) ? kAccent : kLine);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.2f);
    juce::Path arrow;
    const float cx = static_cast<float> (width) - 14.0f;
    const float cy = static_cast<float> (height) * 0.5f;
    arrow.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.setColour (kDim);
    g.fillPath (arrow);
}

void ChugginatorLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                                   bool highlighted, bool down)
{
    auto r = button.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? kAccent : (highlighted ? juce::Colour (0xff3a2c24) : kPanel));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (kLine);
    g.drawRoundedRectangle (r, 4.0f, 1.1f);
}

juce::Font ChugginatorLookAndFeel::getLabelFont (juce::Label&)
{
    return juce::Font (juce::FontOptions (13.0f));
}

juce::Font ChugginatorLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return juce::Font (juce::FontOptions (14.0f));
}

juce::Font ChugginatorLookAndFeel::getTextButtonFont (juce::TextButton&, int)
{
    return juce::Font (juce::FontOptions (13.0f, juce::Font::bold));
}

MeterBar::MeterBar (std::function<float()> s) : source (std::move (s))
{
    startTimerHz (24);
}

void MeterBar::timerCallback()
{
    const float peak = source ? source() : 0.0f;
    shown = std::max (peak, shown * 0.82f);
    repaint();
}

void MeterBar::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff100e0c));
    g.fillRoundedRectangle (r, 3.0f);
    const float db = juce::Decibels::gainToDecibels (shown, -60.0f);
    const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
    auto fill = r.reduced (2.0f);
    fill = fill.removeFromBottom (fill.getHeight() * norm);
    g.setColour (shown > 0.89f ? juce::Colour (0xffd24a3a) : kAccent);
    g.fillRoundedRectangle (fill, 2.0f);
}

ChugginatorEditor::ChugginatorEditor (ChugginatorProcessor& p)
    : AudioProcessorEditor (p),
      proc (p),
      inputMeter ([&p] { return p.getInputPeak(); }),
      outputMeter ([&p] { return p.getOutputPeak(); }),
      keyboard (p.getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&lnf);
    setSize (1320, 900);
    setResizable (false, false);

    auto styleLabel = [this] (juce::Label& lab, const juce::String& text, float size, juce::Colour colour, juce::Justification just)
    {
        lab.setText (text, juce::dontSendNotification);
        lab.setFont (juce::Font (juce::FontOptions (size, juce::Font::bold)));
        lab.setColour (juce::Label::textColourId, colour);
        lab.setJustificationType (just);
        addAndMakeVisible (lab);
    };

    styleLabel (title, "CHUGGINATOR", 26.0f, kText, juce::Justification::centredLeft);
    styleLabel (subtitle, "Relyea  ·  metal rhythm guitar", 14.0f, kDim, juce::Justification::centredLeft);
    styleLabel (presetLabel, "Preset", 13.0f, kDim, juce::Justification::centredLeft);
    styleLabel (tuningL, "Tuning", 13.0f, kDim, juce::Justification::centredLeft);
    styleLabel (pickupL, "Pickup", 13.0f, kDim, juce::Justification::centredLeft);
    styleLabel (modelL, "Guitar", 13.0f, kDim, juce::Justification::centredLeft);
    styleLabel (velL, "Velocity", 13.0f, kDim, juce::Justification::centredLeft);
    styleLabel (chainL, "Signal chain", 14.0f, kText, juce::Justification::centredLeft);
    styleLabel (eqTitle, "Graphic EQ", 14.0f, kText, juce::Justification::centredLeft);
    styleLabel (keysL, "Keyboard", 13.0f, kDim, juce::Justification::centredLeft);

    addAndMakeVisible (presetBox);
    addAndMakeVisible (tuningBox);
    addAndMakeVisible (pickupBox);
    addAndMakeVisible (modelBox);
    addAndMakeVisible (velBox);
    addAndMakeVisible (prevPreset);
    addAndMakeVisible (nextPreset);
    addAndMakeVisible (saveButton);
    addAndMakeVisible (loadButton);
    addAndMakeVisible (auditionButton);
    addAndMakeVisible (chordButton);
    addAndMakeVisible (gritButton);
    addAndMakeVisible (diButton);
    addAndMakeVisible (limiterButton);
    addAndMakeVisible (inputMeter);
    addAndMakeVisible (outputMeter);
    addAndMakeVisible (keyboard);

    keyboard.setAvailableRange (28, 88);
    keyboard.setKeyWidth (34.0f);
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffefe6dc));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff2a2420));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, kLine);
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, kAccent.withAlpha (0.35f));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, kAccent.withAlpha (0.55f));

    addKnob (palm, palmL, "Palm Mute", chug::Param::palmMute);
    addKnob (pickPos, pickPosL, "Pick Position", chug::Param::pickPos);
    addKnob (pickHard, pickHardL, "Pick Hardness", chug::Param::pickHard);
    addKnob (tightness, tightL, "Tightness", chug::Param::tightness);
    addKnob (humanize, humanL, "Humanize", chug::Param::humanize);
    addKnob (inputTrim, inTrimL, "Input Trim", chug::Param::inputTrim);
    addKnob (boost, boostL, "Tight Boost", chug::Param::boost);
    addKnob (ampGain, gainL, "Amp Gain", chug::Param::ampGain);
    addKnob (ampMaster, masterL, "Amp Master", chug::Param::ampMaster);
    addKnob (bass, bassL, "Bass", chug::Param::bass);
    addKnob (mid, midL, "Mid", chug::Param::mid);
    addKnob (treble, trebleL, "Treble", chug::Param::treble);
    addKnob (cab, cabL, "Cabinet", chug::Param::cab);
    addKnob (dbl, dblL, "Double Track", chug::Param::doubleTrack);
    addKnob (outputTrim, outL, "Output Trim", chug::Param::outputTrim);
    const char* eqNames[7] = { "80", "160", "320", "640", "1.6k", "3.2k", "6.4k" };
    for (int i = 0; i < 7; ++i)
        addKnob (eq[i], eqL[i], eqNames[i], chug::eqParamId (i));

    for (int i = 0; i < static_cast<int> (chug::TuningId::Count); ++i)
        tuningBox.addItem (chug::GuitarEngine::tuningName (static_cast<chug::TuningId> (i)), i + 1);
    pickupBox.addItem ("Tight Active Bridge", 1);
    pickupBox.addItem ("High-Output Passive Bridge", 2);
    modelBox.addItem ("Thick Humbucker", 1);
    modelBox.addItem ("Bright Humbucker", 2);
    velBox.addItem ("Normal", 1);
    velBox.addItem ("Riffinator", 2);
    tuningAttach = std::make_unique<BoxAttachment> (proc.apvts, chug::Param::tuning, tuningBox);
    pickupAttach = std::make_unique<BoxAttachment> (proc.apvts, chug::Param::pickup, pickupBox);
    modelAttach = std::make_unique<BoxAttachment> (proc.apvts, chug::Param::guitarModel, modelBox);
    velAttach = std::make_unique<BoxAttachment> (proc.apvts, chug::Param::velMode, velBox);
    chordAttach = std::make_unique<ButtonAttachment> (proc.apvts, chug::Param::autoChord, chordButton);
    gritAttach = std::make_unique<ButtonAttachment> (proc.apvts, chug::Param::pickGrit, gritButton);
    diAttach = std::make_unique<ButtonAttachment> (proc.apvts, chug::Param::diMode, diButton);
    limAttach = std::make_unique<ButtonAttachment> (proc.apvts, chug::Param::limiter, limiterButton);

    refreshPresetBox();
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id >= 1 && id <= proc.getNumPrograms())
            proc.setCurrentProgram (id - 1);
    };
    prevPreset.onClick = [this]
    {
        proc.setCurrentProgram ((proc.getCurrentProgram() + proc.getNumPrograms() - 1) % proc.getNumPrograms());
        refreshPresetBox();
    };
    nextPreset.onClick = [this]
    {
        proc.setCurrentProgram ((proc.getCurrentProgram() + 1) % proc.getNumPrograms());
        refreshPresetBox();
    };
    auditionButton.onClick = [this]
    {
        if (proc.isAuditioning())
            proc.stopAudition();
        else
            proc.startAudition();
    };
    saveButton.onClick = [this]
    {
        auto dir = chug::userPresetDirectory();
        dir.createDirectory();
        auto chooser = std::make_shared<juce::FileChooser> ("Save Chugginator preset", dir.getChildFile ("My Chug.chugpreset"), "*.chugpreset");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, chooser] (const juce::FileChooser& fc)
                              {
                                  auto file = fc.getResult();
                                  if (file != juce::File())
                                  {
                                      if (! file.hasFileExtension ("chugpreset"))
                                          file = file.withFileExtension ("chugpreset");
                                      proc.saveUserPresetFile (file);
                                  }
                              });
    };
    loadButton.onClick = [this]
    {
        auto dir = chug::userPresetDirectory();
        dir.createDirectory();
        auto chooser = std::make_shared<juce::FileChooser> ("Load Chugginator preset", dir, "*.chugpreset");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, chooser] (const juce::FileChooser& fc)
                              {
                                  auto file = fc.getResult();
                                  if (file.existsAsFile())
                                      proc.loadUserPresetFile (file);
                              });
    };

    startTimerHz (12);
}

ChugginatorEditor::~ChugginatorEditor()
{
    setLookAndFeel (nullptr);
}

void ChugginatorEditor::addKnob (juce::Slider& slider, juce::Label& label, const juce::String& text, const juce::String& paramId)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
    slider.setColour (juce::Slider::textBoxTextColourId, kText);
    addAndMakeVisible (slider);
    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::Font (juce::FontOptions (12.5f)));
    label.setColour (juce::Label::textColourId, kText);
    addAndMakeVisible (label);
    sliderAttachments.push_back (std::make_unique<Attachment> (proc.apvts, paramId, slider));
}

void ChugginatorEditor::refreshPresetBox()
{
    presetBox.clear (juce::dontSendNotification);
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
}

void ChugginatorEditor::timerCallback()
{
    auditionButton.setButtonText (proc.isAuditioning() ? "Stop Riff" : "Audition Riff");
}

void ChugginatorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBg);
    g.setColour (kPanel);
    g.fillRoundedRectangle (16.0f, 64.0f, 1288.0f, 118.0f, 8.0f);
    g.fillRoundedRectangle (16.0f, 194.0f, 1288.0f, 150.0f, 8.0f);
    g.fillRoundedRectangle (16.0f, 356.0f, 1288.0f, 168.0f, 8.0f);
    g.fillRoundedRectangle (16.0f, 536.0f, 1288.0f, 168.0f, 8.0f);
    g.setColour (kLine);
    g.drawRoundedRectangle (16.0f, 64.0f, 1288.0f, 118.0f, 8.0f, 1.0f);
    g.drawRoundedRectangle (16.0f, 194.0f, 1288.0f, 150.0f, 8.0f, 1.0f);
    g.drawRoundedRectangle (16.0f, 356.0f, 1288.0f, 168.0f, 8.0f, 1.0f);
    g.drawRoundedRectangle (16.0f, 536.0f, 1288.0f, 168.0f, 8.0f, 1.0f);
}

void ChugginatorEditor::resized()
{
    title.setBounds (24, 10, 280, 30);
    subtitle.setBounds (24, 38, 340, 20);
    presetLabel.setBounds (380, 16, 58, 22);
    presetBox.setBounds (440, 14, 180, 28);
    prevPreset.setBounds (628, 14, 32, 28);
    nextPreset.setBounds (664, 14, 32, 28);
    saveButton.setBounds (708, 14, 64, 28);
    loadButton.setBounds (778, 14, 64, 28);
    auditionButton.setBounds (860, 14, 140, 28);
    diButton.setBounds (1016, 14, 100, 28);
    limiterButton.setBounds (1124, 14, 100, 28);

    tuningL.setBounds (32, 74, 90, 18);
    tuningBox.setBounds (32, 96, 230, 30);
    pickupL.setBounds (276, 74, 90, 18);
    pickupBox.setBounds (276, 96, 230, 30);
    modelL.setBounds (520, 74, 90, 18);
    modelBox.setBounds (520, 96, 200, 30);
    velL.setBounds (734, 74, 90, 18);
    velBox.setBounds (734, 96, 160, 30);
    chordButton.setBounds (860, 96, 168, 30);
    gritButton.setBounds (1036, 96, 140, 30);

    auto placeKnob = [] (juce::Label& lab, juce::Slider& sl, int x, int y)
    {
        lab.setBounds (x, y, 100, 18);
        sl.setBounds (x, y + 18, 100, 96);
    };

    placeKnob (palmL, palm, 36, 206);
    placeKnob (pickPosL, pickPos, 156, 206);
    placeKnob (pickHardL, pickHard, 276, 206);
    placeKnob (tightL, tightness, 396, 206);
    placeKnob (humanL, humanize, 516, 206);

    chainL.setBounds (32, 362, 160, 18);
    inputMeter.setBounds (28, 400, 22, 108);
    placeKnob (inTrimL, inputTrim, 54, 384);
    placeKnob (boostL, boost, 162, 384);
    placeKnob (gainL, ampGain, 270, 384);
    placeKnob (masterL, ampMaster, 378, 384);
    placeKnob (bassL, bass, 486, 384);
    placeKnob (midL, mid, 594, 384);
    placeKnob (trebleL, treble, 702, 384);
    placeKnob (cabL, cab, 810, 384);
    placeKnob (dblL, dbl, 918, 384);
    placeKnob (outL, outputTrim, 1168, 384);
    outputMeter.setBounds (1274, 400, 22, 108);

    eqTitle.setBounds (32, 548, 140, 20);
    for (int i = 0; i < 7; ++i)
        placeKnob (eqL[i], eq[i], 36 + i * 112, 572);

    keysL.setBounds (32, 716, 120, 18);
    keyboard.setBounds (32, 738, 1256, 146);
    keyboard.setKeyWidth (34.8f);
} 
