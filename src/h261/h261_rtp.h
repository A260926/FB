/*
Copyright (c) 2013, Ralf Willenbacher
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in
   the documentation and/or other materials provided with the
   distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBLE SUCH DAMAGE.
*/

/*
 * Picture capture and RFC 2032 (H.261 over RTP) packet output.
 *
 * Include h261_decl.h before this header so h261_context_t is known.
 *
 * h261_rtp_capture_picture() replaces one call pair of
 * h261_write_picture_header() + h261_encode_gobs() in the classic
 * caller flow.  It performs exactly that one official encode on the
 * context (identical bitstream, reconstruction and reference side
 * effects, no flush or padding of the writer) and additionally seals
 * the produced bits plus macroblock boundary information into an
 * independently owned picture object.  The sealed picture survives
 * the context and may be packetized repeatedly with different MTUs.
 *
 * h261_rtp_packetize() emits RFC 2032 section 4 wire packets
 * (12 byte RTP header, PT=31, 4 byte H.261 payload header with
 * I=0/V=1, payload) through the synchronous emit callback.  Packets
 * start and end on legal macroblock layer boundaries only; no zero
 * padding is ever introduced into the H.261 bit stream.
 */

#ifndef __H261_RTP_H__
#define __H261_RTP_H__

#include <stdint.h>
#include <stddef.h>

typedef struct h261_rtp_picture h261_rtp_picture_t;

/* synchronous packet sink; bytes are borrowed for the call only */
typedef void (*h261_rtp_emit_fn)(const uint8_t *packet, size_t bytes, void *opaque);

/* Encode one picture on ctx (as h261_write_picture_header +
 * h261_encode_gobs would) and seal the compressed bits and macroblock
 * boundaries into *out.  Returns 0 on success, nonzero on error.
 * *out is only modified on success. */
int h261_rtp_capture_picture(h261_context_t *ctx, h261_rtp_picture_t **out);

/* Packetize a sealed picture.  mtu is the total packet size including
 * the 12 byte RTP header and the 4 byte H.261 header, range 17..65535.
 * ssrc/timestamp are placed into every RTP header; the marker bit is
 * set on the last packet of the picture only.  *next_sequence is the
 * 16 bit sequence number of the first packet and advances by the
 * number of emitted packets modulo 65536 on success; it stays
 * unchanged on failure.  All argument and size errors are detected
 * before anything is emitted.  Returns 0 on success, nonzero on
 * error. */
int h261_rtp_packetize(const h261_rtp_picture_t *picture, size_t mtu,
                       uint32_t ssrc, uint32_t timestamp, uint16_t *next_sequence,
                       h261_rtp_emit_fn emit, void *opaque);

/* Release a sealed picture; free(NULL) is harmless. */
void h261_rtp_picture_free(h261_rtp_picture_t *picture);

#endif
