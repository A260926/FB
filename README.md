ADPCM-XQ library subset, BSD-3-Clause. Upstream source files are unchanged.
Build and run the existing encoder/decoder with bash task_support/run.sh baseline.
C11 compiler and system libm are the only prerequisites.
The target runner expects tests/bridge_test.c and examples/bridge.c; run it with
bash task_support/run.sh target, which also builds the production API consumer
(checks/api_consumer.c) and the bridge example (examples/bridge.c).

Bridge encoder
--------------

adpcm_encode_bridge() encodes a short, self-contained standard 4-bit IMA ADPCM
block whose real codewords drive a standard decoder from the block header
(pcm[0], initial_index) exactly to (final_predictor, final_index) after
frames - 1 codewords. Among every sequence that reaches that endpoint it
minimises the sum of squared differences between reconstructed and original
PCM (computed exactly in uint64_t), breaking equal-error ties with the
lexicographically smallest 0..15 codeword sequence (not the packed bytes).

  int adpcm_encode_bridge(uint8_t *out, size_t capacity,
      const int16_t *pcm, int frames, int initial_index,
      int16_t final_predictor, int final_index,
      uint32_t state_limit, adpcm_bridge_result *result);

`result` is `{ size_t bytes; uint64_t sse; }`. On success the block is a complete
decodable block of `4 + 4*ceil((frames-1)/8)` bytes: the 4-byte header holds
pcm[0] verbatim and initial_index, real codewords are packed low nibble first,
and any short-chunk codewords are zero padding. Only the frames-1 real codewords
count toward the endpoint and the SSE.

The search is an exact layered Viterbi over merged (predictor, index) decoder
states: each layer keeps the best cost and the lexicographically smallest
codeword prefix for every distinct state, so it never enumerates all 16^(frames-1)
sequences and never uses a greedy walk or a sliding window. It shares
adpcm_step_state() with adpcm_decode_block(), so the step table, delta
construction, saturation and index clamp match production exactly. It does not
take an encoder context and performs no noise shaping; the other code widths
(2/3/5-bit) and shaping paths are untouched.

Constraints and return codes:

  frames                     2..33
  initial_index, final_index 0..88
  state_limit                1..6000000  (bound on distinct states per layer)
  inputs/outputs             must not overlap

  ADPCM_BRIDGE_OK        1   success (out and result written)
  ADPCM_BRIDGE_NO_PATH   0   endpoint is provably unreachable
  ADPCM_BRIDGE_INVALID  -1   bad argument or insufficient capacity
  ADPCM_BRIDGE_LIMIT    -2   a layer exceeded state_limit (search truncated)
  ADPCM_BRIDGE_NOMEM    -3   temporary allocation failed

On every non-success return both `out` and `result` are left completely
untouched, so a later independent retry with the same buffers can still succeed.
LIMIT is never used to hide a skipped search, and a truncated search is never
reported as NO_PATH. When no layer exceeds state_limit the full exact search is
performed and the true global optimum is returned.

Resource limits: the exact state space is bounded by at most 65536*89 distinct
(predictor, index) pairs, and the implementation allocates a fixed 23.3 MiB
deduplication map plus two layer arrays capped at state_limit entries. Very
wide-amplitude 33-frame requests can therefore take several seconds and stay
within that bound; no recursion or all-sequence enumeration is used. A per-layer
distinct-state count above state_limit returns ADPCM_BRIDGE_LIMIT.

Calling example: see examples/bridge.c (prints BRIDGE_EXAMPLE_OK). Tests: see
tests/bridge_test.c, which registers optimal, wire and failure groups through
task_support/check.h and verifies short inputs against an independent exhaustive
enumeration plus a production-decoder round trip.
