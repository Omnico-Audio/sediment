#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <set>

using namespace sediment;

namespace
{
juce::CriticalSection idLock;
std::set<juce::String>& idsInUse() { static std::set<juce::String> ids; return ids; }

enum { pMemory, pRecall, pErosion, pOften, pMix, pCrumble, pSilt, pDrag, pShear, pArc, pArcLength, pTiming, pRoll, pReverse, pPitch, pSpeed, pCut, pWait, pOnly, pSlow, pBreak, pChosen };
const char* const ids[] = { "memory", "recall", "erosion", "often", "mix", "crumble", "silt", "drag", "shear", "arc", "arclength", "timing", "roll", "reverse", "pitch", "speed", "cut", "wait", "only", "slow", "break", "chosen" };
} // namespace

struct SedimentProcessor::Keeper final : juce::Thread
{
    explicit Keeper (SedimentProcessor& p) : juce::Thread ("Sediment memory"), owner (p) { startThread (juce::Thread::Priority::background); }
    void run() override
    {
        while (! threadShouldExit())
        {
            { const juce::ScopedLock sl (owner.engineSwap); if (owner.engine) owner.engine->topUp(); }
            // save once the song has stopped changing what is remembered
            if (owner.wantSave.load())
            {
                std::uint32_t now = 0;
                { const juce::ScopedLock sl (owner.engineSwap); if (owner.engine) now = owner.engine->tapeVersion(); }
                if (now == lastSeen && ++still > 20) { if (owner.saveMemoryNow()) owner.wantSave = false; still = 0; }
                if (now != lastSeen) { lastSeen = now; still = 0; }
            }
            wait (50);
        }
    }
    SedimentProcessor& owner; std::uint32_t lastSeen = 0; int still = 0;
};

juce::AudioProcessorValueTreeState::ParameterLayout SedimentProcessor::layout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto number = [&] (const char* id, const char* name, float lo, float hi, float step, float start, std::function<String (float)> text)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, step), start,
               AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
    };
    auto time = [] (float s) { const int t = roundToInt (s); return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2); };
    auto percent = [] (float v) { return String (roundToInt (v)) + "%"; };
    {
        NormalisableRange<float> memory (1, 180, 1), wait (0.1f, 8.0f, 0.05f); memory.setSkewForCentre (20.0f); wait.setSkewForCentre (1.0f);
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "memory", 1 }, "Memory", memory, 180.0f, AudioParameterFloatAttributes().withStringFromValueFunction ([time] (float v, int) { return v < 59.5f ? String (roundToInt (v)) + " s" : time (v); })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wait", 1 }, "Wait", wait, 0.25f, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, v < 1.0f ? 2 : 1) + " s"; })));
    }
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "only", 1 }, "Returns only", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "chosen", 1 }, "Chosen layers only", false));
    number ("recall", "Recall", -100, 100, 1, 72, [] (float v) { const int r = roundToInt (v); return r > 8 ? "similar " + String (r) : r < -8 ? "contrast " + String (-r) : String ("anything"); });
    number ("erosion", "Erosion", 0, 100, 1, 34, percent);
    number ("often", "How often", 0, 100, 1, 62, percent);
    number ("mix", "Mix", 0, 100, 1, 50, percent);
    number ("crumble", "Crumble", 0, 100, 1, 60, percent);
    number ("silt", "Silt", 0, 100, 1, 45, percent);
    number ("drag", "Drag", 0, 100, 1, 30, percent);
    number ("shear", "Shear", 0, 100, 1, 25, percent);
    number ("roll", "Roll", 0, 100, 1, 35, percent);
    number ("reverse", "Reverse", 0, 100, 1, 25, percent);
    number ("pitch", "Pitch", 0, 100, 1, 25, percent);
    number ("speed", "Speed", 0, 100, 1, 15, percent);
    number ("slow", "Slow", 0, 100, 1, 0, [] (float v) { return v < 0.5f ? String ("off") : String (roundToInt (100.0f - 0.8f * v)) + "% speed"; });
    number ("break", "Break", 0, 100, 1, 40, percent);
    number ("cut", "Cut in", 0, 100, 1, 40, percent);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "arc", 1 }, "Arc", StringArray { "Rise", "Tide", "Steady" }, 2));
    number ("arclength", "Arc length", 60, 600, 15, 300, time);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "timing", 1 }, "Timing", StringArray { "Grid", "Follow" }, 0));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "seed", 1 }, "Seed", 0, 9999, 1234));
    for (int i = 0; i < 16; ++i)
        l.add (std::make_unique<AudioParameterBool> (ParameterID { "protect" + String (i + 1), 1 }, "Protect step " + String (i + 1), i % 4 == 0));
    return l;
}

