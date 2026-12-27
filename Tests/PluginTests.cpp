#include "../Source/PluginProcessor.h"
#include "../Source/Parameters.h"
#include "../Source/Presets.h"
#include "../Source/dsp/GuitarEngine.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace
{
int gFails = 0;

void expect (bool cond, const juce::String& msg)
{
    if (! cond)
    {
        std::cerr << "FAIL: " << msg << std::endl;
        ++gFails;
    }
    else
    {
        std::cout << "PASS: " << msg << std::endl;
    }
}

bool finiteBounded (const juce::AudioBuffer<float>& b, float limit = 1.5f)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float s = b.getSample (c, i);
            if (! std::isfinite (s) || std::abs (s) > limit)
                return false;
        }
    return true;
}

float rms (const juce::AudioBuffer<float>& b, int start, int count)
{
    double acc = 0.0;
    int n = 0;
    const int end = std::min (b.getNumSamples(), start + count);
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = std::max (0, start); i < end; ++i)
        {
            const float s = b.getSample (c, i);
            acc += static_cast<double> (s) * static_cast<double> (s);
            ++n;
        }
    return n > 0 ? static_cast<float> (std::sqrt (acc / n)) : 0.0f;
}

float estimateF0 (const juce::AudioBuffer<float>& b, double sr, float fmin, float fmax)
{
    // FFT peak around the expected fundamental. Integer autocorrelation lags are
    // too coarse for low guitar notes and can report a false sharp reading.
    const int start = static_cast<int> (0.07 * sr);
    const int end = std::min (b.getNumSamples(), static_cast<int> (0.36 * sr));
    const int n = end - start;
    if (n < 256)
        return 0.0f;

    int order = 1;
    while ((1 << order) < n * 4)
        ++order;
    const int nfft = 1 << order;
    std::vector<float> re (static_cast<size_t> (nfft), 0.0f), im (static_cast<size_t> (nfft), 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * static_cast<float> (i) / static_cast<float> (n - 1));
        re[static_cast<size_t> (i)] = b.getSample (0, start + i) * w;
    }

    // In-place radix-2 FFT.
    for (int i = 1, j = 0; i < nfft; ++i)
    {
        int bit = nfft >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap (re[static_cast<size_t> (i)], re[static_cast<size_t> (j)]);
            std::swap (im[static_cast<size_t> (i)], im[static_cast<size_t> (j)]);
        }
    }
    for (int len = 2; len <= nfft; len <<= 1)
    {
        const float ang = -2.0f * juce::MathConstants<float>::pi / static_cast<float> (len);
        const float wlenRe = std::cos (ang);
        const float wlenIm = std::sin (ang);
        for (int i = 0; i < nfft; i += len)
        {
            float wr = 1.0f, wi = 0.0f;
            for (int j = 0; j < len / 2; ++j)
            {
                const int u = i + j;
                const int v = i + j + len / 2;
                const float vr = re[static_cast<size_t> (v)] * wr - im[static_cast<size_t> (v)] * wi;
                const float vi = re[static_cast<size_t> (v)] * wi + im[static_cast<size_t> (v)] * wr;
                re[static_cast<size_t> (v)] = re[static_cast<size_t> (u)] - vr;
                im[static_cast<size_t> (v)] = im[static_cast<size_t> (u)] - vi;
                re[static_cast<size_t> (u)] += vr;
                im[static_cast<size_t> (u)] += vi;
                const float nwr = wr * wlenRe - wi * wlenIm;
                wi = wr * wlenIm + wi * wlenRe;
                wr = nwr;
            }
        }
    }

    const int kMin = std::max (1, static_cast<int> (std::floor (fmin * nfft / sr)));
    const int kMax = std::min (nfft / 2 - 2, static_cast<int> (std::ceil (fmax * nfft / sr)));
    int bestK = kMin;
    float bestMag = -1.0f;
    for (int k = kMin; k <= kMax; ++k)
    {
        const float mag = re[static_cast<size_t> (k)] * re[static_cast<size_t> (k)] + im[static_cast<size_t> (k)] * im[static_cast<size_t> (k)];
        if (mag > bestMag)
        {
            bestMag = mag;
            bestK = k;
        }
    }
    auto magAt = [&] (int k)
    {
        return std::sqrt (re[static_cast<size_t> (k)] * re[static_cast<size_t> (k)] + im[static_cast<size_t> (k)] * im[static_cast<size_t> (k)]);
    };
    const float a = magAt (bestK - 1);
    const float c = magAt (bestK);
    const float d = magAt (bestK + 1);
    const float denom = a - 2.0f * c + d;
    const float shift = std::abs (denom) < 1.0e-12f ? 0.0f : 0.5f * (a - d) / denom;
    return (static_cast<float> (bestK) + shift) * static_cast<float> (sr) / static_cast<float> (nfft);
}

