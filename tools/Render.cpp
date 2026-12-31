// sediment_render in.wav out.wav [name=value ...]   Runs a track through the engine and writes the result.
#include "../Source/engine/Engine.h"
#include "Wav.h"
#include <chrono>
#include <cstdlib>

int main (int argc, char** argv)
{
    using namespace sediment;
    if (argc < 3) { std::printf ("sediment_render in.wav out.wav [timing=grid|follow bpm=120 mix=50 often=62 erosion=34 recall=72 memory=180 wait=0.25 arc=steady|rise|tide arclength=300 seed=1234\n"
                                 "                                crumble=60 silt=45 drag=30 shear=25 roll=35 reverse=25 pitch=25 speed=15 slow=0 break=0 cut=40 protect=hexmask wet=1 list=1]\n"); return 1; }
    Wav w; if (! readWav (argv[1], w)) { std::printf ("could not read %s\n", argv[1]); return 1; }
    Params p; double bpm = 120; float mix = 0.5f; p.arc = Arc::steady; bool wetOnly = false, list = false;
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i]; const auto e = a.find ('='); if (e == std::string::npos) continue;
        const std::string n = a.substr (0, e), v = a.substr (e + 1); const auto x = (float) std::atof (v.c_str());
        if (n == "timing") p.timing = v == "follow" ? Timing::follow : Timing::grid;
        else if (n == "arc") p.arc = v == "tide" ? Arc::tide : v == "rise" ? Arc::rise : Arc::steady; else if (n == "wait") p.waitSeconds = x;
        else if (n == "bpm") bpm = x; else if (n == "mix") mix = x * 0.01f; else if (n == "often") p.often = x; else if (n == "erosion") p.erosion = x;
        else if (n == "recall") p.recall = x; else if (n == "memory") p.memorySeconds = x; else if (n == "arclength") p.arcSeconds = x; else if (n == "seed") p.seed = (int) x;
        else if (n == "crumble") p.treat[0] = x; else if (n == "silt") p.treat[1] = x; else if (n == "drag") p.treat[2] = x; else if (n == "shear") p.treat[3] = x;
        else if (n == "roll") p.moves[0] = x; else if (n == "reverse") p.moves[1] = x; else if (n == "pitch") p.moves[2] = x; else if (n == "speed") p.moves[3] = x; else if (n == "cut") p.cut = x; else if (n == "slow") p.slow = x; else if (n == "break") p.breakage = x;
        else if (n == "protect") p.protectedSteps = (std::uint32_t) std::strtoul (v.c_str(), nullptr, 16);
        else if (n == "wet") wetOnly = x > 0; else if (n == "list") list = x > 0;
        else { std::printf ("unknown setting %s\n", n.c_str()); return 1; }
    }
    if (wetOnly) mix = 1.0f;
    Engine engine (w.rate);
    const size_t length = w.l.size(), tail = (size_t) engine.latency();
    Wav out; out.rate = w.rate; out.l = w.l; out.r = w.r; out.l.resize (length + tail); out.r.resize (length + tail);
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < length + tail; i += 512)
    {
        Transport t; t.playing = true; t.position = (std::int64_t) i; t.bpm = bpm; t.ppq = (double) i / w.rate * bpm / 60.0; t.barStartPpq = std::floor (t.ppq / 4.0) * 4.0;
        engine.process (&out.l[i], &out.r[i], (int) std::min<size_t> (512, length + tail - i), t, p, mix, true, wetOnly);
    }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    out.l.erase (out.l.begin(), out.l.begin() + (long) tail); out.r.erase (out.r.begin(), out.r.begin() + (long) tail);
    float peak = 0; for (size_t i = 0; i < length; ++i) peak = std::max (peak, std::max (std::abs (out.l[i]), std::abs (out.r[i])));
    if (peak > 0.98f) for (size_t i = 0; i < length; ++i) { out.l[i] *= 0.98f / peak; out.r[i] *= 0.98f / peak; }
    if (! writeWav24 (argv[2], out)) { std::printf ("could not write %s\n", argv[2]); return 1; }
    std::printf ("%zu slices, %zu returns, take %04X, peak before trim %.2f, %.1fx real time\n", engine.slices().size(), engine.events().size(), engine.take(), peak, (double) length / w.rate / secs);
    const char* const names[] = { "crumble", "silt   ", "drag   ", "shear  ", "clean  " };
    if (list) for (const auto& e : engine.events()) std::printf ("%8.3f from %8.3f  %s  left %.2f  gain %.2f  len %.2f  piece %.3f x%.1f  semis %d  speed %.0f %s%s\n", (double) e.at / w.rate, (double) e.source / w.rate,
        names[(int) e.treatment], e.left, e.gain, (double) e.length / w.rate, (double) e.piece / w.rate, e.shrink, e.semitones, e.speedTo, e.reverse ? "reverse " : "", e.cuts ? "cut" : "");
    if (list) for (const auto& s : engine.slices()) std::printf ("slice %8.3f bright %.2f pitch %.2f tonal %.2f hz %.0f loud %.2f\n", (double) s.start / w.rate, s.bright, s.pitch, s.tonal, s.hz, s.loud);
}
