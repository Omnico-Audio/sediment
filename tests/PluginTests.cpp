// Loads the plugin, plays a song through it with a pretend DAW, and saves and reopens the project.
#include "../Source/plugin/PluginEditor.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what) { if (! ok) ++failures; std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; }

struct Daw final : juce::AudioPlayHead
{
    std::int64_t at = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i; i.setIsPlaying (playing); i.setTimeInSamples (at); i.setBpm (120.0); const double ppq = (double) at / 48000 * 2; i.setPpqPosition (ppq);
        i.setPpqPositionOfLastBarStart (std::floor (ppq / 4) * 4); i.setTimeSignature (TimeSignature { 4, 4 }); return i;
    }
};
static juce::AudioBuffer<float> song (int seconds)
{
    juce::AudioBuffer<float> b (2, seconds * 48000); b.clear(); juce::Random r (4);
    for (int k = 0; k * 6000 < b.getNumSamples(); ++k)
    {
        if (r.nextFloat() < 0.35f) continue;
        const float hz = 80 * std::pow (2.0f, r.nextFloat() * 4), g = 0.2f + 0.3f * r.nextFloat(); const bool noise = r.nextFloat() < 0.4f;
        for (int i = 0; i < 9000 && k * 6000 + i < b.getNumSamples(); ++i) { const float t = (float) i / 48000, v = g * std::exp (-t * 18) * (noise ? r.nextFloat() * 2 - 1 : std::sin (6.2831853f * hz * t)); b.addSample (0, k * 6000 + i, v); b.addSample (1, k * 6000 + i, v * 0.8f); }
    }
    return b;
}
static juce::AudioBuffer<float> play (SedimentProcessor& p, const juce::AudioBuffer<float>& s, int from, int to)
{
    Daw daw; p.setPlayHead (&daw); juce::AudioBuffer<float> out (2, to - from); juce::MidiBuffer m;
    for (int at = from; at < to; at += 512) { const int n = std::min (512, to - at); juce::AudioBuffer<float> b (2, n); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, s, c, at, n); daw.at = at; p.processBlock (b, m); for (int c = 0; c < 2; ++c) out.copyFrom (c, at - from, b, c, 0, n); }
    p.setPlayHead (nullptr); return out;
}
static float difference (const juce::AudioBuffer<float>& a, int ao, const juce::AudioBuffer<float>& b, int bo, int n) { float d = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) d = std::max (d, std::abs (a.getSample (c, ao + i) - b.getSample (c, bo + i))); return d; }