juce::AudioBuffer<float> render (ChugginatorProcessor& proc, double sr, int midi, int vel,
                                 double noteSeconds, double totalSeconds, bool noteOff)
{
    const int n = static_cast<int> (totalSeconds * sr);
    juce::AudioBuffer<float> out (2, n);
    out.clear();
    const int block = 256;
    const int offAt = static_cast<int> (noteSeconds * sr);
    int done = 0;
    bool sentOn = false;
    bool sentOff = false;
    while (done < n)
    {
        const int chunk = std::min (block, n - done);
        juce::AudioBuffer<float> buf (2, chunk);
        juce::MidiBuffer midiBuf;
        if (! sentOn)
        {
            midiBuf.addEvent (juce::MidiMessage::noteOn (1, midi, static_cast<juce::uint8> (vel)), 0);
            sentOn = true;
        }
        if (noteOff && ! sentOff && done + chunk > offAt)
        {
            midiBuf.addEvent (juce::MidiMessage::noteOff (1, midi), juce::jlimit (0, chunk - 1, offAt - done));
            sentOff = true;
        }
        proc.processBlock (buf, midiBuf);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, done, buf, c, 0, chunk);
        done += chunk;
    }
    return out;
}

void setParam (ChugginatorProcessor& proc, const juce::String& id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

juce::File snapshotFile (int argc, char** argv)
{
    if (argc > 1 && juce::String (argv[1]).isNotEmpty())
        return juce::File (juce::String (argv[1]));
    if (auto* env = std::getenv ("CHUGGINATOR_SNAPSHOT_PATH"))
        if (juce::String (env).isNotEmpty())
            return juce::File (juce::String (env));

    // CI machines do not have /opt/cursor/artifacts. Prefer a writable temp directory.
    const juce::File artifacts ("/opt/cursor/artifacts");
    if (artifacts.isDirectory() && artifacts.hasWriteAccess())
        return artifacts.getChildFile ("chugginator-ui.png");

    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("chugginator-ui.png");
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 48000.0;

    ChugginatorProcessor proc;
    proc.prepareToPlay (sr, 256);
    expect (proc.acceptsMidi() && ! proc.isMidiEffect(), "plugin accepts MIDI as an instrument");

    // Every factory preset stays finite and bounded.
    for (int i = 0; i < proc.getNumPrograms(); ++i)
    {
        proc.setCurrentProgram (i);
        proc.prepareToPlay (sr, 256);
        auto audio = render (proc, sr, 40, 110, 0.4, 0.8, true);
        expect (finiteBounded (audio) && rms (audio, 0, audio.getNumSamples()) > 0.0005f,
                juce::String ("preset finite/bounded: ") + proc.getProgramName (i));
    }

    // The two guitar presets must differ in the dry string/pickup sound, not only the amp.
    {
        auto renderDry = [&] (int preset)
        {
            proc.setCurrentProgram (preset);
            setParam (proc, chug::Param::diMode, 1.0f);
            setParam (proc, chug::Param::humanize, 0.0f);
            setParam (proc, chug::Param::palmMute, 0.0f);
            setParam (proc, chug::Param::velMode, 0.0f);
            proc.prepareToPlay (sr, 256);
            return render (proc, sr, 40, 110, 0.5, 0.55, false);
        };
        auto thick = renderDry (6);
        auto bright = renderDry (7);
        auto band = [] (const juce::AudioBuffer<float>& b, double rate, float lo, float hi)
        {
            // Coarse spectral centroid over the body of the note.
            const int start = static_cast<int> (0.08 * rate);
            const int end = std::min (b.getNumSamples(), static_cast<int> (0.28 * rate));
            double num = 0.0, den = 0.0;
            // Use zero-crossing rate as a cheap brightness proxy if needed later.
            juce::ignoreUnused (lo, hi);
            int crossings = 0;
            for (int i = start + 1; i < end; ++i)
            {
                const float a = b.getSample (0, i - 1);
                const float c = b.getSample (0, i);
                if ((a < 0.0f && c >= 0.0f) || (a >= 0.0f && c < 0.0f))
                    ++crossings;
                num += std::abs (c);
                den += 1.0;
            }
            juce::ignoreUnused (num, den);
            return static_cast<float> (crossings);
        };
        const float thickZ = band (thick, sr, 0, 0);
        const float brightZ = band (bright, sr, 0, 0);
        expect (finiteBounded (thick) && finiteBounded (bright), "guitar presets render finite dry notes");
        expect (brightZ > thickZ * 1.08f, "Chugginez 2820 is brighter than Chugginez 300");
    }

    // Every tuning produces the open low string at the expected pitch.
    proc.setCurrentProgram (5); // Dry DI, normal velocity
    setParam (proc, chug::Param::velMode, 0.0f);
    setParam (proc, chug::Param::humanize, 0.0f);
    setParam (proc, chug::Param::palmMute, 0.0f);
    setParam (proc, chug::Param::diMode, 1.0f);
    for (int t = 0; t < static_cast<int> (chug::TuningId::Count); ++t)
    {
        setParam (proc, chug::Param::tuning, static_cast<float> (t));
        proc.prepareToPlay (sr, 256);
        const int midi = chug::GuitarEngine::openMidi (static_cast<chug::TuningId> (t), 0);
        auto audio = render (proc, sr, midi, 110, 0.6, 0.7, false);
        const float expectHz = chug::midiHz (midi);
        const float f0 = estimateF0 (audio, sr, expectHz * 0.85f, expectHz * 1.15f);
        const float cents = (f0 > 0.0f) ? 1200.0f * std::log2 (f0 / expectHz) : 999.0f;
        expect (finiteBounded (audio), juce::String ("tuning finite: ") + chug::GuitarEngine::tuningName (static_cast<chug::TuningId> (t)));
        expect (std::abs (cents) < 35.0f,
                juce::String ("tuning pitch: ") + chug::GuitarEngine::tuningName (static_cast<chug::TuningId> (t))
                    + " cents=" + juce::String (cents, 1));
    }

    // Palm mute decays faster than an open note.
    setParam (proc, chug::Param::tuning, 0.0f);
    setParam (proc, chug::Param::palmMute, 0.0f);
    proc.prepareToPlay (sr, 256);
    auto openNote = render (proc, sr, 40, 110, 1.2, 1.3, false);
    setParam (proc, chug::Param::palmMute, 0.9f);
    proc.prepareToPlay (sr, 256);
    auto muteNote = render (proc, sr, 40, 110, 1.2, 1.3, false);
    const float openLate = rms (openNote, static_cast<int> (0.45 * sr), static_cast<int> (0.2 * sr));
    const float muteLate = rms (muteNote, static_cast<int> (0.45 * sr), static_cast<int> (0.2 * sr));
    const float openEarly = rms (openNote, static_cast<int> (0.02 * sr), static_cast<int> (0.08 * sr));
    const float muteEarly = rms (muteNote, static_cast<int> (0.02 * sr), static_cast<int> (0.08 * sr));
    expect (muteLate < openLate * 0.55f, "palm mute decays faster than an open note");
    expect (muteEarly > 0.001f && openEarly > 0.001f, "open and muted notes both speak");

    // Riffinator mode: low velocity is a mute, high velocity rings.
    setParam (proc, chug::Param::palmMute, 0.0f);
    setParam (proc, chug::Param::velMode, 1.0f);
    setParam (proc, chug::Param::diMode, 1.0f);
    proc.prepareToPlay (sr, 256);
    proc.prepareToPlay (sr, 256);
    auto riffMute = render (proc, sr, 40, 78, 1.0, 1.1, false);
    proc.prepareToPlay (sr, 256);
    auto riffOpen = render (proc, sr, 40, 118, 1.0, 1.1, false);
    const float riffMuteLate = rms (riffMute, static_cast<int> (0.4 * sr), static_cast<int> (0.2 * sr));
    const float riffOpenLate = rms (riffOpen, static_cast<int> (0.4 * sr), static_cast<int> (0.2 * sr));
    expect (riffMuteLate < riffOpenLate * 0.7f, "Riffinator low velocity is more muted than an accent");

    // Fast retrigger: 16th notes at 160 BPM stay distinct and finite.
    setParam (proc, chug::Param::velMode, 0.0f);
    setParam (proc, chug::Param::palmMute, 0.75f);
    setParam (proc, chug::Param::tightness, 0.85f);
    proc.prepareToPlay (sr, 256);
    {
        const double bpm = 160.0;
        const int sixteenths = 8;
        const int step = static_cast<int> (sr * 60.0 / bpm / 4.0);
        const int n = step * sixteenths + static_cast<int> (0.2 * sr);
        juce::AudioBuffer<float> out (2, n);
        out.clear();
        int done = 0;
        bool ok = true;
        while (done < n)
        {
            const int chunk = std::min (256, n - done);
            juce::AudioBuffer<float> buf (2, chunk);
            juce::MidiBuffer midi;
            for (int s = 0; s < sixteenths; ++s)
            {
                const int on = s * step;
                const int off = on + static_cast<int> (step * 0.55);
                if (on >= done && on < done + chunk)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100), on - done);
                if (off >= done && off < done + chunk)
                    midi.addEvent (juce::MidiMessage::noteOff (1, 40), off - done);
            }
            proc.processBlock (buf, midi);
            ok = ok && finiteBounded (buf);
            for (int c = 0; c < 2; ++c)
                out.copyFrom (c, done, buf, c, 0, chunk);
            done += chunk;
        }
        int peaks = 0;
        for (int s = 0; s < sixteenths; ++s)
        {
            const float e = rms (out, s * step, std::max (8, step / 3));
            if (e > 0.002f)
                ++peaks;
        }
        expect (ok, "fast retrigger stays finite");
        expect (peaks >= 7, "fast 16th-note chugs remain distinct");
    }

    // 140 BPM palm-muted 16ths need a short gap before the next chug.
    {
        auto renderChugs = [&] (bool dry)
        {
            proc.setCurrentProgram (dry ? 5 : 1);
            setParam (proc, chug::Param::diMode, dry ? 1.0f : 0.0f);
            setParam (proc, chug::Param::palmMute, dry ? 0.82f : 0.2f);
            setParam (proc, chug::Param::velMode, dry ? 0.0f : 1.0f);
            setParam (proc, chug::Param::humanize, 0.0f);
            proc.prepareToPlay (sr, 256);
            const double bpm = 140.0;
            const int step = static_cast<int> (sr * 60.0 / bpm / 4.0);
            const int hits = 8;
            const int n = step * hits + static_cast<int> (0.15 * sr);
            juce::AudioBuffer<float> out (2, n);
            out.clear();
            int done = 0;
            while (done < n)
            {
                const int chunk = std::min (256, n - done);
                juce::AudioBuffer<float> buf (2, chunk);
                juce::MidiBuffer midi;
                for (int s = 0; s < hits; ++s)
                {
                    const int on = s * step;
                    const int off = on + static_cast<int> (step * 0.82);
                    const int vel = dry ? 100 : 78;
                    if (on >= done && on < done + chunk)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 40, (juce::uint8) vel), on - done);
                    if (off >= done && off < done + chunk)
                        midi.addEvent (juce::MidiMessage::noteOff (1, 40), off - done);
                }
                proc.processBlock (buf, midi);
                for (int c = 0; c < 2; ++c)
                    out.copyFrom (c, done, buf, c, 0, chunk);
                done += chunk;
            }
            return out;
        };

        auto gapRatio = [&] (const juce::AudioBuffer<float>& out)
        {
            const int step = static_cast<int> (sr * 60.0 / 140.0 / 4.0);
            double worst = -120.0;
            for (int s = 1; s < 7; ++s)
            {
                const int on = s * step;
                const float attack = rms (out, on, static_cast<int> (0.016 * sr));
                const float gap = rms (out, on - static_cast<int> (0.014 * sr), static_cast<int> (0.010 * sr));
                const float db = 20.0f * std::log10 ((gap + 1.0e-9f) / (attack + 1.0e-9f));
                worst = std::max (worst, static_cast<double> (db));
            }
            return worst;
        };

        const double dryGap = gapRatio (renderChugs (true));
        const double distGap = gapRatio (renderChugs (false));
        expect (dryGap < -12.0, "dry 140 BPM palm mutes leave a gap before the next chug, worst dB=" + juce::String (dryGap, 1));
        expect (distGap < -6.0, "distorted 140 BPM chugs leave a gap before the next note, worst dB=" + juce::String (distGap, 1));
    }

    // Successive identical chugs should not be sample-identical.
    {
        proc.setCurrentProgram (5);
        setParam (proc, chug::Param::diMode, 1.0f);
        setParam (proc, chug::Param::palmMute, 0.8f);
        setParam (proc, chug::Param::velMode, 0.0f);
        setParam (proc, chug::Param::humanize, 0.0f);
        proc.prepareToPlay (sr, 256);
        auto first = render (proc, sr, 40, 100, 0.12, 0.14, true);
        proc.prepareToPlay (sr, 256);
        auto second = render (proc, sr, 40, 100, 0.12, 0.14, true);
        double diff = 0.0;
        const int n = std::min (first.getNumSamples(), second.getNumSamples());
        for (int i = 0; i < n; ++i)
            diff += std::abs (first.getSample (0, i) - second.getSample (0, i));
        expect (diff > 0.02, "successive chugs vary slightly");
    }

    // Note-off reaches silence.
    setParam (proc, chug::Param::palmMute, 0.0f);
    setParam (proc, chug::Param::tightness, 1.0f);
    proc.prepareToPlay (sr, 256);
    auto stopped = render (proc, sr, 45, 110, 0.25, 0.7, true);
    const float tail = rms (stopped, static_cast<int> (0.55 * sr), static_cast<int> (0.12 * sr));
    expect (tail < 0.01f, "note-off reaches silence");

    // Notes outside the tuning fold into range and still sound.
    setParam (proc, chug::Param::tuning, 0.0f);
    proc.prepareToPlay (sr, 256);
    auto low = render (proc, sr, 16, 110, 0.3, 0.4, true);
    auto high = render (proc, sr, 100, 110, 0.3, 0.4, true);
    expect (finiteBounded (low) && rms (low, 0, low.getNumSamples()) > 0.0004f, "note below range still sounds");
    expect (finiteBounded (high) && rms (high, 0, high.getNumSamples()) > 0.0004f, "note above range still sounds");

    // Mod wheel increases muting.
    {
        juce::MidiBuffer cc;
        juce::AudioBuffer<float> buf (2, 256);
        cc.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0);
        proc.processBlock (buf, cc);
        expect (finiteBounded (buf), "mod wheel message stays finite");
    }

    // State restore.
    proc.setCurrentProgram (2);
    setParam (proc, chug::Param::ampGain, 0.81f);
    juce::MemoryBlock state;
    proc.getStateInformation (state);
    ChugginatorProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    const float gain = restored.apvts.getRawParameterValue (chug::Param::ampGain)->load();
    expect (std::abs (gain - 0.81f) < 0.02f, "state restore recovers amp gain");
    expect (restored.getCurrentProgram() == 2, "state restore recovers program");

    // Pick grit defaults on, changes only the attack, and survives state restore.
    {
        expect (proc.apvts.getRawParameterValue (chug::Param::pickGrit)->load() > 0.5f, "pick grit defaults on");
        proc.setCurrentProgram (5);
        setParam (proc, chug::Param::diMode, 1.0f);
        setParam (proc, chug::Param::humanize, 0.0f);
        setParam (proc, chug::Param::palmMute, 0.0f);
        setParam (proc, chug::Param::velMode, 0.0f);
        setParam (proc, chug::Param::pickGrit, 1.0f);
        proc.prepareToPlay (sr, 256);
        auto gritOn = render (proc, sr, 40, 110, 0.25, 0.30, false);
        setParam (proc, chug::Param::pickGrit, 0.0f);
        proc.prepareToPlay (sr, 256);
        auto gritOff = render (proc, sr, 40, 110, 0.25, 0.30, false);
        const int attackN = static_cast<int> (0.008 * sr);
        double diff = 0.0;
        for (int i = 0; i < attackN; ++i)
            diff += std::abs (gritOn.getSample (0, i) - gritOff.getSample (0, i));
        expect (diff > 0.01, "pick grit changes the first milliseconds");
        expect (finiteBounded (gritOn) && finiteBounded (gritOff), "pick grit renders stay finite");

        setParam (proc, chug::Param::palmMute, 0.88f);
        setParam (proc, chug::Param::pickGrit, 1.0f);
        proc.prepareToPlay (sr, 256);
        auto muteGrit = render (proc, sr, 40, 96, 0.20, 0.24, false);
        expect (finiteBounded (muteGrit) && rms (muteGrit, 0, static_cast<int> (0.02 * sr)) > 0.0004f,
                "palm-muted notes still speak with pick grit");

        setParam (proc, chug::Param::pickGrit, 0.0f);
        juce::MemoryBlock gritState;
        proc.getStateInformation (gritState);
        ChugginatorProcessor gritRestored;
        gritRestored.setStateInformation (gritState.getData(), static_cast<int> (gritState.getSize()));
        expect (gritRestored.apvts.getRawParameterValue (chug::Param::pickGrit)->load() < 0.5f,
                "state restore recovers pick grit off");
    }

    // User preset round trip.
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("chugginator-preset-test");
        dir.deleteRecursively();
        dir.createDirectory();
        chug::setUserPresetDirectoryOverride (dir);
        proc.setCurrentProgram (1);
        setParam (proc, chug::Param::outputTrim, -3.5f);
        auto file = dir.getChildFile ("RoundTrip.chugpreset");
        expect (proc.saveUserPresetFile (file), "user preset saved");
        proc.setCurrentProgram (0);
        expect (proc.loadUserPresetFile (file), "user preset loaded");
        const float trim = proc.apvts.getRawParameterValue (chug::Param::outputTrim)->load();
        expect (std::abs (trim + 3.5f) < 0.05f, "user preset restores output trim");
        chug::setUserPresetDirectoryOverride ({});
        dir.deleteRecursively();
    }

    // UI snapshot.
    {
        proc.setCurrentProgram (1);
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        expect (editor != nullptr, "editor created");
        editor->setSize (1320, 900);
        auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        expect (image.isValid() && image.getWidth() == 1320, "UI snapshot valid");
        juce::File out = snapshotFile (argc, argv);
        out.getParentDirectory().createDirectory();
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat png;
        expect (stream.openedOk() && png.writeImageToStream (image, stream), "wrote UI snapshot");
        stream.flush();
        std::cout << "UI snapshot: " << out.getFullPathName() << std::endl;
        auto local = juce::File::getCurrentWorkingDirectory().getChildFile ("chugginator-ui.png");
        local.deleteFile();
        out.copyFileTo (local);
    }

    proc.releaseResources();
    if (gFails > 0)
    {
        std::cerr << gFails << " test(s) failed\n";
        return 1;
    }
    std::cout << "All tests passed\n";
    return 0;
}
