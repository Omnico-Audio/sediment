#include "Engine.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sediment
{
namespace
{
constexpr int lookAhead = 6;            // frames after an attack before it is accepted
constexpr int history = 20;             // frames the threshold is measured over
constexpr double maxSliceSeconds = 1.4;
constexpr double maxVoiceSeconds = 4.0;
constexpr float sameSample = 1.0e-5f;   // quieter differences than this don't count as new audio

float rnd (std::int64_t a, std::int64_t b, std::uint32_t c, std::uint32_t d)
{
    auto h = (std::uint64_t) a * 0x9E3779B97F4A7C15ull ^ ((std::uint64_t) b + 0x7F4A7C15ull) * 0xC2B2AE3D27D4EB4Full
           ^ ((std::uint64_t) c * 0x165667B19E3779F9ull) ^ ((std::uint64_t) d * 0x27D4EB2F165667C5ull);
    h ^= h >> 33; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 33; h *= 0xC4CEB9FE1A85EC53ull; h ^= h >> 33;
    return (float) (h >> 40) / 16777216.0f;
}
float clamp01 (float x) { return std::min (1.0f, std::max (0.0f, x)); }
int rateMultiple (double sr) { return sr > 128000 ? 4 : sr > 64000 ? 2 : 1; }
float softClip (float x)                // straight below 0.8, never above 1
{
    const float a = std::abs (x);
    if (a <= 0.8f) return x;
    return std::copysign (0.8f + 0.2f * std::tanh ((a - 0.8f) / 0.2f), x);
}
} // namespace

Engine::Engine (double sampleRate)
    : sr (sampleRate), k (rateMultiple (sampleRate)), N (1024 * k), H (256 * k), D (1536 * k), slop (512 * k), lat (3072 * k),
      chunkSize ((int) sampleRate), maxSamples ((std::int64_t) (maxMinutes * 60 * sampleRate)), maxHops ((int) (maxSamples / H) + 1),
      fft (N), longFft (4096 * k)
{
    tape.resize ((size_t) (maxSamples / chunkSize) + 2);
    hopHeard.assign ((size_t) maxHops, 0); frameDone.assign ((size_t) maxHops, 0);
    flux.assign ((size_t) maxHops, 0.0f); energy.assign ((size_t) maxHops, 0.0f);
    window.resize ((size_t) N);
    for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (2.0 * 3.14159265358979 * i / N);
    spec.assign ((size_t) N / 2, 0.0f); prevSpec.assign ((size_t) N / 2, 0.0f);
    sl.reserve (maxSlices); ev.reserve (maxEvents); st.reserve (maxSteps);
    segs.resize ((size_t) lat + 8);
    segs[0] = { -1, lat, false }; segCount = 1;
    delayL.assign ((size_t) lat, 0.0f); delayR.assign ((size_t) lat, 0.0f);
    wetL.assign (1024, 0.0f); wetR.assign (1024, 0.0f); duck.assign (1024, 1.0f); under.assign (1024, 1.0f);
    for (auto& r : markRequests) r.store (0);
    topUp();
}

Engine::~Engine() { for (auto& s : spares) delete s.exchange (nullptr); }

void Engine::topUp()
{
    for (auto& s : spares)
        if (s.load() == nullptr)
        {
            auto c = std::make_unique<Chunk>();
            c->l.assign ((size_t) chunkSize, 0.0f); c->r.assign ((size_t) chunkSize, 0.0f);
            Chunk* expected = nullptr;
            if (s.compare_exchange_strong (expected, c.get())) c.release();
        }
}

//======================================================================================= tape
void Engine::write (const float* l, const float* r, std::int64_t position, int n, bool offline)
{
    if (position != writeHead)
    {
        runStart = position;
        nextFrame = std::max<std::int64_t> (0, (position - N) / H);
        nextDecision = std::max<std::int64_t> (0, nextFrame - lookAhead);
        prevSpecFrame = -10;
    }
    bool different = false;
    for (int i = 0; i < n;)
    {
        const auto p = position + i;
        const auto c = (size_t) (p / chunkSize); const int o = (int) (p % chunkSize), m = std::min (n - i, chunkSize - o);
        if (! tape[c])
        {
            for (auto& s : spares) if (auto* got = s.exchange (nullptr)) { tape[c].reset (got); break; }
            if (! tape[c] && offline)
            {
                topUp();
                tape[c].reset (spares[0].exchange (nullptr));
            }
        }
        if (! tape[c]) { runStart = p + m; i += m; continue; }     // no memory to hand: leave a gap that is heard next time
        auto* tl = tape[c]->l.data() + o; auto* tr = tape[c]->r.data() + o;
        for (int j = 0; j < m; ++j)
            if (std::abs (tl[j] - l[i + j]) > sameSample || std::abs (tr[j] - r[i + j]) > sameSample)
            {
                tl[j] = l[i + j]; tr[j] = r[i + j]; different = true;
                const auto f1 = (p + j) / H;
                for (auto f = std::max<std::int64_t> (0, f1 - N / H); f <= f1; ++f) frameDone[(size_t) f] = 0;
            }
        i += m;
    }
    writeHead = position + n;
    bool newlyHeard = false;
    for (auto h = position / H; (h + 1) * H <= writeHead; ++h)
        if (! hopHeard[(size_t) h] && runStart <= h * H) { hopHeard[(size_t) h] = 1; newlyHeard = true; }
    if (different || newlyHeard) version.fetch_add (1, std::memory_order_relaxed);
    heardEnd = std::max (heardEnd, writeHead);
}

void Engine::readTape (std::int64_t position, float* l, float* r, int n) const
{
    for (int i = 0; i < n; ++i) { l[i] = tapeAt (position + i, 0); r[i] = tapeAt (position + i, 1); }
}

std::vector<std::pair<std::int64_t, std::int64_t>> Engine::heardRuns() const
{
    std::vector<std::pair<std::int64_t, std::int64_t>> out;
    const auto last = std::min<std::int64_t> (maxHops - 1, heardEnd / H);
    for (std::int64_t h = 0; h <= last; ++h)
        if (hopHeard[(size_t) h])
        {
            if (! out.empty() && out.back().second == h * H) out.back().second += H; else out.push_back ({ h * H, (h + 1) * H });
        }
    return out;
}

//======================================================================================= analysis
void Engine::spectrum (std::int64_t frame, std::vector<float>& out)
{
    if (frame < 0) { std::fill (out.begin(), out.end(), 0.0f); return; }
    for (int i = 0; i < N; ++i)
    {
        fft.re[(size_t) i] = window[(size_t) i] * 0.5f * (tapeAt (frame * H + i, 0) + tapeAt (frame * H + i, 1));
        fft.im[(size_t) i] = 0;
    }
    fft.run();
    const float g = 4.0f / (float) N;
    for (int b = 0; b < N / 2; ++b)
    {
        const float m = g * std::sqrt (fft.re[(size_t) b] * fft.re[(size_t) b] + fft.im[(size_t) b] * fft.im[(size_t) b]);
        out[(size_t) b] = std::log1p (1500.0f * m);
    }
}

void Engine::analyseTo (std::int64_t head)
{
    for (; nextFrame * H + N <= head; ++nextFrame)
    {
        const auto f = nextFrame;
        if (f + N / H >= maxHops) return;
        if (frameDone[(size_t) f]) continue;
        bool ready = true;
        for (auto h = std::max<std::int64_t> (0, f - 1); h < f + N / H; ++h) ready = ready && hopHeard[(size_t) h];
        if (! ready) { flux[(size_t) f] = 0; continue; }
        for (auto h = f; h < f + N / H; ++h)
        {
            float e = 0;
            for (int i = 0; i < H; i += 2) { const float a = tapeAt (h * H + i, 0), b = tapeAt (h * H + i, 1); e += a * a + b * b; }
            e /= (float) H;
            if (energy[(size_t) h] != e) { energy[(size_t) h] = e; changed ((h - 2) * H); }
        }
        if (prevSpecFrame != f - 1) spectrum (f - 1, prevSpec);
        spectrum (f, spec);
        float sum = 0; const int top = std::min (N / 2, (int) (16000.0 * N / sr));
        for (int b = 1; b < top; ++b) sum += std::max (0.0f, spec[(size_t) b] - prevSpec[(size_t) b]);
        flux[(size_t) f] = sum / (float) top;
        std::swap (spec, prevSpec); prevSpecFrame = f;
        frameDone[(size_t) f] = 1;
    }
    for (; nextDecision * H + lookAhead * H + N <= head; ++nextDecision) decide (nextDecision);
    decidedEnd = std::max (decidedEnd, head - (std::int64_t) (2304 * k + slop));
}

void Engine::decide (std::int64_t f)
{
    if (f + lookAhead + D / H + N / H >= maxHops) return;
    const float x = flux[(size_t) f];
    float mean = 0; int count = 0; bool peak = x > 0.02f;
    for (auto i = f - history; i <= f + lookAhead; ++i)
    {
        if (i < 0) continue;
        const float y = flux[(size_t) i];
        if (i != f) { mean += y; ++count; }
        if (i < f && i >= f - lookAhead && y >= x) peak = false;
        if (i > f && y > x) peak = false;
    }
    mean /= (float) std::max (1, count);
    Slice s;
    const bool is = peak && x > mean * 1.9f + 0.025f && describe (f, s);

    auto it = std::lower_bound (sl.begin(), sl.end(), (int) f, [] (const Slice& a, int v) { return a.frame < v; });
    const bool was = it != sl.end() && it->frame == (int) f;
    if (! is && ! was) return;
    if (is && was)
    {
        if (it->start == s.start && it->bright == s.bright && it->pitch == s.pitch && it->loud == s.loud && it->rms == s.rms) return;
        const auto from = std::min (it->start, s.start);
        *it = s; mark (*it); changed (from);
    }
    else if (is)
    {
        if ((int) sl.size() >= maxSlices) return;
        mark (s);
        sl.insert (it, s); changed (s.start);
    }
    else { const auto from = it->start; sl.erase (it); changed (from); }
}

bool Engine::describe (std::int64_t f, Slice& s)
{
    // where the attack starts: the first sample to reach a third of the loudest one nearby
    const auto a = std::max<std::int64_t> (0, f * H + N / 2 - H); const int len = N / 2 + H;
    float top = 0;
    for (int i = 0; i < len; ++i) top = std::max (top, std::abs (tapeAt (a + i, 0)) + std::abs (tapeAt (a + i, 1)));
    if (top < 0.002f) return false;
    int first = 0;
    while (first < len && std::abs (tapeAt (a + first, 0)) + std::abs (tapeAt (a + first, 1)) < top * 0.33f) ++first;
    s.frame = (int) f;
    s.start = std::max (a, a + first - (std::int64_t) (sr * 0.002));

    float e = 0;
    for (int i = 0; i < D; ++i) { const float l = tapeAt (s.start + i, 0), r = tapeAt (s.start + i, 1); e += 0.5f * (l * l + r * r); }
    s.rms = std::sqrt (e / (float) D);
    s.loud = clamp01 ((20.0f * std::log10 (s.rms + 1.0e-9f) + 54.0f) / 48.0f);

    const int M = longFft.n;
    for (int i = 0; i < M; ++i)
    {
        longFft.re[(size_t) i] = i < D ? 0.5f * (tapeAt (s.start + i, 0) + tapeAt (s.start + i, 1)) * (0.5f + 0.5f * (float) std::cos (3.14159265 * i / D)) : 0.0f;
        longFft.im[(size_t) i] = 0;
    }
    longFft.run();
    double num = 0, den = 1.0e-12;
    for (int b = 1; b < M / 2; ++b)
    {
        const auto B = (size_t) b;
        const double p = std::sqrt ((double) longFft.re[B] * longFft.re[B] + (double) longFft.im[B] * longFft.im[B]), hz = b * sr / M;
        if (hz > 40 && hz < 16000) { num += p * hz; den += p; }
    }
    s.bright = clamp01 ((float) (std::log2 (std::max (150.0, num / den) / 150.0) / std::log2 (8000.0 / 150.0)));

    for (int b = 0; b < M; ++b)          // power spectrum back to the autocorrelation
    {
        const auto B = (size_t) b;
        longFft.re[B] = longFft.re[B] * longFft.re[B] + longFft.im[B] * longFft.im[B]; longFft.im[B] = 0;
    }
    longFft.run();
    const float zero = longFft.re[0] + 1.0e-9f; const int lo = (int) (sr / 1000.0), hi = std::min (D / 2, (int) (sr / 60.0));
    float best = 0; int bestLag = 0;
    for (int g = lo; g < hi; ++g)
    {
        const auto G = (size_t) g; const float v = longFft.re[G] / (zero * (1.0f - (float) g / (float) D));
        if (v > best * 1.03f && longFft.re[G] >= longFft.re[G - 1] && longFft.re[G] >= longFft.re[G + 1]) { best = v; bestLag = g; }
    }
    s.tonal = clamp01 ((best - 0.35f) / 0.4f);
    s.hz = bestLag > 0 ? (float) (sr / bestLag) : 0.0f;
    const float note = s.hz > 0 ? clamp01 (std::log2 (s.hz / 60.0f) / std::log2 (1000.0f / 60.0f)) : 0.5f;
    s.pitch = s.tonal * note + (1.0f - s.tonal) * s.bright;
    return true;
}

//======================================================================================= plan
int Engine::firstSliceAtOrAfter (std::int64_t p) const
{
    return (int) (std::lower_bound (sl.begin(), sl.end(), p, [] (const Slice& a, std::int64_t v) { return a.start < v; }) - sl.begin());
}

/* Something at or after `from` is different: forget the plan from there on, and give the slices back what later returns took. */
void Engine::changed (std::int64_t from)
{
    from -= slop / 2;                           // a step may take its cue from an attack that lands just after it
    if (from >= planned) return;
    planned = std::max<std::int64_t> (0, from);
    ev.erase (std::lower_bound (ev.begin(), ev.end(), planned, [] (const Event& e, std::int64_t v) { return e.at < v; }), ev.end());
    for (auto& s : sl) s.left = 1.0f;
    for (const auto& e : ev)
    {
        const auto i = (size_t) firstSliceAtOrAfter (e.source);
        if (i < sl.size() && sl[i].start == e.source) wear (sl[i]);
    }
}

void Engine::wear (Slice& s) const
{
    if (! s.locked) s.left *= 1.0f - par.erosion * 0.01f * 0.62f;
    if (choosing() && s.chosen) s.left = std::max (par.chosenFloor(), s.left);
}

void Engine::addSteps (const Transport& t, std::int64_t position, int n)
{
    if (t.bpm <= 0 || t.quartersPerBar <= 0) return;
    const double perStep = 0.25 * 60.0 / t.bpm * sr, startStep = t.ppq * 4.0 + (double) (position - t.position) / perStep;
    barLength = t.quartersPerBar * 4.0 * perStep;
    const double barPos = std::fmod (std::fmod ((t.ppq - t.barStartPpq) * 4.0 + (double) (position - t.position) / perStep, t.quartersPerBar * 4.0) + t.quartersPerBar * 4.0, t.quartersPerBar * 4.0);
    barStart = (double) position - barPos * perStep;

    auto lo = std::lower_bound (st.begin(), st.end(), position + 2, [] (const Step& s, std::int64_t v) { return s.at < v; });
    for (auto it = lo; it != st.end() && it->at < position + n - 2;)     // steps from an older tempo or meter
    {
        const double at = ((double) it->bar - startStep) * perStep + (double) position;
        if (std::abs (at - (double) it->at) > 2.0) { changed (it->at); it = st.erase (it); } else ++it;
    }
    for (auto s = (std::int64_t) std::ceil (startStep - 0.01);; ++s)
    {
        const auto at = position + (std::int64_t) std::llround (((double) s - startStep) * perStep);
        if (at >= position + n) break;
        if (at < position) continue;
        const double inBar = (double) s - t.barStartPpq * 4.0, bar = t.quartersPerBar * 4.0;
        const int step = (int) std::llround (std::fmod (std::fmod (inBar, bar) + bar, bar)) % 16;
        auto it = std::lower_bound (st.begin(), st.end(), at - 2, [] (const Step& a, std::int64_t v) { return a.at < v; });
        if (it != st.end() && it->at <= at + 2 && it->bar == (std::int32_t) s)
        {
            if (it->inBar != step) { it->inBar = step; changed (it->at); }
            continue;
        }
        if ((int) st.size() >= maxSteps) return;
        st.insert (std::lower_bound (st.begin(), st.end(), at, [] (const Step& a, std::int64_t v) { return a.at < v; }), { at, (std::int32_t) s, step });
        changed (at);
    }
}

void Engine::setSteps (const std::vector<Step>& v)
{
    st.assign (v.begin(), v.begin() + (long) std::min<size_t> (v.size(), maxSteps));
    dirty = true;
}

float Engine::arcAt (std::int64_t at) const
{
    const float x = (float) ((double) at / sr / par.arcSeconds);
    if (par.arc == Arc::steady) return 1.0f;
    if (par.arc == Arc::tide) return 0.5f - 0.5f * std::cos (2.0f * 3.14159265f * (x - std::floor (x)));
    const float y = std::min (1.0f, x); return y * y * (3.0f - 2.0f * y);
}

float Engine::levelAt (std::int64_t at) const
{
    const auto h = at / H; float e = 0; int n = 0;
    for (auto i = std::max<std::int64_t> (0, h - 10); i <= std::min<std::int64_t> (maxHops - 1, h + 1); ++i) { e += energy[(size_t) i]; ++n; }
    return n ? std::sqrt (e / (float) n) : 0.0f;
}

void Engine::planTo (std::int64_t end)
{
    if (end <= planned) return;
    if (par.timing == Timing::grid)
    {
        auto i = (size_t) (std::lower_bound (st.begin(), st.end(), planned, [] (const Step& s, std::int64_t v) { return s.at < v; }) - st.begin());
        for (; i < st.size() && st[i].at < end; ++i)
        {
            if ((par.protectedSteps >> st[i].inBar) & 1u) continue;
            const double unit = i > 0 && st[i].bar == st[i - 1].bar + 1 ? (double) (st[i].at - st[i - 1].at) : 0.125 * sr;
            int bar = 16;                                                      // steps in a bar, from the last barline
            for (size_t b = i; b > 0 && i - b < 32; --b) if (st[b].inBar < st[b - 1].inBar) { bar = st[b - 1].inBar + 1; break; }
            int free = 1; while (free < 4 && ! ((par.protectedSteps >> ((st[i].inBar + free) % bar)) & 1u)) ++free;
            const int j = firstSliceAtOrAfter (st[i].at + slop / 2) - 1;       // the sound playing on this step
            if (j >= 0 && st[i].at - sl[(size_t) j].start < (std::int64_t) (2.0 * sr)) planOne (st[i].at, st[i].bar, 0, &sl[(size_t) j], unit, unit * free);
        }
    }
    else
    {
        // on the track's own attacks, and halfway into the gap that follows if the gap before was as long
        for (auto i = (size_t) firstSliceAtOrAfter (planned - (std::int64_t) (1.6 * sr)); i < sl.size() && sl[i].start < end; ++i)
        {
            const auto a = sl[i].start;
            const auto gap = i > 0 ? a - sl[i - 1].start : (std::int64_t) (0.25 * sr), half = a + gap / 2;
            const double room = std::min (1.0 * sr, std::max (0.08 * sr, (double) gap));
            double unit = room; while (unit > 0.24 * sr) unit *= 0.5;          // the track's own pace, without a tempo
            if (a >= planned) planOne (a, (std::int32_t) (a & 0x7fffffff), 1, &sl[i], unit, room);
            if (i == 0) continue;
            if (gap < (std::int64_t) (0.16 * sr) || gap > (std::int64_t) (1.5 * sr) || half < planned || half >= end) continue;
            if (i + 1 < sl.size() && sl[i + 1].start <= half) continue;
            planOne (half, (std::int32_t) (half & 0x7fffffff), 2, &sl[i], unit, room * 0.5);
        }
    }
    planned = end;
}

void Engine::planOne (std::int64_t at, std::int32_t keyA, std::int32_t keyB, const Slice* target, double unit, double room)
{
    const float amount = arcAt (at) * par.often * 0.01f; const auto seed = (std::uint32_t) par.seed;
    if (amount < 0.01f || rnd (keyA, keyB, 1, seed) > amount * 0.72f || (int) ev.size() >= maxEvents) return;
    const float level = levelAt (at);
    if (level < 0.0012f) return;                                                // leave silence alone

    const auto newest = at - (std::int64_t) (std::max (0.1, (double) par.waitSeconds) * sr), oldest = at - (std::int64_t) ((double) par.memorySeconds * sr);
    const float want = par.recall * 0.01f * 1.5f, span = (float) std::max<std::int64_t> (1, newest - oldest);
    Slice* best = nullptr; float bestScore = 1.0e9f;
    auto consider = [&] (Slice& c)
    {
        if (choosing() ? ! c.chosen : c.left < 0.08f || c.loud < 0.12f) return;
        const float d = std::abs (c.bright - target->bright) * 1.1f + std::abs (c.pitch - target->pitch) * 0.8f + std::abs (c.loud - target->loud) * 0.5f;
        if (choosing())                                                                     // few, and all asked for: share the returns out, leaning with Recall
        {
            const float score = d * want * 0.5f + rnd (c.start, at, 2, seed);
            if (score < bestScore) { bestScore = score; best = &c; }
            return;
        }
        const float atBest = d * want - std::min (1.0f, (float) (newest - c.start) / span) * 0.25f
                           - (c.locked ? 0.3f : c.left < 1.0f ? 0.24f * c.left : 0.0f);     // what has returned tends to return again
        if (atBest >= bestScore) return;                                                    // chance can only raise it
        const float score = atBest + rnd (c.start, at, 2, seed) * 0.34f;
        if (score < bestScore) { bestScore = score; best = &c; }
    };
    const auto first = (size_t) firstSliceAtOrAfter (oldest);
    const auto& kept = choosing() ? chosen : locked;                            // available after they leave the memory
    for (int i = 0; i < kept.n; ++i)
    {
        const auto j = (size_t) firstSliceAtOrAfter (kept.at[(size_t) i]);
        if (j < first && j < sl.size() && sl[j].start == kept.at[(size_t) i] && sl[j].start < newest) consider (sl[j]);
    }
    for (size_t i = first; i < sl.size() && sl[i].start < newest; ++i) consider (sl[i]);
    if (best == nullptr) return;

    float total = 0; for (auto w : par.treat) total += w;
    float r = rnd (keyA, keyB, 4, seed) * total; int t = total > 0 ? 0 : (int) Treatment::clean;
    while (t < 3 && r > par.treat[(size_t) t]) { r -= par.treat[(size_t) t]; ++t; }

    Event e;
    e.at = at; e.source = best->start; e.left = best->left; e.treatment = (Treatment) t;
    const auto next = (size_t) (best - sl.data()) + 1;
    const auto toNext = next < sl.size() ? sl[next].start - best->start : (std::int64_t) (maxSliceSeconds * sr);
    e.sourceLength = (int) std::min<std::int64_t> ((std::int64_t) (maxSliceSeconds * sr), std::max<std::int64_t> ((std::int64_t) (0.09 * sr), toNext));
    e.readable = (int) std::min<std::int64_t> (e.sourceLength + (std::int64_t) (0.1 * sr), at - best->start);     // a young slice may still be sounding
    e.sourceLength = std::min (e.sourceLength, e.readable);
    e.gain = std::min (2.5f, std::max (0.15f, std::pow (level / std::max (1.0e-5f, best->rms), 0.85f))) * (0.45f + 0.55f * best->left);
    e.pan = (rnd (keyA, keyB, 5, seed) - 0.5f) * 0.8f;
    e.salt = (std::uint32_t) (rnd (keyA, keyB, 6, seed) * 16777216.0f);
    addMoves (e, *best, *target, keyA, keyB, unit, room);
    wear (*best);
    ev.push_back (e);
}

/* The moves: each is a chance of its own, so a return can be rolled, reversed and slowed at once (an idea from PLEIADIC).
   They change how a slice is played, never which slice returns or when. */
void Engine::addMoves (Event& e, const Slice& from, const Slice& target, std::int32_t keyA, std::int32_t keyB, double unit, double room) const
{
    const auto seed = (std::uint32_t) par.seed;
    auto chance = [&] (std::uint32_t id) { return rnd (keyA, keyB, id, seed); };
    auto takes = [&] (int m) { return chance (20u + (std::uint32_t) m) < par.moves[(size_t) m] * 0.01f; };
    const bool shear = e.treatment == Treatment::shear, drag = e.treatment == Treatment::drag;

    e.reverse = takes (moveReverse);
    e.cuts = chance (30) < par.cut * 0.01f;
    if (takes (movePitch) && ! drag)
    {
        if (from.tonal > 0.5f && target.tonal > 0.5f && from.hz > 0 && target.hz > 0)
        {   // to the note playing now, the short way round
            e.semitones = (int) std::lround (12.0 * std::log2 (target.hz / from.hz));
            while (e.semitones > 6) e.semitones -= 12;
            while (e.semitones < -6) e.semitones += 12;
        }
        else e.semitones = chance (31) < 0.6f ? -12 : 12;                       // no clear note: octaves are never out of key
    }
    if (takes (moveSpeed)) e.speedTo = chance (32) < 0.6f || e.semitones > 0 ? 0.0f : 2.0f;

    e.pace = 1.0f - 0.8f * clamp01 (par.slow * 0.01f);
    const double rate = std::pow (2.0, e.semitones / 12.0) * e.pace, cap = maxVoiceSeconds * sr;
    if (shear) { e.piece = (int) (sr * (0.045 + 0.05 * rnd (e.salt, 0, 11, 0)) / e.pace); e.length = e.piece * 6; }
    else if (drag) e.length = (int) std::min (cap, e.sourceLength * 1.7 / e.pace);
    else e.length = (int) std::min (cap, e.sourceLength / (rate * (e.speedTo > 1 ? 1.5 : 1.0)));

    const bool rolls = takes (moveRoll) && ! shear;                             // Shear is a roll already
    if (rolls)
    {
        e.length = (int) std::min (cap, unit * (2 + (int) (chance (33) * 2.999f)));
        const double part[] = { 1.0, 0.5, 2.0 / 3.0, 1.0 / 3.0, 0.25 };
        e.piece = (int) (unit * part[(int) (chance (34) * 4.999f)]);
        if (chance (35) < 0.45f) e.shrink = 0.8f;
        if (e.pace < 1.0f) e.shrink = 1.0f + 0.5f * (1.0f - e.pace);          // slowed: the repeats run down instead of up
        if (chance (36) < 0.5f) e.fade = 0.82f;
    }
    if (e.cuts) e.length = std::min (e.length, (int) room);
    if (par.breakage > 0)
    {
        const float b = clamp01 (par.breakage * 0.01f), worn = 1.0f - e.left;
        for (std::uint32_t f = 0; f < 4; ++f) if (chance (40 + f) < b * 0.8f) e.faults = (std::uint8_t) (e.faults | (1u << f));
        e.harm = clamp01 (0.12f + 0.75f * b * b + 0.35f * b * worn);           // gentle at first, then quickly out of hand; worn slices fail worse
        e.level = from.rms;
    }
    if (rolls) while (e.piece * 2 > e.length || e.piece * rate > e.sourceLength + 0.05 * sr) e.piece /= 2;
    if (e.cuts)
    {   // stand in for the track at its own level, and be gone by the next protected beat
        const int used = std::max (1, std::min (e.sourceLength, e.piece > 0 && ! shear ? std::min (e.piece, e.length) : shear ? e.piece : e.length));
        const auto heard = std::max<std::int64_t> (1, (std::int64_t) (used * std::min (1.0, rate))); float power = 0; int hops = 0;
        for (auto h = e.source / H; h <= std::min<std::int64_t> (maxHops - 1, (e.source + heard) / H); ++h) { power += energy[(size_t) h]; ++hops; }
        const float lost = e.treatment == Treatment::silt ? 2.0f : e.treatment == Treatment::crumble ? 1.35f : 1.0f;    // what the treatment takes away
        e.gain = std::min (4.0f, std::max (0.15f, lost * levelAt (e.at) / std::sqrt (power / (float) std::max (1, hops) + 1.0e-10f)));
    }
}

void Engine::planAll (const Params& p)
{
    if (p != par || dirty) { par = p; dirty = false; planned = std::max<std::int64_t> (planned, 1); changed (0); }
    planTo (decidedEnd);
}

std::uint32_t Engine::take() const
{
    std::uint32_t h = 7;
    for (const auto& e : ev)
    {
        h = (h ^ (std::uint32_t) (e.at * 31 + e.source)) * 16777619u;
        h = (h ^ (std::uint32_t) ((int) e.treatment + (int) std::lround (e.left * 1000.0f) * 7)) * 16777619u;
        h = (h ^ (std::uint32_t) (e.length + e.piece * 8191 + e.semitones * 131 + (int) (e.speedTo * 2) * 17 + (e.reverse ? 5 : 0) + (e.cuts ? 11 : 0))) * 16777619u;
        h = (h ^ (std::uint32_t) ((int) (e.shrink * 100) * 101 + (int) (e.fade * 100) + (int) (e.pace * 1000) * 10007 + e.faults * 7919 + (int) (e.harm * 1000) * 613)) * 16777619u;
    }
    return (h ^ (h >> 16)) & 0xffffu;
}

//======================================================================================= locks
void Engine::Marks::set (std::int64_t s, bool on)
{
    const auto i = std::find (at.begin(), at.begin() + n, s); const bool was = i != at.begin() + n;
    if (on && ! was && n < maxLocks) at[(size_t) n++] = s;
    if (! on && was) *i = at[(size_t) --n];
}
void Engine::Marks::setAll (const std::vector<std::int64_t>& v) { n = 0; for (auto s : v) set (s, true); }

void Engine::request (std::int64_t v)
{
    const int w = markWrite.load();
    markRequests[(size_t) (w % markQueue)].store (v);
    markWrite.store (w + 1, std::memory_order_release);
}
void Engine::requestLock (std::int64_t start, bool on) { const auto v = 2 * (start + 1); request (on ? v : -v); }
void Engine::requestChoice (std::int64_t start, bool on) { const auto v = 2 * (start + 1) + 1; request (on ? v : -v); }
void Engine::requestNoChoices() { request (0); }
void Engine::setLocks (const std::vector<std::int64_t>& v) { locked.setAll (v); for (auto& s : sl) mark (s); dirty = true; }
void Engine::setChoices (const std::vector<std::int64_t>& v) { chosen.setAll (v); for (auto& s : sl) mark (s); dirty = true; }
std::vector<std::int64_t> Engine::locks() const { return locked.list(); }
std::vector<std::int64_t> Engine::choices() const { return chosen.list(); }

void Engine::applyMarks()
{
    const int w = markWrite.load (std::memory_order_acquire);
    if (w == markRead) return;
    for (; markRead < w; ++markRead)
    {
        const auto v = markRequests[(size_t) (markRead % markQueue)].load(), a = std::abs (v);
        if (v == 0) { chosen.n = 0; if (par.chosenOnly) dirty = true; continue; }
        const bool choice = (a & 1) != 0; (choice ? chosen : locked).set (a / 2 - 1, v > 0);
        if (! choice || par.chosenOnly) dirty = true;           // a choice made while they don't count changes nothing yet
    }
    for (auto& s : sl) mark (s);
}

//======================================================================================= sound
int Engine::voiceLength (const Event& e) const { return e.length > 0 ? e.length : e.sourceLength; }

void Engine::startVoice (const Event& e, int skip)
{
    const int length = voiceLength (e);
    if (skip >= length) return;
    Voice* v = nullptr;
    for (auto& x : voices) if (! x.on) { v = &x; break; }
    if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if (x.length - x.n < v->length - v->n) v = &x; }
    *v = {}; v->on = true; v->e = e; v->length = length;
    double cutoff = 320.0 + 17000.0 * std::pow ((double) e.left, 1.7);
    if (e.treatment == Treatment::silt) cutoff = 220.0 + cutoff * 0.09;
    v->a = (float) (1.0 - std::exp (-2.0 * 3.14159265 * std::min (cutoff, sr * 0.45) / sr));
    v->rate = std::pow (2.0, e.semitones / 12.0) * e.pace;
    v->waitForStick = (int) std::min (0.18 * sr, length * (0.08 + 0.2 * rnd (e.salt, 0, 50, 0)));   // early enough to hear in a short return
    startPiece (*v, e.piece > 0 ? e.piece : length);
    // a voice always runs from its first sample, so landing in the middle of one sounds the same as playing into it
    float l[256], r[256];
    while (skip > 0) { const int m = std::min (skip, 256); std::memset (l, 0, sizeof l); std::memset (r, 0, sizeof r); renderVoice (*v, l, r, nullptr, nullptr, m); skip -= m; }
}

