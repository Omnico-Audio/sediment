# Changelog

## 0.2.1 (preview)

Replaces 0.2.0. Projects made with it open as they were.

- Chosen layers only: a switch under the controls. While it is on, click layers in the rings to choose them, and every glitch comes from those. Click one again to let it go, or Clear for all. With none chosen, or the switch off, glitches come from the whole memory as before. The choice is saved with the project.

## 0.2.0 (preview)

Installs beside 0.1 as its own plugin; 0.1 is left as it was.

- Works at once on short clips and loops: Memory goes down to 1 second, the new Wait control lets a sound return after 0.1 s (it was fixed at 4), and the new Steady arc, now the starting one, is at full strength from the first moment.
- Fixed: with Mix above 50%, the track faded out even when nothing was returning, so a short clip could be silent. The track now gives way only while a return sounds. Returns only is a button of its own.
- The song view closes in on short pieces. IN and OUT meters. The rings are drawn as in 0.1.
- Break: one slider for how badly returns malfunction. They tear, stick, rot and stall.
- Slow: one slider that drags every return down, to a fifth of its speed.
- A few words under every slider say what it does. Hover for more.
- Controls can be dragged up and down as well as left and right. Shift is finer, Alt-click resets.
- The build now checks that sound comes through the finished plugins.

## 0.1.0 (preview)

First build.

- Remembers up to 20 minutes of the song, filed by song position, and can return slices from the last 0:30 to 3:00.
- Four treatments (Crumble, Silt, Drag, Shear) and two arcs (Rise, Tide).
- Five moves that stack on the treatments, borrowed from PLEIADIC and fitted to a song-long memory: Roll, Reverse, Pitch, Speed and Cut in.
- Two timings: Grid, on the DAW's sixteenths, and Follow, on the track's own attacks.
- Loops, jumps and exports give the same returns once the song has been heard.
- Locked slices, protected beats, seeds and a take code.
- The Rings screen.
- The memory is saved outside the project, in Documents/inert.studio/Sediment/Memory.
- The standalone app opens a track, plays it and saves the result.
