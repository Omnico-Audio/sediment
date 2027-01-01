#pragma once
#include "Fft.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace sediment
{
/*  How Sediment stays repeatable
    -----------------------------
    Everything is a function of what the song sounds like and the settings, never of where the playhead has been:

      tape      what was heard, filed by song position (looping overwrites, it never appends)
      slices    found from the tape; each decision looks only at the tape around it
      events    every return, planned from the start of the song; each uses slices from earlier in the song only
      sound     each return is rendered from the tape, its event and how far into it we are

    So a loop, a jump and an export give the same returns, as long as Sediment has heard the song up to that point. */

enum class Treatment { crumble, silt, drag, shear, clean };      // clean: all four turned down
/*  Break: ways a return can fail while it plays. One slider sets how many and how badly; the slice and the seed choose which.
    tear    low, middle and high drift apart in time and speed
    stick   one of those bands catches on a fragment and lets go by chance, while the others play on
    rot     the samples are held and rounded in packets, and some packets are lost
    stall   the transport sags, stops and lurches back */
enum Fault : std::uint8_t { faultTear = 1, faultStick = 2, faultRot = 4, faultStall = 8 };
enum { moveRoll, moveReverse, movePitch, moveSpeed };
enum class Arc { rise, tide, steady };             // steady: all of it from the first moment
enum class Timing { grid, follow };

struct Params
{
    float memorySeconds = 180.0f;               // 1..180
    float waitSeconds = 0.25f;                  // 0.1..8: how old a sound must be before it can return
    float recall = 72.0f;                       // -100 contrast .. 100 similar
    float erosion = 34.0f;                      // 0..100
    float often = 62.0f;                        // 0..100
    std::array<float, 4> treat { 60, 45, 30, 25 };
    std::array<float, 4> moves { 35, 25, 25, 15 };                  // chance of each; they stack on the treatment and on each other
    float slow = 0.0f;                          // 0..100: every return plays slower, lower and longer, down to a fifth of its speed
    float breakage = 0.0f;                      // 0..100
    float cut = 40.0f;                          // chance that a return takes the track's place
    std::uint32_t protectedSteps = 0x1111;      // bit per sixteenth of the bar
    Arc arc = Arc::rise;
    float arcSeconds = 300.0f;                  // 60..600
    Timing timing = Timing::grid;
    int seed = 1234;
    bool chosenOnly = false;                    // returns come only from the chosen slices; with none chosen, from all of them

    /** Chosen slices return over and over, so they wear down to this and no further: Erosion still sets how worn they get. */
    float chosenFloor() const { return 1.0f - 0.92f * erosion * 0.01f; }

    bool operator== (const Params& o) const
    {
        return memorySeconds == o.memorySeconds && waitSeconds == o.waitSeconds && recall == o.recall && erosion == o.erosion && often == o.often && treat == o.treat
            && slow == o.slow && breakage == o.breakage && moves == o.moves && cut == o.cut
            && protectedSteps == o.protectedSteps && arc == o.arc && arcSeconds == o.arcSeconds && timing == o.timing && seed == o.seed && chosenOnly == o.chosenOnly;
    }
    bool operator!= (const Params& o) const { return ! (*this == o); }
};

struct Slice
{
    std::int64_t start = 0;
    int frame = 0;                              // analysis frame that found it
    float bright = 0, pitch = 0, tonal = 0, loud = 0;   // 0..1
    float hz = 0, rms = 0;
    float left = 1;                             // what the plan has left of it so far
    bool locked = false, chosen = false;
};

struct Event
{
    std::int64_t at = 0;                        // where it returns
    std::int64_t source = 0;                    // start of the slice it came from
    int sourceLength = 0;                       // samples
    float left = 1;                             // before this return
    float gain = 1, pan = 0;
    Treatment treatment = Treatment::crumble;
    std::uint32_t salt = 0;
    int readable = 0;                           // how far into the tape it may read: never past the moment it returns
    int length = 0;                             // samples it sounds for; 0: as long as its source
    int piece = 0;                              // rolls: samples before it starts again; 0: played once
    float shrink = 1, fade = 1;                 // of each repeat against the one before
    int semitones = 0;
    float pace = 1;                             // from Slow: 1 is its own speed, 0.2 the slowest
    float speedTo = 1;                          // speed it ends at: 0 stops like tape, 2 doubles
    bool reverse = false, cuts = false;
    std::uint8_t faults = 0; float harm = 0, level = 0;      // harm: how badly, 0..1; level: of the slice
};

struct Step { std::int64_t at = 0; std::int32_t bar = 0; std::int32_t inBar = 0; };

/** Where the host is at the start of a block. */
struct Transport
{
    bool playing = false;
    std::int64_t position = 0;                  // samples from the start of the song
    double bpm = 120, ppq = 0, barStartPpq = 0;
    double quartersPerBar = 4;
};

/** What the screen draws, copied out in one go. */
struct Snapshot
{
    std::vector<Slice> slices;
    std::vector<Event> events;
    std::int64_t position = 0, heardUntil = 0;
    double barStart = 0, barLength = 1;         // samples, the bar at the playhead
    std::uint32_t take = 0;
    int chosen = 0;                             // how many slices are chosen, heard yet or not
    bool full = false;
    double sampleRate = 48000;
};

class Engine
{
public:
    static constexpr int maxMinutes = 20;
    static constexpr int maxSlices = 12000, maxEvents = 24000, maxSteps = 24000, maxLocks = 256;

    explicit Engine (double sampleRate);
    ~Engine();
    Engine (const Engine&) = delete;
    Engine& operator= (const Engine&) = delete;

    double sampleRate() const { return sr; }
    int latency() const { return lat; }

    /** Audio thread. In place, stereo. mix 0..1: up to the middle returns are added, past it the track gives way to them while they
        sound, and never otherwise. returnsOnly leaves the track out. Never allocates unless offline is true. */
    void process (float* left, float* right, int numSamples, const Transport&, const Params&, float mix, bool offline, bool returnsOnly = false);

    /** Not on the audio thread: tops up spare memory so that process() has some to use. */
    void topUp();

    /** Teach it audio without playing it (loading a saved memory, or a file in the standalone app). Not while process() runs. */
    void learn (const float* left, const float* right, std::int64_t position, int numSamples, const Transport&, const Params&);

    /** Finish planning everything heard so far. learn() and process() keep this up to date by themselves. */
    void planAll (const Params&);

    // Locks, by slice start. Safe to call from one other thread; taken up by the next block.
    void requestLock (std::int64_t sliceStart, bool on);
    void setLocks (const std::vector<std::int64_t>&);           // not while process() runs
    std::vector<std::int64_t> locks() const;

    // Chosen slices, the same way. They count only while Params::chosenOnly is on. Like locked ones, they outlive the memory.
    void requestChoice (std::int64_t sliceStart, bool on);
    void requestNoChoices();
    void setChoices (const std::vector<std::int64_t>&);         // not while process() runs
    std::vector<std::int64_t> choices() const;

    /** Plays one slice by itself, for [Hear]. Safe from one other thread. */
    void requestHear (std::int64_t sliceStart) { hearRequest.store (sliceStart); }

    /** Quick enough (tens of microseconds) to do while holding the lock that process() runs under. */
    void fillSnapshot (Snapshot&) const;
    static void prepare (Snapshot&);

    // Reading the state directly: tests, the command-line renderer and saving. Not while process() runs.
    const std::vector<Slice>& slices() const { return sl; }
    const std::vector<Event>& events() const { return ev; }
    const std::vector<Step>& steps() const { return st; }
    std::uint32_t take() const;
    std::int64_t heardUntil() const { return heardEnd; }
    bool heard (std::int64_t hop) const { return hop >= 0 && hop < maxHops && hopHeard[(size_t) hop] != 0; }
    int hopSize() const { return H; }
    void readTape (std::int64_t position, float* left, float* right, int numSamples) const;
    std::vector<std::pair<std::int64_t, std::int64_t>> heardRuns() const;    // [from, to) in samples
    void setSteps (const std::vector<Step>&);                               // before learn(), when loading
    std::uint32_t tapeVersion() const { return version.load(); }

private:
    struct Chunk { std::vector<float> l, r; };
    struct Voice
    {
        bool on = false; Event e; int n = 0, length = 0; bool preview = false;
        float a = 1, lpL = 0, lpR = 0, lp2L = 0, lp2R = 0;
        int in = 0, piece = 0; double phase = 0, span = 0, rate = 1; float level = 1;     // of the repeat being played
        // faults
        float speed = 1; double stuckAt = 0; int stuckN = 0, stuckLength = 0, stuckTurn = 0, waitForStick = 0, held = 0;
        float bandLow[2][2] {}, bandHigh[2][2] {}, heldL = 0, heldR = 0;
    };
    struct Segment { std::int64_t position; int length; bool playing; };

    // tape
    void write (const float*, const float*, std::int64_t position, int n, bool offline);
    float tapeAt (std::int64_t position, int channel) const
    {
        if (position < 0) return 0.0f;
        const auto c = (size_t) (position / chunkSize);
        if (c >= tape.size() || ! tape[c]) return 0.0f;
        return (channel ? tape[c]->r : tape[c]->l)[(size_t) (position % chunkSize)];
    }

    // analysis
    void analyseTo (std::int64_t head);
    void spectrum (std::int64_t frame, std::vector<float>& out);
    void decide (std::int64_t frame);
    bool describe (std::int64_t frame, Slice&);
    void changed (std::int64_t from);

    // plan
    void addSteps (const Transport&, std::int64_t position, int n);
    void planTo (std::int64_t end);
    void planOne (std::int64_t at, std::int32_t keyA, std::int32_t keyB, const Slice* target, double unit, double room);
    void addMoves (Event&, const Slice& from, const Slice& target, std::int32_t keyA, std::int32_t keyB, double unit, double room) const;
    float levelAt (std::int64_t) const;
    float arcAt (std::int64_t at) const;
    int firstSliceAtOrAfter (std::int64_t) const;
    struct Marks                                // slices the user has marked, by start
    {
        std::array<std::int64_t, maxLocks> at {}; int n = 0;
        bool has (std::int64_t s) const { return std::find (at.begin(), at.begin() + n, s) != at.begin() + n; }
        void set (std::int64_t s, bool on);
        void setAll (const std::vector<std::int64_t>&);
        std::vector<std::int64_t> list() const { return { at.begin(), at.begin() + n }; }
    };
    void mark (Slice& s) const { s.locked = locked.has (s.start); s.chosen = chosen.has (s.start); }
    void request (std::int64_t);
    void applyMarks();
    bool choosing() const { return par.chosenOnly && chosen.n > 0; }
    void wear (Slice&) const;

    // sound
    void render (std::int64_t position, float* l, float* r, float* duck, float* under, int n);
    void renderVoice (Voice&, float* l, float* r, float* duck, float* under, int n);
    void startPiece (Voice&, int length) const;
    void startVoice (const Event&, int skip);
    int voiceLength (const Event&) const;
    void rebuildVoices (std::int64_t position);

    const double sr;
    const int k, N, H, D, slop, lat;                  // rate multiple, frame, hop, description window, latency
    const int chunkSize;
    const std::int64_t maxSamples; const int maxHops;

    std::vector<std::unique_ptr<Chunk>> tape;
    static constexpr int spareCount = 16;
    std::array<std::atomic<Chunk*>, spareCount> spares {};

    std::vector<std::uint8_t> hopHeard, frameDone;
    std::vector<float> flux, energy;            // per frame, per hop
    std::int64_t runStart = 0, writeHead = -1, nextFrame = 0, nextDecision = 0, heardEnd = 0, decidedEnd = 0;
    std::atomic<std::uint32_t> version { 0 };

    Fft fft, longFft;
    std::vector<float> window, spec, prevSpec;
    std::int64_t prevSpecFrame = -10;

    std::vector<Slice> sl;
    std::vector<Event> ev;
    std::vector<Step> st;
    Marks locked, chosen;
    std::int64_t planned = 0;                   // everything before this is planned
    Params par; bool dirty = true; int sinceReplan = 1 << 20;

    std::array<Voice, 48> voices;
    std::vector<Segment> segs; int segHead = 0, segCount = 0;
    std::vector<float> delayL, delayR; int delayPos = 0;
    std::int64_t outPosition = -1; bool outPlaying = false;
    std::vector<float> wetL, wetR, duck, under;     // how much of the track is left: by returns that cut in, by the others
    float mixNow = -1, onlyNow = -1;

    std::atomic<std::int64_t> hearRequest { -1 };
    static constexpr int markQueue = 64;        // each request: 0 forgets the choices, otherwise 2 * (start + 1), plus 1 for a choice, negative for off
    std::array<std::atomic<std::int64_t>, markQueue> markRequests; std::atomic<int> markWrite { 0 }; int markRead = 0;
    double barStart = 0, barLength = 1;
};
} // namespace sediment