/* The next repeat, or the whole return if it plays once. */
void Engine::startPiece (Voice& v, int length) const
{
    v.in = 0; v.phase = 0; v.piece = std::max ((int) (0.012 * sr), length);
    if (! v.e.reverse) return;
    // how much of the slice it will get through, so that a reversed one arrives at the attack as it ends
    const double L = v.length, from = v.n, to = std::min (L, (double) (v.n + v.piece));
    v.span = v.rate * (to - from + (v.e.speedTo - 1.0) * (to * to - from * from) / (2.0 * L));
    if (v.e.treatment == Treatment::drag) v.span *= 0.66 - 0.1 * to / L;
}

void Engine::renderVoice (Voice& v, float* l, float* r, float* duckTo, float* underTo, int n)
{
    const Event& e = v.e; const auto salt = (std::int64_t) e.salt;
    const float panL = std::min (1.0f, 1.0f - e.pan), panR = std::min (1.0f, 1.0f + e.pan);
    const int fadeIn = (int) (0.0015 * sr), fadeOut = std::min (v.length / 3, (int) ((e.reverse ? 0.003 : e.cuts ? 0.01 : 0.03) * sr));
    const int G = std::max (32, (int) (0.021 * sr)), edge = std::max (8, (int) (0.0025 * sr));
    const bool crumble = e.treatment == Treatment::crumble && ! v.preview, clean = e.treatment == Treatment::clean || v.preview;
    const float hole = clean ? 0.0f : std::min (0.86f, (1.0f - e.left) * 0.72f + (crumble ? 0.26f : 0.0f));
    auto open = [&] (int g) { return g < 0 || rnd (salt, g, 7, 0) >= hole ? 1.0f : 0.0f; };

    const bool stall = ! v.preview && (e.faults & faultStall), rot = ! v.preview && (e.faults & faultRot), stick = ! v.preview && (e.faults & faultStick), tear = ! v.preview && (e.faults & faultTear);
    const int stretch = (int) std::min (0.18 * sr, std::max (0.025 * sr, v.length * (0.12 + 0.14 * rnd (salt, 0, 51, 0)))), packet = (int) (sr * (0.012 + 0.03 * rnd (salt, 0, 52, 0)));
    const int stuckBand = std::min (2, (int) (rnd (salt, 0, 53, 0) * 3.0f)); const double readable = e.readable > 0 ? e.readable : e.sourceLength + 0.1 * sr;
    const float glide = (float) (1.0 - std::exp (-1.0 / (0.012 * sr))), splitLow = (float) (1.0 - std::exp (-2.0 * 3.14159265 * 350.0 / sr)), splitHigh = (float) (1.0 - std::exp (-2.0 * 3.14159265 * 2600.0 / sr));
    float drift[3], turn[3], creep[3];
    for (int b = 0; b < 3; ++b)
    {
        const auto B = (std::int64_t) b;
        drift[b] = (float) sr * 0.03f * e.harm * (0.3f + 0.7f * rnd (salt, B, 54, 0)); turn[b] = 6.2831853f * (0.6f + 5.0f * rnd (salt, B, 55, 0)) / (float) sr;
        creep[b] = (rnd (salt, B, 56, 0) - 0.65f) * 0.5f * e.harm;             // more often behind than ahead
    }
    auto lost = [&] (int p) { return p > 0 && rnd (salt, p, 57, 0) < 0.35f * e.harm; };
    int packetNow = -1, back = 0, hold = 1; float steps = 0;

    int grain = -1; float now = 1, before = 1; double shift = 0;
    for (int i = 0; i < n && v.on; ++i, ++v.n)
    {
        if (v.n >= v.length) { v.on = false; break; }
        const int g = v.n / G, in = v.n % G; const double u = (double) v.n / v.length;
        if (g != grain)
        {
            grain = g; now = open (g); before = open (g - 1);
            shift = crumble ? std::floor ((rnd (salt, g, 8, 0) - 0.5f) * (0.03f + 0.16f * (1.0f - e.left)) * (float) sr) : 0;
        }
        const float whole = std::min (1.0f, (float) v.n / (float) fadeIn) * std::min (1.0f, (float) (v.length - v.n) / (float) fadeOut);
        if (duckTo != nullptr && ! v.preview) (e.cuts ? duckTo : underTo)[i] *= 1.0f - whole;
        float env = whole;
        if (e.piece > 0)
        {
            if (v.in >= v.piece) { v.level *= e.fade; startPiece (v, (int) ((float) v.piece * e.shrink)); }
            env *= v.level * std::min (1.0f, std::min ((float) v.in / (float) fadeIn, (float) (v.piece - v.in) / (float) edge));
            if (e.treatment == Treatment::shear) env *= 1.0f - 0.75f * (float) u;
        }
        double p = e.treatment == Treatment::drag && ! v.preview ? v.phase * (0.66 - 0.1 * u) : v.phase;
        if (e.reverse) p = v.span - p;
        if (crumble)
        {
            p += shift;
            env *= now * std::min (1.0f, std::min ((float) in, (float) (G - in)) / (float) edge);
        }
        else env *= before + (now - before) * std::min (1.0f, (float) in / (float) edge);
        p = std::max (0.0, p);
        if (stall)
        {
            const int s = v.n / stretch; auto sags = [&] (int j) { return j == 1 || (j > 1 && rnd (salt, j, 58, 0) < 0.25f + 0.5f * e.harm); }; const bool sag = sags (s), was = sags (s - 1);
            const float to = sag ? (1.0f - e.harm) * 0.7f * rnd (salt, s, 59, 0) : was ? 1.0f + 0.5f * e.harm : 1.0f;                  // after a sag it hurries
            v.speed += glide * (to - v.speed);
        }
        ++v.in; v.phase += v.rate * v.speed * (1.0 + (e.speedTo - 1.0) * u);
        if (rot && v.n / packet != packetNow)
        {
            packetNow = v.n / packet; back = 0; while (lost (packetNow - back)) ++back;                                                 // a lost packet plays the last good one
            hold = 1 + (int) (rnd (salt, packetNow, 60, 0) * 26.0f * e.harm * (float) k);
            steps = std::pow (2.0f, 9.0f - 7.0f * e.harm * rnd (salt, packetNow, 61, 0)) / std::max (1.0e-4f, e.level * 4.0f);
        }
        if (back > 0) p = std::max (0.0, p - (e.reverse ? -1.0 : 1.0) * back * packet * v.rate);

        if (p >= readable) env = 0;
        auto read = [&] (double from, int c)
        {
            if (from >= readable) return 0.0f;
            const auto p0 = (std::int64_t) from; const auto f = (float) (from - (double) p0); const auto at = e.source + p0;
            const float x0 = tapeAt (at, c); if (f <= 0) return x0;
            const float xm = tapeAt (at - 1, c), x1 = tapeAt (at + 1, c), x2 = tapeAt (at + 2, c);
            const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
            return ((c3 * f + c2) * f + c1) * f + x0;
        };
        float a = 0, b = 0;
        if (! tear && ! stick) { a = read (p, 0); b = read (p, 1); }
        else
        {
            double where[3] = { p, p, p }; float loud = 1;
            if (tear) for (int j = 0; j < 3; ++j) where[j] = std::max (0.0, p + drift[j] * std::sin (turn[j] * (float) v.n) + creep[j] * (float) v.n);
            if (stick && --v.waitForStick < 0)
            {
                if (v.stuckLength > 0 && v.stuckN >= v.stuckLength)
                {
                    v.stuckN = 0; ++v.stuckTurn;
                    if (rnd (salt, v.stuckTurn, 62, 0) < 0.22f - 0.16f * e.harm) { v.stuckLength = 0; v.waitForStick = (int) (sr * (0.04 + 0.25 * rnd (salt, v.stuckTurn, 63, 0))); }   // it lets go, for now
                }
                else if (v.stuckLength == 0) { v.stuckAt = where[stuckBand]; v.stuckLength = (int) (sr * (0.009 + 0.06 * rnd (salt, v.stuckTurn, 64, 0))); v.stuckN = 0; }
                if (v.stuckLength > 0)
                {
                    where[stuckBand] = std::max (0.0, v.stuckAt - (v.stuckLength - v.stuckN) * v.rate);                                // the fragment it has just played, so it is always there
                    loud = std::min (1.0f, (float) std::min (v.stuckN, v.stuckLength - v.stuckN) / (0.0012f * (float) sr)); ++v.stuckN;
                }
            }
            for (int c = 0; c < 2; ++c)
            {
                const float x0 = read (where[0], c), x1 = read (where[1], c), x2 = read (where[2], c);
                auto* lo = v.bandLow[c]; auto* hi = v.bandHigh[c];
                lo[0] += splitLow * (x0 - lo[0]); lo[1] += splitLow * (x1 - lo[1]); hi[0] += splitHigh * (x1 - hi[0]); hi[1] += splitHigh * (x2 - hi[1]);
                float band[3] = { lo[0], hi[0] - lo[1], x2 - hi[1] }; if (stick && v.stuckLength > 0) band[stuckBand] *= loud;
                (c ? b : a) = band[0] + band[1] + band[2];
            }
        }
        if (rot)
        {
            if (--v.held <= 0) { v.held = hold; v.heldL = std::round (a * steps) / steps; v.heldR = std::round (b * steps) / steps; }
            a = v.heldL; b = v.heldR;
        }
        if (! v.preview)
        {
            v.lpL += v.a * (a - v.lpL); v.lp2L += v.a * (v.lpL - v.lp2L); v.lpR += v.a * (b - v.lpR); v.lp2R += v.a * (v.lpR - v.lp2R);
            a = v.lp2L; b = v.lp2R;
            if (e.treatment == Treatment::silt) { a = std::tanh (a * 2.2f); b = std::tanh (b * 2.2f); }
        }
        l[i] += a * env * e.gain * panL; r[i] += b * env * e.gain * panR;
    }
}

