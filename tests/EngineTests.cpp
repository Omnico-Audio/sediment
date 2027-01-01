// The promise under test: the same song and settings give the same returns however the playhead got there.
#include "../Source/engine/Engine.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

using namespace sediment;
// Overlapping returns may be added up in another order, which can move a sample by one rounding step (about -160 dB).
constexpr float rounding = 1.0e-7f;
// After an edit, the engine keeps old samples that differ from the new ones by less than -100 dB.
constexpr float afterEdit = 2.0e-5f;
static int failures = 0, checks = 0;
static void check (bool ok, const std::string& what) { ++checks; if (! ok) ++failures; std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str()); }

struct Song { double rate; double bpm; std::vector<float> l, r; };

static Song makeSong (double rate, double seconds, double bpm, unsigned seed)
{
    Song s { rate, bpm, {}, {} }; const auto n = (size_t) (rate * seconds); s.l.assign (n, 0); s.r.assign (n, 0);
    std::mt19937 g (seed); auto u = [&] { return (float) (g() >> 8) / 16777216.0f; };
    const double step = 15.0 / bpm * rate;
    for (int k = 0; k * step < (double) n; ++k)
    {
        const int kind = k % 4 == 0 ? 0 : k % 4 == 2 ? 1 : u() < 0.35f ? 2 : 3;
        if (kind == 3) continue;
        const auto at = (size_t) (k * step); const float hz = kind == 0 ? 55 : 220 * std::pow (2.0f, (float) (int) (u() * 12) / 12), pan = u(), level = 0.25f + 0.3f * u();
        for (size_t i = 0; i < (size_t) (rate * 0.3) && at + i < n; ++i)
        {
            const float t = (float) (i / rate);
            const float v = level * (kind == 0 ? std::sin (6.2831853f * hz * t) * std::exp (-t * 12) : kind == 1 ? (u() * 2 - 1) * std::exp (-t * 60)
                                                 : (std::fmod (hz * t, 1.0f) * 2 - 1) * std::exp (-t * 9)) * std::min (1.0f, (float) i / 40.0f);
            s.l[at + i] += v * (1 - 0.5f * pan); s.r[at + i] += v * (0.5f + 0.5f * pan);
        }
    }
    return s;
}

/** Plays song samples [from, to) and returns what came out for them (latency removed by playing on, then silence). */
struct Player
{
    Engine& e; const Song& s; Params p; float mix = 0.5f; bool offline = true, only = true; std::vector<float> out;
    std::vector<std::int64_t> where;                                    // song position of each output sample
    std::vector<std::int64_t> queue;
    Player (Engine& en, const Song& so, Params pa) : e (en), s (so), p (pa), queue ((size_t) en.latency(), -1) {}
    void run (std::int64_t from, std::int64_t to, int block)
    {
        std::vector<float> a, b;
        for (auto i = from; i < to;)
        {
            const int n = (int) std::min<std::int64_t> (block, to - i);
            a.resize ((size_t) n); b.resize ((size_t) n);
            for (int j = 0; j < n; ++j) { a[(size_t) j] = s.l[(size_t) (i + j)]; b[(size_t) j] = s.r[(size_t) (i + j)]; queue.push_back (i + j); }
            Transport t; t.playing = true; t.position = i; t.bpm = s.bpm; t.ppq = (double) i / s.rate * s.bpm / 60; t.barStartPpq = std::floor (t.ppq / 4) * 4;
            e.process (a.data(), b.data(), n, t, p, mix, offline, only);
            for (int j = 0; j < n; ++j) { out.push_back (a[(size_t) j]); out.push_back (b[(size_t) j]); where.push_back (queue[out.size() / 2 - 1]); }
            i += n;
        }
    }
};
/** Greatest difference between two runs at the song positions they share, from `skip` output samples in. */
static float difference (const Player& a, const Player& ref, size_t skip, size_t* compared = nullptr)
{
    std::vector<std::int64_t> index (ref.s.l.size(), -1);
    for (size_t i = 0; i < ref.where.size(); ++i) if (ref.where[i] >= 0) index[(size_t) ref.where[i]] = (std::int64_t) i;
    float d = 0; size_t n = 0;
    for (size_t i = skip; i < a.where.size(); ++i)
        if (a.where[i] >= 0 && index[(size_t) a.where[i]] >= 0)
        {
            const auto j = (size_t) index[(size_t) a.where[i]]; ++n;
            d = std::max (d, std::max (std::abs (a.out[2 * i] - ref.out[2 * j]), std::abs (a.out[2 * i + 1] - ref.out[2 * j + 1])));
        }
    if (compared) *compared = n;
    return d;
}

