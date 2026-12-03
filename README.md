libilbc
=======

[![Build Status](https://travis-ci.org/TimothyGu/libilbc.svg)](https://travis-ci.org/TimothyGu/libilbc)

This is a packaging friendly copy of the iLBC codec from the WebRTC
project. It provides a base for distribution packages and can be used
as drop-in replacement for the non-free code from RFC 3591.

Continuous decoding across frame sizes
--------------------------------------

`WebRtcIlbcfix_DecoderInitContinuous()` and
`WebRtcIlbcfix_DecodeContinuous()` decode a single 8 kHz stream whose
frames may be 20 ms or 30 ms long without restarting synthesis when the
frame length changes. Initialize once, then call `DecodeContinuous` once
per frame, stating the frame length in `mode`:

* good frame: `len` is 38 (20 ms) or 50 (30 ms) bytes, `lost = 0`;
* lost frame: `encoded = NULL`, `len = 0`, `lost = 1`.

Every call advances exactly one frame and returns 160 or 240 samples
(the caller provides room for 240). The path has a fixed playback delay
of 80 samples: with `T` the number of samples produced before the call,
a frame of length `n` yields the source-axis interval `[T-80, T+n-80)`.
Negative coordinates at the very start of a stream are filled with a
zero residual and a unit LPC filter. Switching between 20 and 30 ms
keeps LSF interpolation, synthesis/high-pass memory, pitch and enhancer
history, and the PLC random state; the legacy entry points keep their
old fixed-mode behaviour. An instance uses either the legacy or the
continuous entry points; re-initializing switches between them.

Contributing
------------

Only bug fixes and upstream merges are allowed. If you would like to fix
the source code that would benefit upstream as well, please consider sending
your patch to WebRTC first.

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
