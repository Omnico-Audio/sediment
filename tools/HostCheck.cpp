// HostCheck plugin...   Loads built plugins (VST3, and AU on a Mac) the way a DAW does and checks that sound comes through:
// stopped, playing, looping, with the window open, bypassed, and after saving and reopening.
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>

static int failures = 0;
static void check (bool ok, const juce::String& what) { if (! ok) ++failures; std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; }

struct Daw final : juce::AudioPlayHead
{
    std::int64_t at = 0; bool playing = false; double rate = 48000, bpm = 120;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i; i.setIsPlaying (playing); i.setTimeInSamples (at); i.setTimeInSeconds ((double) at / rate); i.setBpm (bpm); const double ppq = (double) at / rate * bpm / 60; i.setPpqPosition (ppq);
        i.setPpqPositionOfLastBarStart (std::floor (ppq / 4) * 4); i.setTimeSignature (TimeSignature { 4, 4 }); return i;
    }
};

struct Result { float in = 0, out = 0; bool finite = true; };
/** Plays bursts through it and measures what goes in and comes out. */
static Result play (juce::AudioPluginInstance& p, Daw& daw, double seconds, int block, bool bypassed = false)
{
    const int channels = std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()); juce::Random r (7); juce::MidiBuffer m; Result result; double in = 0, out = 0;
    for (int done = 0; done < (int) (seconds * daw.rate); done += block)
    {
        juce::AudioBuffer<float> b (channels, block); b.clear();
        for (int i = 0; i < block; ++i)
        {
            const double t = (double) (daw.at + done * (daw.playing ? 0 : 1) + i) / daw.rate, beat = std::fmod (t, 0.25);
            const auto v = (float) (0.4 * std::exp (-beat * 14) * std::sin (6.2831853 * (110 + 55 * (int) (t * 4) % 440) * t)) + 0.02f * (r.nextFloat() - 0.5f);
            for (int c = 0; c < std::min (2, channels); ++c) b.setSample (c, i, v);
        }
        in += std::pow ((double) b.getRMSLevel (0, 0, block), 2) * block;
        if (bypassed) p.processBlockBypassed (b, m); else p.processBlock (b, m);
        for (int c = 0; c < std::min (2, p.getTotalNumOutputChannels()); ++c) for (int i = 0; i < block; ++i) if (! std::isfinite (b.getSample (c, i))) result.finite = false;
        out += std::pow ((double) b.getRMSLevel (std::min (1, channels - 1), 0, block), 2) * block;
        if (daw.playing) daw.at += block;
    }
    result.in = (float) std::sqrt (in / (seconds * daw.rate)); result.out = (float) std::sqrt (out / (seconds * daw.rate)); return result;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; juce::AudioPluginFormatManager formats; juce::addDefaultFormatsToManager (formats);
    for (int a = 1; a < argc; ++a)
    {
        const juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[a]))); juce::OwnedArray<juce::PluginDescription> found;
        for (auto* f : formats.getFormats()) f->findAllTypesForFile (found, file.exists() ? file.getFullPathName() : juce::String (argv[a]));
        check (! found.isEmpty(), "found " + juce::String (argv[a])); if (found.isEmpty()) continue;
        for (double rate : { 44100.0, 48000.0, 96000.0 }) for (int block : { 64, 512, 2048 })
        {
            juce::String error; auto p = formats.createPluginInstance (*found[0], rate, block, error); check (p != nullptr, "loads " + error); if (p == nullptr) break;
            Daw daw; daw.rate = rate; p->setPlayHead (&daw); p->setRateAndBufferSizeDetails (rate, block); p->prepareToPlay (rate, block);
            auto turn = [&] (const char* name, float v) { for (auto* q : p->getParameters()) if (q->getName (64) == name) q->setValueNotifyingHost (v); };
            const auto label = found[0]->pluginFormatName + " " + juce::String (rate) + " Hz, " + juce::String (block) + ": ";
            auto passes = [&] (const Result& x, const juce::String& what) { check (x.finite && x.out > 0.5f * x.in && x.out < 3 * x.in, label + what + "  (in " + juce::String (x.in, 4) + ", out " + juce::String (x.out, 4) + ")"); };
            passes (play (*p, daw, 1, block), "stopped");
            daw.playing = true; passes (play (*p, daw, 20, block), "playing");
            daw.at = (std::int64_t) (4 * rate); passes (play (*p, daw, 3, block), "after a jump back");
            passes (play (*p, daw, 1, block, true), "bypassed"); passes (play (*p, daw, 1, block), "bypass off again");
            juce::MemoryBlock state; p->getStateInformation (state); p->releaseResources(); p->prepareToPlay (rate, block); passes (play (*p, daw, 2, block), "after the DAW restarts it");
            p->setStateInformation (state.getData(), (int) state.getSize()); passes (play (*p, daw, 2, block), "after its settings are restored");
            turn ("Mix", 1.0f); passes (play (*p, daw, 2, block), "Mix at 100"); turn ("Mix", 0.0f); passes (play (*p, daw, 1, block), "Mix at 0");
            daw.playing = false; passes (play (*p, daw, 1, block), "stopped again");
        }
    }
    std::cout << (failures ? "FAILED\n" : "all passed\n"); return failures ? 1 : 0;
}