SedimentProcessor::SedimentProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SEDIMENT", layout())
{
    for (size_t i = 0; i < raw.size(); ++i) raw[i] = apvts.getRawParameterValue (ids[i]);
    for (size_t i = 0; i < 16; ++i) rawProtect[i] = apvts.getRawParameterValue ("protect" + juce::String ((int) i + 1));
    takeId (juce::Uuid().toString());
    keeper = std::make_unique<Keeper> (*this);
}

SedimentProcessor::~SedimentProcessor()
{
    keeper->stopThread (20000);
    if (wantSave.load()) saveMemoryNow();       // closed straight after saving the project
    releaseId();
}

Params SedimentProcessor::params() const
{
    Params p; auto v = [&] (int i) { return raw[(size_t) i]->load(); };
    p.memorySeconds = v (pMemory); p.waitSeconds = v (pWait); p.recall = v (pRecall); p.erosion = v (pErosion); p.often = v (pOften);
    p.treat = { v (pCrumble), v (pSilt), v (pDrag), v (pShear) };
    p.moves = { v (pRoll), v (pReverse), v (pPitch), v (pSpeed) }; p.cut = v (pCut); p.slow = v (pSlow); p.breakage = v (pBreak);
    p.arc = (Arc) juce::jlimit (0, 2, juce::roundToInt (v (pArc))); p.arcSeconds = v (pArcLength);
    p.timing = v (pTiming) > 0.5f ? Timing::follow : Timing::grid;
    p.seed = (int) std::lround (apvts.getRawParameterValue ("seed")->load());
    p.chosenOnly = v (pChosen) > 0.5f;
    p.protectedSteps = 0;
    for (size_t i = 0; i < 16; ++i) if (rawProtect[i]->load() > 0.5f) p.protectedSteps |= 1u << i;
    return p;
}

bool SedimentProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto in = b.getMainInputChannelSet(), out = b.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
}

void SedimentProcessor::replaceEngine (std::unique_ptr<Engine> e)
{
    const juce::ScopedLock keep (engineSwap);
    { const juce::SpinLock::ScopedLockType sl (engineLock); std::swap (engine, e); }
    // the old one is freed here, outside the audio thread's lock
}

void SedimentProcessor::prepareToPlay (double rate, int)
{
    // The same rate again (a DAW does this before an export) keeps the memory: that is what makes the export match.
    if (engine == nullptr || engine->sampleRate() != rate)
    {
        auto e = std::make_unique<Engine> (rate);
        if (engine) e->setLocks (engine->locks());
        replaceEngine (std::move (e)); savedVersion = 0;
        if (waiting.isValid()) { const auto w = waiting; waiting = {}; loadMemory (w); }
        if (standalone() && trackFile != juce::File()) loadTrack();
    }
    setLatencySamples (engine->latency());
}

void SedimentProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) { run (b, raw[pMix]->load() * 0.01f, raw[pOnly]->load() > 0.5f); }
void SedimentProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&) { run (b, 0.0f, false); }

