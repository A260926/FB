Local build: CMake, a C99 compiler and libm. libogg is bundled under vendor/ogg.
Run `bash task_support/run.sh baseline` to compile the unchanged scalar production codec and encode/decode eight synthetic frames. The baseline also checks the existing post-header Huffman setter rejection. It does not implement compressed-packet rewriting.
After adding the requested implementation, tests and example, run `bash task_support/run.sh target`. This requires tests/rehuff_cases.c and examples/rehuff_demo.c, runs all three registered assertion groups, generates and reads back an Ogg Theora example, and reruns the baseline.
The CMake scaffold builds portable scalar sources from lib/*.c and excludes encoder_disabled.c and collect.c. New production .c files there are included on the next configure.

The original codec sources are unchanged; the rewrite feature is the new `include/theora/rehuff.h` + `lib/rehuff.c` (and the build files list them). Files under repro/ and task_support/ are local build and execution scaffolding, offered under CC0-1.0; upstream license files remain authoritative for their own source.

## Direct Huffman migration (`th_rehuff_*`)

`include/theora/rehuff.h` provides a compressed-packet-only path for moving an existing Theora 3.2.x stream onto a unified set of 80 complete Huffman tables:

- `th_rehuff_alloc(info, setup, codes)` copies the header geometry, the quantizer parameters and the source decode trees, and copies the 80 target `th_huff_code[80][32]` tables. The caller may release `th_setup_info` and the code array afterwards. Invalid tables (wrong lengths, non-complete/non-prefix trees) or allocation failure return `NULL`.
- `th_rehuff_headerout(ctx, &op)` serializes the replacement setup packet: the original quantizer tables are re-emitted unchanged and only the 80 Huffman trees are replaced. The identification and comment packets stay with the caller and are passed through untouched.
- `th_rehuff_packetin(ctx, &in, &out)` rewrites one video packet. It walks the exact bitstream state machine (frame header, coded-block flags and their RLE runs, macro-block modes, motion vectors, QI RLE passes, the four table-selection nibbles, and the coefficient/color-plane interleaved token stream with zero runs and EOB runs that cross planes and coefficient positions), maps every external 32-symbol token to the matching target codeword, and copies all extra bits and every non-token field verbatim. Only the final byte is zero-padded. Rewriting with the same tables is byte-identical to the canonical encoded packet.
- `th_rehuff_free(ctx)` releases the context; `free(NULL)` is safe.

### Packet memory ownership

The `ogg_packet` filled by either output call references memory owned by the `th_rehuff_ctx`. That memory is borrowed: it remains valid until the next **successful** `th_rehuff_headerout()`/`th_rehuff_packetin()` on the same context or until `th_rehuff_free()`. A failed output call does not modify the caller's `ogg_packet` and does not invalidate the previous successful result; the context can be reused for a later legal packet. Callers that need to keep an output packet across subsequent calls must copy its `packet`/`bytes` (the demo and tests do this before muxing or decoding). Input packets and their contents/metadata are never modified.

### Why no reference pixels are needed

The transform is a pure entropy-coding remap. The Huffman tables only assign codewords to the fixed 32 DCT token alphabet; the token identity, its extra bits, the run/EOB structure and every syntax element that determines reconstruction are preserved bit-for-bit. The rewriter therefore never allocates pixel planes, never calls the pixel decode or encode entry points, and never reconstructs or re-quantizes coefficients. Its working set is proportional to the number of fragments in the current frame (geometry tables plus per-packet flag/state scratch), not to the whole video or any reference frame. Because the decoded token stream is semantically identical, a normal decoder using the replacement setup reproduces exactly the same pixels and granule positions; the tests verify this plane-by-plane and row-by-row for continuous I/P sequences in 4:2:0, 4:2:2 and 4:4:4.
