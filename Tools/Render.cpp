#include "../Source/PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <iostream>

namespace
{
void setParam (ChugginatorProcessor& proc, const juce::String& id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sr)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());
    if (stream == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), sr, static_cast<unsigned> (buffer.getNumChannels()), 24, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    return writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
}

juce::AudioBuffer<float> renderNote (ChugginatorProcessor& proc, int note, int velocity, double seconds, double sr)
{
    const int n = static_cast<int> (seconds * sr);
    juce::AudioBuffer<float> out (2, n);
    out.clear();
    const int block = 256;
    int done = 0;
    bool onSent = false;
    bool offSent = false;
    const int offAt = static_cast<int> (seconds * 0.72 * sr);
    while (done < n)
    {
        const int chunk = std::min (block, n - done);
        juce::AudioBuffer<float> buf (2, chunk);
        juce::MidiBuffer midi;
        if (! onSent)
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (velocity)), 0);
            onSent = true;
        }
        if (! offSent && done + chunk > offAt)
        {
            midi.addEvent (juce::MidiMessage::noteOff (1, note), juce::jlimit (0, chunk - 1, offAt - done));
            offSent = true;
        }
        proc.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, done, buf, c, 0, chunk);
        done += chunk;
    }
    return out;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File outDir = argc > 1 ? juce::File (argv[1]) : juce::File::getCurrentWorkingDirectory();
    outDir.createDirectory();

    const double sr = 48000.0;
    ChugginatorProcessor proc;
    proc.prepareToPlay (sr, 256);

    auto renderNamed = [&] (const juce::String& name, int preset, int midi, int vel, double seconds)
    {
        proc.setCurrentProgram (preset);
        proc.prepareToPlay (sr, 256);
        auto audio = renderNote (proc, midi, vel, seconds, sr);
        const auto file = outDir.getChildFile (name);
        if (! writeWav (file, audio, sr))
            std::cerr << "failed to write " << file.getFullPathName() << "\n";
        else
            std::cout << "wrote " << file.getFullPathName() << "\n";
    };

    auto renderDryModel = [&] (int preset, const juce::String& tag)
    {
        proc.setCurrentProgram (preset);
        setParam (proc, chug::Param::diMode, 1.0f);
        setParam (proc, chug::Param::humanize, 0.0f);
        setParam (proc, chug::Param::palmMute, 0.0f);
        setParam (proc, chug::Param::velMode, 0.0f);
        setParam (proc, chug::Param::autoChord, 0.0f);
        setParam (proc, chug::Param::pickGrit, 1.0f);
        proc.prepareToPlay (sr, 256);
        for (int midi : { 40, 43, 45, 47, 48, 50, 52, 55 })
        {
            auto audio = renderNote (proc, midi, 110, 2.0, sr);
            writeWav (outDir.getChildFile (tag + "-open-" + juce::String (midi) + ".wav"), audio, sr);
        }
        setParam (proc, chug::Param::palmMute, 0.88f);
        proc.prepareToPlay (sr, 256);
        for (int midi : { 40, 43, 45, 50 })
        {
            auto audio = renderNote (proc, midi, 96, 1.4, sr);
            writeWav (outDir.getChildFile (tag + "-mute-" + juce::String (midi) + ".wav"), audio, sr);
        }
    };

    // Dry DI single notes for calibration against the reference recordings.
    proc.setCurrentProgram (5);
    setParam (proc, chug::Param::humanize, 0.0f);
    setParam (proc, chug::Param::palmMute, 0.0f);
    setParam (proc, chug::Param::velMode, 0.0f);
    proc.prepareToPlay (sr, 256);
    for (int midi : { 40, 45, 50, 55, 59, 64 })
    {
        auto audio = renderNote (proc, midi, 110, 2.0, sr);
        writeWav (outDir.getChildFile ("di-open-" + juce::String (midi) + ".wav"), audio, sr);
    }
    setParam (proc, chug::Param::palmMute, 0.85f);
    proc.prepareToPlay (sr, 256);
    for (int midi : { 40, 52, 64 })
    {
        auto audio = renderNote (proc, midi, 90, 1.2, sr);
        writeWav (outDir.getChildFile ("di-mute-" + juce::String (midi) + ".wav"), audio, sr);
    }

    renderDryModel (6, "chugginez300");
    renderDryModel (7, "chugginez2820");

    proc.setCurrentProgram (6);
    setParam (proc, chug::Param::diMode, 1.0f);
    setParam (proc, chug::Param::humanize, 0.0f);
    setParam (proc, chug::Param::palmMute, 0.0f);
    setParam (proc, chug::Param::velMode, 0.0f);
    setParam (proc, chug::Param::pickGrit, 0.0f);
    proc.prepareToPlay (sr, 256);
    writeWav (outDir.getChildFile ("chugginez300-open-40-gritoff.wav"), renderNote (proc, 40, 110, 2.0, sr), sr);
    setParam (proc, chug::Param::palmMute, 0.88f);
    proc.prepareToPlay (sr, 256);
    writeWav (outDir.getChildFile ("chugginez300-mute-40-gritoff.wav"), renderNote (proc, 40, 96, 1.4, sr), sr);
    setParam (proc, chug::Param::pickGrit, 1.0f);

    renderNamed ("demo-modern-chug.wav", 1, 36, 118, 2.4);
    renderNamed ("demo-thrash.wav", 0, 40, 120, 2.2);
    renderNamed ("demo-djent.wav", 2, 30, 116, 2.2);
    renderNamed ("demo-dry-di.wav", 5, 40, 110, 2.2);

    // Short riff renders.
    auto renderRiff = [&] (const juce::String& name, int preset)
    {
        proc.setCurrentProgram (preset);
        proc.prepareToPlay (sr, 256);
        const int root = chug::GuitarEngine::openMidi (
            static_cast<chug::TuningId> (juce::roundToInt (proc.apvts.getRawParameterValue (chug::Param::tuning)->load())), 0);
        const double bpm = 140.0;
        const int n = static_cast<int> (sr * 60.0 / bpm * 4.0); // one bar
        juce::AudioBuffer<float> out (2, n);
        out.clear();
        const int block = 256;
        const double step = sr * 60.0 / bpm / 4.0;
        int done = 0;
        while (done < n)
        {
            const int chunk = std::min (block, n - done);
            juce::AudioBuffer<float> buf (2, chunk);
            juce::MidiBuffer midi;
            for (int s = 0; s < 16; ++s)
            {
                const int on = static_cast<int> (std::llround (s * step));
                const int off = static_cast<int> (std::llround ((s + 0.7) * step));
                const int vel = (s % 4 == 0) ? 118 : 78;
                const int note = (s == 12) ? root + 5 : root;
                if (on >= done && on < done + chunk)
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (vel)), on - done);
                if (off >= done && off < done + chunk)
                    midi.addEvent (juce::MidiMessage::noteOff (1, note), off - done);
            }
            proc.processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                out.copyFrom (c, done, buf, c, 0, chunk);
            done += chunk;
        }
        writeWav (outDir.getChildFile (name), out, sr);
        std::cout << "wrote " << name << "\n";
    };

    renderRiff ("riff-modern-chug.wav", 1);
    renderRiff ("riff-distorted-chug.wav", 1);

    auto renderChugPhrase = [&] (const juce::String& name, int preset, bool dry)
    {
        proc.setCurrentProgram (preset);
        if (dry)
        {
            setParam (proc, chug::Param::diMode, 1.0f);
            setParam (proc, chug::Param::palmMute, 0.82f);
            setParam (proc, chug::Param::velMode, 0.0f);
        }
        setParam (proc, chug::Param::humanize, 0.0f);
        proc.prepareToPlay (sr, 256);
        const int root = chug::GuitarEngine::openMidi (
            static_cast<chug::TuningId> (juce::roundToInt (proc.apvts.getRawParameterValue (chug::Param::tuning)->load())), 0);
        const double bpm = 140.0;
        const int bars = 2;
        const int n = static_cast<int> (sr * 60.0 / bpm * 4.0 * bars);
        juce::AudioBuffer<float> out (2, n);
        out.clear();
        const int block = 256;
        const double step = sr * 60.0 / bpm / 4.0;
        const int steps = 16 * bars;
        int done = 0;
        while (done < n)
        {
            const int chunk = std::min (block, n - done);
            juce::AudioBuffer<float> buf (2, chunk);
            juce::MidiBuffer midi;
            for (int s = 0; s < steps; ++s)
            {
                const int on = static_cast<int> (std::llround (s * step));
                const int off = static_cast<int> (std::llround ((s + 0.82) * step));
                const int vel = dry ? 100 : ((s % 4 == 0) ? 118 : 78);
                if (on >= done && on < done + chunk)
                    midi.addEvent (juce::MidiMessage::noteOn (1, root, static_cast<juce::uint8> (vel)), on - done);
                if (off >= done && off < done + chunk)
                    midi.addEvent (juce::MidiMessage::noteOff (1, root), off - done);
            }
            proc.processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                out.copyFrom (c, done, buf, c, 0, chunk);
            done += chunk;
        }
        writeWav (outDir.getChildFile (name), out, sr);
    };

    renderChugPhrase ("chug-140-dry.wav", 5, true);
    renderChugPhrase ("chug-140-distorted.wav", 1, false);
    renderRiff ("riff-thrash.wav", 0);
    renderRiff ("riff-deathcore.wav", 3);
    renderRiff ("riff-doom.wav", 4);
    renderRiff ("riff-dry-di.wav", 5);
    renderRiff ("riff-djent.wav", 2);
    renderRiff ("riff-chugginez-300.wav", 6);
    renderRiff ("riff-chugginez-2820.wav", 7);
    return 0;
}
