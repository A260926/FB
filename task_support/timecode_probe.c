/*
time code probe for the optional gop start time code.

encodes a few short 30000/1001 sequences with b frame reordering from different
start time codes ( 23.976p source with 3:2 soft pulldown ), reads the gop headers
and picture headers out of the produced elementary stream and checks the time
code of every gop against the actual display order of the picture that starts
that gop ( the picture with temporal_reference 0, which may trail the I frame in
decode order ).

also covers ordinary 25p non drop frame, 29.97 drop frame walking over the
tenth minute, a sequence starting close to midnight, and rejection of invalid
start values before any picture is accepted.
*/

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "y262api.h"
#include "timecode.h"

enum { W = 64, H = 64, MAX_PICTURES = 256, MAX_GOPS = 64 };

static uint8_t rgui8_stream[ 1 << 16 ];
static int32_t i_stream_len;
static int32_t i_num_gop;
static int32_t i_num_pictures;
static int32_t i_num_errors;
static int32_t rgi_picture_pon[ MAX_PICTURES ]; /* display order by decode order */

typedef struct {
	int32_t b_drop;
	int32_t rgi_tc[ 4 ];      /* h, m, s, f as read from the gop header */
	int32_t i_first_tr;       /* temporal_reference of the first picture in the gop ( decode order ) */
	int32_t i_first_type;
	int32_t i_first_pon;
} gop_info_t;

static gop_info_t rgs_gop[ MAX_GOPS ];

static void error_cb( void *u, int32_t code, int8_t *text )
{
	( void )u;
	fprintf( stderr, "ENCODER_ERROR %d %s\n", code, text );
	i_num_errors++;
}

static void result_cb( void *u, int32_t kind, y262_result_t *r )
{
	( void )u;
	if( kind == Y262_RESULT_BITSTREAM )
	{
		uint8_t *p = r->bitstream_unit.pui8_unit;
		int32_t n = r->bitstream_unit.i_unit_length;
		assert( n > 0 );
		if( i_stream_len + n > ( int32_t )sizeof( rgui8_stream ) )
		{
			fprintf( stderr, "stream buffer too small\n" );
			exit( 1 );
		}
		memcpy( rgui8_stream + i_stream_len, p, ( size_t )n );
		i_stream_len += n;
	}
	else if( kind == Y262_RESULT_RECON )
	{
		int32_t don = r->recon.i_don;
		/* record every picture; the caller knows the cadence per picture */
		if( don >= 0 && don < MAX_PICTURES )
		{
			rgi_picture_pon[ don ] = r->recon.i_pon;
		}
		i_num_pictures++;
	}
}

static void put_picture( void *e, int32_t i_idx, int32_t b_repeat, uint8_t *pui8_y, uint8_t *pui8_cb, uint8_t *pui8_cr )
{
	y262_input_picture_t p;
	int32_t i, j, rc;

	for( j = 0; j < H; j++ )
	{
		for( i = 0; i < W; i++ )
		{
			pui8_y[ j * W + i ] = ( uint8_t )( 32 + ( ( ( i + i_idx * 2 ) / 4 * 11 + j / 4 * 7 ) % 192 ) );
		}
	}
	for( j = 0; j < H / 2; j++ )
	{
		for( i = 0; i < W / 2; i++ )
		{
			pui8_cb[ j * W / 2 + i ] = ( uint8_t )( 96 + ( i / 3 + i_idx ) % 40 );
			pui8_cr[ j * W / 2 + i ] = ( uint8_t )( 112 + ( j / 3 + i_idx ) % 40 );
		}
	}
	memset( &p, 0, sizeof( p ) );
	p.pui8_luma = pui8_y;
	p.pui8_cb = pui8_cb;
	p.pui8_cr = pui8_cr;
	p.i_frame_structure = b_repeat ? Y262_INPUT_PICTURE_FRAME_PROGRESSIVE_REPEAT : Y262_INPUT_PICTURE_FRAME_PROGRESSIVE;
	rc = y262_push_input_picture( e, &p, i_idx );
	assert( rc == Y262_PUSH_INPUT_CONTINUE );
}
typedef struct {
	int32_t i_nominal_fps;
	int32_t b_drop;
	int32_t rgi_base[ 4 ];
	int32_t b_pulldown; /* 3:2 from 23.976p to 29.97 */
} seq_desc_t;

typedef struct {
	int32_t rgi_tc[ 4 ];
	int32_t b_drop;
} tc_t;

