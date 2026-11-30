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
 * Picture capture and RFC 2032 packet output.
 *
 * The capture reuses the unmodified encoder core.  The GOB driver
 * loop from h261_gob.c is compiled in once more (the same way
 * h261_moded.c reuses h261_mbcoder.c) with the macroblock encode and
 * write calls routed through local hooks, so the official bit stream
 * is produced by the very same encoder functions while macroblock
 * boundaries and the coding state in effect after each coded
 * macroblock are recorded on the side.  Trial writes performed by
 * mode decision never reach these hooks, so they leave no record.
 * Nothing is flushed or padded: the bit positions recorded are those
 * of the running elementary stream writer, and the sealed picture
 * simply copies the bytes (including the still pending tail bits of
 * the writer's codeword) that this picture contributed.
 */

#include "h261_decl.h"
#include "h261_rtp.h"

#define H261_RTP_HEADER_BYTES   12
#define H261_RTP_H261_BYTES     4
#define H261_RTP_OVERHEAD       ( H261_RTP_HEADER_BYTES + H261_RTP_H261_BYTES )

#define H261_RTP_MTU_MIN        17
#define H261_RTP_MTU_MAX        65535

#define H261_RTP_PAYLOAD_TYPE   31

/* one indivisible packetization unit: a picture/GOB header run glued
 * to the first coded macroblock of its GOB, a lone coded macroblock,
 * or the header of an empty GOB */
typedef struct {
	uint32_t	i_start_bit;	/* bit offset within the sealed picture */
	uint32_t	i_end_bit;
	uint8_t		b_header_start;	/* atom begins with picture or GOB header */
	uint8_t		b_has_mb;
	uint8_t		i_gobn;		/* GOB number of the last coded macroblock */
	uint8_t		i_mba;		/* its 1-based macroblock address */
	uint8_t		i_quant;	/* quantizer in effect after it */
	uint8_t		b_mc;		/* it was motion compensated */
	int8_t		i_mv_x;		/* its motion vector (reference for MVD) */
	int8_t		i_mv_y;
} h261_rtp_atom_t;

struct h261_rtp_picture {
	uint8_t			*pui8_data;	/* bytes carrying the picture bits */
	size_t			i_data_bytes;
	uint32_t		i_total_bits;	/* number of picture bits */
	uint32_t		i_start_bit;	/* bit offset of the first picture bit in pui8_data[0] */
	h261_rtp_atom_t		*ps_atoms;
	size_t			i_atom_count;
};

/* ---- capture time boundary recording -------------------------------- */

#define H261_RTP_OPEN_NONE	0
#define H261_RTP_OPEN_PH	1
#define H261_RTP_OPEN_GH	2

typedef struct {
	h261_rtp_atom_t	*ps_atoms;
	size_t		i_atom_count;
	size_t		i_atom_cap;
	int		i_failed;
	long		l_bits_before;	/* writer position at picture start */
	long		l_last_write_end;
	int		i_last_gobn;
	int		i_open_kind;	/* pending header run not yet joined to a macroblock */
	long		l_open_start;
	int		i_open_gobn;
	int		i_abs_mba;	/* 1-based macroblock address within current GOB */
} h261_rtp_builder_t;

/* only non-NULL while a capture is running on this thread of control */
static h261_rtp_builder_t *g_ps_rtp_builder;

static void h261_rtp_trace_reset( h261_rtp_builder_t *ps_builder, long l_bits_before )
{
	memset( ps_builder, 0, sizeof( *ps_builder ) );
	ps_builder->l_bits_before = l_bits_before;
	ps_builder->l_last_write_end = l_bits_before;
	ps_builder->i_last_gobn = -1;
	ps_builder->i_open_kind = H261_RTP_OPEN_NONE;
}

static void h261_rtp_push_atom( h261_rtp_builder_t *ps_builder, long l_start, long l_end,
	int i_header_start, int i_has_mb, int i_gobn, int i_mba, int i_quant,
	int i_mc, int i_mv_x, int i_mv_y )
{
	h261_rtp_atom_t *ps_atom;

	if( ps_builder->i_failed )
	{
		return;
	}
	if( ps_builder->i_atom_count == ps_builder->i_atom_cap )
	{
		size_t i_new_cap = ps_builder->i_atom_cap ? ps_builder->i_atom_cap * 2 : 64;
		h261_rtp_atom_t *ps_new = realloc( ps_builder->ps_atoms, i_new_cap * sizeof( h261_rtp_atom_t ) );
		if( !ps_new )
		{
			ps_builder->i_failed = 1;
			return;
		}
		ps_builder->ps_atoms = ps_new;
		ps_builder->i_atom_cap = i_new_cap;
	}
	ps_atom = &ps_builder->ps_atoms[ ps_builder->i_atom_count++ ];
	ps_atom->i_start_bit = ( uint32_t ) ( l_start - ps_builder->l_bits_before );
	ps_atom->i_end_bit = ( uint32_t ) ( l_end - ps_builder->l_bits_before );
	ps_atom->b_header_start = ( uint8_t ) i_header_start;
	ps_atom->b_has_mb = ( uint8_t ) i_has_mb;
	ps_atom->i_gobn = ( uint8_t ) i_gobn;
	ps_atom->i_mba = ( uint8_t ) i_mba;
	ps_atom->i_quant = ( uint8_t ) i_quant;
	ps_atom->b_mc = ( uint8_t ) i_mc;
	ps_atom->i_mv_x = ( int8_t ) i_mv_x;
	ps_atom->i_mv_y = ( int8_t ) i_mv_y;
}

static void h261_rtp_trace_picture_header( h261_rtp_builder_t *ps_builder, long l_start, long l_end )
{
	/* the picture header cannot end a packet; it glues to whatever follows */
	ps_builder->i_open_kind = H261_RTP_OPEN_PH;
	ps_builder->l_open_start = l_start;
	ps_builder->l_last_write_end = l_end;
}

static void h261_rtp_trace_mb_entry( h261_rtp_builder_t *ps_builder, h261_context_t *ps_ctx )
{
	h261_gob_t *ps_gob = &ps_ctx->s_picture.s_groups_of_blocks;
	long l_pos = h261_bitstream_bits( &ps_ctx->s_bitstream );

	if( ps_gob->i_group_number != ps_builder->i_last_gobn )
	{
		/* the new GOB header spans [l_last_write_end, l_pos) */
		if( ps_builder->i_open_kind == H261_RTP_OPEN_GH )
		{
			/* previous GOB carried no coded macroblock: its header
			 * is a complete atom on its own */
			h261_rtp_push_atom( ps_builder, ps_builder->l_open_start, ps_builder->l_last_write_end,
				1, 0, ps_builder->i_open_gobn, 0, 0, 0, 0, 0 );
			ps_builder->l_open_start = ps_builder->l_last_write_end;
		}
		else if( ps_builder->i_open_kind == H261_RTP_OPEN_NONE )
		{
			ps_builder->l_open_start = ps_builder->l_last_write_end;
		}
		/* H261_RTP_OPEN_PH keeps l_open_start at the picture header start */
		ps_builder->i_open_kind = H261_RTP_OPEN_GH;
		ps_builder->i_open_gobn = ps_gob->i_group_number;
		ps_builder->i_last_gobn = ps_gob->i_group_number;
		ps_builder->i_abs_mba = 0;
		ps_builder->l_last_write_end = l_pos;
	}
}

static void h261_rtp_trace_mb_written( h261_rtp_builder_t *ps_builder, h261_context_t *ps_ctx,
	int i_mba_diff, long l_start, long l_end )
{
	h261_gob_t *ps_gob = &ps_ctx->s_picture.s_groups_of_blocks;
	h261_macroblock_t *ps_mb = &ps_gob->s_macroblock;
	int i_quant = ps_gob->s_coding_vars.i_quantiser;
	int i_mc = ( ps_mb->i_macroblock_type_flags & H261_MB_MC ) != 0;
	int i_mv_x = 0, i_mv_y = 0;

	/* coding state in effect after this macroblock, mirroring the
	 * update rules of the GOB driver loop */
	if( ps_mb->i_macroblock_type_flags & H261_MB_COEFF )
	{
		i_quant = ps_mb->i_macroblock_quant;
	}
	if( i_mc )
	{
		i_mv_x = ps_mb->rgi_mv[ 0 ];
		i_mv_y = ps_mb->rgi_mv[ 1 ];
	}

	ps_builder->i_abs_mba += i_mba_diff;

	if( ps_builder->i_open_kind != H261_RTP_OPEN_NONE )
	{
		/* first coded macroblock of the GOB: the pending header run
		 * (picture header and/or GOB header) stays glued to it */
		h261_rtp_push_atom( ps_builder, ps_builder->l_open_start, l_end,
			1, 1, ps_builder->i_last_gobn, ps_builder->i_abs_mba, i_quant, i_mc, i_mv_x, i_mv_y );
		ps_builder->i_open_kind = H261_RTP_OPEN_NONE;
	}
	else
	{
		h261_rtp_push_atom( ps_builder, l_start, l_end,
			0, 1, ps_builder->i_last_gobn, ps_builder->i_abs_mba, i_quant, i_mc, i_mv_x, i_mv_y );
	}
	ps_builder->l_last_write_end = l_end;
}

static void h261_rtp_trace_picture_end( h261_rtp_builder_t *ps_builder, long l_end )
{
	if( ps_builder->i_open_kind == H261_RTP_OPEN_GH )
	{
		/* trailing GOB without any coded macroblock */
		h261_rtp_push_atom( ps_builder, ps_builder->l_open_start, l_end,
			1, 0, ps_builder->i_open_gobn, 0, 0, 0, 0, 0 );
	}
	ps_builder->i_open_kind = H261_RTP_OPEN_NONE;
	ps_builder->l_last_write_end = l_end;
}

static Int32 h261_rtp_hook_encode_mb( h261_context_t *ps_ctx )
{
	if( g_ps_rtp_builder )
	{
		h261_rtp_trace_mb_entry( g_ps_rtp_builder, ps_ctx );
	}
	return h261_encode_macroblock( ps_ctx );
}

static Int32 h261_rtp_hook_write_mb( h261_context_t *ps_ctx, Int32 i_mb_addr )
{
	long l_start = h261_bitstream_bits( &ps_ctx->s_bitstream );
	Int32 i_ret = h261_write_macroblock( ps_ctx, i_mb_addr );
	long l_end = h261_bitstream_bits( &ps_ctx->s_bitstream );

	if( g_ps_rtp_builder )
	{
		h261_rtp_trace_mb_written( g_ps_rtp_builder, ps_ctx, i_mb_addr, l_start, l_end );
	}
	return i_ret;
}

/* reuse the encoder's GOB driver loop with the macroblock encode and
 * write calls routed through the recording hooks above; the produced
 * bit stream is identical to the unmodified driver */
static Void h261_rtp_encode_gobs_rec( h261_context_t *ps_ctx );
static Void h261_rtp_encode_gob_rec( h261_context_t *ps_ctx, Int32 i_gob_index, Int32 i_offset_x, Int32 i_offset_y );
static Void h261_rtp_write_gob_header_rec( h261_context_t *ps_ctx );

#define h261_encode_gobs	h261_rtp_encode_gobs_rec
#define h261_encode_gob		h261_rtp_encode_gob_rec
#define h261_write_gob_header	h261_rtp_write_gob_header_rec
#define h261_encode_macroblock	h261_rtp_hook_encode_mb
#define h261_write_macroblock	h261_rtp_hook_write_mb
#include "h261_gob.c"
#undef h261_encode_gobs
#undef h261_encode_gob
#undef h261_write_gob_header
#undef h261_encode_macroblock
#undef h261_write_macroblock

/* ---- public API ------------------------------------------------------ */

int h261_rtp_capture_picture( h261_context_t *ctx, h261_rtp_picture_t **out )
{
	h261_rtp_builder_t s_builder;
	h261_rtp_picture_t *ps_picture;
	h261_bitstream_t *ps_bitstream;
	long l_bits_before, l_bits_after;
	size_t i_first_byte, i_complete_bytes, i_data_bytes;
	int i_fill;

	if( !ctx || !out )
	{
		return 1;
	}

	ps_bitstream = &ctx->s_bitstream;
	l_bits_before = h261_bitstream_bits( ps_bitstream );

	h261_rtp_trace_reset( &s_builder, l_bits_before );
	g_ps_rtp_builder = &s_builder;

	/* the one official encode of this picture */
	h261_write_picture_header( ctx );
	h261_rtp_trace_picture_header( &s_builder, l_bits_before, h261_bitstream_bits( ps_bitstream ) );
	h261_rtp_encode_gobs_rec( ctx );

	l_bits_after = h261_bitstream_bits( ps_bitstream );
	h261_rtp_trace_picture_end( &s_builder, l_bits_after );
	g_ps_rtp_builder = NULL;

	if( s_builder.i_failed || !s_builder.i_atom_count )
	{
		free( s_builder.ps_atoms );
		return 1;
	}

	ps_picture = calloc( 1, sizeof( h261_rtp_picture_t ) );
	if( !ps_picture )
	{
		free( s_builder.ps_atoms );
		return 1;
	}

	/* seal the picture bits: complete bytes from the writer plus the
	 * still pending tail bits of its codeword, without flushing it */
	i_first_byte = ( size_t ) ( l_bits_before >> 3 );
	i_complete_bytes = ( size_t ) ( l_bits_after >> 3 );
	i_fill = ( int ) ( l_bits_after & 7 );
	i_data_bytes = i_complete_bytes - i_first_byte + ( i_fill ? 1 : 0 );

	ps_picture->pui8_data = malloc( i_data_bytes ? i_data_bytes : 1 );
	if( !ps_picture->pui8_data )
	{
		free( s_builder.ps_atoms );
		free( ps_picture );
		return 1;
	}
	if( i_complete_bytes > i_first_byte )
	{
		memcpy( ps_picture->pui8_data, ps_bitstream->pui8_bitstream + i_first_byte,
			i_complete_bytes - i_first_byte );
	}
	if( i_fill )
	{
		ps_picture->pui8_data[ i_data_bytes - 1 ] = ( uint8_t ) ( ps_bitstream->ui_codeword >> 24 );
	}

	ps_picture->i_data_bytes = i_data_bytes;
	ps_picture->i_total_bits = ( uint32_t ) ( l_bits_after - l_bits_before );
	ps_picture->i_start_bit = ( uint32_t ) ( l_bits_before & 7 );
	ps_picture->ps_atoms = s_builder.ps_atoms;
	ps_picture->i_atom_count = s_builder.i_atom_count;

	*out = ps_picture;
	return 0;
}

static size_t h261_rtp_payload_bytes( const h261_rtp_picture_t *ps_picture, uint32_t ui_bit0, uint32_t ui_bit1 )
{
	uint32_t ui_abs0 = ps_picture->i_start_bit + ui_bit0;
	uint32_t ui_abs1 = ps_picture->i_start_bit + ui_bit1;

	return ( size_t ) ( ( ( ui_abs1 - 1 ) >> 3 ) - ( ui_abs0 >> 3 ) + 1 );
}

int h261_rtp_packetize( const h261_rtp_picture_t *picture, size_t mtu,
	uint32_t ssrc, uint32_t timestamp, uint16_t *next_sequence,
	h261_rtp_emit_fn emit, void *opaque )
{
	uint8_t *pui8_packet;
	size_t i_atom, i_num_atoms;
	uint16_t ui16_seq;

	if( !picture || !next_sequence || !emit )
	{
		return 1;
	}
	if( mtu < H261_RTP_MTU_MIN || mtu > H261_RTP_MTU_MAX )
	{
		return 1;
	}
	if( !picture->i_atom_count || !picture->i_total_bits )
	{
		return 1;
	}

	/* preflight: every indivisible unit must fit on its own; nothing
	 * has been emitted yet when this fails */
	i_num_atoms = picture->i_atom_count;
	for( i_atom = 0; i_atom < i_num_atoms; i_atom++ )
	{
		size_t i_bytes = h261_rtp_payload_bytes( picture,
			picture->ps_atoms[ i_atom ].i_start_bit, picture->ps_atoms[ i_atom ].i_end_bit );
		if( H261_RTP_OVERHEAD + i_bytes > mtu )
		{
			return 1;
		}
	}

	pui8_packet = malloc( mtu );
	if( !pui8_packet )
	{
		return 1;
	}

	ui16_seq = *next_sequence;
	i_atom = 0;
	while( i_atom < i_num_atoms )
	{
		size_t i_last = i_atom;
		uint32_t ui_bit0 = picture->ps_atoms[ i_atom ].i_start_bit;
		uint32_t ui_bit1 = picture->ps_atoms[ i_atom ].i_end_bit;
		uint32_t ui_abs0, ui_abs1;
		size_t i_payload, i_total;
		unsigned ui_sbit, ui_ebit, ui_gobn = 0, ui_mbap = 0, ui_quant = 0, ui_hmvd = 0, ui_vmvd = 0;
		const h261_rtp_atom_t *ps_first;

		/* extend to the furthest complete unit that still fits */
		while( i_last + 1 < i_num_atoms )
		{
			uint32_t ui_cand_end = picture->ps_atoms[ i_last + 1 ].i_end_bit;
			if( H261_RTP_OVERHEAD + h261_rtp_payload_bytes( picture, ui_bit0, ui_cand_end ) > mtu )
			{
				break;
			}
			i_last++;
			ui_bit1 = ui_cand_end;
		}

		ps_first = &picture->ps_atoms[ i_atom ];
		if( !ps_first->b_header_start && i_atom > 0 && picture->ps_atoms[ i_atom - 1 ].b_has_mb )
		{
			/* mid-GOB start: describe the last coded macroblock before
			 * this packet (the state in effect at the slice start) */
			const h261_rtp_atom_t *ps_prev = &picture->ps_atoms[ i_atom - 1 ];
			ui_gobn = ps_prev->i_gobn;
			ui_mbap = ( unsigned ) ( ps_prev->i_mba - 1 ) & 31;
			ui_quant = ps_prev->i_quant & 31;
			if( ps_prev->b_mc )
			{
				ui_hmvd = ( unsigned ) ps_prev->i_mv_x & 31;
				ui_vmvd = ( unsigned ) ps_prev->i_mv_y & 31;
			}
		}

		ui_abs0 = picture->i_start_bit + ui_bit0;
		ui_abs1 = picture->i_start_bit + ui_bit1;
		ui_sbit = ui_abs0 & 7;
		ui_ebit = ( 8 - ( ui_abs1 & 7 ) ) & 7;
		i_payload = h261_rtp_payload_bytes( picture, ui_bit0, ui_bit1 );
		i_total = H261_RTP_OVERHEAD + i_payload;

		pui8_packet[ 0 ] = 0x80; /* V=2 */
		pui8_packet[ 1 ] = ( uint8_t ) ( ( i_last == i_num_atoms - 1 ? 0x80 : 0 ) | H261_RTP_PAYLOAD_TYPE );
		pui8_packet[ 2 ] = ( uint8_t ) ( ui16_seq >> 8 );
		pui8_packet[ 3 ] = ( uint8_t ) ( ui16_seq & 0xff );
		pui8_packet[ 4 ] = ( uint8_t ) ( timestamp >> 24 );
		pui8_packet[ 5 ] = ( uint8_t ) ( timestamp >> 16 );
		pui8_packet[ 6 ] = ( uint8_t ) ( timestamp >> 8 );
		pui8_packet[ 7 ] = ( uint8_t ) ( timestamp & 0xff );
		pui8_packet[ 8 ] = ( uint8_t ) ( ssrc >> 24 );
		pui8_packet[ 9 ] = ( uint8_t ) ( ssrc >> 16 );
		pui8_packet[ 10 ] = ( uint8_t ) ( ssrc >> 8 );
		pui8_packet[ 11 ] = ( uint8_t ) ( ssrc & 0xff );
		pui8_packet[ 12 ] = ( uint8_t ) ( ( ui_sbit << 5 ) | ( ui_ebit << 2 ) | 1 ); /* I=0, V=1 */
		pui8_packet[ 13 ] = ( uint8_t ) ( ( ui_gobn << 4 ) | ( ui_mbap >> 1 ) );
		pui8_packet[ 14 ] = ( uint8_t ) ( ( ui_mbap << 7 ) | ( ui_quant << 2 ) | ( ui_hmvd >> 3 ) );
		pui8_packet[ 15 ] = ( uint8_t ) ( ( ui_hmvd << 5 ) | ui_vmvd );
		memcpy( pui8_packet + H261_RTP_OVERHEAD, picture->pui8_data + ( ui_abs0 >> 3 ), i_payload );

		emit( pui8_packet, i_total, opaque );
		ui16_seq = ( uint16_t ) ( ui16_seq + 1 );
		i_atom = i_last + 1;
	}

	free( pui8_packet );
	*next_sequence = ui16_seq;
	return 0;
}

void h261_rtp_picture_free( h261_rtp_picture_t *picture )
{
	if( !picture )
	{
		return;
	}
	free( picture->ps_atoms );
	free( picture->pui8_data );
	free( picture );
}
