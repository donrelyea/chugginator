#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
float raw (juce::AudioProcessorValueTreeState& s, const char* id)
{
    if (auto* v = s.getRawParameterValue (id))
        return v->load();
    return 0.0f;
}
}

ChugginatorProcessor::ChugginatorProcessor()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Chugginator", chug::createParameterLayout())
{
    chug::applyFactoryPreset (apvts, currentProgram);
}

void ChugginatorProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    sampleRate = sr > 8000.0 ? sr : 48000.0;
    guitar.prepare (sampleRate);
    amp.prepare (sampleRate);
    mono.setSize (1, std::max (samplesPerBlock, 32));
    pullParams();
}

void ChugginatorProcessor::releaseResources()
{
    guitar.reset();
    amp.reset();
}

bool ChugginatorProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void ChugginatorProcessor::pullParams()
{
    chug::GuitarParams g;
    g.tuning = static_cast<chug::TuningId> (juce::jlimit (0, 7, juce::roundToInt (raw (apvts, chug::Param::tuning))));
    g.pickup = static_cast<chug::PickupVoicing> (juce::jlimit (0, 1, juce::roundToInt (raw (apvts, chug::Param::pickup))));
    g.model = static_cast<chug::GuitarModel> (juce::jlimit (0, 1, juce::roundToInt (raw (apvts, chug::Param::guitarModel))));
    g.velocityMode = static_cast<chug::VelocityMode> (juce::jlimit (0, 1, juce::roundToInt (raw (apvts, chug::Param::velMode))));
    g.palmMute = raw (apvts, chug::Param::palmMute);
    // UI 0..1 maps from near the bridge to a more open pluck.
    g.pickPosition = 0.08f + raw (apvts, chug::Param::pickPos) * 0.12f;
    g.pickHardness = raw (apvts, chug::Param::pickHard);
    g.tightness = raw (apvts, chug::Param::tightness);
    g.humanize = raw (apvts, chug::Param::humanize);
    g.pickGrit = raw (apvts, chug::Param::pickGrit) > 0.5f;
    g.autoPowerChord = raw (apvts, chug::Param::autoChord) > 0.5f;
    g.modWheel = modWheel.load();
    guitar.setParams (g);

    chug::AmpParams a;
    a.inputTrimDb = raw (apvts, chug::Param::inputTrim);
    a.boost = raw (apvts, chug::Param::boost);
    a.ampGain = raw (apvts, chug::Param::ampGain);
    a.ampMaster = raw (apvts, chug::Param::ampMaster);
    a.bass = raw (apvts, chug::Param::bass);
    a.mid = raw (apvts, chug::Param::mid);
    a.treble = raw (apvts, chug::Param::treble);
    a.cabMix = raw (apvts, chug::Param::cab);
    a.diMode = raw (apvts, chug::Param::diMode) > 0.5f;
    a.doubleTrack = raw (apvts, chug::Param::doubleTrack);
    for (int i = 0; i < 7; ++i)
    {
        const auto id = chug::eqParamId (i);
        a.eqDb[static_cast<size_t> (i)] = raw (apvts, id.toRawUTF8());
    }
    a.limiterOn = raw (apvts, chug::Param::limiter) > 0.5f;
    a.outputTrimDb = raw (apvts, chug::Param::outputTrim);
    amp.setParams (a);
}

void ChugginatorProcessor::handleMidi (const juce::MidiMessage& msg)
{
    if (msg.isNoteOn())
        guitar.noteOn (msg.getNoteNumber(), msg.getVelocity());
    else if (msg.isNoteOff())
        guitar.noteOff (msg.getNoteNumber());
    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        guitar.allNotesOff();
    else if (msg.isController() && msg.getControllerNumber() == 1)
        modWheel.store (static_cast<float> (msg.getControllerValue()) / 127.0f);
}

