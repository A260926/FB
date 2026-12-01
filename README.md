libilbc
=======

[![Build Status](https://travis-ci.org/TimothyGu/libilbc.svg)](https://travis-ci.org/TimothyGu/libilbc)

This is a packaging friendly copy of the iLBC codec from the WebRTC
project. It provides a base for distribution packages and can be used
as drop-in replacement for the non-free code from RFC 3591.

Contributing
------------

Only bug fixes and upstream merges are allowed. If you would like to fix
the source code that would benefit upstream as well, please consider sending
your patch to WebRTC first.

Continuous decoding of mixed 20 ms / 30 ms frames
--------------------------------------------------

The classic `WebRtcIlbcfix_Decode()` API is bound to one frame length:
feeding it a packet of the other length re-initializes the decoder, which
discards the enhancer, synthesis, PLC and LSF history. For a playback stream
that alternates 20 ms and 30 ms frames, use the continuous entry points
instead:

```c
#include "ilbc/interface/ilbc.h"

int16_t WebRtcIlbcfix_DecoderInitContinuous(iLBC_decinst_t *inst, int16_t mode);
int16_t WebRtcIlbcfix_DecodeContinuous(iLBC_decinst_t *inst,
                                       const int16_t *encoded, int16_t len,
                                       int16_t mode, int16_t lost,
                                       int16_t *decoded, int16_t *speechType);
```

`mode` (20 or 30) is given explicitly on every call, so a single instance can
consume `20 → 30 → 20 …` without resetting. Each call advances exactly one
frame. Pass `encoded = NULL, len = 0, lost = 1` for a lost frame; otherwise
`len` must be 38 bytes (20 ms) or 50 bytes (30 ms). The call returns 160 or
240
(the samples written to `decoded`) and sets `*speechType = 1`. Invalid
arguments return -1 and leave both the decoder state and the output buffer
untouched. Provide room for at least 240 output samples.

The continuous decoder always uses the enhancer. The legacy entry points
(`WebRtcIlbcfix_Decode`, `Decode20Ms`, `Decode30Ms`, `DecodePlc`) refuse an
instance initialized continuously and return -1; re-initializing the instance
switches between the two families. A 30 ms-only stream decoded through the
continuous API is sample-identical to the legacy fixed-mode decoder.

### Playback time line

The continuous path has a fixed 80-sample (10 ms at 8 kHz) output delay. Let
`T` be the number of samples already returned by earlier calls and `n` the
length of the current frame (160 or 240). The `n` samples returned by the call
are the audio source samples on the absolute axis `[T-80, T+n-80)`. Source
positions before zero are synthesized with a zero residual and the unit LPC
filter, so the first returned block starts with 80 leading zeros. Every
subsequent call continues exactly where the previous one stopped; nothing is
inserted or removed at a frame-length change.

Internally all state lives on that axis: the residual history, the synthesis
filter used for each 40-sample sub-block, the enhancer buffer and its pitch
prediction, and the PLC state. Switching frame lengths keeps the LSF
interpolation history, synthesis and high-pass filter state, pitch, enhancer
residual and period history, and the PLC residual/random state.

### Packet loss

Lost frames may follow received frames of either length. The PLC predicts and
selects samples from the most recent real reconstruction, including residual
that the PLC itself generated earlier; at least the last 240 samples are
retained and a shorter history is zero padded at its front. The accumulated
lost-sample count includes the current frame, and the Q15 base gain is
`32767`, `29491`, `22938`, `16384` and `0` for totals past `320`, `640`,
`960` and `1280` samples respectively. A received frame clears the count but
keeps the synthesis history and the random generator state. All of this state
belongs to the instance and does not grow with playback time.

How Do I Merge Upstream Changes?
--------------------------------

It is very easy, as I have merged the WebRTC sources to create Git metadata
for file renames.

    git remote add upstream http://git.chromium.org/external/webrtc.git
    git fetch upstream
    git merge upstream/master

In most cases this will turn out fine. If there are some upstream additions,
you will have to remove them by hand.

**Always check `git status` before committing the merge** to make sure
nothing unneeded is added!!!
