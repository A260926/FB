# Picture capture and RFC2032 packet output

Use `#include "h261_decl.h"` before the new `h261_rtp.h`.
The public header includes stdint.h/stddef.h and defines an opaque `h261_rtp_picture_t`.

```c
typedef struct h261_rtp_picture h261_rtp_picture_t;
typedef void (*h261_rtp_emit_fn)(const uint8_t *packet, size_t bytes, void *opaque);
int h261_rtp_capture_picture(h261_context_t *ctx, h261_rtp_picture_t **out);
int h261_rtp_packetize(const h261_rtp_picture_t *picture, size_t mtu,
                       uint32_t ssrc, uint32_t timestamp, uint16_t *next_sequence,
                       h261_rtp_emit_fn emit, void *opaque);
void h261_rtp_picture_free(h261_rtp_picture_t *picture);
```

Both int APIs return 0 on success and nonzero on error. Null required arguments
are errors; free(NULL) is harmless. capture does not retain the context or
external frame buffers. It replaces only `h261_write_picture_header(ctx)` and
`h261_encode_gobs(ctx)` in the old caller; init/rate/reference management stays
in the caller. The original writer's phase and future elementary stream are
preserved, with no flush or padding introduced by capture. `out` changes only
on successful capture. No promise of recovering the context after allocation
failure during encoding is required; release all partial resources.

The packet callback is synchronous, borrows bytes only for the call, and cannot
fail or reenter. Preflight all size/argument errors before emitting anything.
On successful packetization next_sequence advances by the actual packet count,
modulo 65536; on failure it stays unchanged. No context is accessed while
packetizing a sealed picture. MTU is a total packet size in [17,65535].
There are no CSRCs, extensions, padding, or aggregation across pictures.
Previous encoded MBA is the actual 1-based address, so MBAP stores address-1.
Reference MV fields describe the last encoded MC macroblock, even when the next
MBA gap or row boundary will cause the decoder to reset that predictor. If that
last encoded macroblock was non-MC, both fields are zero. A header start has all
five context fields zero. Use the signed 5-bit fields exactly as RFC2032.
