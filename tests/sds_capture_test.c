/*
** Copyright (C) 2026 Erik de Castro Lopo <erikd@mega-nerd.com>
**
** This program is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** Tests for reading raw MIDI Sample Dump Standard (SDS) wire captures
** through sf_open_sds_capture() : transparent System Real-Time bytes,
** identical retransmission collapsing, 7-bit packet number wrap, short
** tail cropping, shared logical frame sequence for all four readers and
** sf_seek(), and explicit bad-packet / truncation reporting.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#include <sndfile.h>

#define	SDS_BLOCK				127
#define	SDS_AUDIO_BYTES			120
/* A 16-bit SDS sample occupies three 7-bit data bytes, hence 120 / 3. */
#define	TEST_SAMPLES_PER_PACKET	(SDS_AUDIO_BYTES / 3)
#define	TEST_DEVICE				5
#define	TEST_BITWIDTH			16
#define	TEST_SAMPLERATE			48000

/* expect_open_failure() classification argument. */
#define	WANT_BAD_PACKET			0
#define	WANT_TRUNCATED			1

static int	fail_count = 0 ;

#define	CHECK(cond)																	\
	do																				\
	{	if (! (cond))																\
		{	printf ("\n\nLine %d : CHECK failed : %s\n", __LINE__, #cond) ;			\
			fail_count ++ ;															\
			} ;																		\
	} while (0)

/*------------------------------------------------------------------------------
** In-memory file behind SF_VIRTUAL_IO.
*/

typedef struct
{	sf_count_t	offset, length ;
	unsigned char	*data ;
	size_t		cap ;
} MEMFILE ;

static sf_count_t
mem_get_filelen (void *user_data)
{	return ((MEMFILE *) user_data)->length ;
} /* mem_get_filelen */

static sf_count_t
mem_seek (sf_count_t offset, int whence, void *user_data)
{	MEMFILE *m = (MEMFILE *) user_data ;

	switch (whence)
	{	case SEEK_SET :
			m->offset = offset ;
			break ;
		case SEEK_CUR :
			m->offset = m->offset + offset ;
			break ;
		case SEEK_END :
			m->offset = m->length + offset ;
			break ;
		default :
			break ;
		} ;

	return m->offset ;
} /* mem_seek */

static sf_count_t
mem_read (void *ptr, sf_count_t count, void *user_data)
{	MEMFILE *m = (MEMFILE *) user_data ;

	if (m->offset + count > m->length)
		count = m->length - m->offset ;
	if (count > 0)
		memcpy (ptr, m->data + m->offset, (size_t) count) ;
	m->offset += count ;
	return count ;
} /* mem_read */

static sf_count_t
mem_write (const void *ptr, sf_count_t count, void *user_data)
{	MEMFILE *m = (MEMFILE *) user_data ;

	if (m->offset + count > (sf_count_t) m->cap)
	{	size_t newcap = (size_t) ((m->offset + count) * 2) ;
		unsigned char *nd = realloc (m->data, newcap) ;
		if (nd == NULL)
		{	perror ("realloc") ;
			exit (1) ;
			} ;
		m->data = nd ;
		m->cap = newcap ;
		} ;

	memcpy (m->data + m->offset, ptr, (size_t) count) ;
	m->offset += count ;
	if (m->offset > m->length)
		m->length = m->offset ;
	return count ;
} /* mem_write */

static sf_count_t
mem_tell (void *user_data)
{	return ((MEMFILE *) user_data)->offset ;
} /* mem_tell */

static SF_VIRTUAL_IO mem_vio =
{	mem_get_filelen, mem_seek, mem_read, mem_write, mem_tell
} ;

/*------------------------------------------------------------------------------
** Raw MIDI byte capture builder.
*/

typedef struct
{	unsigned char	*buf ;
	size_t			len, cap ;
} BUILDER ;

static void
bput (BUILDER *b, unsigned char c)
{	if (b->len >= b->cap)
	{	size_t newcap = b->cap ? b->cap * 2 : 256 ;
		unsigned char *nb = realloc (b->buf, newcap) ;
		if (nb == NULL)
		{	perror ("realloc") ;
			exit (1) ;
			} ;
		b->buf = nb ;
		b->cap = newcap ;
		} ;
	b->buf [b->len++] = c ;
} /* bput */

static void
bput_rt (BUILDER *b)
{	/* Real-Time status bytes 0xF8..0xFF, transparent inside/outside SysEx. */
	static const unsigned char rt_bytes [] = { 0xF8, 0xFA, 0xFC, 0xFE, 0xFF } ;
	static int rt_indx = 0 ;

	bput (b, rt_bytes [rt_indx++ % (int) (sizeof (rt_bytes))]) ;
} /* bput_rt */

static void
encode_3byte (unsigned char out [3], unsigned int value)
{	out [0] = value & 0x7F ;
	out [1] = (value >> 7) & 0x7F ;
	out [2] = (value >> 14) & 0x7F ;
} /* encode_3byte */

static void
build_header (BUILDER *b, int device, int bitwidth, unsigned int sample_period,
				unsigned int valid_frames, int rt_inside)
{	unsigned char tmp [3] ;

	bput (b, 0xF0) ;
	bput (b, 0x7E) ;
	bput (b, (unsigned char) (device & 0x7F)) ;
	if (rt_inside)
		bput_rt (b) ;
	bput (b, 0x01) ;					/* Dump header id. */
	bput (b, 0) ;					/* Sample number, 2 bytes. */
	bput (b, 0) ;
	bput (b, (unsigned char) bitwidth) ;
	encode_3byte (tmp, sample_period) ;
	bput (b, tmp [0]) ; bput (b, tmp [1]) ; bput (b, tmp [2]) ;
	encode_3byte (tmp, valid_frames) ;
	bput (b, tmp [0]) ; bput (b, tmp [1]) ; bput (b, tmp [2]) ;
	encode_3byte (tmp, 0) ;			/* Sustain loop start. */
	bput (b, tmp [0]) ; bput (b, tmp [1]) ; bput (b, tmp [2]) ;
	encode_3byte (tmp, 0) ;			/* Sustain loop end. */
	bput (b, tmp [0]) ; bput (b, tmp [1]) ; bput (b, tmp [2]) ;
	bput (b, 0) ;					/* Loop type. */
	if (rt_inside)
		bput_rt (b) ;
	bput (b, 0xF7) ;
} /* build_header */

/* Build one 127-byte SDS data packet for 16-bit mono samples (three 7-bit
** data bytes per sample, 40 samples per packet), optionally injecting
** Real-Time bytes around and inside it. Returns the raw file offset of
** the packet's opening F0.
*/
static sf_count_t
build_packet (BUILDER *b, int device, int packet_num, const short *samples,
				int sample_count, int rt_inside, unsigned char checksum_tweak)
{	unsigned char	pkt [SDS_BLOCK] ;
	unsigned char	checksum ;
	int				k ;
	sf_count_t		start ;

	memset (pkt, 0, sizeof (pkt)) ;
	pkt [0] = 0xF0 ;
	pkt [1] = 0x7E ;
	pkt [2] = (unsigned char) (device & 0x7F) ;
	pkt [3] = 2 ;						/* Data packet id. */
	pkt [4] = (unsigned char) (packet_num & 0x7F) ;

	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
	{	unsigned int s ;
		short v = (k < sample_count) ? samples [k] : 0 ;
		/* Mirror sds_3byte_write(): the 16-bit sample lives in the upper
		** half of the internal 32-bit word before the SDS bias.
		*/
		s = ((unsigned int) v << 16) + 0x80000000u ;
		pkt [5 + 3 * k] = (s >> 25) & 0x7F ;
		pkt [5 + 3 * k + 1] = (s >> 18) & 0x7F ;
		pkt [5 + 3 * k + 2] = (s >> 11) & 0x7F ;
		} ;

	checksum = pkt [1] ;
	for (k = 2 ; k <= SDS_BLOCK - 3 ; k++)
		checksum ^= pkt [k] ;
	pkt [SDS_BLOCK - 2] = (checksum & 0x7F) ^ checksum_tweak ;
	pkt [SDS_BLOCK - 1] = 0xF7 ;

	if (rt_inside)
		bput_rt (b) ;					/* Real-Time byte outside the SysEx. */
	start = (sf_count_t) b->len ;
	for (k = 0 ; k < SDS_BLOCK ; k++)
	{	if (rt_inside && (k == 3 || k == 50 || k == 126))
			bput_rt (b) ;				/* Real-Time byte inside the SysEx. */
		bput (b, pkt [k]) ;
		} ;

	return start ;
} /* build_packet */

static short
expected_sample (int frame)
{	/* Distinct, in-range 16-bit value for every logical frame. */
	return (short) (frame - 3840) ;
} /* expected_sample */

/*------------------------------------------------------------------------------
** Good capture : Real-Time bytes, identical retransmissions, a 127 -> 0
** packet number wrap and a real short tail.
**
** 129 logical packets (wire numbers 0..127 then 0 again) carry
** 129 * 40 = 5160 sample slots; the header declares 5163 valid samples, so
** the final packet is a genuine 3-sample short tail whose 37 padding slots
** must be cropped.
*/

#define	WRAP_LOGICAL_PACKETS	129
#define	WRAP_FRAMES				((WRAP_LOGICAL_PACKETS - 1) * TEST_SAMPLES_PER_PACKET + 3)
#define	WRAP_BOUNDARY_FRAME		(128 * TEST_SAMPLES_PER_PACKET)

typedef struct
{	sf_count_t	offset ;
	int			logical_packet ;
	int			packet_num ;
	int			frame_start, frame_end ;	/* Half-open PCM frame range. */
} PACKET_MAP ;

static void
build_good_capture (BUILDER *b, PACKET_MAP *map, int map_size)
{	int	p, m = 0 ;

	bput_rt (b) ;						/* Leading Real-Time byte. */
	build_header (b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
					WRAP_FRAMES, SF_TRUE) ;
	bput_rt (b) ;						/* Real-Time byte between messages. */

	for (p = 0 ; p < WRAP_LOGICAL_PACKETS ; p++)
	{	short	samples [TEST_SAMPLES_PER_PACKET] ;
		int		k, n ;
		int		packet_num = p & 0x7F ;
		int		frame_start = p * TEST_SAMPLES_PER_PACKET ;

		n = TEST_SAMPLES_PER_PACKET ;
		if (frame_start + n > WRAP_FRAMES)
			n = WRAP_FRAMES - frame_start ;
		for (k = 0 ; k < n ; k++)
			samples [k] = expected_sample (frame_start + k) ;

		if (m < map_size)
		{	map [m].offset = build_packet (b, TEST_DEVICE, packet_num, samples, n, SF_TRUE, 0) ;
			map [m].logical_packet = p ;
			map [m].packet_num = packet_num ;
			map [m].frame_start = frame_start ;
			map [m].frame_end = frame_start + n ;
			m++ ;
			} ;

		/* Byte-identical retransmission of the first packet and of the
		** post-wrap packet 0 : collapsed, never appended as another PCM
		** stretch. The two share wire number 0 but are distinct packets.
		*/
		if (p == 0 || p == WRAP_LOGICAL_PACKETS - 1)
		{	build_packet (b, TEST_DEVICE, packet_num, samples, n, SF_TRUE, 0) ;
			bput_rt (b) ;
			} ;
		} ;

	bput_rt (b) ;						/* Trailing Real-Time byte. */
	CHECK (m == WRAP_LOGICAL_PACKETS) ;
} /* build_good_capture */

static void
test_packet_map (const PACKET_MAP *map)
{	int	p ;

	printf ("\n-- Packet to PCM range table (raw offsets include Real-Time bytes) --\n") ;
	for (p = 0 ; p < WRAP_LOGICAL_PACKETS ; p++)
	{	if (p != 0 && p != 63 && p != 126 && p != 127 && p != 128)
			continue ;
		printf ("   logical packet %3d : wire number %3d, raw F0 offset %5lld, "
				"PCM frames [%d, %d)\n",
				map [p].logical_packet, map [p].packet_num,
				(long long) map [p].offset, map [p].frame_start, map [p].frame_end) ;

		CHECK (map [p].logical_packet == p) ;
		CHECK (map [p].packet_num == (p & 0x7F)) ;
		CHECK (map [p].frame_start == p * TEST_SAMPLES_PER_PACKET) ;
		CHECK (map [p].frame_end == ((p + 1) * TEST_SAMPLES_PER_PACKET < WRAP_FRAMES
										? (p + 1) * TEST_SAMPLES_PER_PACKET : WRAP_FRAMES)) ;
		} ;

	/* The 129th logical packet reuses wire number 0 but starts a fresh
	** range immediately after wire packet 127 : identity follows order.
	** It is the short tail, ending exactly at the header's valid count.
	*/
	CHECK (map [127].packet_num == 127) ;
	CHECK (map [128].packet_num == 0) ;
	CHECK (map [128].frame_start == WRAP_BOUNDARY_FRAME) ;
	CHECK (map [128].frame_end == WRAP_FRAMES) ;
	CHECK (WRAP_FRAMES - map [128].frame_start == 3) ;
} /* test_packet_map */

static void
test_good_capture_readers (MEMFILE *mem)
{	SF_INFO		info ;
	SNDFILE		*file ;
	int			*ibuf ;
	short		*sbuf ;
	float		*fbuf ;
	double		*dbuf ;
	int			k ;

	memset (&info, 0, sizeof (info)) ;
	file = sf_open_sds_capture (NULL, &mem_vio, SFM_READ, &info, mem) ;
	if (file == NULL)
	{	printf ("\n\nLine %d : sf_open_sds_capture failed : %s\n", __LINE__, sf_strerror (NULL)) ;
		fail_count ++ ;
		return ;
		} ;

	CHECK (info.frames == WRAP_FRAMES) ;
	CHECK (info.channels == 1) ;
	CHECK ((info.format & SF_FORMAT_TYPEMASK) == SF_FORMAT_SDS) ;
	CHECK (info.samplerate == TEST_SAMPLERATE) ;

	ibuf = calloc (WRAP_FRAMES, sizeof (int)) ;
	sbuf = calloc (WRAP_FRAMES, sizeof (short)) ;
	fbuf = calloc (WRAP_FRAMES, sizeof (float)) ;
	dbuf = calloc (WRAP_FRAMES, sizeof (double)) ;

	/* Forward sequential read through the int entry point: every frame of
	** the whole capture, including the 3-sample short tail, must match.
	*/
	{	sf_count_t got = sf_readf_int (file, ibuf, WRAP_FRAMES) ;
		CHECK (got == WRAP_FRAMES) ;
		for (k = 0 ; k < WRAP_FRAMES ; k++)
			CHECK (ibuf [k] == (int) expected_sample (k) << 16) ;
		/* Tail padding is cropped, not returned as zero PCM frames. */
		CHECK (sf_readf_int (file, ibuf, 8) == 0) ;
		}

	/* Reverse seek through the short entry point, exercising SEEK_SET,
	** SEEK_CUR and SEEK_END on the shared logical frame sequence.
	*/
	{	sf_count_t pos ;
		pos = sf_seek (file, WRAP_FRAMES - 10, SEEK_SET) ;
		CHECK (pos == WRAP_FRAMES - 10) ;
		CHECK (sf_readf_short (file, sbuf, 10) == 10) ;
		for (k = 0 ; k < 10 ; k++)
			CHECK (sbuf [k] == expected_sample (WRAP_FRAMES - 10 + k)) ;

		pos = sf_seek (file, -20, SEEK_CUR) ;
		CHECK (pos == WRAP_FRAMES - 20) ;
		CHECK (sf_readf_short (file, sbuf, 20) == 20) ;
		for (k = 0 ; k < 20 ; k++)
			CHECK (sbuf [k] == expected_sample (WRAP_FRAMES - 20 + k)) ;

		pos = sf_seek (file, -5, SEEK_END) ;
		CHECK (pos == WRAP_FRAMES - 5) ;
		CHECK (sf_readf_short (file, sbuf, 5) == 5) ;
		for (k = 0 ; k < 5 ; k++)
			CHECK (sbuf [k] == expected_sample (WRAP_FRAMES - 5 + k)) ;

		/* Backwards across the 127 -> 0 packet number wrap boundary,
		** staying inside frames that exist on both sides of it (the last
		** packet is a 3-frame tail beginning at WRAP_BOUNDARY_FRAME).
		*/
		pos = sf_seek (file, WRAP_BOUNDARY_FRAME - 2, SEEK_SET) ;
		CHECK (pos == WRAP_BOUNDARY_FRAME - 2) ;
		CHECK (sf_readf_short (file, sbuf, 4) == 4) ;
		for (k = 0 ; k < 4 ; k++)
			CHECK (sbuf [k] == expected_sample (WRAP_BOUNDARY_FRAME - 2 + k)) ;
		/* The 4-frame read advanced the cursor to B+2; move back 4 frames
		** to revisit B-2, then jump 4 more frames back via SEEK_SET.
		*/
		pos = sf_seek (file, -4, SEEK_CUR) ;
		CHECK (pos == WRAP_BOUNDARY_FRAME - 2) ;
		pos = sf_seek (file, WRAP_BOUNDARY_FRAME - 6, SEEK_SET) ;
		CHECK (pos == WRAP_BOUNDARY_FRAME - 6) ;
		CHECK (sf_readf_short (file, sbuf, 4) == 4) ;
		for (k = 0 ; k < 4 ; k++)
			CHECK (sbuf [k] == expected_sample (WRAP_BOUNDARY_FRAME - 6 + k)) ;
		}

	/* Float and double entry points share the same logical sequence. */
	CHECK (sf_seek (file, 0, SEEK_SET) == 0) ;
	CHECK (sf_readf_float (file, fbuf, WRAP_FRAMES) == WRAP_FRAMES) ;
	for (k = 0 ; k < WRAP_FRAMES ; k++)
		CHECK (fabsf (fbuf [k] - (float) (((int) expected_sample (k) << 16) / (double) 0x80000000)) < 1e-9) ;

	CHECK (sf_seek (file, 0, SEEK_SET) == 0) ;
	CHECK (sf_readf_double (file, dbuf, WRAP_FRAMES) == WRAP_FRAMES) ;
	for (k = 0 ; k < WRAP_FRAMES ; k++)
		CHECK (fabs (dbuf [k] - ((int) expected_sample (k) << 16) / (double) 0x80000000) < 1e-12) ;

	/* Read to the tail end in small chunks so the short final block is
	** reached through normal block transitions, not a single big read.
	*/
	{	int		frame = 0 ;
		int		chunk ;

		CHECK (sf_seek (file, 0, SEEK_SET) == 0) ;
		while (frame < WRAP_FRAMES)
		{	chunk = WRAP_FRAMES - frame ;
			if (chunk > 17)
				chunk = 17 ;
			CHECK (sf_readf_short (file, sbuf, chunk) == chunk) ;
			for (k = 0 ; k < chunk ; k++)
				CHECK (sbuf [k] == expected_sample (frame + k)) ;
			frame += chunk ;
			} ;
		CHECK (frame == WRAP_FRAMES) ;
		CHECK (sf_readf_short (file, sbuf, 1) == 0) ;
		CHECK (sf_seek (file, 0, SEEK_CUR) == WRAP_FRAMES) ;
		}

	CHECK (sf_close (file) == 0) ;
	free (ibuf) ; free (sbuf) ; free (fbuf) ; free (dbuf) ;
} /* test_good_capture_readers */

/*------------------------------------------------------------------------------
** Failure reporting. Every open must fail and the SFC_GET_LOG_INFO text must
** name the first undeterminable logical frame, the raw byte offset and the
** expected packet number.
*/

static void
parse_failure_log (int *frame, long long *offset, int *expected)
{	char	log [2048] ;
	char	*p ;

	*frame = -1 ; *offset = -1 ; *expected = -1 ;
	sf_command (NULL, SFC_GET_LOG_INFO, log, sizeof (log)) ;

	/* Anchor on the report wording so earlier header-log numbers are ignored. */
	if ((p = strstr (log, "logical sample frame")) != NULL)
		sscanf (p, "logical sample frame %d", frame) ;
	if ((p = strstr (log, "byte offset")) != NULL)
		sscanf (p, "byte offset %lld", offset) ;
	if ((p = strstr (log, "expected packet number")) != NULL)
		sscanf (p, "expected packet number %d", expected) ;
} /* parse_failure_log */

static void
expect_open_failure (const char *name, MEMFILE *mem, int truncated,
						int want_frame, long long want_offset, int want_expected)
{	SF_INFO		info ;
	SNDFILE		*file ;
	int			frame = -99, expected = -99 ;
	long long	offset = -99 ;
	char		log [2048] ;

	memset (&info, 0, sizeof (info)) ;
	file = sf_open_sds_capture (NULL, &mem_vio, SFM_READ, &info, mem) ;
	CHECK (file == NULL) ;
	/* The internal reason is an SDS capture error (non-zero); its human
	** text and the structured frame/offset/packet report arrive through
	** sf_strerror() / SFC_GET_LOG_INFO rather than a public error enum.
	*/
	CHECK (sf_error (NULL) != SF_ERR_NO_ERROR) ;
	CHECK (strstr (sf_strerror (NULL), "SDS capture") != NULL) ;

	parse_failure_log (&frame, &offset, &expected) ;
	if (frame != want_frame || offset != want_offset || expected != want_expected)
	{	printf ("\n\n%s : report mismatch (frame %d != %d, offset %lld != %lld, "
				"expected packet %d != %d)\n", name, frame, want_frame,
				offset, want_offset, expected, want_expected) ;
		fail_count ++ ;
		} ;

	sf_command (NULL, SFC_GET_LOG_INFO, log, sizeof (log)) ;
	if (truncated && strstr (log, "EOF") == NULL)
	{	printf ("\n\n%s : expected an EOF truncation report, got :\n%s\n", name, log) ;
		fail_count ++ ;
		} ;
	if (! truncated && strstr (log, "error") == NULL)
	{	printf ("\n\n%s : expected a bad-packet report, got :\n%s\n", name, log) ;
		fail_count ++ ;
		} ;
} /* expect_open_failure */

static void
load_mem (MEMFILE *mem, BUILDER *b)
{	mem->data = b->buf ;
	mem->length = b->len ;
	mem->cap = b->cap ;
} /* load_mem */

static void
reset_build (BUILDER *b, MEMFILE *mem)
{	free (b->buf) ;
	memset (b, 0, sizeof (*b)) ;
	memset (mem, 0, sizeof (*mem)) ;
} /* reset_build */

static void
test_bad_packets (void)
{	BUILDER		b ;
	MEMFILE		mem ;
	sf_count_t	second_offset ;
	short		samples [TEST_SAMPLES_PER_PACKET] ;
	int			k, p ;

	memset (&b, 0, sizeof (b)) ;
	memset (&mem, 0, sizeof (mem)) ;

	/* 1. Bad checksum on packet 0 : frame 0, raw offset of that F0, expected 0. */
	{	sf_count_t off ;

		for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		off = build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0x01) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("bad checksum", &mem, WANT_BAD_PACKET, 0, (long long) off, 0) ;
		reset_build (&b, &mem) ;
		}

	/* 2. Device mismatch : packet device number differs from the header. */
	{	sf_count_t off ;

		for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		off = build_packet (&b, TEST_DEVICE + 1, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("device mismatch", &mem, WANT_BAD_PACKET, 0, (long long) off, 0) ;
		reset_build (&b, &mem) ;
		}

	/* 3. Previous packet number with different data : not a retransmission. */
	{	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						3 * TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		samples [7] = (short) (samples [7] ^ 0x1234) ;
		second_offset = build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("altered retransmit", &mem, WANT_BAD_PACKET,
								TEST_SAMPLES_PER_PACKET, (long long) second_offset, 1) ;
		reset_build (&b, &mem) ;
		}

	/* 4. Missing packet : 0 then 2, packet 1 never appeared. */
	{	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						3 * TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		second_offset = build_packet (&b, TEST_DEVICE, 2, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("missing packet", &mem, WANT_BAD_PACKET,
								TEST_SAMPLES_PER_PACKET, (long long) second_offset, 1) ;
		reset_build (&b, &mem) ;
		}

	/* 5. At the top of the 7-bit range, packet 127 re-sent with altered
	** data while packet 0 is the expected next number. The first
	** undeterminable frame is 128 * 40, expected packet number 0.
	*/
	{	sf_count_t off ;

		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						128 * TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		for (p = 0 ; p < 128 ; p++)
		{	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
				samples [k] = expected_sample (p * TEST_SAMPLES_PER_PACKET + k) ;
			build_packet (&b, TEST_DEVICE, p & 0x7F, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
			} ;
		for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (127 * TEST_SAMPLES_PER_PACKET + k) ;
		samples [3] ^= 0x0F0F ;
		off = build_packet (&b, TEST_DEVICE, 127, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("altered high-number retransmit", &mem, WANT_BAD_PACKET,
								128 * TEST_SAMPLES_PER_PACKET, (long long) off, 0) ;
		reset_build (&b, &mem) ;
		}

	/* 6. EOF before the header's valid sample count : missing packets are
	** an error, never a normal end of file. Offset is the raw EOF position.
	*/
	{	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						3 * TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		build_packet (&b, TEST_DEVICE, 1, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("truncated EOF", &mem, WANT_TRUNCATED,
								2 * TEST_SAMPLES_PER_PACKET, (long long) b.len, 2) ;
		reset_build (&b, &mem) ;
		}

	/* 7. Non-Real-Time trailing byte after a complete single dump. */
	{	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		bput (&b, 0x42) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("trailing junk", &mem, WANT_BAD_PACKET,
								TEST_SAMPLES_PER_PACKET, (long long) (b.len - 1), 1) ;
		reset_build (&b, &mem) ;
		}

	/* 8. A brand-new packet after the header's count is fully covered is
	** rejected; the report points at frame == valid count, not a padding
	** slot, and names the next expected number.
	*/
	{	sf_count_t off ;

		for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		off = build_packet (&b, TEST_DEVICE, 1, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		expect_open_failure ("new packet after completion", &mem, WANT_BAD_PACKET,
								TEST_SAMPLES_PER_PACKET, (long long) off, 1) ;
		reset_build (&b, &mem) ;
		}

	/* 9. A byte-identical retransmission of the last packet remains legal
	** after completion (exercised end-to-end by the good capture too);
	** verify it opens here with a single declared packet re-sent twice.
	*/
	{	SF_INFO info ;
		SNDFILE *file ;

		for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE,
						TEST_SAMPLES_PER_PACKET, SF_FALSE) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		memset (&info, 0, sizeof (info)) ;
		file = sf_open_sds_capture (NULL, &mem_vio, SFM_READ, &info, &mem) ;
		CHECK (file != NULL) ;
		if (file != NULL)
		{	short got [TEST_SAMPLES_PER_PACKET] ;

			CHECK (info.frames == TEST_SAMPLES_PER_PACKET) ;
			CHECK (sf_readf_short (file, got, TEST_SAMPLES_PER_PACKET) == TEST_SAMPLES_PER_PACKET) ;
			for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
				CHECK (got [k] == expected_sample (k)) ;
			CHECK (sf_close (file) == 0) ;
			} ;
		free (b.buf) ;
		}

	/* 10. A header declaring zero valid samples opens as an empty capture;
	** only transparent Real-Time bytes may follow it.
	*/
	{	SF_INFO info ;
		SNDFILE *file ;
		short one ;

		memset (&b, 0, sizeof (b)) ;
		memset (&mem, 0, sizeof (mem)) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE, 0, SF_TRUE) ;
		bput_rt (&b) ;				/* A trailing Real-Time byte is fine. */
		load_mem (&mem, &b) ;
		memset (&info, 0, sizeof (info)) ;
		file = sf_open_sds_capture (NULL, &mem_vio, SFM_READ, &info, &mem) ;
		CHECK (file != NULL) ;
		if (file != NULL)
		{	CHECK (info.frames == 0) ;
			CHECK (sf_readf_short (file, &one, 1) == 0) ;
			CHECK (sf_seek (file, 0, SEEK_SET) == 0) ;
			CHECK (sf_close (file) == 0) ;
			} ;
		free (b.buf) ;

		/* The same zero-sample header with a stray data packet must fail. */
		memset (&b, 0, sizeof (b)) ;
		memset (&mem, 0, sizeof (mem)) ;
		for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
			samples [k] = expected_sample (k) ;
		build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE, 0, SF_FALSE) ;
		build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
		load_mem (&mem, &b) ;
		memset (&info, 0, sizeof (info)) ;
		CHECK (sf_open_sds_capture (NULL, &mem_vio, SFM_READ, &info, &mem) == NULL) ;
		free (b.buf) ;
		}
} /* test_bad_packets */

/*------------------------------------------------------------------------------
** File interface (as opposed to the in-memory virtual I/O interface).
*/

static void
test_file_interface (const MEMFILE *good_mem)
{	const char	*fname = "sds_capture_wire.sds" ;
	SF_INFO		info ;
	SNDFILE		*file ;
	FILE		*fp ;
	short		*sbuf ;
	int			k ;

	fp = fopen (fname, "wb") ;
	CHECK (fp != NULL) ;
	if (fp == NULL)
		return ;
	CHECK (fwrite (good_mem->data, 1, (size_t) good_mem->length, fp) == (size_t) good_mem->length) ;
	fclose (fp) ;

	memset (&info, 0, sizeof (info)) ;
	file = sf_open_sds_capture (fname, NULL, SFM_READ, &info, NULL) ;
	if (file == NULL)
	{	printf ("\n\nLine %d : file open failed : %s\n", __LINE__, sf_strerror (NULL)) ;
		fail_count ++ ;
		remove (fname) ;
		return ;
		} ;

	CHECK (info.frames == WRAP_FRAMES) ;
	sbuf = calloc (WRAP_FRAMES, sizeof (short)) ;
	CHECK (sf_readf_short (file, sbuf, WRAP_FRAMES) == WRAP_FRAMES) ;
	for (k = 0 ; k < WRAP_FRAMES ; k++)
		CHECK (sbuf [k] == expected_sample (k)) ;
	CHECK (sf_close (file) == 0) ;
	remove (fname) ;
	free (sbuf) ;

	/* Argument validation : exactly one interface, read-only mode. */
	{	SF_INFO dummy ;

		memset (&dummy, 0, sizeof (dummy)) ;
		CHECK (sf_open_sds_capture (NULL, NULL, SFM_READ, &dummy, NULL) == NULL) ;
		CHECK (sf_open_sds_capture (fname, &mem_vio, SFM_READ, &dummy, NULL) == NULL) ;
		CHECK (sf_open_sds_capture (NULL, &mem_vio, SFM_WRITE, &dummy, NULL) == NULL) ;
		} ;
} /* test_file_interface */

/*------------------------------------------------------------------------------
** Default (canonical) SDS path observation, kept deliberately separate.
**
** This documents the pre-existing behaviour and must not change: a
** canonical file written through sf_open(..., SFM_WRITE, ...) stores full
** 127-byte blocks, so 81 16-bit frames (40 samples per block) occupy three
** on-disk blocks, the last one physically holding 39 zero padding slots.
**
** Observed (legacy) short-tail behaviour, verified rather than assumed :
**   - sf_open() still reports 81 frames and reads stop at frame 81;
**   - the first 80 frames (the two full blocks) round-trip exactly;
**   - the single frame 80 in the partial third block reads back as 0
**     because sds_3byte_read() zeroes any block whose start is past the
**     declared frame count. That is the legacy short-tail defect; the
**     assertion below pins the observed value instead of pretending the
**     whole tail is correct. The new wire-capture path below does crop the
**     tail correctly and checks every tail frame explicitly.
*/

static void
test_default_sds_short_tail_observation (void)
{	const char	*fname = "sds_capture_canonical.sds" ;
	SF_INFO		info ;
	SNDFILE		*file ;
	short		in [81], out [81] ;
	int			k ;

	printf ("\n-- Default canonical SDS path : pre-existing short-tail observation --\n") ;

	for (k = 0 ; k < 81 ; k++)
		in [k] = (short) ((k - 40) * 500) ;

	memset (&info, 0, sizeof (info)) ;
	info.samplerate = 48000 ;
	info.channels = 1 ;
	info.format = SF_FORMAT_SDS | SF_FORMAT_PCM_16 ;
	file = sf_open (fname, SFM_WRITE, &info) ;
	CHECK (file != NULL) ;
	CHECK (sf_writef_short (file, in, 81) == 81) ;
	CHECK (sf_close (file) == 0) ;

	{	FILE	*fp = fopen (fname, "rb") ;
		long	size ;

		CHECK (fp != NULL) ;
		fseek (fp, 0, SEEK_END) ;
		size = ftell (fp) ;
		fclose (fp) ;
		/* 21 byte header plus three full 127-byte blocks on disk. */
		printf ("   canonical file holds 3 full data blocks (size %ld = 21 + 3 * 127);\n"
				"   the last block physically contains 39 padding slots after frame 80.\n", size) ;
		CHECK (size == 21 + 3 * SDS_BLOCK) ;
		} ;

	memset (&info, 0, sizeof (info)) ;
	file = sf_open (fname, SFM_READ, &info) ;
	CHECK (file != NULL) ;
	if (file != NULL)
	{	CHECK (info.frames == 81) ;
		CHECK (sf_readf_short (file, out, 81) == 81) ;

		/* The two complete blocks (frames 0..79) round-trip exactly. */
		for (k = 0 ; k < 80 ; k++)
			CHECK (out [k] == in [k]) ;

		/* Legacy defect, observed and pinned: the partial-tail frame is
		** returned as zero rather than the written value. This is the
		** pre-existing default-path behaviour the task asked to record;
		** it is deliberately not asserted as the correct sample.
		*/
		printf ("   legacy readback of partial-tail frame 80 : got %d (written %d); "
				"pre-existing default-path defect, left unchanged.\n", out [80], in [80]) ;
		CHECK (out [80] == 0) ;

		/* The default path still ends at the declared frame count. */
		CHECK (sf_readf_short (file, out, 1) == 0) ;
		CHECK (sf_seek (file, 0, SEEK_CUR) == 81) ;
		CHECK (sf_close (file) == 0) ;
		} ;

	remove (fname) ;
} /* test_default_sds_short_tail_observation */

/* Same 81 declared frames over three wire packets through the capture
** path : the third packet is a real wire short tail (one valid sample)
** whose padding is cropped against the header's valid sample count, and
** the check covers every tail frame rather than only a prefix.
*/

static void
test_capture_short_tail_full_check (void)
{	BUILDER		b ;
	MEMFILE		mem ;
	SF_INFO		info ;
	SNDFILE		*file ;
	short		samples [TEST_SAMPLES_PER_PACKET], out [81] ;
	int			k ;

	memset (&b, 0, sizeof (b)) ;
	memset (&mem, 0, sizeof (mem)) ;

	build_header (&b, TEST_DEVICE, TEST_BITWIDTH, 1000000000u / TEST_SAMPLERATE, 81, SF_FALSE) ;
	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
		samples [k] = expected_sample (k) ;
	build_packet (&b, TEST_DEVICE, 0, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
		samples [k] = expected_sample (TEST_SAMPLES_PER_PACKET + k) ;
	build_packet (&b, TEST_DEVICE, 1, samples, TEST_SAMPLES_PER_PACKET, SF_FALSE, 0) ;
	for (k = 0 ; k < TEST_SAMPLES_PER_PACKET ; k++)
		samples [k] = (k < 1) ? expected_sample (2 * TEST_SAMPLES_PER_PACKET + k) : (short) 0x7777 ;
	build_packet (&b, TEST_DEVICE, 2, samples, 1, SF_FALSE, 0) ;

	load_mem (&mem, &b) ;

	memset (&info, 0, sizeof (info)) ;
	file = sf_open_sds_capture (NULL, &mem_vio, SFM_READ, &info, &mem) ;
	CHECK (file != NULL) ;
	if (file != NULL)
	{	CHECK (info.frames == 81) ;
		CHECK (sf_readf_short (file, out, 81) == 81) ;
		for (k = 0 ; k < 81 ; k++)
			CHECK (out [k] == expected_sample (k)) ;
		/* Padding slots after frame 80 (filled with 0x7777) must never
		** surface: reading at and beyond frame 81 yields nothing.
		*/
		CHECK (sf_seek (file, 81, SEEK_SET) == 81) ;
		CHECK (sf_readf_short (file, out, TEST_SAMPLES_PER_PACKET) == 0) ;
		CHECK (sf_close (file) == 0) ;
		} ;

	free (b.buf) ;
} /* test_capture_short_tail_full_check */

/*------------------------------------------------------------------------------
*/

int
main (void)
{	BUILDER		b ;
	MEMFILE		good_mem ;
	PACKET_MAP	map [WRAP_LOGICAL_PACKETS] ;

	memset (&b, 0, sizeof (b)) ;
	memset (&good_mem, 0, sizeof (good_mem)) ;
	memset (map, 0, sizeof (map)) ;

	build_good_capture (&b, map, WRAP_LOGICAL_PACKETS) ;
	load_mem (&good_mem, &b) ;

	test_packet_map (map) ;
	test_good_capture_readers (&good_mem) ;
	test_bad_packets () ;
	test_file_interface (&good_mem) ;
	test_capture_short_tail_full_check () ;
	test_default_sds_short_tail_observation () ;

	free (b.buf) ;

	if (fail_count == 0)
	{	puts ("\nAll SDS capture tests passed.") ;
		return 0 ;
		} ;

	printf ("\n%d SDS capture test check(s) failed.\n", fail_count) ;
	return 1 ;
} /* main */