void SedimentProcessor::run (juce::AudioBuffer<float>& buffer, float mix, bool returnsOnly)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), channels = buffer.getNumChannels();
    if (n == 0 || channels == 0) return;
    const juce::SpinLock::ScopedLockType sl (engineLock);
    if (engine == nullptr) return;

    Transport t;
    if (standalone())
    {
        // our own transport, at 120 BPM: with Follow, the tempo only sets how long one ring is
        const auto length = (std::int64_t) track.getNumSamples(); auto at = trackPosition.load();
        t.playing = trackPlaying.load() && length > 0;
        t.position = at; t.bpm = 120; t.ppq = (double) at / engine->sampleRate() * 2.0; t.barStartPpq = std::floor (t.ppq / 4.0) * 4.0;
        buffer.clear();
        if (t.playing)
        {
            const int m = (int) std::min<std::int64_t> (n, length - at);
            for (int c = 0; c < std::min (channels, 2); ++c) if (m > 0) buffer.copyFrom (c, 0, track, c, (int) at, m);
            auto expected = at; trackPosition.compare_exchange_strong (expected, at + n);       // a jump made meanwhile wins
            if (at + n >= length + engine->latency()) trackPlaying = false;
        }
    }
    else if (auto* head = getPlayHead())
        if (const auto p = head->getPosition())
        {
            const auto samples = p->getTimeInSamples();
            t.playing = p->getIsPlaying() && samples.hasValue(); t.position = samples.orFallback (0);
            t.bpm = p->getBpm().orFallback (120.0); if (t.bpm < 1.0) t.bpm = 120.0;
            t.ppq = p->getPpqPosition().orFallback ((double) t.position / engine->sampleRate() * t.bpm / 60.0);
            const auto sig = p->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature { 4, 4 });
            t.quartersPerBar = juce::jlimit (0.25, 16.0, 4.0 * sig.numerator / std::max (1, sig.denominator));
            t.barStartPpq = p->getPpqPositionOfLastBarStart().orFallback (std::floor (t.ppq / t.quartersPerBar) * t.quartersPerBar);
        }
    playingNow = t.playing;
    auto meter = [&] (std::atomic<float>& to) { const float now = buffer.getMagnitude (0, n); if (now > to.load()) to.store (now); };
    meter (peakIn);

    auto* l = buffer.getWritePointer (0);
    if (channels > 1) engine->process (l, buffer.getWritePointer (1), n, t, params(), mix, isNonRealtime(), returnsOnly);
    else
    {
        // mono: the engine works in stereo, so give it two copies and fold the result
        float r[512];
        for (int o = 0; o < n; o += 512)
        {
            const int m = std::min (512, n - o); std::copy (l + o, l + o + m, r); auto u = t; u.position += o;
            u.ppq += (double) o / engine->sampleRate() * t.bpm / 60.0;
            engine->process (l + o, r, m, u, params(), mix, isNonRealtime(), returnsOnly);
            for (int i = 0; i < m; ++i) l[o + i] = 0.5f * (l[o + i] + r[i]);
        }
    }
    meter (peakOut);
}

