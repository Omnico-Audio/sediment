#pragma once
// Just enough WAV reading and writing for the tests and the command-line renderer.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

struct Wav { int rate = 0; std::vector<float> l, r; };

inline bool readWav (const std::string& path, Wav& w)
{
    std::FILE* f = std::fopen (path.c_str(), "rb"); if (! f) return false;
    std::vector<unsigned char> d; unsigned char buf[65536]; size_t got;
    while ((got = std::fread (buf, 1, sizeof buf, f)) > 0) d.insert (d.end(), buf, buf + got);
    std::fclose (f);
    auto u32 = [&] (size_t p) { return (std::uint32_t) d[p] | (std::uint32_t) d[p + 1] << 8 | (std::uint32_t) d[p + 2] << 16 | (std::uint32_t) d[p + 3] << 24; };
    auto u16 = [&] (size_t p) { return (int) d[p] | (int) d[p + 1] << 8; };
    if (d.size() < 44 || std::memcmp (d.data(), "RIFF", 4) || std::memcmp (d.data() + 8, "WAVE", 4)) return false;
    int fmt = 0, ch = 0, bits = 0;
    for (size_t p = 12; p + 8 <= d.size();)
    {
        const size_t size = u32 (p + 4), at = p + 8;
        if (! std::memcmp (&d[p], "fmt ", 4) && at + 16 <= d.size())
        {
            fmt = u16 (at); ch = u16 (at + 2); w.rate = (int) u32 (at + 4); bits = u16 (at + 14);
            if (fmt == 0xFFFE && size >= 26 && at + 26 <= d.size()) fmt = u16 (at + 24);
        }
        else if (! std::memcmp (&d[p], "data", 4))
        {
            const size_t bytes = std::min (size, d.size() - at), frame = (size_t) (ch * bits / 8);
            if (ch < 1 || frame == 0) return false;
            auto one = [&] (size_t q) -> float
            {
                if (fmt == 3 && bits == 32) { float v; std::memcpy (&v, &d[q], 4); return v; }
                if (bits == 16) return (float) (std::int16_t) u16 (q) / 32768.0f;
                if (bits == 24) return (float) ((std::int32_t) ((std::uint32_t) d[q] << 8 | (std::uint32_t) d[q + 1] << 16 | (std::uint32_t) d[q + 2] << 24) >> 8) / 8388608.0f;
                if (bits == 32) return (float) (std::int32_t) u32 (q) / 2147483648.0f;
                return 0.0f;
            };
            for (size_t i = 0; i + frame <= bytes; i += frame) { w.l.push_back (one (at + i)); w.r.push_back (one (at + i + (ch > 1 ? (size_t) bits / 8 : 0))); }
            return true;
        }
        p = at + size + (size & 1);
    }
    return false;
}

inline bool writeWav24 (const std::string& path, const Wav& w)
{
    std::FILE* f = std::fopen (path.c_str(), "wb"); if (! f) return false;
    const std::uint32_t bytes = (std::uint32_t) (w.l.size() * 6);
    auto u32 = [&] (std::uint32_t v) { for (int i = 0; i < 4; ++i) std::fputc ((int) (v >> (8 * i)) & 255, f); };
    auto u16 = [&] (int v) { std::fputc (v & 255, f); std::fputc (v >> 8 & 255, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f); u32 (16); u16 (1); u16 (2);
    u32 ((std::uint32_t) w.rate); u32 ((std::uint32_t) w.rate * 6); u16 (6); u16 (24); std::fwrite ("data", 1, 4, f); u32 (bytes);
    for (size_t i = 0; i < w.l.size(); ++i)
        for (float x : { w.l[i], w.r[i] })
        {
            const auto v = (std::int32_t) std::lround (std::max (-1.0f, std::min (1.0f, x)) * 8388607.0f);
            std::fputc (v & 255, f); std::fputc (v >> 8 & 255, f); std::fputc (v >> 16 & 255, f);
        }
    return std::fclose (f) == 0;
}