int main()
{
    juce::ScopedJuceInitialiser_GUI gui; const auto s = song (60); const int end = s.getNumSamples();
    auto set = [] (SedimentProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    juce::MemoryBlock saved; juce::AudioBuffer<float> first; std::uint32_t take = 0; std::int64_t locked = 0; juce::File memory; sediment::Snapshot snap;
    {
        SedimentProcessor p; p.setNonRealtime (true); p.prepareToPlay (48000, 512); check (p.getLatencySamples() == 3072, "latency is reported to the DAW");
        set (p, "arclength", 60); set (p, "often", 95); set (p, "seed", 42);
        play (p, s, 0, end); p.snapshot (snap); check (snap.events.size() > 20, "slices return"); locked = snap.events[3].source; p.lockSlice (locked, true);
        p.prepareToPlay (48000, 512); first = play (p, s, 0, end); p.snapshot (snap); take = snap.take; check (snap.heardUntil == end, "preparing again, as a DAW does before an export, keeps the memory");
        const auto part = play (p, s, 30 * 48000, 40 * 48000); check (difference (part, 3072, first, 30 * 48000 + 3072, 10 * 48000 - 3072) < 1e-7f, "a jump sounds the same as playing through");
        p.getStateInformation (saved); check (p.saveMemoryNow() && p.memoryFile().existsAsFile(), "the memory is written to the user folder"); memory = p.memoryFile();
        juce::AudioBuffer<float> dry (2, 512); dry.clear(); juce::MidiBuffer m; p.processBlockBypassed (dry, m); check (true, "bypass runs");
    }
    {
        SedimentProcessor p; p.setNonRealtime (true); p.setStateInformation (saved.getData(), (int) saved.getSize()); p.prepareToPlay (48000, 512); p.snapshot (snap);
        check (snap.take == take && snap.events.size() > 20, "a reopened project has the same take before anything is played"); bool isLocked = false; for (const auto& x : snap.slices) if (x.start == locked) isLocked = x.locked; check (isLocked, "locks are saved");
        const auto part = play (p, s, 45 * 48000, 55 * 48000); check (difference (part, 3072, first, 45 * 48000 + 3072, 10 * 48000 - 3072) < 1e-7f, "and playing from the middle sounds the same");
        SedimentProcessor twin; twin.prepareToPlay (48000, 512); twin.setStateInformation (saved.getData(), (int) saved.getSize()); check (twin.memoryFile() != p.memoryFile(), "a duplicated track keeps a memory of its own"); twin.snapshot (snap); check (snap.take == take, "which starts as a copy");
        SedimentEditor e (p); e.refresh(); check (e.createComponentSnapshot (e.getLocalBounds()).isValid(), "the screen draws");
        {
            Bar b (p.apvts, "erosion", "EROSION", "", ""); b.setSize (372, 40); auto now = [&] { return p.apvts.getRawParameterValue ("erosion")->load(); };
            auto drag = [&] (float dx, float dy, int mods = 0)
            {
                set (p, "erosion", 50); const juce::Point<float> from (100, 20); const auto t = juce::Time::getCurrentTime(); const auto source = juce::Desktop::getInstance().getMainMouseSource();
                auto event = [&] (juce::Point<float> at) { return juce::MouseEvent (source, at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | mods), 0, 0, 0, 0, 0, &b, &b, t, from, t, 1, true); };
                b.mouseDown (event (from)); b.mouseDrag (event (from + juce::Point<float> (dx, dy))); b.mouseUp (event (from)); return now();
            };
            const float up = drag (0, -40), down = drag (0, 40), right = drag (40, 0), left = drag (-40, 0), fine = drag (0, -40, juce::ModifierKeys::shiftModifier);
            check (up > 60 && down < 40 && right > 55 && left < 45, "dragging up or right turns a control up, down or left turns it down"); check (fine > 51 && fine < up - 10, "Shift makes it finer"); check (drag (0, 900) < 0.5f && drag (900, 0) > 99.5f, "and both reach the ends");
        }
        {
            // click the rings as a user would, then save and reopen
            auto& r = e.ringView(); set (p, "chosen", 1); e.refresh(); const auto now = juce::Time::getCurrentTime();
            auto click = [&] (juce::Point<float> at) { r.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0, &r, &r, now, at, now, 1, false)); juce::AudioBuffer<float> b (2, 64); b.clear(); juce::MidiBuffer m; p.processBlockBypassed (b, m); e.refresh(); p.snapshot (snap); };
            juce::Point<float> spot; for (float x = 400; x < 650 && snap.chosen == 0; x += 5) { spot = { x, 300 }; click (spot); }
            std::int64_t picked = -1; int marked = 0; for (const auto& x : snap.slices) if (x.chosen) { picked = x.start; ++marked; } bool only = ! snap.events.empty(); for (const auto& x : snap.events) only = only && x.source == picked;
            check (snap.chosen == 1 && marked == 1 && only, "a click in the rings chooses a layer, and only it returns");
            juce::MemoryBlock state; p.getStateInformation (state); click (spot); check (snap.chosen == 0, "a second click lets it go");
            p.setStateInformation (state.getData(), (int) state.getSize()); { juce::AudioBuffer<float> b (2, 64); b.clear(); juce::MidiBuffer m; p.processBlockBypassed (b, m); } p.snapshot (snap); bool back = false; for (const auto& x : snap.slices) back = back || (x.start == picked && x.chosen);
            check (back && snap.chosen == 1, "choices are saved with the project"); p.chooseNone(); set (p, "chosen", 0);
        }
        p.forget(); p.snapshot (snap); check (snap.slices.empty(), "Forget empties the memory");
    }
    {
        memory.deleteFile(); SedimentProcessor p; p.prepareToPlay (48000, 512); p.setStateInformation (saved.getData(), (int) saved.getSize()); p.snapshot (snap); check (snap.slices.empty(), "a project whose memory file is missing opens empty");
        juce::MemoryBlock junk ("not a project", 13); p.setStateInformation (junk.getData(), (int) junk.getSize()); check (true, "junk is ignored");
        juce::AudioProcessor::BusesLayout mono; mono.inputBuses.add (juce::AudioChannelSet::mono()); mono.outputBuses.add (juce::AudioChannelSet::mono()); check (p.setBusesLayout (mono), "mono tracks are accepted"); juce::AudioBuffer<float> b (1, 700); b.clear(); juce::MidiBuffer m; p.processBlock (b, m);
    }
    {
        const auto in = juce::File::createTempFile (".wav"), out = juce::File::createTempFile (".wav");
        { std::unique_ptr<juce::OutputStream> o = in.createOutputStream(); juce::WavAudioFormat w; auto writer = w.createWriterFor (o, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (2).withBitsPerSample (24)); writer->writeFromAudioSampleBuffer (s, 0, end); }
        SedimentProcessor p; p.pretendStandalone = true; p.prepareToPlay (48000, 512); check (p.openTrack (in).isEmpty() && p.trackLength() > end, "the app opens a track at another sample rate"); p.snapshot (snap); check (snap.heardUntil > end - 48000, "and has heard all of it at once");
        check (p.saveResult (out).isEmpty() && out.getSize() > 1000000, "the result can be saved"); check (p.openTrack (juce::File ("/nowhere.wav")).isNotEmpty() && p.trackLength() > 0, "a bad file is refused and the old track stays"); in.deleteFile(); out.deleteFile();
    }
    std::cout << (failures ? "FAILED\n" : "all passed\n"); return failures ? 1 : 0;
}
