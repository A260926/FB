# version
v0.8
Matthew Szatmary m3u8@twitch.tv / matt@szatmary.org

# libcaption

libcaption is a library written in C to aid in the creating and parsing of closed caption data, open sourced under the MIT license to use within community developed broadcast tools. To maintain consistency across platforms libcaption aims to implement a subset of EIA608, CEA708 as supported by the Apple iOS platform.

608 support is currently limited to encoding and decoding the necessary control and preamble codes as well as support for the Basic North American, Special North American and Extended Western European character sets.

708 support is limited to encoding the 608 data in NTSC field 1 user data type structure.

In addition, utility functions to create h.264 SEI (Supplementary enhancement information) NALUs (Network Abstraction Layer Unit) for inclusion into an h.264 elementary stream are provided.

H.264 utility functions are limited to wrapping the 708 payload into a SEI NALU. This is accomplished by prepending the 708 payload with 3 bytes (nal_unit_type = 6, payloadType = 4, and PayloadSize = variable), and appending a stop bit encoded into a full byte (with a value of 127). In addition if the 708 payload contains an emulated start code, a three byte sequence equaling 0,0,1 an emulation prevention byte (3) is inserted. Functions to reverse this operation are also provided.

## SEI wire codec
`caption/sei_wire.h` exposes a standalone SEI wire codec that shares the message
chain (`sei_t` / `sei_message_t`) with the rest of the library:

- `caption_sei_decode(sei_t *out, const uint8_t *nal, size_t size)` takes a
  complete H.264 SEI NAL (including the `0x06` header and the trailing stop
  byte) and fills `out` (which must already be `sei_init`ed and empty) with an
  independent message chain at timestamp 0. On failure it returns -1 and
  `out` stays empty.
- `caption_sei_encode(const sei_t *in, uint8_t **out, size_t *size)` allocates
  an independent NAL (owned by the caller). An empty chain becomes `06 80`.
  Escaping is applied over the complete RBSP, so zero runs that span a message
  header or a payload boundary are escaped too.

The legacy `sei_parse` (payload without the NAL header) and `sei_render`
(result with the NAL header) entry points use the same implementation.

## FLV caption splitter
`caption/flv_splitter.h` distributes one AVC/FLV stream to four caption
services without re-encoding audio or video. Service 1..4 carry CC1..CC4.
Every output is a complete FLV (header plus tags); only US ATSC GA94
`user_data_type_code` 3 SEI 608 entries are projected. Native 708, invalid
entries, padding, other providers/countries and non-caption SEI messages pass
through untouched, and message order is preserved.

Routing is derived from the original input stream, not from the four filtered
outputs: each field starts on its first channel, and preambles, mid-row codes,
special/extended characters and channel-carrying controls update the selection
while basic characters inherit it. Field 1 maps to CC1/CC2 and field 2 to
CC3/CC4. Field 2 XDS sequences (which may span tags) are kept in all four
outputs and do not change the selection.

Backpressure and ownership:

- `caption_flv_splitter_new(max_tag, emit, opaque)` requires `max_tag >= 13`
  (one complete tag: 11-byte header + body + 4-byte PreviousTagSize).
- The callback receives a borrowed buffer that is valid only for the call; the
  splitter never frees caller memory and the callback must not modify the
  buffer. Return 0 to accept, 1 to pause, -1 to abort. Services are offered in
  order 1..4; after a pause only the not-yet-accepted service is retried with
  the same bytes.
- `caption_flv_splitter_feed(ctx, data, size, &consumed)` consumes whole
  headers/tags only after all four outputs are accepted, so `*consumed` is the
  number of input bytes actually taken. Feed zero bytes to re-drive pending
  output.
- `caption_flv_splitter_finish` is idempotent after success; a truncated or
  malformed stream, or a callback abort, permanently fails the splitter.
- `caption_flv_splitter_free` discards pending output; it never flushes it.

## Characters
| | | | | | | | | | | | | | | | | |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
|BNA| |!|"|#|$|%|&|’|(|)|á|+|,|-|.|/|
|BNA|0|1|2|3|4|5|6|7|8|9|:|;|<|=|>|?|
|BNA|@|A|B|C|D|E|F|G|H|I|J|K|L|M|N|O|
|BNA|P|Q|R|S|T|U|V|W|X|Y|Z|[|é|]|í|ó|
|BNA|ú|a|b|c|d|e|f|g|h|i|j|k|l|m|n|o|
|BNA|p|q|r|s|t|u|v|w|x|y|z|ç|÷|Ñ|ñ|█|
|SNA|®|°|½|¿|™|¢|£|♪|à|&nbsp;|è|â|ê|î|ô|û|
|WES|Á|É|Ó|Ú|Ü|ü|‘|¡|*|'|—|©|℠|•|“|”|
|WEF|À|Â|Ç|È|Ê|Ë|ë|Î|Ï|ï|Ô|Ù|ù|Û|«|»|
|WEP|Ã|ã|Í|Ì|ì|Ò|ò|Õ|õ|{|}|&#92;|^|_|&#124;|~|
|WEG|Ä|ä|Ö|ö|ß|¥|¤|¦|Å|å|Ø|ø|┌|┐|└|┘|

* BNA = Basic North American character set
* SNA = Special North American character set
* WES = Extended Western European character set : Extended Spanish/Miscellaneous
* WEF = Extended Western European character set : Extended French
* WEP = Extended Western European character set : Portuguese
* WEG = Extended Western European character set : German/Danish

## Limitations
Current B-frame support for caption creation is minimal. libcaption ensures no re-ordering of captions is required
on playback.

## Build Directions
# Mac Os/Linux
Install build dependencies (git, cmake, a compiler such as xcode, gcc or clang and optionally re2c and ffmpeg)
* run `cmake . && make`
* or to compile without re2c `cmake -DENABLE_RE2C=OFF . && make`
* finally `sudo make install` to install
# Windows
I have never tested libcaption in windows. It is written in pure C with no dependencies,
so there is no reason it would not work.
