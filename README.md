# SDL_sound

SDL_sound; an abstract soundfile decoder.

## What is this?

SDL_sound is a library that handles the decoding of several popular sound file
formats, such as .WAV and .MP3. It is meant to make the programmer's sound
playback tasks simpler. The programmer gives SDL_sound a filename, or feeds
it data directly from one of many sources, and then reads the decoded
waveform data back at her leisure. If resource constraints are a concern,
SDL_sound can process sound data in programmer-specified blocks. Alternately,
SDL_sound can decode a whole sound file and hand back a single pointer to the
whole waveform. SDL_sound can also handle sample rate, audio format, and
channel conversion on-the-fly and behind-the-scenes, if the programmer
desires.

Please check the website for the most up-to-date information about SDL_sound:

https://icculus.org/SDL_sound/

SDL_sound _REQUIRES_ Simple Directmedia Layer (SDL) 3.x to function, and cannot
be built without it. You can get SDL from https://www.libsdl.org/

Current versions of SDL_sound do not use any external libraries for decoding
various file formats. All needed decoder source code is included with the
library. Unless explicitly disabled during initial build configuration,
SDL_sound always supports the following file formats internally:

- Wave (.WAV) files
- MPEG-1 layers I-III (.MP3, .MP2, .MP1)
- Ogg Vorbis (.OGG) files
- Free Lossless Audio Codec (.FLAC) files
- Audio Interchange format (.AIFF) files
- Sun/NeXT Audio (.AU) files
- Shorten (.SHN) files
- Creative Labs Voice (.VOC) files
- Various "module" formats (.MOD, .669, .AMF, .XM, .IT, .S3M, .STM, etc)
- MIDI (.mid) files
- Raw PCM data
- (macOS/iOS only) anything that CoreAudio can decode.

## Building/Installing:

Please read docs/INSTALL.txt.

## Finite loop regions (WAV)

For seekable 16-bit PCM and Microsoft ADPCM mono/stereo RIFF/WAVE files,
`Sound_SetLoop()` configures a finite loop in native sample frames without
storing an expanded copy: the logical input is the source material `[0,end)`,
the region `[start,end)` repeated `additional_repeats` times, then the tail
`[end,N)`. A repeat count of zero leaves the material unchanged while still
enabling the frame-accurate position query and seek.

There are two kinds of repositioning, and they treat converter history
differently:

- **Natural backjumps** happen inside the decoder. When the playhead reaches
  `end` while repeats remain, the decoder is re-seeked to `start`, but the
  same `SDL_AudioStream` keeps receiving every repeat and the tail. It is
  never flushed, cleared or recreated, so resampling stays continuous across
  the whole logical input; the stream is only flushed once, when the logical
  input ends.
- **Explicit seeks** through `Sound_SeekLoopFrame()` start a new playback
  generation from the target frame (zero to the logical total, inclusive).
  Queued PCM, pending EOF/error state and the converter's filter history are
  cleared, the output frame counter restarts at zero, and the loop
  configuration and repeat relationship are retained. The millisecond
  `Sound_Seek()` is refused while a loop is installed; `Sound_Rewind()` is
  equivalent to seeking to logical frame zero.

`Sound_GetLoopPosition()` reports the delivered-frame clock (frames actually
handed to the caller, not the decoder's readahead) with exact integer math,
and maps the logical playhead back to the source frame and the repeats still
ahead. Loop configuration may only be installed before the first decode of a
generation or after `Sound_Rewind()`; invalid regions, overflowing totals and
unsupported formats are rejected with the previous configuration preserved.

## Reporting bugs/commenting:

Please visit https://github.com/icculus/SDL_sound/issues for the bug tracker.