void ChugginatorProcessor::renderAudition (int numSamples, juce::MidiBuffer& generated)
{
    if (! auditioning.load())
        return;

    // One bar of 16th-note chugs at 140 BPM, alternating muted hits and open accents,
    // then a short ringing power-chord figure. Uses the current tuning's lowest string.
    const int tuning = juce::jlimit (0, 7, juce::roundToInt (raw (apvts, chug::Param::tuning)));
    const int root = chug::GuitarEngine::openMidi (static_cast<chug::TuningId> (tuning), 0);
    const double bpm = 140.0;
    const double samplesPer16 = sampleRate * 60.0 / bpm / 4.0;
    const int start = auditionSample.load();

    struct Hit { int step; int note; int vel; int lenSteps; };
    const Hit hits[] = {
        { 0, root, 118, 1 }, { 1, root, 78, 1 }, { 2, root, 78, 1 }, { 3, root, 80, 1 },
        { 4, root, 120, 2 }, { 6, root, 76, 1 }, { 7, root, 78, 1 },
        { 8, root + 3, 116, 2 }, { 10, root, 78, 1 }, { 11, root, 80, 1 },
        { 12, root + 5, 122, 3 }, { 15, root, 74, 1 },
    };

    for (const auto& h : hits)
    {
        const int on = static_cast<int> (std::llround (h.step * samplesPer16));
        const int off = static_cast<int> (std::llround ((h.step + h.lenSteps) * samplesPer16)) - 8;
        if (on >= start && on < start + numSamples)
            generated.addEvent (juce::MidiMessage::noteOn (1, h.note, static_cast<juce::uint8> (h.vel)), on - start);
        if (off >= start && off < start + numSamples)
            generated.addEvent (juce::MidiMessage::noteOff (1, h.note), off - start);
    }

    const int end = static_cast<int> (std::llround (16.0 * samplesPer16)) + static_cast<int> (sampleRate * 0.4);
    const int next = start + numSamples;
    auditionSample.store (next);
    if (next >= end)
    {
        auditioning.store (false);
        guitar.allNotesOff();
    }
}

void ChugginatorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    pullParams();

    keyboardState.processNextMidiBuffer (midi, 0, buffer.getNumSamples(), true);
    uiMidi.clear();
    // UI notes are merged by the keyboard state when the editor is open; also accept queued notes.
    for (const auto metadata : uiMidi)
        midi.addEvent (metadata.getMessage(), metadata.samplePosition);

    juce::MidiBuffer audition;
    renderAudition (buffer.getNumSamples(), audition);
    for (const auto metadata : audition)
        midi.addEvent (metadata.getMessage(), metadata.samplePosition);

    if (mono.getNumSamples() < buffer.getNumSamples())
        mono.setSize (1, buffer.getNumSamples(), false, false, true);

    auto* dry = mono.getWritePointer (0);
    int sample = 0;
    for (const auto metadata : midi)
    {
        const int eventTime = juce::jlimit (0, buffer.getNumSamples(), metadata.samplePosition);
        while (sample < eventTime)
            dry[sample++] = guitar.process();
        handleMidi (metadata.getMessage());
    }
    while (sample < buffer.getNumSamples())
        dry[sample++] = guitar.process();

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    amp.process (left, right, buffer.getNumSamples(), dry);
    if (right == nullptr)
    {
        // already written
    }

    inputPeak.store (amp.inputPeak());
    outputPeak.store (amp.outputPeak());
}

void ChugginatorProcessor::startAudition()
{
    guitar.allNotesOff();
    auditionSample.store (0);
    auditioning.store (true);
}

void ChugginatorProcessor::stopAudition()
{
    auditioning.store (false);
    guitar.allNotesOff();
}

void ChugginatorProcessor::noteOnFromUi (int midi, int velocity)
{
    keyboardState.noteOn (1, midi, static_cast<float> (velocity) / 127.0f);
}

void ChugginatorProcessor::noteOffFromUi (int midi)
{
    keyboardState.noteOff (1, midi, 0.0f);
}

int ChugginatorProcessor::getNumPrograms()
{
    return static_cast<int> (chug::factoryPresets().size());
}

void ChugginatorProcessor::setCurrentProgram (int index)
{
    currentProgram = juce::jlimit (0, getNumPrograms() - 1, index);
    chug::applyFactoryPreset (apvts, currentProgram);
}

const juce::String ChugginatorProcessor::getProgramName (int index)
{
    const auto& presets = chug::factoryPresets();
    if (index < 0 || index >= static_cast<int> (presets.size()))
        return {};
    return presets[static_cast<size_t> (index)].name;
}

void ChugginatorProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ChugginatorProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto tree = juce::ValueTree::fromXml (*xml);
        if (tree.isValid())
        {
            currentProgram = static_cast<int> (tree.getProperty ("program", currentProgram));
            apvts.replaceState (tree);
        }
    }
}

bool ChugginatorProcessor::saveUserPresetFile (const juce::File& file)
{
    return chug::saveUserPreset (apvts, file);
}

bool ChugginatorProcessor::loadUserPresetFile (const juce::File& file)
{
    return chug::loadUserPreset (apvts, file);
}

juce::AudioProcessorEditor* ChugginatorProcessor::createEditor()
{
    return new ChugginatorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChugginatorProcessor();
}
