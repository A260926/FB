# Resumable render sessions in libSoX

A resumable render session drives an already-assembled effects chain in
fixed-size steps without a background thread, so an offline editor can
render a preview one chunk at a time and yield between chunks.

## API

* `sox_render_session_t * sox_render_session_create(sox_effects_chain_t * chain)`
* `int sox_render_session_step(sox_render_session_t * session, size_t frame_budget, size_t * frames_written, sox_bool * finished)`
* `void sox_render_session_delete(sox_render_session_t * session)`

The type is opaque; only the three functions above may touch it.

## Budget units

`frame_budget` and `frames_written` are counted in **complete frames** at
the input of the final sink effect.  One frame contains every channel of
that signal, so for a stereo sink a budget of 7 means at most 14 samples
reach the sink during the call.  The sink never accepts more than the
budget; a budget of 0 makes the call succeed without any progress.  A sink
is free to accept fewer frames than offered (even a single frame when input
is available); the scheduler keeps flowing within the same step until the
budget is met or the chain cannot produce more right now.

All flow/drain scheduling, samples already read but not yet delivered, the
interleaved/uninterleaved per-channel buffer layouts and the upstream
end-of-stream state are held in the chain's existing fixed-size buffers and
in the session, so memory use does not grow with the length of the audio and
`sox_globals.bufsiz` is never modified to emulate a budget.

## Ownership and chain restrictions

* The chain is **borrowed**, never owned.  `sox_render_session_delete()`
  does not delete the chain or stop its effects; the caller still owns it
  and must eventually call `sox_delete_effects_chain()`.
* At creation the chain must already be assembled, with at least a source
  effect first and a final sink effect.  Creation consumes no PCM and does
  not start any effect again; effects stay in the state `sox_add_effect()`
  left them.
* Only one session may exist for a chain at a time.  While a session is
  alive the chain must not be edited, and the legacy
  `sox_flow_effects()` entry point must not be called on it (it rejects a
  chain that has an active session).  Two sessions on two different chains
  may be advanced interleaved; they share no state.
* A session may be deleted before it has finished (the render is simply
  abandoned); the chain can then be deleted normally.

## Return values and lifecycle after an error

* A step returns `SOX_SUCCESS` while the session is usable.
* A normal end of stream sets `*finished` to true.  Later steps keep
  returning `SOX_SUCCESS` with `*frames_written == 0` and
  `*finished == true`.  When a step reaches exactly its budget it may
  return `*finished == false`; the following step confirms the end.
* An intermediate effect returning `SOX_EOF` (for example `trim` ending at
  its position while upstream data remains) is a normal trim completion,
  not an error: the remaining effects continue to drain.
* If the **final sink** returns `SOX_EOF`, the session terminates as an
  error.  Complete frames already consumed during that call are retained,
  the step returns `SOX_EOF`, and every subsequent step returns `SOX_EOF`
  without entering any effect, until the session is deleted.
* Null output pointers, a null session, or an invalid chain are rejected
  before any effect is called.

The legacy `sox_flow_effects()` keeps its existing callback and return
conventions and shares the same flow/drain execution core; the abort
behavior of its callback is not made resumable.

## Reference programs

* `examples/render_worker.c` — standalone worker that renders an in-memory
  128-frame stereo signal through real `trim` and `gain` effects, driven by
  4-byte little-endian frame-budget commands on stdin and answering with an
  8-byte little-endian header (frames, status) followed by s32le PCM.
* `examples/render_session.cpp` — C++17/POSIX host that starts the worker
  over two pipes with `fork`/`exec`, drives it with interleaved 0/1/7/11
  budgets, streams each PCM response straight to an output file, and waits
  for the worker to exit.
