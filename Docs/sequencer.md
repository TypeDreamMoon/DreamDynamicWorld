---
title: Sequencer and offline renders
description: Time of day and weather tracks, and the cinematic mode for Movie Render Queue.
---

## Sequencer

Module `DreamWorldSequencer` (track editors in `DreamWorldPlayEditor`); *+ Track ▸ Dream World* in a level sequence:

* **Time of Day** — the section's `Hours` curve (0–24, beyond into the next days, from the clock's start date or the
  section's own `Date`) sets the world clock while it is active. The clock does not run on its own meanwhile
  (`BeginExternalDrive`); playing runs it there, so the hour's events fire; scrubbing or a cut jumps it.
* **Weather** — sections of three kinds: a **preset** (forced while active at its weight; the section's easing is the
  transition, overlap two to crossfade, the lower row first), **channels** (curves per weather channel; only keyed
  ones apply), **lightning** (every key a strike, its value the intensity, at `Location` relative to the view or in
  the world, scattered the same way on every play). They go through the weather's modifier stack
  (`UpdateModifier` keeps one modifier per section per sequence instance): the tracks keep no weather of their own.
* **Sky** — sections of sky modifiers: each holds its modifier at `Weight` times the section's easing while active, its
  priority raised by `BasePriority` (1000, plus the row) over the game's own; scrubbing takes it where the time says,
  with no fade of its own. For a [moment](sky/moments.md) in a cutscene: an eclipse, a memory in toon, a held sun.
* **Offline renders.** `DreamWorld.CinematicMode` (-1 by default: on while a Movie Render Queue render drives the
  frames; 1 always, 0 never; `SetCinematicModeOverride`): every frame a full update with no easing anywhere — the
  sky's lighting snaps, the view probe casts its whole round — so each rendered frame stands on its own.

Multiplayer is not done yet; the clock's drive and the modifiers are the one place the state lives, ready for it.
