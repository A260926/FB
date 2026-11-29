# Layered Standard MIDI File format 2 playback

This document describes the optional layered playback mode for Standard MIDI
Files of format 2, added by `adl_setSMF2Layered()`.

## Overview

A Standard MIDI File of format 2 contains several *independent* sequences, one
per track. The ordinary libADLMIDI sequencer gathers the tempo events of the
whole file into one global time line, which is not correct for format 2: a
tempo change in one sequence must not stretch the other sequences.

The layered mode plays every track as its own sequence:

* each track starts at its own tick zero with a default tempo of 500000
  microseconds per quarter note (120 BPM);
* a tempo meta event (`0x51`) changes the time conversion of *its own track*
  only, starting from the tick where the event is placed;
* when several tempo events share a tick, the last one in the in-track order
  wins for the time that follows that tick;
* all tracks are mapped onto one second-based time line and due events are
  dispatched in the order `(time, original track index, in-track index)`;
* a track that has ended does not stop the other tracks; the total length of
  the song is the maximum of the individual track end times plus the usual
  one-second silence tail of the library;
* an event that is due at an instant is executed before the output sample of
  that instant. An instant that does not land on an integer output frame is
  rounded up once, when the event is scheduled, and never re-rounded, so the
  way the caller splits its audio requests can not accumulate rounding drift.

## API

```c
int adl_setSMF2Layered(struct ADL_MIDIPlayer *device, int enabled);
```

* `enabled == 0` disables the mode (the default). The original handling of
  format 2 files is preserved unchanged.
* `enabled == 1` enables the mode.
* Returns `0` on success.
* Returns `-1` when the device is `NULL`, when `enabled` is neither `0` nor
  `1`, or when the instance has already successfully loaded a song. In all of
  these cases the configuration is left unchanged.

The switch must be set before loading a song. It never changes the handling of
SMF formats 0 and 1 or of any other supported format: when the mode is enabled
and the loaded file is not a format 2 Standard MIDI File, the ordinary path is
used.

## Supported input

The layered loader accepts:

* Standard MIDI Files with the `MThd`/`MTrk` structure and format 2;
* a PPQN time division in the range 1..9600;
* 1 to 8 tracks;
* the ordinary MIDI channel events, SysEx events and the standard meta events.

It rejects the file (loading fails and the error string describes the reason):

* SMPTE time division (the top bit of the division field is set);
* a PPQN outside 1..9600;
* a track count outside 1..8;
* loop markers (`loopstart`, `loopend`, and their `=<n>` variants) in marker
  or cue-point meta events;
* device/port switching meta events in the input (`0x09` device name and
  `0x21` MIDI port).

## Ports

Every track is routed to its own MIDI port, named `SMF2/0`, `SMF2/1`, and so
on. The MIDI channel numbers inside the file are still 0..15; the port adds a
multiple-of-16 offset through the existing device-switch mechanism of the
sequencer. Keys, program, bank, volume, pan, pitch bend and pedal changes
therefore can not leak from one track into another, while the existing
multi-port allocation and physical voice stealing rules are reused unchanged.

## Transport

* `adl_positionTell()`, `adl_totalTimeLength()` and `adl_positionSeek()` all use
  the same unified second-based time line.
* Seeking follows the rules of the existing seek: the player is panicked,
  historical note-on events are ignored, and the controller state built up
  before the destination is restored. Every track finds the correct next event
  and its own tempo map; no single global tempo is revived.
* Rewinding re-establishes the begin of every track.
* After a seek or a rewind, any pending delay, carry or skipped samples from the
  previous position are dropped, so the next pull can not emit audio cached
  before the jump.
* `adl_setTempo()` scales the seconds time of all tracks uniformly. Changing the
  multiplier during playback continues from the currently delivered position and
  does not touch the tempo maps that were parsed from the file.

Two instances played interleaved, or reloaded, keep independent track clocks,
ports and remaining output.

## Example

`examples/smf2_layered.cpp` builds a format 2 file with two independently timed
tracks, enables the layered mode, pulls audio offline and writes the non-zero
stereo signed 16-bit little-endian PCM to the path given on the command line.
The output is raw PCM without any WAV header.

## Tests

`tests/smf2_layered.cpp` registers the `clocks`, `ports` and `transport` groups
with the task harness. The oracles are independent of the implementation: the
clock expectations are integrated by hand from the per-track tempo maps, and the
port/transport expectations are built from an equivalent format 1 file whose
device-name meta events establish the same `SMF2/N` ports and whose ticks are
derived independently from the per-track tempo maps.