//======================================================================================= screen
void SedimentProcessor::snapshot (Snapshot& s) { const juce::SpinLock::ScopedLockType sl (engineLock); if (engine) engine->fillSnapshot (s); }
void SedimentProcessor::lockSlice (std::int64_t start, bool on) { const juce::SpinLock::ScopedLockType sl (engineLock); if (engine) engine->requestLock (start, on); updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
void SedimentProcessor::chooseSlice (std::int64_t start, bool on) { { const juce::SpinLock::ScopedLockType sl (engineLock); if (engine) engine->requestChoice (start, on); } updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
void SedimentProcessor::chooseNone() { { const juce::SpinLock::ScopedLockType sl (engineLock); if (engine) engine->requestNoChoices(); } updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
void SedimentProcessor::hearSlice (std::int64_t start) { const juce::SpinLock::ScopedLockType sl (engineLock); if (engine) engine->requestHear (start); }
void SedimentProcessor::forget()
{
    if (engine == nullptr) return;
    replaceEngine (std::make_unique<Engine> (engine->sampleRate())); savedVersion = 0; wantSave = false;
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

//======================================================================================= saving
juce::File SedimentProcessor::memoryFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("inert.studio").getChildFile ("Sediment").getChildFile ("Memory");
}

void SedimentProcessor::takeId (const juce::String& id)
{
    const juce::ScopedLock sl (idLock); releaseId();
    memoryId = idsInUse().count (id) ? juce::Uuid().toString() : id;        // a duplicated track gets a memory of its own
    idsInUse().insert (memoryId);
}
void SedimentProcessor::releaseId() { const juce::ScopedLock sl (idLock); idsInUse().erase (memoryId); }
bool SedimentProcessor::unsaved() const { return engine != nullptr && engine->tapeVersion() != savedVersion.load(); }

bool SedimentProcessor::saveMemoryNow()
{
    const juce::ScopedLock keep (engineSwap);
    if (engine == nullptr || engine->heardUntil() == 0) return true;
    const auto version = engine->tapeVersion();
    if (version == savedVersion.load()) return true;
    const auto file = memoryFile();
    if (! file.getParentDirectory().createDirectory()) return false;
    juce::TemporaryFile temp (file);
    {
        std::unique_ptr<juce::OutputStream> out = temp.getFile().createOutputStream();
        if (out == nullptr) return false;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (engine->sampleRate()).withNumChannels (2).withBitsPerSample (32)
                                                    .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr) return false;
        juce::AudioBuffer<float> b (2, 32768); const auto length = engine->heardUntil();
        for (std::int64_t p = 0; p < length; p += b.getNumSamples())
        {
            const int m = (int) std::min<std::int64_t> (b.getNumSamples(), length - p);
            engine->readTape (p, b.getWritePointer (0), b.getWritePointer (1), m);
            if (! writer->writeFromAudioSampleBuffer (b, 0, m)) return false;
        }
    }
    if (! temp.overwriteTargetFileWithTemporary()) return false;
    savedVersion = version; return true;
}

void SedimentProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("version", JucePlugin_VersionString, nullptr);
    if (standalone()) state.setProperty ("track", trackFile.getFullPathName(), nullptr);
    if (engine != nullptr)
    {
        std::vector<Step> steps; std::vector<std::int64_t> locks, choices; std::vector<std::pair<std::int64_t, std::int64_t>> runs;
        { const juce::SpinLock::ScopedLockType sl (engineLock); steps = engine->steps(); locks = engine->locks(); choices = engine->choices(); runs = engine->heardRuns(); }
        juce::ValueTree m ("MEMORY");
        m.setProperty ("id", memoryId, nullptr); m.setProperty ("rate", engine->sampleRate(), nullptr);
        juce::StringArray a; for (const auto& r : runs) a.add (juce::String (r.first) + "-" + juce::String (r.second)); m.setProperty ("heard", a.joinIntoString (" "), nullptr);
        a.clear(); for (auto x : locks) a.add (juce::String (x)); m.setProperty ("locks", a.joinIntoString (" "), nullptr);
        a.clear(); for (auto x : choices) a.add (juce::String (x)); m.setProperty ("choices", a.joinIntoString (" "), nullptr);
        juce::MemoryOutputStream s; for (const auto& x : steps) { s.writeInt64 (x.at); s.writeInt (x.bar); s.writeInt (x.inBar); }
        m.setProperty ("steps", s.getMemoryBlock().toBase64Encoding(), nullptr);
        state.appendChild (m, nullptr);
        if (unsaved() && ! standalone()) wantSave = true;
    }
    else if (waiting.isValid()) state.appendChild (waiting.createCopy(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void SedimentProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto state = juce::ValueTree::fromXml (*xml);
    const auto memory = state.getChildWithName ("MEMORY").createCopy();
    state.removeChild (state.getChildWithName ("MEMORY"), nullptr);
    const juce::File file (state.getProperty ("track").toString().isEmpty() ? juce::File() : juce::File (state.getProperty ("track").toString()));
    apvts.replaceState (state);
    if (standalone()) { if (file.existsAsFile()) openTrack (file); return; }
    if (! memory.isValid()) return;
    if (engine == nullptr) { waiting = memory; return; }
    loadMemory (memory);
}

void SedimentProcessor::loadMemory (const juce::ValueTree& m)
{
    const auto id = m.getProperty ("id").toString();
    if (! juce::Uuid (id).toString().equalsIgnoreCase (id)) return;         // not one of our names, so not one of our files
    auto starts = [&m] (const char* name) { std::vector<std::int64_t> v; for (const auto& s : juce::StringArray::fromTokens (m.getProperty (name).toString(), " ", "")) if (s.isNotEmpty()) v.push_back (s.getLargeIntValue()); return v; };
    const auto locks = starts ("locks"); auto choices = starts ("choices");
    if (std::abs ((double) m.getProperty ("rate") - engine->sampleRate()) >= 0.5) choices.clear();     // they name samples at another rate: nothing would ever match, so nothing would return

    auto e = std::make_unique<Engine> (engine->sampleRate());
    e->setLocks (locks); e->setChoices (choices);
    if (id == memoryId && engine->heardUntil() > 0)     // undo in the DAW, for instance: the memory is already here
    {
        const juce::SpinLock::ScopedLockType sl (engineLock); engine->setLocks (locks); engine->setChoices (choices); return;
    }
    const auto file = memoryFolder().getChildFile (id + ".wav"); bool loaded = false;
    if (std::abs ((double) m.getProperty ("rate") - engine->sampleRate()) < 0.5 && file.existsAsFile())
    {
        juce::WavAudioFormat wav; std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
        if (reader != nullptr && reader->numChannels == 2)
        {
            std::vector<Step> steps; juce::MemoryBlock block; block.fromBase64Encoding (m.getProperty ("steps").toString());
            juce::MemoryInputStream in (block, false); std::int64_t before = -1;
            while (in.getNumBytesRemaining() >= 16) { Step s; s.at = in.readInt64(); s.bar = in.readInt(); s.inBar = in.readInt() & 15; if (s.at > before) steps.push_back (s); before = s.at; }
            e->setSteps (steps);
            juce::AudioBuffer<float> b (2, 32768); const auto p = params();
            for (const auto& run : juce::StringArray::fromTokens (m.getProperty ("heard").toString(), " ", ""))
            {
                const auto from = std::max<std::int64_t> (0, run.upToFirstOccurrenceOf ("-", false, false).getLargeIntValue());
                const auto to = std::min<std::int64_t> (reader->lengthInSamples, run.fromFirstOccurrenceOf ("-", false, false).getLargeIntValue());
                for (auto at = from; at < to; at += b.getNumSamples())
                {
                    const int n = (int) std::min<std::int64_t> (b.getNumSamples(), to - at);
                    if (! reader->read (&b, 0, n, at, true, true)) break;
                    e->learn (b.getReadPointer (0), b.getReadPointer (1), at, n, {}, p); loaded = true;
                }
            }
            e->planAll (p);
        }
    }
    takeId (id);
    const auto version = e->tapeVersion(); const bool same = memoryId == id;
    replaceEngine (std::move (e));
    savedVersion = loaded && same ? version : 0;
}

//======================================================================================= the standalone app's own track
juce::String SedimentProcessor::openTrack (const juce::File& file)
{
    const auto before = trackFile; trackFile = file;
    if (engine == nullptr) return {};           // prepareToPlay loads it
    if (! loadTrack()) { trackFile = before; return "Could not read " + file.getFileName() + ". Try a WAV, AIFF or FLAC file."; }
    return {};
}

bool SedimentProcessor::loadTrack()
{
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (trackFile));
    if (reader == nullptr || reader->lengthInSamples < 1 || reader->sampleRate <= 0) return false;
    const double rate = engine->sampleRate();
    const auto take = (int) std::min<std::int64_t> (reader->lengthInSamples, (std::int64_t) ((Engine::maxMinutes * 60 - 3) * reader->sampleRate));
    juce::AudioBuffer<float> b (2, take); reader->read (&b, 0, take, 0, true, true);
    if (std::abs (reader->sampleRate - rate) > 0.5)
    {
        const double ratio = reader->sampleRate / rate; const int n = (int) (take / ratio) - 8;
        if (n < 1) return false;
        juce::AudioBuffer<float> c (2, n);
        for (int ch = 0; ch < 2; ++ch) { juce::WindowedSincInterpolator i; i.process (ratio, b.getReadPointer (ch), c.getWritePointer (ch), n, take, 0); }
        b = std::move (c);
    }
    auto e = std::make_unique<Engine> (rate); const auto p = params();
    for (int at = 0; at < b.getNumSamples(); at += 32768)
    {
        Transport t; t.playing = true; t.position = at; t.bpm = 120; t.ppq = at / rate * 2.0; t.barStartPpq = std::floor (t.ppq / 4.0) * 4.0;
        e->learn (b.getReadPointer (0, at), b.getReadPointer (1, at), at, std::min (32768, b.getNumSamples() - at), t, p);
    }
    e->planAll (p);
    trackPlaying = false;
    { const juce::ScopedLock keep (engineSwap); const juce::SpinLock::ScopedLockType sl (engineLock); std::swap (track, b); std::swap (engine, e); trackPosition = 0; }
    return true;
}

juce::String SedimentProcessor::saveResult (const juce::File& file)
{
    if (engine == nullptr || track.getNumSamples() == 0) return "Open a track first.";
    const double rate = engine->sampleRate(); Engine e (rate); e.setLocks (engine->locks()); e.setChoices (engine->choices()); const auto p = params(); const float mix = raw[pMix]->load() * 0.01f;
    const int length = track.getNumSamples(), late = e.latency(), tail = (int) (2.5 * rate);
    juce::AudioBuffer<float> all (2, length + late + tail); all.clear();
    for (int c = 0; c < 2; ++c) all.copyFrom (c, 0, track, c, 0, length);
    for (int at = 0; at < all.getNumSamples(); at += 1024)
    {
        const int n = std::min (1024, all.getNumSamples() - at);
        Transport t; t.playing = true; t.position = at; t.bpm = 120; t.ppq = at / rate * 2.0; t.barStartPpq = std::floor (t.ppq / 4.0) * 4.0;
        e.process (all.getWritePointer (0, at), all.getWritePointer (1, at), n, t, p, mix, true, raw[pOnly]->load() > 0.5f);
    }
    const float peak = all.getMagnitude (late, length + tail); if (peak > 0.98f) all.applyGain (0.98f / peak);
    juce::TemporaryFile temp (file);
    {
        std::unique_ptr<juce::OutputStream> out = temp.getFile().createOutputStream();
        if (out == nullptr) return "Could not write to that folder.";
        juce::WavAudioFormat wav; auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (all, late, length + tail)) return "Could not write the file.";
    }
    return temp.overwriteTargetFileWithTemporary() ? juce::String() : juce::String ("Could not write the file.");
}

juce::AudioProcessorEditor* SedimentProcessor::createEditor() { return new SedimentEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SedimentProcessor(); }