/* advance a valid label by n labels, drop noted, wraps at 24h */
static tc_t advance_tc( const seq_desc_t *s, int64_t i64_num_labels )
{
	int32_t fps = s->i_nominal_fps;
	int32_t drop = s->b_drop ? ( fps >= 60 ? 4 : 2 ) : 0;
	int64_t per_10 = ( int64_t )fps * 600 - ( int64_t )drop * 9;
	int64_t per_day = s->b_drop ? per_10 * 144 : ( int64_t )fps * 86400;
	int64_t frame, label, chunks, inchunk;
	tc_t t;

	/* base label -> actual frame number ( base is guaranteed valid ) */
	frame = ( ( int64_t )s->rgi_base[ 0 ] * 3600 + s->rgi_base[ 1 ] * 60 + s->rgi_base[ 2 ] ) * fps + s->rgi_base[ 3 ];
	if( s->b_drop )
	{
		frame -= ( ( int64_t )s->rgi_base[ 0 ] * 60 + s->rgi_base[ 1 ] -
			( ( int64_t )s->rgi_base[ 0 ] * 60 + s->rgi_base[ 1 ] ) / 10 ) * drop;
	}
	frame = ( frame + i64_num_labels ) % per_day;
	if( frame < 0 )
	{
		frame += per_day;
	}
	label = frame;
	if( s->b_drop )
	{
		int64_t per_min = ( int64_t )fps * 60 - drop;
		chunks = frame / per_10;
		inchunk = frame % per_10;
		if( inchunk > drop )
		{
			label += ( int64_t )drop * 9 * chunks + ( int64_t )drop * ( ( inchunk - drop ) / per_min );
		}
		else
		{
			label += ( int64_t )drop * 9 * chunks;
		}
	}
	t.rgi_tc[ 3 ] = ( int32_t )( label % fps );
	label /= fps;
	t.rgi_tc[ 2 ] = ( int32_t )( label % 60 );
	label /= 60;
	t.rgi_tc[ 1 ] = ( int32_t )( label % 60 );
	t.rgi_tc[ 0 ] = ( int32_t )( ( label / 60 ) % 24 );
	t.b_drop = s->b_drop;
	return t;
}

/* display fields occupied before input picture pon in a 3:2 cadence, or 2 per picture without */
static int64_t display_fields_before( const seq_desc_t *s, int32_t i_pon )
{
	if( !s->b_pulldown )
	{
		return ( int64_t )i_pon * 2;
	}
	/* 3:2 cadence repeats fields on inputs 0 and 2 of every 4: 10 display fields per 4 pictures */
	{
		int32_t i_full = i_pon / 4;
		int32_t i_rem = i_pon % 4;
		int32_t rgi_rem[ 4 ] = { 0, 3, 5, 8 };
		return ( int64_t )i_full * 10 + rgi_rem[ i_rem ];
	}
}

/* parse gop headers and picture headers ( only what is needed here ) */
static void parse_stream( void )
{
	int32_t i, i_cur_gop, i_pic_don;

	i_num_gop = 0;
	i_cur_gop = -1;
	i_pic_don = 0;
	for( i = 0; i + 8 <= i_stream_len; i++ )
	{
		if( rgui8_stream[ i ] != 0 || rgui8_stream[ i + 1 ] != 0 || rgui8_stream[ i + 2 ] != 1 )
		{
			continue;
		}
		{
			int32_t code = rgui8_stream[ i + 3 ];
			if( code == 0xb8 )
			{
				uint32_t ui;
				gop_info_t *g;
				assert( i_num_gop < MAX_GOPS );
				g = &rgs_gop[ i_num_gop++ ];
				i_cur_gop = i_num_gop - 1;
				ui = ( ( uint32_t )rgui8_stream[ i + 4 ] << 24 ) | ( ( uint32_t )rgui8_stream[ i + 5 ] << 16 ) |
					( ( uint32_t )rgui8_stream[ i + 6 ] << 8 ) | ( uint32_t )rgui8_stream[ i + 7 ];
				/* drop(1) hours(5) minutes(6) marker(1) seconds(6) frames(6) = 25 bits, msb first */
				g->b_drop = ( int32_t )( ( ui >> 31 ) & 1 );
				g->rgi_tc[ 0 ] = ( int32_t )( ( ui >> 26 ) & 0x1f );
				g->rgi_tc[ 1 ] = ( int32_t )( ( ui >> 20 ) & 0x3f );
				g->rgi_tc[ 2 ] = ( int32_t )( ( ui >> 13 ) & 0x3f );
				g->rgi_tc[ 3 ] = ( int32_t )( ( ui >> 7 ) & 0x3f );
				g->i_first_tr = -1;
				g->i_first_type = 0;
				g->i_first_pon = -1;
			}
			else if( code == 0x00 && i_cur_gop >= 0 )
			{
				gop_info_t *g = &rgs_gop[ i_cur_gop ];
				int32_t tr = ( ( int32_t )rgui8_stream[ i + 4 ] << 2 ) | ( ( rgui8_stream[ i + 5 ] >> 6 ) & 3 );
				int32_t pt = ( ( rgui8_stream[ i + 5 ] >> 3 ) & 7 );
				if( g->i_first_tr < 0 )
				{
					g->i_first_tr = tr;
					g->i_first_type = pt;
					/* decode order don of this picture is the running picture counter */
					g->i_first_pon = rgi_picture_pon[ i_pic_don ];
				}
				(void)pt;
				i_pic_don++;
			}
		}
	}
}

