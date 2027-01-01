# Sediment 0.2 manual

Sediment listens to your song, remembers it, and lets earlier moments surface again later, more worn each time.

## Install

- **Mac:** copy `Sediment 0.2.vst3` to `~/Library/Audio/Plug-Ins/VST3`. For Logic, copy `Sediment 0.2.component` to `~/Library/Audio/Plug-Ins/Components`. This preview isn't notarised, so macOS may block it: open System Settings, then Privacy & Security, and choose Open Anyway.
- **Windows:** copy the `Sediment 0.2.vst3` folder to `C:\Program Files\Common Files\VST3`.

Then rescan plugins in your DAW.

## First listen

1. Put Sediment on a track, a group or the master.
2. Play the song once from the start. It is already working during this first play.
3. After that, loops, jumps and exports all give the same returns. **Heard** at the top shows how far it has listened.

If you change the music, play the changed part through again. If you jump into a part it hasn't heard, it uses what it has.

No DAW handy? Open the standalone app, drop a track on it and press Listen. Save result writes a WAV.

## Short clips and whole songs

**A clip or a loop.** The starting settings work at once: Arc on Steady, Wait at 0.25 s. The first return comes within about a bar. For tight stutters, set Wait to 0.1 s and Memory to a second or two. A loop that repeats in the arrangement repeats its glitches exactly; press New seed for a different set.

**A whole song.** Set Arc to Rise or Tide, and raise Wait to 4 s or more so that only older moments come back.

The IN and OUT meters at the top show sound arriving and leaving. If IN stays empty, nothing is reaching the plugin.

## Controls

| Control | What it does |
| --- | --- |
| Memory | How far back a return can come from, 1 second to 3:00 |
| Wait | How old a sound must be before it can return, 0.1 to 8 seconds |
| Recall | Right: slices that resemble the sound playing now. Left: its opposite |
| Erosion | How much a slice loses each time it returns |
| How often | How often Sediment steps in at the top of the arc |
| Break | How badly returns malfunction. Four faults: low, middle and high tear apart in time; one of them sticks on a fragment and lets go by chance while the rest plays on; samples rot into coarse, held, partly lost packets; the transport stalls and lurches back. Which ones strike depends on the slice and the seed. Gentle at first, out of hand past the middle, and worse for worn slices. The track itself is never broken |
| Slow | Plays every return slower, lower and longer, down to a fifth of its speed. Rolls run down instead of speeding up. The track itself keeps its speed. With Cut in at 100%, the track itself seems to break and slow down |
| Mix | Up to 50%, returns are added to the track. Past that, the track gives way to them while they sound. It never goes silent |
| Returns only | Leaves the track out, so you hear the returns by themselves |
| Chosen layers only | On: glitches come only from the layers you click in the rings. Off: they come from the whole memory |
| Crumble, Silt, Drag, Shear | How often each treatment is chosen: grains drop out; muffled; slower and lower; a short stutter |
| Roll | How many returns repeat in short pieces, in time, sometimes faster or quieter with each repeat. Shear already repeats, so it never rolls |
| Reverse | How many returns play backwards and arrive at their attack |
| Pitch | How many returns move to the note playing now, or by an octave when there is no clear note. Drag has its own pitch |
| Speed | How many returns slow to a stop like tape, or speed up |
| Cut in | How many returns take the track's place for a moment. The rest play along with it. In Grid, the track is always back for a protected beat |
| Protected beats | Steps where Sediment never steps in (Grid only) |
| Arc | Steady is at full strength from the first moment. Rise grows, then stays. Tide swells and drains once per arc |
| Arc length | For Rise and Tide, 1 to 10 minutes. If the song is shorter than the arc, shorten the arc to hear its top |
| Timing | Grid lands on the DAW's sixteenths. Follow lands on the track's own attacks, for music played without a click |
| Seed | Same seed and settings, same returns |
| Take | A short code for the whole set of returns. Two plays with the same code used the same returns |

Drag a control right or up for more, left or down for less. Hold Shift for finer steps. Double-click or Alt-click to reset it.

**How the two groups work together.** Crumble, Silt, Drag and Shear share out the returns: each return gets one of them. With all four at 0, slices return whole. Roll, Reverse, Pitch, Speed and Cut in are separate chances that stack on top, so one return can be muffled, reversed and cut in at once. They never change which slice returns or when, so you can turn them without losing a take you like. For a sharper glitch, raise Roll and Cut in. For ghosts behind the track, turn Cut in to 0.

## Reading the rings

The rim is now and the centre is the oldest sound. Once round is one bar. Dark to pale is dark to bright, blue is pitched, and red has already returned. Click a slice to hear it or lock it. A locked slice never wears, and stays available after it leaves the memory.

**Choosing layers.** Turn on Chosen layers only, then click the layers you want. They keep their colour and gain an outline, and the rest fade. Click one again to let it go, or Clear to let go of all of them. While none are chosen, glitches come from the whole memory. A chosen layer can return only after the point in the song where it plays, so choose early ones for glitches throughout. It stays available however short Memory is, and Erosion sets how worn it gets, without ever wearing it away.

## Good to know

- Sediment delays the track by about 64 ms (up to 70 ms, depending on the sample rate) so it can hear an attack before answering it. Your DAW makes up for this, but avoid it on a track you are playing live.
- It remembers the first 20 minutes of a song. After that, the track passes through.
- The memory is saved in `Documents/inert.studio/Sediment/Memory`, about 23 MB a minute at 48 kHz. Move that folder too if you move a project to another computer. Without it the project still opens, and needs one more listen.
- Changing the sample rate empties the memory, so play the song once more. Export at the project's sample rate.
- Automating a control changes the plan while the song plays. Heavy automation can differ slightly between a live play and an export.
- Each preview version installs beside the last as its own plugin.
