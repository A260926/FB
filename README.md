# h261enc
A useless H.261 encoder with RDO

I do not know how the H.261 video buffer model works.

## RTP packet output (src/h261/h261_rtp.h)

`h261_rtp_capture_picture()` replaces one `h261_write_picture_header()` +
`h261_encode_gobs()` pair in the classic caller flow. It performs exactly that
one official encode on the context — identical bitstream, reconstruction and
reference side effects, and the writer's bit phase is preserved: capture never
flushes or pads the elementary stream. Along the way it seals the produced
bits (including tail bits the writer has not yet committed to a full byte) and
the macroblock boundary information into an opaque `h261_rtp_picture_t`.

The sealed picture owns its data. It stays valid after the context and the
external frame buffers are released, it can be packetized any number of times
with different MTUs, and captures on different contexts never share state.
Release it with `h261_rtp_picture_free()` (`free(NULL)` is harmless).

`h261_rtp_packetize()` emits RFC 2032 section 4 packets through a synchronous
callback: a fixed 12 byte RTP header (PT=31, marker only on the last packet of
a picture, 16 bit sequence number wrap), then the 4 byte H.261 payload header
(I=0, V=1), then the payload. `mtu` is the total packet size (17..65535)
including both headers. All argument and size errors are reported before any
packet is emitted; a too-small MTU can simply be retried larger on the same
sealed picture without re-encoding.

### Bit boundaries

Packets begin and end only on complete macroblock-layer units; no zero
stuffing is introduced at picture, GOB or macroblock boundaries. A non-empty
GOB header travels in the same packet as the first coded macroblock of its
GOB; an empty GOB header is one atomic unit; GOBs may be merged into one
packet. SBIT/EBIT mark the unused bits of the first/last payload byte, so
neighbouring packets may share a source byte and the concatenated valid bits
reproduce the captured picture exactly. Packets that start at a picture or GOB
header zero all five context fields (GOBN/MBAP/QUANT/HMVD/VMVD); other packets
describe the last coded macroblock before the packet (MBAP = address-1, QUANT
= GQUANT/MQUANT in effect, HMVD/VMVD = its signed 5-bit motion vector if it
was MC, else zero), so a receiver can resume decoding after packet loss.

When this path is not used, the encoder keeps emitting the raw elementary
stream exactly as before.

## Example

`examples/rtp_capture.c <output>` captures two QCIF frames and writes each
RTP packet as a 4 byte big-endian length followed by the packet bytes.