void Engine::rebuildVoices (std::int64_t position)
{
    for (auto& v : voices) v.on = false;
    const auto from = position - (std::int64_t) (maxVoiceSeconds * sr);
    auto it = std::lower_bound (ev.begin(), ev.end(), from, [] (const Event& e, std::int64_t v) { return e.at < v; });
    for (; it != ev.end() && it->at < position; ++it) startVoice (*it, (int) (position - it->at));
}

void Engine::render (std::int64_t position, float* l, float* r, float* duckTo, float* underTo, int n)
{
    for (auto& v : voices) if (v.on) renderVoice (v, l, r, duckTo, underTo, n);
    if (position < 0) return;
    auto it = std::lower_bound (ev.begin(), ev.end(), position, [] (const Event& e, std::int64_t v) { return e.at < v; });
    for (; it != ev.end() && it->at < position + n; ++it)
    {
        const int o = (int) (it->at - position);
        startVoice (*it, 0);
        for (auto& v : voices) if (v.on && v.n == 0 && v.e.at == it->at && ! v.preview) { renderVoice (v, l + o, r + o, duckTo + o, underTo + o, n - o); break; }
    }
}

void Engine::process (float* left, float* right, int total, const Transport& t, const Params& p, float mix, bool offline, bool returnsOnly)
{
    if (p != par) { par = p; dirty = true; }
    applyMarks();
    if (mixNow < 0) mixNow = mix;
    const float only = returnsOnly ? 1.0f : 0.0f; if (onlyNow < 0) onlyNow = only;
    const float onlyStep = (only - onlyNow) / (float) std::max (1, total);
    const float mixStep = (mix - mixNow) / (float) std::max (1, total);

    const auto hear = hearRequest.exchange (-1);
    if (hear >= 0)
    {
        const auto i = (size_t) firstSliceAtOrAfter (hear);
        if (i < sl.size() && sl[i].start == hear)
        {
            Event e; e.source = hear; e.gain = 1.0f; e.at = -1;
            e.sourceLength = (int) std::min<std::int64_t> ((std::int64_t) (maxSliceSeconds * sr), i + 1 < sl.size() ? sl[i + 1].start - hear : (std::int64_t) (0.5 * sr));
            startVoice (e, 0);
            for (auto& v : voices) if (v.on && v.n == 0 && v.e.at == -1) v.preview = true;
        }
    }

    for (int done = 0; done < total;)
    {
        const int n = std::min (total - done, 1024); float* l = left + done; float* r = right + done;
        const auto position = t.position + done;
        const bool rolling = t.playing && position >= 0 && position + n < maxSamples - 2 * chunkSize;
        if (rolling)
        {
            write (l, r, position, n, offline);
            addSteps (t, position, n);
            analyseTo (position + n);
        }
        // A new plan for a long song takes a few milliseconds, so while a control is moving it is made at most 20 times a second.
        sinceReplan = std::min (sinceReplan + n, 1 << 24);
        if (dirty && (offline || sinceReplan >= (int) (sr * 0.05))) { dirty = false; sinceReplan = 0; changed (0); }
        planTo (decidedEnd);

        {   // note where this block belongs, for when it comes out of the delay
            auto& last = segs[(size_t) ((segHead + segCount - 1) % (int) segs.size())];
            if (segCount > 0 && last.playing == rolling && (! rolling || last.position + last.length == position)) last.length += n;
            else segs[(size_t) ((segHead + segCount++) % (int) segs.size())] = { rolling ? position : -1, n, rolling };
        }
        std::fill (wetL.begin(), wetL.end(), 0.0f); std::fill (wetR.begin(), wetR.end(), 0.0f); std::fill (duck.begin(), duck.end(), 1.0f); std::fill (under.begin(), under.end(), 1.0f);
        for (int o = 0; o < n;)
        {
            auto& s = segs[(size_t) segHead]; const int m = std::min (n - o, s.length);
            if (s.playing)
            {
                if (s.position != outPosition || ! outPlaying) rebuildVoices (s.position);
                render (s.position, wetL.data() + o, wetR.data() + o, duck.data() + o, under.data() + o, m);
                s.position += m; outPosition = s.position;
            }
            else render (-1, wetL.data() + o, wetR.data() + o, duck.data() + o, under.data() + o, m);              // stopped: let what is sounding finish
            outPlaying = s.playing;
            s.length -= m; o += m;
            if (s.length == 0 && segCount > 1) { segHead = (segHead + 1) % (int) segs.size(); --segCount; }
        }
        for (int i = 0; i < n; ++i)
        {
            const auto d = (size_t) delayPos; const float dl = delayL[d], dr = delayR[d];
            delayL[d] = l[i]; delayR[d] = r[i]; delayPos = delayPos + 1 == lat ? 0 : delayPos + 1;
            mixNow += mixStep; onlyNow += onlyStep;
            const float wet = std::min (1.0f, 2.0f * mixNow), over = std::max (0.0f, 2.0f * mixNow - 1.0f);
            // The track only ever gives way to a return that is sounding: turned right up on a song it hardly knows, Sediment is still not silent
            const float kept = (1.0f - onlyNow) * (1.0f - wet * (1.0f - duck[(size_t) i])) * (1.0f - over * (1.0f - under[(size_t) i]));
            l[i] = dl * kept + softClip (wetL[(size_t) i]) * wet; r[i] = dr * kept + softClip (wetR[(size_t) i]) * wet;
        }
        done += n;
    }
    mixNow = mix; onlyNow = only;
}

void Engine::learn (const float* l, const float* r, std::int64_t position, int n, const Transport& t, const Params& p)
{
    if (p != par) { par = p; dirty = true; }
    for (int done = 0; done < n;)
    {
        const int m = std::min (n - done, 4096);
        if (position + done + m >= maxSamples - 2 * chunkSize) break;
        write (l + done, r + done, position + done, m, true);
        if (t.playing) addSteps (t, position + done, m);
        analyseTo (position + done + m);
        done += m;
    }
}

void Engine::prepare (Snapshot& s) { s.slices.reserve (maxSlices); s.events.reserve (maxEvents); }

void Engine::fillSnapshot (Snapshot& s) const
{
    s.slices.assign (sl.begin(), sl.end()); s.events.assign (ev.begin(), ev.end());
    s.position = outPosition; s.heardUntil = heardEnd; s.barStart = barStart; s.barLength = barLength; s.take = take(); s.sampleRate = sr; s.chosen = chosen.n;
    s.full = heardEnd >= maxSamples - 3 * chunkSize;
}
} // namespace sediment
