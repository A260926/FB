# Damage-aware MPEG-1 session

New public header `pdmp3_damage.h` exposes an opaque `pdmp3_damage_session`, and:

```c
pdmp3_damage_session *pdmp3_damage_new(void);
void pdmp3_damage_delete(pdmp3_damage_session *s);
int pdmp3_damage_feed(pdmp3_damage_session *s, const unsigned char *data,
                      const unsigned char *known, size_t bytes);
int pdmp3_damage_finish(pdmp3_damage_session *s);
int pdmp3_damage_getformat(const pdmp3_damage_session *s, long *rate, unsigned *channels);
int pdmp3_damage_read(pdmp3_damage_session *s, int16_t *pcm, uint8_t *suppressed,
                      size_t frame_capacity, size_t *frames_done);
```

Header includes stddef.h/stdint.h. Status values: OK=0, END=1, ERR=-1,
NEED_MORE=-10, NO_SPACE=7. No output format barrier. getformat is a query:
NEED_MORE before a complete first header, then OK, does not advance decoding.
Input is fixed-rate/fixed-channel MPEG-1 Layer III, table bitrates, valid side
information and structurally valid main data before any known=0 overwrite.
CRC words and all header/side-info bytes must be known; CRC revalidation and
corrupt structural syntax are outside scope. Ordinary/joint/dual stereo and
mono, all four window types and mixed blocks, VBR/padding/CRC presence are in
scope. Unknown data is confined to main-data slots, including ancillary bytes.
No ID3, gapless, free format or MPEG-2/2.5. First frame main_data_begin=0.

feed atomically copies data and one known byte (0 or 1) per compressed byte.
NULL known means all trusted. Zero length succeeds without dereferencing data.
NO_SPACE accepts nothing; callers may chunk input to fit. Successful feed must
copy the mask along with data; later caller writes have no effect. Invalid
parameters accept nothing. No feed after finish. finish is idempotent and adds
no padding frame. read returns OK for any nonempty output, NEED_MORE for no
output before EOF, END after all complete frames, ERR for a truncated final
frame after any already completed PCM is drained. Zero capacity returns OK and
done=0 without advancing. A nonzero output capacity needs both output pointers.

`pcm` is native signed-16 interleaved audio, capacity/done in complete channel
frames. `suppressed[i]` is the bitmask of channels whose *new spectrum* in the
source granule for output frame i was suppressed (bit0=L/mono, bit1=R). It does
not claim the PCM or historical overlap is zero. Read may split a granule at any
sample, so marks and PCM must stay aligned. Two granules per physical frame,
576 output frames per granule; finish emits every complete frame exactly once.

Construct the logical byte tape by concatenating physical main-data slots,
excluding headers, CRC and side information. Frame i starts its part2_3 data
at bit `8*(C_i-main_data_begin)` in this tape, where C_i is total earlier
main-data bytes. Granule/channel spans follow gr0L,gr0R,gr1L,gr1R (mono has two).
A span is untrusted if it intersects any unknown byte. Zero-bit fields do not
intersect any byte. A channel/granule with any untrusted scalefactor or Huffman
bits cannot reconstruct its new spectrum. Still preserve trusted scalefactor
groups parsed before a damaged Huffman suffix. SCFSI propagation is per reused
long-block group: only a reused group with unknown source bits propagates
suppression. Damage to gr0 Huffman alone does not poison a reused known group.
Untrusted unused ancillary bytes do not suppress anything. For joint stereo
with nonzero mode_extension, if either channel is suppressed, suppress both
channels in that granule before stereo reconstruction. In ordinary stereo or
dual channel, the other channel remains usable.

Never Huffman-decode an untrusted span. Skip by declared bit lengths and keep
valid channel spans parseable. Replace suppressed channels by zero spectrum
at the requantized/reordered spectral boundary, then run normal antialias,
IMDCT/window/overlap and QMF continuously. Retain known source scalefactors for
SCFSI even if a joint-stereo dependency suppresses the channel's audio.
No reset, PCM mute, previous-PCM repetition, full-file buffering or alternate
codec. Input mask, reservoir, scalefactors, pending PCM, IMDCT and QMF histories
are session-owned; two sequentially interleaved sessions are independent.
Storage has a documented fixed bound independent of stream duration.

New implementation `pdmp3_damage.c` must use the original decoder stages;
refactoring production stages into src/ is allowed. Keep legacy symbols and
ordinary single-session valid audio compatible. This task does not retrofit
legacy format-change notifications.