static void check_sequence( const char *name, const seq_desc_t *s, int32_t i_frames, int32_t i_first_expected_pon )
{
	void *e;
	y262_configuration_t c;
	int32_t i, rc, i_done, i_gop;
	uint8_t *pui8_y, *pui8_cb, *pui8_cr;

	(void)i_first_expected_pon;
	memset( rgui8_stream, 0, sizeof( rgui8_stream ) );
	memset( rgi_picture_pon, 0xff, sizeof( rgi_picture_pon ) );
	i_stream_len = 0;
	i_num_gop = 0;
	i_num_pictures = 0;
	i_num_errors = 0;

	pui8_y = ( uint8_t * )malloc( W * H );
	pui8_cb = ( uint8_t * )malloc( W * H / 4 );
	pui8_cr = ( uint8_t * )malloc( W * H / 4 );
	assert( pui8_y && pui8_cb && pui8_cr );

	e = y262_create( &c );
	assert( e );
	c.i_coded_width = c.i_display_width = W;
	c.i_coded_height = c.i_display_height = H;
	c.i_multithreading = 0;
	c.i_num_threads = 1;
	c.i_lookahead_pictures = 10;
	c.i_bframes = 2;
	c.i_keyframe_ref_distance = 4;
	c.i_rcmode = BITRATE_CONTROL_CQ;
	c.i_quantizer = 8;
	c.b_variance_aq = 0;
	c.i_quality_for_speed = 0;
	c.i_frame_rate_code = s->b_pulldown ? 1 : 3;
	c.i_pulldown_frame_rate_code = s->b_pulldown ? 4 : 3;
	c.b_timecode_enabled = 1;
	c.b_timecode_drop_frame = s->b_drop;
	c.i_timecode_hours = s->rgi_base[ 0 ];
	c.i_timecode_minutes = s->rgi_base[ 1 ];
	c.i_timecode_seconds = s->rgi_base[ 2 ];
	c.i_timecode_frames = s->rgi_base[ 3 ];
	c.pf_result_callback = result_cb;
	c.pf_error_callback = error_cb;
	rc = y262_initialize( e, &c );
	assert( rc == Y262_INIT_SUCCESS );

	for( i = 0; i < i_frames; i++ )
	{
		int32_t b_repeat = s->b_pulldown ? ( ( i % 4 ) == 0 || ( i % 4 ) == 2 ) : 0;
		put_picture( e, i, b_repeat, pui8_y, pui8_cb, pui8_cr );
	}
	i_done = 0;
	for( i = 0; i < 512; i++ )
	{
		rc = y262_push_input_picture( e, NULL, i_frames );
		if( rc == Y262_PUSH_INPUT_FLUSHED )
		{
			i_done = 1;
			break;
		}
	}
	assert( i_done );
	assert( i_num_pictures == i_frames );
	assert( i_num_errors == 0 );
	y262_deinitialize( e );
	free( pui8_y );
	free( pui8_cb );
	free( pui8_cr );

	parse_stream( );
	assert( i_num_gop > 0 );

	for( i_gop = 0; i_gop < i_num_gop; i_gop++ )
	{
		gop_info_t *g = &rgs_gop[ i_gop ];
		int32_t i_group_start_pon;
		int64_t i64_fields, i64_labels;
		tc_t exp;

		assert( g->i_first_pon >= 0 );
		/* first presented picture of the group = first decode order picture pon - its temporal reference */
		i_group_start_pon = g->i_first_pon - g->i_first_tr;
		i64_fields = display_fields_before( s, i_group_start_pon );
		i64_labels = i64_fields / 2;
		exp = advance_tc( s, i64_labels );

		if( ( g->b_drop != 0 ) != ( exp.b_drop != 0 ) ||
			memcmp( g->rgi_tc, exp.rgi_tc, sizeof( exp.rgi_tc ) ) != 0 )
		{
			fprintf( stderr, "%s: gop %d tc %02d:%02d:%02d%s%02d for group start pon %d ( first I pon %d tr %d, %lld fields ) expected %02d:%02d:%02d%s%02d\n",
				name, i_gop, g->rgi_tc[ 0 ], g->rgi_tc[ 1 ], g->rgi_tc[ 2 ], g->b_drop ? ";" : ":", g->rgi_tc[ 3 ],
				i_group_start_pon, g->i_first_pon, g->i_first_tr, ( long long )i64_fields,
				exp.rgi_tc[ 0 ], exp.rgi_tc[ 1 ], exp.rgi_tc[ 2 ], exp.b_drop ? ";" : ":", exp.rgi_tc[ 3 ] );
			exit( 1 );
		}
		if( g->i_first_type != 1 )
		{
			fprintf( stderr, "%s: gop %d does not start with an I picture\n", name, i_gop );
			exit( 1 );
		}
		printf( "%s: gop %2d tc %02d:%02d:%02d%s%02d <- I pon %2d tr %2d, first presented pon %2d (%lld display fields)\n",
			name, i_gop, g->rgi_tc[ 0 ], g->rgi_tc[ 1 ], g->rgi_tc[ 2 ], g->b_drop ? ";" : ":", g->rgi_tc[ 3 ],
			g->i_first_pon, g->i_first_tr, i_group_start_pon, ( long long )i64_fields );
	}
}