int main (int argc, char** argv)
{
    const std::string part = argc > 1 ? argv[1] : "all";       // grid, follow, moves, rest or all: ctest runs them side by side
    for (const auto timing : { Timing::grid, Timing::follow })
    {
        if (part != "all" && part != (timing == Timing::grid ? "grid" : "follow")) continue;
        const std::string mode = timing == Timing::grid ? "grid: " : "follow: ";
        const Song song = makeSong (48000, 70, 124, 5); const auto end = (std::int64_t) song.l.size();
        Params p; p.arcSeconds = 60; p.often = 90; p.timing = timing; p.waitSeconds = 0.1f; p.slow = timing == Timing::grid ? 70.0f : 0.0f; p.breakage = timing == Timing::grid ? 90.0f : 60.0f; p.moves = { 55, 45, 45, 45 }; p.cut = 50;

        Engine e1 (48000); Player first (e1, song, p); first.run (0, end, 512);
        const auto take = e1.take(); const auto count = e1.events().size();
        std::printf ("%s%zu slices, %zu returns, take %04X\n", mode.c_str(), e1.slices().size(), count, take);
        check (e1.slices().size() > 150 && e1.slices().size() < 700, mode + "attacks are found");
        check (count > 40, mode + "slices return");
        float loudest = 0; for (auto x : first.out) loudest = std::max (loudest, std::abs (x));
        check (loudest > 0.05f && loudest <= 1.0f, mode + "returns can be heard and never exceed full scale");

        { Engine e (48000); Player o (e, song, p); o.run (0, end, 37); check (difference (o, first, 0) < rounding && e.take() == take, mode + "block size makes no difference"); }
        { Engine e (48000); Player o (e, song, p); o.offline = false; std::int64_t i = 0; while (i < end) { const auto n = std::min<std::int64_t> (48000, end - i); o.run (i, i + n, 512); e.topUp(); i += n; }
          check (difference (o, first, 0) < rounding, mode + "real time and export are the same"); }
        { Player again (e1, song, p); again.queue.assign ((size_t) e1.latency(), -1); again.run (0, end, 512);
          check (difference (again, first, (size_t) e1.latency()) < rounding && e1.take() == take, mode + "a second play is the same as the first"); }
        { const auto lo = (std::int64_t) (30.3 * 48000), hi = (std::int64_t) (38.1 * 48000); Player loop (e1, song, p);
          for (int i = 0; i < 4; ++i) { loop.run (lo, hi, 480); }
          loop.run (hi, end, 480); size_t n = 0;
          check (difference (loop, first, (size_t) e1.latency(), &n) < rounding && n > 1000000 && e1.take() == take, mode + "looping a section four times, then playing on, is the same"); }
        { Player jump (e1, song, p); for (double at : { 55.0, 12.345, 41.7, 3.0, 62.2 }) jump.run ((std::int64_t) (at * 48000), (std::int64_t) (at * 48000) + 150001, 256);
          check (difference (jump, first, (size_t) e1.latency()) < rounding, mode + "jumping around lands in the same sound, mid-return included"); }
        { Engine e (48000); std::int64_t i = 0; while (i < end) { const int n = (int) std::min<std::int64_t> (5000, end - i); Transport t; t.playing = true; t.position = i; t.bpm = song.bpm; t.ppq = (double) i / 48000 * song.bpm / 60; t.barStartPpq = std::floor (t.ppq / 4) * 4;
              e.learn (&song.l[(size_t) i], &song.r[(size_t) i], i, n, t, p); i += n; }
          e.planAll (p); check (e.take() == take, mode + "a saved memory gives the same returns"); 
          Player o (e, song, p); o.run (40 * 48000, 50 * 48000, 512); check (difference (o, first, (size_t) e.latency()) < rounding, mode + "and the same sound"); }
        { Engine e (48000); Player o (e, song, p); o.run (45 * 48000, 60 * 48000, 512); const auto partial = e.take(); o.run (0, end, 512);
          check (e.take() == take && partial != take, mode + "hearing the song out of order ends in the same place once it has all been heard"); }
        { Song edited = song; const Song other = makeSong (48000, 70, 124, 99); for (size_t i = 20 * 48000; i < 26 * 48000; ++i) { edited.l[i] = other.l[i]; edited.r[i] = other.r[i]; }
          Engine fresh (48000); Player f (fresh, edited, p); f.run (0, end, 512); Player o (e1, edited, p); o.run (0, end, 512); Player o2 (e1, edited, p); o2.run (0, end, 512);
          check (e1.take() == fresh.take() && difference (o2, f, (size_t) e1.latency()) < afterEdit, mode + "after an edit, one more listen matches a fresh start"); }
        { Engine e (48000); Params q = p; q.seed = 77; Player o (e, song, q); o.run (0, end, 512); check (e.take() != take, mode + "another seed gives another take");
          o.p.seed = p.seed; o.run (0, 512, 512); check (e.take() == take, mode + "going back to a seed brings its take back"); }

        std::printf ("\n");
        Engine e (48000); Player o (e, song, p); o.run (0, end, 512);
        const auto lock = e.events()[5].source; e.requestLock (lock, true); o.run (0, 512, 512);
        bool wornOk = true, gapOk = true, protectedOk = true, lockedOk = true; int lockedReturns = 0;
        for (size_t i = 0; i < e.events().size(); ++i)
        {
            const auto& x = e.events()[i];
            if (x.at - x.source < p.waitSeconds * 48000 - 1) gapOk = false;
            if (timing == Timing::grid) for (const auto& s : e.steps()) if (s.at == x.at && s.inBar % 4 == 0) protectedOk = false;
            if (x.source == lock) { ++lockedReturns; if (x.left != 1.0f) lockedOk = false; }
            for (size_t j = 0; j < i; ++j) if (e.events()[j].source == x.source && x.source != lock && e.events()[j].left <= x.left) wornOk = false;
        }
        check (wornOk, mode + "every return of a slice is more worn than the one before");
        check (gapOk, mode + "nothing returns before the wait is over");
        check (protectedOk, mode + "protected beats are left alone");
        check (lockedOk && lockedReturns > 0, mode + "a locked slice never wears");
        Params m = p; m.memorySeconds = 30; o.p = m; o.run (0, 512, 512); bool windowOk = true;
        for (const auto& x : e.events()) if (x.source != lock && x.at - x.source > 30 * 48000) windowOk = false;
        check (windowOk, mode + "the memory window is respected");
        Params none = p; none.often = 0; Engine quiet (48000); Player dry (quiet, song, none); dry.mix = 0.0f; dry.only = false; dry.run (0, end, 333); float d = 0;
        for (size_t i = 0; i < dry.where.size(); ++i) if (dry.where[i] >= 0) d = std::max (d, std::abs (dry.out[2 * i] - song.l[(size_t) dry.where[i]]));
        check (d == 0.0f, mode + "at Mix 0 the track passes through untouched");
        std::printf ("\n");
    }
    if (part == "all" || part == "moves")
    {   // each move by itself, on whole slices, against the tape
        const Song song = makeSong (48000, 70, 124, 5); const auto end = (std::int64_t) song.l.size();
        Params base; base.arcSeconds = 60; base.often = 90; base.erosion = 0; base.treat = { 0, 0, 0, 0 }; base.moves = { 0, 0, 0, 0 }; base.cut = 0;
        auto wetRun = [&] (Engine& e, const Params& p) { Player o (e, song, p); o.run (0, end, 512); std::vector<float> w ((size_t) end, 0.0f); for (size_t i = 0; i < o.where.size(); ++i) if (o.where[i] >= 0) w[(size_t) o.where[i]] = o.out[2 * i]; return w; };
        // events with nothing else sounding over them
        auto alone = [] (const Engine& e, size_t i) { const auto& v = e.events(); for (size_t j = 0; j < v.size(); ++j) if (j != i && v[j].at < v[i].at + v[i].length && v[j].at + v[j].length > v[i].at) return false; return true; };
        auto alike = [] (const float* a, const float* b, int n, int step) { double x = 0, y = 0, z = 0; for (int i = 0; i < n; ++i) { x += (double) a[i] * b[i * step]; y += (double) a[i] * a[i]; z += (double) b[i * step] * b[i * step]; } return x / std::sqrt (y * z + 1e-20); };

        Engine plain (48000); wetRun (plain, base); const auto takePlain = plain.take(); bool untouched = true;
        for (const auto& x : plain.events()) if (x.piece || x.reverse || x.cuts || x.semitones || x.speedTo != 1.0f || x.treatment != Treatment::clean) untouched = false;
        check (untouched && plain.events().size() > 40, "with everything turned down, slices return whole");
        {
            Params p = base; p.moves = { 60, 60, 60, 60 }; p.cut = 60; Engine e (48000); wetRun (e, p); bool same = e.events().size() == plain.events().size(); int stacked = 0;
            for (size_t i = 0; same && i < e.events().size(); ++i) { const auto& x = e.events()[i]; same = x.at == plain.events()[i].at && x.source == plain.events()[i].source; stacked += (x.piece > 0) + x.reverse + (x.speedTo != 1.0f) > 1; }
            check (same && stacked > 10 && e.take() != takePlain, "moves change how a slice is played, never which one returns or when, and they stack");
        }
        {
            Params p = base; p.moves[moveReverse] = 100; Engine e (48000); const auto w = wetRun (e, p); int seen = 0, good = 0;
            for (size_t i = 0; i < e.events().size(); ++i) { const auto& x = e.events()[i]; if (x.at + x.length >= end || ! alone (e, i)) continue; ++seen; const int n = x.length - 400;
                good += alike (&w[(size_t) x.at + 200], &song.l[(size_t) (x.source + x.length - 200)], n, -1) > 0.85; }
            std::printf ("reverse: %d of %d\n", good, seen); check (seen > 5 && good * 10 >= seen * 9, "a reversed return is its slice backwards, ending on the attack");
        }
        {
            Params p = base; p.slow = 62.5f; Engine e (48000); const auto w = wetRun (e, p); int seen = 0, good = 0; bool same = e.events().size() == plain.events().size(), longer = true;      // half speed
            for (size_t i = 0; i < e.events().size(); ++i) { const auto& x = e.events()[i]; const auto& y = plain.events()[i]; same = same && x.at == y.at && x.source == y.source; longer = longer && x.length >= std::min (192000, 2 * y.length) - 2;
                if (x.at + x.length >= end || ! alone (e, i)) continue; ++seen; std::vector<float> half; const int n = x.length / 2 - 1000; for (int j = 0; j < n; ++j) half.push_back (w[(size_t) (x.at + 200 + 2 * j)]);
                good += alike (half.data(), &song.l[(size_t) x.source + 100], n, 1) > 0.9; }
            std::printf ("slow: %d of %d\n", good, seen); check (same && longer && seen > 3 && good * 10 >= seen * 9, "Slow at half speed plays the same returns at the same moments, half as fast");
        }
        {   // the faults: many seeds at a middle setting, to catch each one striking alone
            const char* const names[] = { "tear", "stick", "rot", "stall" }; int seen[4] {}, changed[4] {}; double level[4] {}; bool still = true, finite = true;
            for (int seed = 1; seed <= 8; ++seed)
            {
                Params q = base; q.seed = seed; Params p = q; p.breakage = 65; Engine whole (48000), e (48000); const auto before = wetRun (whole, q), w = wetRun (e, p); still = still && e.events().size() == whole.events().size();
                for (auto x : w) finite = finite && std::isfinite (x);
                for (size_t i = 0; still && i < e.events().size(); ++i)
                {
                    const auto& x = e.events()[i]; still = x.at == whole.events()[i].at && x.source == whole.events()[i].source; const int n = x.length - 300; if (x.at + x.length >= end || n < 4000 || ! alone (e, i)) continue;
                    for (int f = 0; f < 4; ++f) if (x.faults == (1 << f))
                    {
                        double a = 0, b = 0; for (int k = 0; k < n; ++k) { a += std::pow ((double) before[(size_t) (x.at + 100 + k)], 2); b += std::pow ((double) w[(size_t) (x.at + 100 + k)], 2); }
                        ++seen[f]; level[f] += 10 * std::log10 ((b + 1e-9) / (a + 1e-9)); changed[f] += alike (&w[(size_t) x.at + 100], &before[(size_t) x.at + 100], n, 1) < 0.98;
                    }
                }
            }
            check (still && finite, "Break never moves a return, and the sound stays finite");
            for (int f = 0; f < 4; ++f)
            {
                std::printf ("%s: alone in %d returns, clearly changes %d, level %+.1f dB\n", names[f], seen[f], changed[f], level[f] / std::max (1, seen[f]));
                check (seen[f] > 4 && changed[f] * 2 > seen[f] && std::abs (level[f] / std::max (1, seen[f])) < 6, std::string ("Break: ") + names[f] + " changes the sound and keeps its level");
            }
        }
        {
            Params p = base; p.moves[moveRoll] = 100; Engine e (48000); const auto w = wetRun (e, p); int seen = 0, good = 0, onGrid = 0, total = 0;
            for (size_t i = 0; i < e.events().size(); ++i) { const auto& x = e.events()[i]; ++total; const double steps = x.length / (15.0 / 124 * 48000); onGrid += std::abs (steps - std::round (steps)) < 0.01 && steps < 4.01;
                if (x.at + x.length >= end || ! alone (e, i) || x.shrink < 1.0f || x.piece < 600) continue; ++seen; good += alike (&w[(size_t) x.at + 100], &w[(size_t) (x.at + x.piece) + 100], x.piece - 250, 1) > 0.95; }
            std::printf ("roll: %d of %d\n", good, seen); check (seen > 3 && good == seen && onGrid == total, "a roll repeats its attack and lasts whole sixteenths");
        }
        {
            Params p = base; p.moves[movePitch] = 100; Engine e (48000); wetRun (e, p); int notes = 0; bool ok = true;
            for (const auto& x : e.events()) { const Slice *from = nullptr, *to = nullptr; for (const auto& s : e.slices()) { if (s.start == x.source) from = &s; if (s.start < x.at + 256) to = &s; }
                if (from->tonal > 0.5f && to->tonal > 0.5f) { ++notes; const double off = 12 * std::log2 (from->hz / to->hz) + x.semitones; ok = ok && std::abs (off - 12 * std::round (off / 12)) < 0.51 && std::abs (x.semitones) <= 6; } else ok = ok && std::abs (x.semitones) == 12; }
            check (ok && notes > 3, "pitch lands on the note playing now, or moves by an octave");
        }
        {
            Params p = base; p.cut = 100; Engine e (48000), e2 (48000); Player both (e, song, p), only (e2, song, p); both.only = false; both.run (0, end, 512); only.run (0, end, 512);
            const size_t lat = (size_t) e.latency(); bool gone = true, back = true;
            for (const auto& x : e.events()) if (x.at + x.length < end - 4096) { const auto m = (size_t) (x.at + x.length / 2) + lat; if (std::abs (both.out[2 * m] - only.out[2 * m]) > 1e-6f) gone = false; }
            for (const auto& s : e.steps()) if (s.inBar % 4 == 0 && s.at < end - 4096) { const auto m = (size_t) (s.at + 2) + lat; if (std::abs (both.out[2 * m] - only.out[2 * m] - song.l[(size_t) s.at + 2]) > 1e-6f) back = false; }
            check (gone, "a return that cuts in takes the track's place"); check (back, "and the track is back in full on every protected beat");
        }
        {
            Params p = base; p.moves[moveSpeed] = 100; Engine e (48000); const auto w = wetRun (e, p); bool finite = true; int stops = 0; for (auto x : w) finite = finite && std::isfinite (x); for (const auto& x : e.events()) stops += x.speedTo == 0.0f;
            check (finite && stops > 10 && stops < (int) e.events().size(), "speed slows some to a stop and doubles others");
        }
        std::printf ("\n");
    }
    if (part == "all" || part == "rest")
    {   // chosen slices
        const Song song = makeSong (48000, 40, 124, 5); const auto end = (std::int64_t) song.l.size(); Params p; p.arc = Arc::steady; p.often = 90; p.erosion = 90; p.memorySeconds = 10;
        Engine e (48000); Player o (e, song, p); o.run (0, end, 512); const auto all = e.take(); const auto a = e.slices()[2].start, b = e.slices()[9].start;
        e.requestChoice (a, true); e.requestChoice (b, true); o.run (0, 512, 512); check (e.take() == all, "choosing slices changes nothing while the switch is off");
        o.p.chosenOnly = true; o.run (0, 512, 512); int fromA = 0, fromB = 0, late = 0; bool only = true, after = true, worn = true;
        for (const auto& x : e.events()) { fromA += x.source == a; fromB += x.source == b; only = only && (x.source == a || x.source == b); after = after && x.at - x.source >= p.waitSeconds * 48000 - 1; worn = worn && x.left >= o.p.chosenFloor() - 1e-6f; late += x.at > 30 * 48000; }
        std::printf ("chosen: %d and %d returns, %d in the last ten seconds\n", fromA, fromB, late);
        check (only && fromA * 4 > fromB && fromB * 4 > fromA, "with it on, returns come only from the chosen slices"); check (after, "and never before those have played"); check (late > 3 && worn, "they outlive a short memory and never wear away");
        const auto take = e.take(); Player again (e, song, o.p); again.run (0, end, 512);
        { Engine f (48000); f.setChoices (e.choices()); Player q (f, song, o.p); q.run (0, end, 333); check (f.take() == take && difference (q, again, (size_t) e.latency()) < rounding, "a fresh start with the same choices sounds the same"); }
        e.requestChoice (a, false); o.run (0, 512, 512); only = ! e.events().empty(); for (const auto& x : e.events()) only = only && x.source == b; check (only, "a slice can be let go");
        e.requestNoChoices(); o.run (0, 512, 512); check (e.take() == all, "with none chosen, all of them return again");
    }
    if (part == "all" || part == "rest")
    {   // short pieces: one bar, two bars, a loop, and every Mix setting
        const Song song = makeSong (48000, 8, 120, 11); const std::int64_t bar = 96000; Params p; p.arc = Arc::steady;
        for (const auto timing : { Timing::grid, Timing::follow })
        {
            p.timing = timing; const std::string mode = timing == Timing::grid ? "grid: " : "follow: ";
            Engine e (48000); Player o (e, song, p); o.run (0, 2 * bar, 512); std::int64_t firstAt = 1 << 30; for (const auto& x : e.events()) firstAt = std::min (firstAt, x.at);
            std::printf ("%stwo bars: %zu slices, %zu returns, the first at %.2f s\n", mode.c_str(), e.slices().size(), e.events().size(), (double) firstAt / 48000);
            check (firstAt < bar && e.events().size() >= 5, mode + "returns start within the first bar of a clip");
            bool past = true; for (const auto& x : e.events()) if (x.source + x.readable > x.at) past = false; check (past, mode + "a return never reads sound from after itself");
            Player loop (e, song, p); for (int i = 0; i < 3; ++i) loop.run (0, 2 * bar, 480); check (difference (loop, o, (size_t) e.latency()) < rounding, mode + "a two-bar loop repeats exactly");
            Params m = p; m.memorySeconds = 1; Engine e2 (48000); Player s (e2, song, m); s.run (0, 4 * bar, 512); bool near = true; for (const auto& x : e2.events()) if (x.at - x.source > 48000) near = false;
            check (near && e2.events().size() >= 8, mode + "a one-second memory works");
        }
        bool heard = true; for (float mix : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) for (const auto arc : { Arc::rise, Arc::tide, Arc::steady })
        {
            Params q; q.arc = arc; Engine e (48000); Player o (e, song, q); o.only = false; o.mix = mix; o.run (0, 2 * bar, 512); double in = 0, out = 0;
            for (size_t i = 0; i < o.where.size(); ++i) if (o.where[i] >= 0) { in += std::pow ((double) song.l[(size_t) o.where[i]], 2); out += std::pow ((double) o.out[2 * i], 2); }
            if (out < 0.4 * in) { heard = false; std::printf ("mix %.2f arc %d: %.2f of the track\n", mix, (int) arc, out / in); }
        }
        check (heard, "the track is heard at every Mix and Arc setting, from the first listen");
        std::printf ("\n");
    }
    if (part == "all" || part == "rest") for (double rate : { 44100.0, 88200.0, 96000.0 })
    {
        const Song song = makeSong (rate, 40, 120, 3); Params p; p.arcSeconds = 60; p.often = 100; Engine e (rate); Player o (e, song, p); o.run (0, (std::int64_t) song.l.size(), 512);
        bool clean = true; for (auto x : o.out) if (! std::isfinite (x)) clean = false;
        check (clean && e.events().size() > 10, std::to_string ((int) rate) + " Hz works, latency " + std::to_string (1000.0 * e.latency() / rate).substr (0, 4) + " ms");
    }
    if (part == "all" || part == "rest")
    {   // how long the audio thread could be held up when a setting changes near the end of a long song
        const Song song = makeSong (48000, 600, 128, 8); Params p; Engine e (48000); Player o (e, song, p); o.run (0, (std::int64_t) song.l.size(), 512);
        double worst = 0; for (int i = 0; i < 20; ++i) { o.p.recall = (float) i; const auto t = std::chrono::steady_clock::now(); o.run (500 * 48000, 500 * 48000 + 512, 512); worst = std::max (worst, std::chrono::duration<double> (std::chrono::steady_clock::now() - t).count()); }
        std::printf ("ten-minute song: %zu slices, %zu returns; a changed setting takes up to %.2f ms\n", e.slices().size(), e.events().size(), worst * 1000);
        check (worst < 0.05, "replanning a ten-minute song is quick");
    }
    std::printf ("\n%d of %d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
