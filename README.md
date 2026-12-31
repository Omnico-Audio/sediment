# Sediment

A glitch effect that remembers the whole song and builds later glitches from earlier moments. By inert.studio.

**Status: 0.1, a preview** (VST3, AU and a standalone app; macOS 12 or later, Windows 10 or later). [Manual](docs/MANUAL.md) · [Changes](CHANGELOG.md)

## How it stays repeatable

Everything is a function of what the song sounds like and the settings, never of where the playhead has been.

1. **Tape.** What was heard, filed by song position. Looping overwrites; it never adds a second copy.
2. **Slices.** Found from the tape. Each decision looks only at the audio around it.
3. **Returns.** Planned from the start of the song. Each uses slices from earlier in the song only, so a straight first play already gives the final result.
4. **Sound.** Each return is rendered from the tape, its plan and how far into it we are, so landing in the middle of one sounds the same as playing into it.

`tests/EngineTests.cpp` checks this for loops, jumps, block sizes, exports, saved memories, edits and hearing the song out of order.

## Layout

| Path | What it is |
| --- | --- |
| `Source/engine/` | The engine. Plain C++17, no JUCE |
| `Source/plugin/` | The JUCE processor and the Rings screen |
| `tools/Render.cpp` | `sediment_render in.wav out.wav timing=follow mix=60 ...` runs a file through the engine |
| `tools/EditorSnapshot.cpp` | Draws the window to a PNG |
| `tests/` | Engine and plugin tests |

## Building

Needs CMake 3.22 and a C++20 compiler. JUCE 9.0.7 is downloaded, or point `SD_JUCE_DIR` at a copy.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build --output-on-failure -j 4
cmake -B build-engine -DSD_BUILD_PLUGIN=OFF    # engine and tests only
```

Every push builds and tests the Mac and Windows versions. A push to `main` also replaces the preview release.

All rights reserved. See [LICENSE](LICENSE).