static void expect_init_error( const char *name, int32_t b_drop, int32_t h, int32_t m, int32_t s, int32_t f )
{
	void *e;
	y262_configuration_t c;
	int32_t rc;

	e = y262_create( &c );
	assert( e );
	c.i_coded_width = c.i_display_width = W;
	c.i_coded_height = c.i_display_height = H;
	c.i_lookahead_pictures = 10;
	c.i_bframes = 2;
	c.i_frame_rate_code = 1;
	c.i_pulldown_frame_rate_code = 4;
	c.b_timecode_enabled = 1;
	c.b_timecode_drop_frame = b_drop;
	c.i_timecode_hours = h;
	c.i_timecode_minutes = m;
	c.i_timecode_seconds = s;
	c.i_timecode_frames = f;
	c.b_variance_aq = 0;
	c.pf_error_callback = error_cb;
	c.pf_result_callback = result_cb;
	rc = y262_initialize( e, &c );
	if( rc != Y262_INIT_ERROR_TIMECODE )
	{
		fprintf( stderr, "%s: expected Y262_INIT_ERROR_TIMECODE, got %d\n", name, rc );
		exit( 1 );
	}
	printf( "%s: rejected start value\n", name );
	/* a failed initialize leaves the context unusable; just release the bare allocation */
	(void)e;
}

