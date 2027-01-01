#pragma once
#include "../engine/Engine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

/** Sediment: a glitch effect that remembers the whole song and builds later glitches from earlier moments. */
class SedimentProcessor final : public juce::AudioProcessor
{
public:
    SedimentProcessor();
    ~SedimentProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // for the screen
    juce::AudioProcessorValueTreeState apvts;
    sediment::Params params() const;
    void snapshot (sediment::Snapshot&);
    void lockSlice (std::int64_t start, bool on);
    void chooseSlice (std::int64_t start, bool on);
    void chooseNone();
    void hearSlice (std::int64_t start);
    void forget();                              // empties the memory
    float takePeakIn() { return peakIn.exchange (0.0f); }          // since last asked
    float takePeakOut() { return peakOut.exchange (0.0f); }
    bool isPlaying() const { return playingNow.load(); }
    bool memoryIsSaved() const { return ! unsaved(); }

    // the standalone app plays a file of its own, because it has no DAW to follow
    bool standalone() const { return wrapperType == wrapperType_Standalone || pretendStandalone; }
    juce::String openTrack (const juce::File&); // empty if it worked, otherwise what went wrong
    juce::String saveResult (const juce::File&);
    void setPlaying (bool p) { trackPlaying.store (p); }
    void jumpTo (std::int64_t sample) { trackPosition.store (juce::jlimit<std::int64_t> (0, std::max (0, track.getNumSamples() - 1), sample)); }
    std::int64_t trackLength() const { return track.getNumSamples(); }
    juce::String trackName() const { return trackFile.getFileNameWithoutExtension(); }
    bool pretendStandalone = false;             // tests and the snapshot tool only

    static juce::File memoryFolder();
    juce::File memoryFile() const { return memoryFolder().getChildFile (memoryId + ".wav"); }
    bool saveMemoryNow();                       // used by the background thread, and by tests

private:
    struct Keeper;                              // background thread: spare memory for recording, and saving
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void run (juce::AudioBuffer<float>&, float mix, bool returnsOnly);
    void replaceEngine (std::unique_ptr<sediment::Engine>);
    void loadMemory (const juce::ValueTree&);
    void takeId (const juce::String&);
    void releaseId();
    bool unsaved() const;
    bool loadTrack();

    // The audio thread holds this while it runs. Everyone else holds it only to swap a pointer or copy a few lists.
    juce::SpinLock engineLock;
    std::unique_ptr<sediment::Engine> engine;
    juce::CriticalSection engineSwap;           // keeps the engine alive for the background thread
    std::atomic<bool> playingNow { false }; std::atomic<float> peakIn { 0 }, peakOut { 0 };

    juce::String memoryId; std::atomic<std::uint32_t> savedVersion { 0 }; std::atomic<bool> wantSave { false };
    juce::ValueTree waiting;                    // a saved memory that can't be loaded until the sample rate is known

    juce::File trackFile; juce::AudioBuffer<float> track;
    std::atomic<bool> trackPlaying { false }; std::atomic<std::int64_t> trackPosition { 0 };

    std::array<std::atomic<float>*, 22> raw {}; std::array<std::atomic<float>*, 16> rawProtect {};
    std::unique_ptr<Keeper> keeper;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SedimentProcessor)
};