int main( void )
{
	seq_desc_t s;

	setvbuf( stdout, NULL, _IONBF, 0 );
	/* starts exactly on a tenth minute ( first frame label 00 ) */
	s.i_nominal_fps = 30;
	s.b_drop = 0;
	s.b_pulldown = 1;
	s.rgi_base[ 0 ] = 0; s.rgi_base[ 1 ] = 10; s.rgi_base[ 2 ] = 0; s.rgi_base[ 3 ] = 0;
	check_sequence( "tc-nodrop-tenth", &s, 84, 0 );

	/* starts a few fields before an ordinary minute */
	s.rgi_base[ 0 ] = 0; s.rgi_base[ 1 ] = 5; s.rgi_base[ 2 ] = 29; s.rgi_base[ 3 ] = 22;
	check_sequence( "tc-nodrop-ordinary", &s, 84, 0 );

	/* close to midnight, wraps past 24:00:00:00 */
	s.rgi_base[ 0 ] = 23; s.rgi_base[ 1 ] = 59; s.rgi_base[ 2 ] = 58; s.rgi_base[ 3 ] = 0;
	check_sequence( "tc-nodrop-midnight", &s, 84, 0 );

	/* drop frame walking over the tenth minute boundary */
	s.b_drop = 1;
	s.rgi_base[ 0 ] = 0; s.rgi_base[ 1 ] = 9; s.rgi_base[ 2 ] = 59; s.rgi_base[ 3 ] = 28;
	check_sequence( "tc-drop-tenth", &s, 84, 0 );

	/* drop frame, start a few frames before an ordinary minute ( labels 00/01 skipped ) */
	s.rgi_base[ 0 ] = 0; s.rgi_base[ 1 ] = 5; s.rgi_base[ 2 ] = 59; s.rgi_base[ 3 ] = 15;
	check_sequence( "tc-drop-ordinary", &s, 84, 0 );

	/* drop frame close to midnight */
	s.rgi_base[ 0 ] = 23; s.rgi_base[ 1 ] = 59; s.rgi_base[ 2 ] = 58; s.rgi_base[ 3 ] = 28;
	check_sequence( "tc-drop-midnight", &s, 84, 0 );

	/* ordinary 25p, no drop, non pulldown */
	s.i_nominal_fps = 25;
	s.b_drop = 0;
	s.b_pulldown = 0;
	s.rgi_base[ 0 ] = 0; s.rgi_base[ 1 ] = 0; s.rgi_base[ 2 ] = 0; s.rgi_base[ 3 ] = 0;
	check_sequence( "tc-25p", &s, 84, 0 );

	expect_init_error( "tc-bad-hours", 0, 24, 0, 0, 0 );
	expect_init_error( "tc-bad-minutes", 0, 0, 60, 0, 0 );
	expect_init_error( "tc-bad-seconds", 0, 0, 0, 60, 0 );
	expect_init_error( "tc-bad-frames", 0, 0, 0, 0, 30 );
	expect_init_error( "tc-drop-skip-label", 1, 0, 5, 0, 0 );
	expect_init_error( "tc-negative", 0, -1, 0, 0, 0 );

	/* known answer time code arithmetic ( independent of the encoder path ) */
	{
		struct { int32_t b_drop; int32_t h, m, s, f; int64_t n; int32_t eh, em, es, ef; } rgs_ka[ 6 ] = {
			{ 0, 0,  9, 59, 29, 1,  0, 10,  0,  0 }, /* ordinary minute, non drop */
			{ 0, 0, 59, 59, 29, 1,  1,  0,  0,  0 }, /* hour boundary */
			{ 0, 23, 59, 59, 29, 1,  0,  0,  0,  0 }, /* midnight wrap */
			{ 1, 0,  9, 59, 29, 1,  0, 10,  0,  0 }, /* drop: skip 00/01 would hit tenth minute, so lands on label 00 */
			{ 1, 0,  5, 59, 29, 1,  0,  6,  0,  2 }, /* drop: ordinary minute starts at label 02 */
			{ 1, 0, 10,  0,  0, 1,  0, 10,  0,  1 }, /* drop inside a tenth minute is contiguous */
		};
		int32_t i_idx;
		for( i_idx = 0; i_idx < 6; i_idx++ )
		{
			int32_t h = 0, m = 0, s = 0, f = 0;
			int32_t rc = y262_timecode_advance( 30, rgs_ka[ i_idx ].b_drop, rgs_ka[ i_idx ].h, rgs_ka[ i_idx ].m,
				rgs_ka[ i_idx ].s, rgs_ka[ i_idx ].f, rgs_ka[ i_idx ].n, &h, &m, &s, &f );
			if( rc != 0 || h != rgs_ka[ i_idx ].eh || m != rgs_ka[ i_idx ].em ||
				s != rgs_ka[ i_idx ].es || f != rgs_ka[ i_idx ].ef )
			{
				fprintf( stderr, "known-answer %d failed: %02d:%02d:%02d%s%02d\n", i_idx, h, m, s,
					rgs_ka[ i_idx ].b_drop ? ";" : ":", f );
				exit( 1 );
			}
		}
		/* a non tenth minute label 00/01 is not representable in drop frame */
		if( y262_timecode_is_valid( 30, 1, 0, 5, 0, 0 ) != -1 || y262_timecode_is_valid( 30, 1, 0, 10, 0, 0 ) != 0 )
		{
			fprintf( stderr, "drop frame label validity check failed\n" );
			exit( 1 );
		}
		printf( "timecode known answers ok\n" );
	}

	printf( "TIMECODE_PROBE_OK\n" );
	return 0;
}
