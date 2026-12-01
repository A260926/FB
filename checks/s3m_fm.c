/*
 * checks/s3m_fm.c - verification for the ibxm-ac S3M FM extension.
 *
 * Registers the three required case groups with task_support/check.h:
 *   instruments  - in-memory S3M with PCM + two distinct SCRI FM timbres,
 *                  channel settings 16..24, C2SPD zero handling, legacy MOD
 *   timing       - per-sample comparison against an independent raw Nuked
 *                  OPL register timeline, interleaved glide / delayed attack /
 *                  Q retrigger / key-off / mute suppression and recovery,
 *                  plus shared-module dual replays
 *   seek_compat  - cross-tick seek parity with linear playback, downward
 *                  aligned return rule and replay_set_sequence_pos reset
 *
 * The reference voices drive vendor/nuked-opl3/opl3.h directly; they never
 * call the new s3m_fm production adapter.  No main() is defined here: the
 * task_support/driver.c harness supplies it and runs task_cases.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "task_support/check.h"
#include "task_support/mod_fixture.h"
#include "ibxm-ac/ibxm.h"
#include "ibxm-ac/s3m_fm.h"
#include "vendor/nuked-opl3/opl3.h"

#define FM_RATE 32000
#define FM_FRAMES 48
#define FM_TICK 640
#define FM_MAXSAMP ( FM_TICK * FM_FRAMES )

/* Two deliberately different FM timbres (the 11 S3M instrument bytes). */
static const unsigned char TIM_A[ 11 ] = {
	0x01, 0x20, 0xF0, 0x10, 0x00,	/* modulator  20/40/60/80/E0 (slot 0) */
	0x01, 0x00, 0xF0, 0x24, 0x00,	/* carrier    23/43/63/83/E3 (slot 3) */
	0x00 };							/* C0 feedback/connection */
static const unsigned char TIM_B[ 11 ] = {
	0x02, 0x10, 0x70, 0x05, 0x01,
	0x01, 0x00, 0xA0, 0x63, 0x02,
	0x0A };

static unsigned char g_s3m[ 8192 ];
static int g_s3m_len;

static void fx_w8( unsigned char *b, int o, unsigned v ) { b[ o ] = v & 0xFF; }
static void fx_w16( unsigned char *b, int o, unsigned v ) {
	b[ o ] = v & 0xFF; b[ o + 1 ] = ( v >> 8 ) & 0xFF;
}
static void fx_w32( unsigned char *b, int o, unsigned v ) {
	b[ o ] = v & 0xFF; b[ o + 1 ] = ( v >> 8 ) & 0xFF;
	b[ o + 2 ] = ( v >> 16 ) & 0xFF; b[ o + 3 ] = ( v >> 24 ) & 0xFF;
}

/* Build the memory S3M used by every case: compacted channels 0=PCM
   (slot setting 0), 1=FM timbre A (setting 16), 2=FM timbre B (setting 17).
   Pattern rows 0..7 interleave a plain attack, a G glide, an SD delayed
   attack, a Q retrigger, a 0xFE key-off and a D volume slide. */
static int build_fm_s3m( unsigned char *f, int cap ) {
	int i, pos;
	memset( f, 0, ( size_t ) cap );
	memcpy( f + 0, "FMTEST", 6 );
	fx_w16( f, 32, 1 );			/* sequence length */
	fx_w16( f, 34, 3 );			/* instruments: 1 PCM, 2 FM */
	fx_w16( f, 36, 1 );			/* patterns */
	fx_w16( f, 38, 0 );			/* flags */
	fx_w16( f, 40, 0x1300 );		/* S3M version (fast volume slides) */
	fx_w16( f, 42, 1 );			/* signed samples */
	fx_w32( f, 44, 0x4D524353 );	/* "SCRM" */
	fx_w8( f, 48, 64 );			/* global volume */
	fx_w8( f, 49, 6 );			/* speed (ticks per row) */
	fx_w8( f, 50, 125 );			/* tempo -> 640 samples/tick at 32 kHz */
	fx_w8( f, 51, 0x80 | 64 );		/* stereo + master gain 64 */
	fx_w8( f, 53, 0xFC );			/* use channel panning table */
	for( i = 0; i < 32; i++ ) {
		fx_w8( f, 64 + i, 0xFF );	/* unused slots */
	}
	fx_w8( f, 64, 0x00 );			/* slot 0: PCM */
	fx_w8( f, 65, 16 );			/* slot 1: FM setting 16 */
	fx_w8( f, 66, 17 );			/* slot 2: FM setting 17 */
	fx_w8( f, 96, 0 );				/* order 0 -> pattern 0 */

	/* Pointer tables start at 96 + sequence_len. */
	{
		int pt = 97;
		fx_w16( f, pt + 0, 0x10 );	/* instrument 1 header @ 0x100 */
		fx_w16( f, pt + 2, 0x18 );	/* instrument 2 header @ 0x180 */
		fx_w16( f, pt + 4, 0x20 );	/* instrument 3 header @ 0x200 */
		fx_w16( f, pt + 6, 0x50 );	/* pattern tokens @ (0x50<<4)+2 = 0x502 */
		/* 32-byte panning table at pt+8 = 105, left zeroed. */
	}

	/* PCM instrument 1 @ 0x100 with a 64-byte looping signed sample @ 0x300. */
	{
		int i1 = 0x100;
		fx_w8( f, i1 + 0, 1 );		/* type = sample */
		fx_w8( f, i1 + 13, 0 );
		fx_w16( f, i1 + 14, 0x30 );	/* sample pointer 0x300 (nibble encoding) */
		fx_w32( f, i1 + 16, 64 );	/* sample length */
		fx_w32( f, i1 + 20, 0 );	/* loop start */
		fx_w32( f, i1 + 24, 64 );	/* loop end */
		fx_w8( f, i1 + 28, 64 );	/* volume */
		fx_w8( f, i1 + 30, 0 );		/* not packed */
		fx_w8( f, i1 + 31, 0x01 );	/* loop enabled, 8-bit */
		fx_w32( f, i1 + 32, 8363 );	/* C2 speed */
		memcpy( f + i1 + 48, "PCMVOICE", 8 );
		memcpy( f + i1 + 76, "SCRS", 4 );
		for( i = 0; i < 64; i++ ) {	/* triangle wave */
			int v = i < 32 ? ( i * 4 - 64 ) : ( 64 - ( i - 32 ) * 4 );
			f[ 0x300 + i ] = ( unsigned char ) v;
		}
	}

	/* FM instrument 2 (timbre A) @ 0x180, "SCRI" marker. */
	{
		int i2 = 0x180;
		fx_w8( f, i2 + 0, 2 );		/* type = FM */
		memcpy( f + i2 + 16, TIM_A, 11 );
		fx_w8( f, i2 + 28, 64 );	/* volume */
		fx_w32( f, i2 + 32, 8363 );	/* C2 speed */
		memcpy( f + i2 + 48, "FM_A", 4 );
		memcpy( f + i2 + 76, "SCRI", 4 );
	}

	/* FM instrument 3 (timbre B) @ 0x200, C2SPD = 0 -> must become 8363. */
	{
		int i3 = 0x200;
		fx_w8( f, i3 + 0, 2 );
		memcpy( f + i3 + 16, TIM_B, 11 );
		fx_w8( f, i3 + 28, 48 );	/* different default volume */
		fx_w32( f, i3 + 32, 0 );	/* C2 speed zero */
		memcpy( f + i3 + 48, "FM_B", 4 );
		memcpy( f + i3 + 76, "SCRI", 4 );
	}

	/* Packed pattern at 0x500: two padding bytes, tokens at 0x502. */
	pos = 0x502;
#define FX_CELL_KI( slot, key, ins ) do { \
		unsigned char tok = ( unsigned char )( 0x20 | ( ( slot ) & 0x1F ) ); \
		f[ pos++ ] = tok; f[ pos++ ] = ( key ); f[ pos++ ] = ( ins ); } while( 0 )
#define FX_CELL_K( slot, key ) do { \
		unsigned char tok = ( unsigned char )( 0x20 | ( ( slot ) & 0x1F ) ); \
		f[ pos++ ] = tok; f[ pos++ ] = ( key ); } while( 0 )
#define FX_CELL_E( slot, key, ins, eff, par ) do { \
		unsigned char tok = ( unsigned char )( 0x20 | 0x80 | ( ( slot ) & 0x1F ) ); \
		f[ pos++ ] = tok; f[ pos++ ] = ( key ); f[ pos++ ] = ( ins ); \
		f[ pos++ ] = ( eff ); f[ pos++ ] = ( par ); } while( 0 )
#define FX_CELL_EONLY( slot, eff, par ) do { \
		unsigned char tok = ( unsigned char )( 0x80 | ( ( slot ) & 0x1F ) ); \
		f[ pos++ ] = tok; f[ pos++ ] = ( eff ); f[ pos++ ] = ( par ); } while( 0 )
	for( i = 0; i < 64; i++ ) {
		if( i == 0 ) {
			/* Row 0: plain attacks on all three channels. */
			FX_CELL_KI( 0, 0x40, 1 );
			FX_CELL_KI( 1, 0x40, 2 );
			FX_CELL_KI( 2, 0x40, 3 );
		} else if( i == 1 ) {
			/* Row 1: G tone portamento on FM channel 1 (0x43 is the target). */
			FX_CELL_E( 1, 0x43, 2, 7, 0x08 );
		} else if( i == 2 ) {
			/* Row 2: S "SD2" note delay of 2 ticks on FM channel 1. */
			FX_CELL_E( 1, 0x40, 2, 0x13, 0xD2 );
		} else if( i == 3 ) {
			/* Row 3: Q02 retrigger every 2 ticks on FM channel 2. */
			FX_CELL_E( 2, 0x40, 3, 0x11, 0x02 );
		} else if( i == 4 ) {
			/* Row 4: S3M note 0xFE key-off on FM channel 1.  The 0x20
			   token flag carries both key and instrument, so emit ins=0. */
			FX_CELL_KI( 1, 0xFE, 0 );
		} else if( i == 5 ) {
			/* Row 5: D05 volume slide on FM channel 2. */
			FX_CELL_E( 2, 0x40, 3, 4, 0x05 );
		} else if( i == 6 ) {
			/* Row 6: fresh attack on FM channel 1 after the key-off. */
			FX_CELL_KI( 1, 0x40, 2 );
		} else if( i == 7 ) {
			/* Row 7: H vibrato (effect-only) on FM channel 1; it must only
			   move the pitch, never re-key the envelope. */
			FX_CELL_EONLY( 1, 8, 0x22 );
		}
		f[ pos++ ] = 0;	/* end of row */
	}
#undef FX_CELL_KI
#undef FX_CELL_K
#undef FX_CELL_E
#undef FX_CELL_EONLY
	return pos;
}

static struct module* load_fixture( char *msg ) {
	struct data d;
	g_s3m_len = build_fm_s3m( g_s3m, ( int ) sizeof( g_s3m ) );
	d.buffer = ( char * ) g_s3m;
	d.length = g_s3m_len;
	return module_load( &d, msg );
}

/* Independent re-implementation of the contract f-number selection, used only
   for formula assertions (the reference OPL voice itself is driven by the
   recorded register timeline). */
static void ref_fnumber( int freq_q32, int *block_out, int *fnum_out ) {
	long long den = ( long long ) 32 * 49716;
	long long num;
	int b, f;
	if( freq_q32 < 1 ) {
		freq_q32 = 1;
	}
	for( b = 0; b <= 7; b++ ) {
		num = ( long long ) freq_q32 * ( 1LL << ( 20 - b ) );
		f = ( int )( ( num + den / 2 ) / den );
		if( f <= 1023 ) {
			*block_out = b;
			*fnum_out = f;
			return;
		}
	}
	*block_out = 7;
	*fnum_out = 1023;
}

/* Replay a voice's recorded register timeline into a fresh, independent OPL
   chip (raw vendor core only) and compare every rendered sample with the
   production capture.  Returns the number of mismatching samples. */
static int trace_reference_compare( struct replay *r, int chan,
		const int16_t *prod, int *total_out ) {
	struct s3m_fm_voice *v = replay_fm_voice( r, chan );
	opl3_chip ref;
	int ti = 0, si = 0, f, s, mism = 0;
	if( !v ) {
		return -1;
	}
	OPL3_Reset( &ref, FM_RATE );
	for( f = 0; f < v->mark_count; f++ ) {
		while( ti < v->marks[ f ].trace_index ) {
			OPL3_WriteReg( &ref, v->trace[ ti ].reg, v->trace[ ti ].val );
			ti++;
		}
		for( s = 0; s < v->marks[ f ].samples; s++ ) {
			int16_t buf[ 2 ];
			OPL3_Generate( &ref, buf );
			if( prod[ si ] != buf[ 0 ] ) {
				mism++;
			}
			si++;
		}
	}
	if( total_out ) {
		*total_out = si;
	}
	return mism;
}

static int trace_has_write( const struct s3m_fm_voice *v, unsigned short reg, unsigned char val ) {
	int t;
	for( t = 0; t < v->trace_count; t++ ) {
		if( v->trace[ t ].reg == reg && v->trace[ t ].val == val ) {
			return 1;
		}
	}
	return 0;
}

/* ---- group instruments --------------------------------------------------- */

static int case_instruments( void ) {
	char msg[ 64 ] = { 0 };
	struct module *m = load_fixture( msg );
	struct instrument *a, *b, *pc;
	int bk, fn;
	TASK_CHECK( m != NULL );
	if( !m ) {
		printf( "  module_load failed: %s\n", msg );
		return 1;
	}
	TASK_CHECK( m->num_channels == 3 );
	TASK_CHECK( m->num_instruments == 3 );
	TASK_CHECK( m->num_patterns == 1 );
	TASK_CHECK( m->fm_channels != NULL );
	TASK_CHECK( m->fm_channels[ 0 ] == 0 );
	TASK_CHECK( m->fm_channels[ 1 ] == 1 );
	TASK_CHECK( m->fm_channels[ 2 ] == 1 );
	a = &m->instruments[ 2 ];
	b = &m->instruments[ 3 ];
	pc = &m->instruments[ 1 ];
	TASK_CHECK( a->fm == 1 && b->fm == 1 && pc->fm == 0 );
	TASK_CHECK( memcmp( a->fm_regs, TIM_A, 11 ) == 0 );
	TASK_CHECK( memcmp( b->fm_regs, TIM_B, 11 ) == 0 );
	TASK_CHECK( a->fm_c2spd == 8363 );
	TASK_CHECK( b->fm_c2spd == 8363 );	/* C2SPD=0 normalised */
	TASK_CHECK( b->samples[ 0 ].rel_note == 0 );
	TASK_CHECK( b->samples[ 0 ].fine_tune == 0 );
	TASK_CHECK( a->samples[ 0 ].volume == 64 );
	TASK_CHECK( b->samples[ 0 ].volume == 48 );
	TASK_CHECK( pc->samples[ 0 ].data != NULL );
	TASK_CHECK( pc->samples[ 0 ].loop_length == 64 );
	TASK_CHECK( m->default_panning[ 0 ] == 51 );	/* setting 0 -> left */
	TASK_CHECK( m->default_panning[ 1 ] == 204 );	/* FM default right */
	dispose_module( m );
	m = NULL;

	/* Endpoint channel settings 24 (the top of the supported 16..24 range)
	   must still classify the slots as FM channels. */
	g_s3m[ 65 ] = 24;
	g_s3m[ 66 ] = 24;
	{
		struct data d;
		d.buffer = ( char * ) g_s3m;
		d.length = g_s3m_len;
		m = module_load( &d, msg );
	}
	TASK_CHECK( m != NULL );
	if( m ) {
		TASK_CHECK( m->num_channels == 3 );
		TASK_CHECK( m->fm_channels[ 1 ] == 1 && m->fm_channels[ 2 ] == 1 );
		dispose_module( m );
		m = NULL;
	}

	/* Pure conversion contract checks (independent formula). */
	ref_fnumber( 8363, &bk, &fn );
	TASK_CHECK( bk == 3 && fn == 689 );	/* C-4 reference pitch */
	ref_fnumber( 32, &bk, &fn );			/* 1 Hz */
	TASK_CHECK( bk == 0 && fn == 21 );
	ref_fnumber( 2000000, &bk, &fn );		/* far too high */
	TASK_CHECK( bk == 7 && fn == 1023 );	/* clamp */
	/* The production conversion must agree with the independent formula. */
	{
		int pb, pf;
		s3m_fm_select_fnumber( 123456, &pb, &pf );
		ref_fnumber( 123456, &bk, &fn );
		TASK_CHECK( pb == bk && pf == fn );
	}
	return 0;
}

static int case_legacy_mod( void ) {
	unsigned char bytes[ 2140 ];
	struct data d;
	char msg[ 64 ] = { 0 };
	struct module *m;
	struct replay *r;
	int *a, *b;
	int n, i, energy = 0;
	make_mod( bytes );
	d.buffer = ( char * ) bytes;
	d.length = ( int ) sizeof( bytes );
	m = module_load( &d, msg );
	TASK_CHECK( m != NULL );
	if( !m ) {
		printf( "  MOD load failed: %s\n", msg );
		return 1;
	}
	TASK_CHECK( m->num_channels == 4 );
	TASK_CHECK( m->fm_channels == NULL );
	r = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( r != NULL );
	a = calloc( calculate_mix_buf_len( FM_RATE ), sizeof( int ) );
	b = calloc( calculate_mix_buf_len( FM_RATE ), sizeof( int ) );
	TASK_CHECK( r && a && b );
	if( !r || !a || !b ) {
		free( a ); free( b ); dispose_replay( r ); dispose_module( m );
		return 1;
	}
	TASK_CHECK( replay_calculate_duration( r ) == 245760 );
	n = replay_get_audio( r, a, 0 );
	TASK_CHECK( n == 640 );
	for( i = 0; i < n * 2; i++ ) {
		int v = a[ i ];
		energy += v < 0 ? -v : v;
	}
	TASK_CHECK( energy > 100000 );
	for( i = 0; i < 4; i++ ) {
		TASK_CHECK( replay_fm_is_fm( r, i ) == 0 );
		TASK_CHECK( replay_fm_frame( r, i, NULL, 0 ) == 0 );
	}
	replay_set_sequence_pos( r, 0 );
	TASK_CHECK( replay_get_audio( r, b, 0 ) == n );
	TASK_CHECK( memcmp( a, b, ( size_t ) n * 2 * sizeof( int ) ) == 0 );
	TASK_CHECK( replay_seek( r, 1280 ) == 1280 );
	TASK_CHECK( replay_get_audio( r, b, 0 ) == 640 );
	free( a ); free( b );
	dispose_replay( r );
	dispose_module( m );
	return 0;
}

/* ---- group timing -------------------------------------------------------- */

static int16_t g_fm_prod[ 3 ][ FM_MAXSAMP ];
static int16_t g_fm_prod2[ 3 ][ FM_MAXSAMP ];

static int run_timeline_capture( struct replay *r, int mute_schedule,
		int16_t *storage[ 3 ], int offsets[ 3 ] ) {
	int fr, c;
	int off[ 3 ] = { 0, 0, 0 };
	int mixlen = calculate_mix_buf_len( FM_RATE );
	int *mix = calloc( mixlen, sizeof( int ) );
	if( !mix ) {
		return -1;
	}
	for( fr = 0; fr < FM_FRAMES; fr++ ) {
		int mute = 0;
		int n;
		if( mute_schedule ) {
			mute = ( fr >= 10 && fr < 20 ) ? 0x2 : 0x0;	/* mute FM ch1 */
		}
		n = replay_get_audio( r, mix, mute );
		for( c = 1; c <= 2; c++ ) {
			int got = replay_fm_frame( r, c, storage[ c ] + off[ c ],
				FM_MAXSAMP - off[ c ] );
			off[ c ] += got;
			offsets[ c ] = off[ c ];
			( void ) n;
		}
	}
	free( mix );
	return 0;
}

static int case_timeline( void ) {
	char msg[ 64 ] = { 0 };
	struct module *m = load_fixture( msg );
	struct replay *r, *r2, *ra, *rb;
	struct s3m_fm_voice *v1, *v2;
	int off1[ 3 ] = { 0, 0, 0 }, off2[ 3 ] = { 0, 0, 0 };
	int16_t *store1[ 3 ] = { NULL, g_fm_prod[ 1 ], g_fm_prod[ 2 ] };
	int16_t *store2[ 3 ] = { NULL, g_fm_prod2[ 1 ], g_fm_prod2[ 2 ] };
	int mism1, mism2, total1 = 0, total2 = 0;
	int t, f, i, q_pairs, glide_changes, glide_n, fe_seen, delay_burst;
	int mixlen, *mixA, *mixB;
	int lg, rg, s, badL = 0, badR = 0, recover_diff = 0;

	TASK_CHECK( m != NULL );
	if( !m ) {
		printf( "  timeline load failed: %s\n", msg );
		return 1;
	}

	/* Production run with trace + the mute schedule. */
	r = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( r != NULL );
	replay_fm_set_trace( r, 1 );
	replay_set_sequence_pos( r, 0 );
	v1 = replay_fm_voice( r, 1 );
	v2 = replay_fm_voice( r, 2 );
	TASK_CHECK( v1 && v2 && v1->is_fm && v2->is_fm );
	/* Row-0 reference pitch: note 0x40 -> freq ~8363 -> block 3 / fnum 689. */
	TASK_CHECK( v1->block == 3 && v1->fnum == 689 );
	TASK_CHECK( v2->block == 3 && v2->fnum == 689 );
	{
		int rb, rf;
		ref_fnumber( v1->last_freq, &rb, &rf );
		TASK_CHECK( rb == v1->block && rf == v1->fnum );
	}
	TASK_CHECK( run_timeline_capture( r, 1, store1, off1 ) == 0 );
	TASK_CHECK( off1[ 1 ] == FM_TICK * FM_FRAMES );
	TASK_CHECK( off1[ 2 ] == FM_TICK * FM_FRAMES );

	/* Per-sample comparison against the independent OPL register timeline. */
	mism1 = trace_reference_compare( r, 1, g_fm_prod[ 1 ], &total1 );
	mism2 = trace_reference_compare( r, 2, g_fm_prod[ 2 ], &total2 );
	TASK_CHECK( mism1 == 0 );
	TASK_CHECK( mism2 == 0 );
	TASK_CHECK( total1 == FM_TICK * FM_FRAMES );
	TASK_CHECK( total2 == FM_TICK * FM_FRAMES );
	if( mism1 || mism2 ) {
		printf( "  trace parity mismatches ch1=%d ch2=%d\n", mism1, mism2 );
	}

	/* Both distinct timbres were actually written to voice 0 slots 0/3/C0. */
	TASK_CHECK( trace_has_write( v1, 0x20, TIM_A[ 0 ] ) );
	TASK_CHECK( trace_has_write( v1, 0xE3, TIM_A[ 9 ] ) );
	TASK_CHECK( trace_has_write( v1, 0xC0, TIM_A[ 10 ] ) );
	TASK_CHECK( trace_has_write( v2, 0x20, TIM_B[ 0 ] ) );
	TASK_CHECK( trace_has_write( v2, 0xE3, TIM_B[ 9 ] ) );
	TASK_CHECK( trace_has_write( v2, 0xC0, TIM_B[ 10 ] ) );
	/* The two cores must not share register images. */
	TASK_CHECK( v1->trace_count > 0 && v2->trace_count > 0 );
	TASK_CHECK( memcmp( v1->regs, TIM_A, 11 ) == 0 );
	TASK_CHECK( memcmp( v2->regs, TIM_B, 11 ) == 0 );

	/* Glide (row 1 = frames 6..11): f-number must move monotonically and the
	   segment must contain no key-off B0 (envelope not restarted). */
	glide_n = 0; glide_changes = 0;
	{
		int prev = -1, keyoff_in_glide = 0;
		int i0 = v1->marks[ 6 ].trace_index;
		int i1 = v1->marks[ 12 ].trace_index;
		for( t = i0; t + 1 < i1 && t < v1->trace_count; t++ ) {
			if( v1->trace[ t ].reg == 0xB0 && !( v1->trace[ t ].val & 0x20 ) ) {
				keyoff_in_glide = 1;
			}
			if( v1->trace[ t ].reg == 0xA0 && v1->trace[ t + 1 ].reg == 0xB0 ) {
				int fnum = v1->trace[ t ].val | ( ( v1->trace[ t + 1 ].val & 3 ) << 8 );
				int blk = ( v1->trace[ t + 1 ].val >> 2 ) & 7;
				glide_n++;
				TASK_CHECK( blk == 3 );
				TASK_CHECK( fnum >= 1 && fnum <= 1023 );
				if( prev >= 0 && fnum != prev ) {
					glide_changes++;
				}
				prev = fnum;
			}
		}
		TASK_CHECK( glide_n >= 4 );
		TASK_CHECK( glide_changes >= 2 );
		TASK_CHECK( keyoff_in_glide == 0 );
		printf( "  glide pitch updates=%d changes=%d\n", glide_n, glide_changes );
	}

	/* Delayed attack (row 2, SD2): the timbre write must land between the
	   frame-13 and frame-14 markers (attack at the 2nd delayed tick). */
	delay_burst = 0;
	{
		int i0 = v1->marks[ 13 ].trace_index;
		int i1 = v1->marks[ 14 ].trace_index;
		for( t = i0; t < i1 && t < v1->trace_count; t++ ) {
			if( v1->trace[ t ].reg == 0x20 && v1->trace[ t ].val == TIM_A[ 0 ] ) {
				delay_burst++;
			}
		}
	}
	TASK_CHECK( delay_burst == 1 );

	/* Q retrigger (row 3 = frames 18..23) on ch2: at least two genuine
	   key-off -> key-on B0 pairs on the current pitch. */
	q_pairs = 0;
	{
		int i0 = v2->marks[ 18 ].trace_index;
		int i1 = v2->marks[ 24 ].trace_index;
		for( t = i0; t + 2 < i1 && t + 2 < v2->trace_count; t++ ) {
			if( v2->trace[ t ].reg == 0xB0 && !( v2->trace[ t ].val & 0x20 )
				&& v2->trace[ t + 1 ].reg == 0xA0
				&& v2->trace[ t + 2 ].reg == 0xB0
				&& ( v2->trace[ t + 2 ].val & 0x20 )
				&& ( ( v2->trace[ t + 2 ].val & 0x1C ) == ( v2->trace[ t ].val & 0x1C ) ) ) {
				q_pairs++;
			}
		}
	}
	TASK_CHECK( q_pairs >= 2 );
	printf( "  Q re-key pairs in row3: %d\n", q_pairs );

	/* 0xFE key-off (row 4 = frames 24..29) on ch1 must emit key-clear B0. */
	fe_seen = 0;
	{
		int i0 = v1->marks[ 24 ].trace_index;
		int i1 = v1->marks[ 30 ].trace_index;
		for( t = i0; t < i1 && t < v1->trace_count; t++ ) {
			if( v1->trace[ t ].reg == 0xB0 && !( v1->trace[ t ].val & 0x20 ) ) {
				fe_seen = 1;
				break;
			}
		}
	}
	TASK_CHECK( fe_seen == 1 );

	/* H vibrato (row 7 = frames 42..47) must wobble only the pitch: the
	   f-number sequence varies while no key-off B0 is emitted. */
	{
		int vib_distinct = 0, vib_min = 1024, vib_max = 0, vib_keyoff = 0;
		int last_f = -1;
		int i0 = v1->marks[ 42 ].trace_index;
		int i1 = v1->trace_count;
		printf( "  H vibrato fnum sequence:" );
		for( t = i0; t + 1 < i1; t++ ) {
			if( v1->trace[ t ].reg == 0xB0 && !( v1->trace[ t ].val & 0x20 ) ) {
				vib_keyoff = 1;
			}
			if( v1->trace[ t ].reg == 0xA0 && v1->trace[ t + 1 ].reg == 0xB0 ) {
				int fnum = v1->trace[ t ].val | ( ( v1->trace[ t + 1 ].val & 3 ) << 8 );
				if( fnum < vib_min ) { vib_min = fnum; }
				if( fnum > vib_max ) { vib_max = fnum; }
				if( fnum != last_f ) { vib_distinct++; last_f = fnum; }
				printf( " %d", fnum );
			}
		}
		printf( "\n" );
		TASK_CHECK( vib_keyoff == 0 );
		TASK_CHECK( vib_distinct >= 3 );
		TASK_CHECK( vib_max - vib_min >= 2 );
		printf( "  H vibrato fnum min=%d max=%d distinct=%d keyoff=%d\n",
			vib_min, vib_max, vib_distinct, vib_keyoff );
	}

	/* Mute must not change the chip timeline or the raw FM stream: a second
	   traced run with mute always off produces identical traces/samples. */
	r2 = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( r2 != NULL );
	replay_fm_set_trace( r2, 1 );
	replay_set_sequence_pos( r2, 0 );
	TASK_CHECK( run_timeline_capture( r2, 0, store2, off2 ) == 0 );
	{
		struct s3m_fm_voice *w1 = replay_fm_voice( r2, 1 );
		struct s3m_fm_voice *w2 = replay_fm_voice( r2, 2 );
		TASK_CHECK( w1->trace_count == v1->trace_count );
		TASK_CHECK( w2->trace_count == v2->trace_count );
		TASK_CHECK( memcmp( w1->trace, v1->trace,
			( size_t ) v1->trace_count * sizeof( v1->trace[ 0 ] ) ) == 0 );
		TASK_CHECK( memcmp( w2->trace, v2->trace,
			( size_t ) v2->trace_count * sizeof( v2->trace[ 0 ] ) ) == 0 );
		TASK_CHECK( memcmp( g_fm_prod[ 1 ], g_fm_prod2[ 1 ],
			( size_t ) FM_MAXSAMP * sizeof( int16_t ) ) == 0 );
		TASK_CHECK( memcmp( g_fm_prod[ 2 ], g_fm_prod2[ 2 ],
			( size_t ) FM_MAXSAMP * sizeof( int16_t ) ) == 0 );
	}
	dispose_replay( r2 );

	/* Mute overlay contract + recovery with two lockstep instances sharing m:
	   one frame with ch1 muted vs unmuted; the mix delta must be exactly the
	   fixed-point FM overlay using the stored gains. */
	mixlen = calculate_mix_buf_len( FM_RATE );
	mixA = calloc( mixlen, sizeof( int ) );
	mixB = calloc( mixlen, sizeof( int ) );
	ra = new_replay( m, FM_RATE, 1 );
	rb = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( mixA && mixB && ra && rb );
	if( mixA && mixB && ra && rb ) {
		for( f = 0; f < 5; f++ ) {
			replay_get_audio( ra, mixA, 0 );
			replay_get_audio( rb, mixB, 0 );
		}
		replay_get_audio( ra, mixA, 0x2 );	/* mute compacted channel 1 */
		replay_get_audio( rb, mixB, 0x0 );
		TASK_CHECK( replay_fm_overlay_gain( ra, 1, &lg, &rg ) == FM_TICK );
		{
			short fm[ FM_TICK ];
			TASK_CHECK( replay_fm_frame( ra, 1, fm, FM_TICK ) == FM_TICK );
			for( s = 0; s < FM_TICK; s++ ) {
				int dl = mixB[ s * 2 ] - mixA[ s * 2 ];
				int dr = mixB[ s * 2 + 1 ] - mixA[ s * 2 + 1 ];
				int el = ( fm[ s ] * lg ) >> 15;
				int er = ( fm[ s ] * rg ) >> 15;
				if( dl != el ) { badL++; }
				if( dr != er ) { badR++; }
			}
		}
		TASK_CHECK( badL == 0 && badR == 0 );
		/* Unmute both for the next frame: lockstep state -> identical mix. */
		memset( mixA, 0, ( size_t ) mixlen * sizeof( int ) );
		memset( mixB, 0, ( size_t ) mixlen * sizeof( int ) );
		replay_get_audio( ra, mixA, 0 );
		replay_get_audio( rb, mixB, 0 );
		for( i = 0; i < FM_TICK * 2; i++ ) {
			if( mixA[ i ] != mixB[ i ] ) {
				recover_diff++;
			}
		}
		TASK_CHECK( recover_diff == 0 );
		dispose_replay( ra );
		dispose_replay( rb );
		free( mixA );
		free( mixB );
	}
	dispose_replay( r );
	dispose_module( m );
	return 0;
}

/* ---- shared module dual instances --------------------------------------- */

static int case_dual_instances( void ) {
	char msg[ 64 ] = { 0 };
	struct module *m = load_fixture( msg );
	struct replay *a, *b;
	struct s3m_fm_voice *va1, *vb1, *va2, *vb2;
	static int16_t fa1[ FM_TICK * 12 ], fb1[ FM_TICK * 12 ];
	static int16_t fa2[ FM_TICK * 12 ], fb2[ FM_TICK * 12 ];
	int mixlen = calculate_mix_buf_len( FM_RATE );
	int *mix = calloc( mixlen, sizeof( int ) );
	int f, c, mism = 0;
	TASK_CHECK( m != NULL );
	if( !m ) {
		printf( "  dual load failed: %s\n", msg );
		return 1;
	}
	a = new_replay( m, FM_RATE, 1 );
	b = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( a && b && mix );
	if( !a || !b || !mix ) {
		free( mix ); dispose_replay( a ); dispose_replay( b ); dispose_module( m );
		return 1;
	}
	va1 = replay_fm_voice( a, 1 ); vb1 = replay_fm_voice( b, 1 );
	va2 = replay_fm_voice( a, 2 ); vb2 = replay_fm_voice( b, 2 );
	TASK_CHECK( va1 && vb1 && va2 && vb2 );
	/* Distinct chips per replay (voices embed their own opl3_chip). */
	TASK_CHECK( va1 != vb1 );
	TASK_CHECK( va2 != vb2 );
	TASK_CHECK( &va1->opl != &vb1->opl );
	TASK_CHECK( &va2->opl != &vb2->opl );
	/* Module instrument bytes are shared and must remain untouched. */
	TASK_CHECK( memcmp( m->instruments[ 2 ].fm_regs, TIM_A, 11 ) == 0 );
	TASK_CHECK( memcmp( m->instruments[ 3 ].fm_regs, TIM_B, 11 ) == 0 );

	for( f = 0; f < 12; f++ ) {
		/* Instance a mutes FM channel 1 from frame 3 on; b never mutes. */
		int muteA = f >= 3 ? 0x2 : 0x0;
		replay_get_audio( a, mix, muteA );
		replay_get_audio( b, mix, 0x0 );
		TASK_CHECK( replay_fm_frame( a, 1, fa1 + f * FM_TICK, FM_TICK ) == FM_TICK );
		TASK_CHECK( replay_fm_frame( b, 1, fb1 + f * FM_TICK, FM_TICK ) == FM_TICK );
		TASK_CHECK( replay_fm_frame( a, 2, fa2 + f * FM_TICK, FM_TICK ) == FM_TICK );
		TASK_CHECK( replay_fm_frame( b, 2, fb2 + f * FM_TICK, FM_TICK ) == FM_TICK );
	}
	for( c = 0; c < 12 * FM_TICK; c++ ) {
		if( fa1[ c ] != fb1[ c ] ) { mism++; }
		if( fa2[ c ] != fb2[ c ] ) { mism++; }
	}
	TASK_CHECK( mism == 0 );	/* mute does not change the chip stream */
	TASK_CHECK( memcmp( m->instruments[ 2 ].fm_regs, TIM_A, 11 ) == 0 );
	TASK_CHECK( memcmp( m->instruments[ 3 ].fm_regs, TIM_B, 11 ) == 0 );
	/* The two instances' own pitch state evolves identically. */
	TASK_CHECK( va1->block == vb1->block && va1->fnum == vb1->fnum );
	TASK_CHECK( va2->block == vb2->block && va2->fnum == vb2->fnum );
	free( mix );
	dispose_replay( a );
	dispose_replay( b );
	dispose_module( m );
	return 0;
}

/* ---- group seek_compat --------------------------------------------------- */

static int case_seek_compat( void ) {
	char msg[ 64 ] = { 0 };
	struct module *m = load_fixture( msg );
	struct replay *lin, *seek, *seek2, *seek3, *rr, *fresh;
	int mixlen = calculate_mix_buf_len( FM_RATE );
	int *mix = calloc( mixlen, sizeof( int ) );
	static int16_t lin1[ FM_TICK * 18 ], lin2[ FM_TICK * 18 ];
	static int16_t post1[ FM_TICK ], post2[ FM_TICK ];
	static int16_t reset1[ FM_TICK ], reset2[ FM_TICK ], fresh1[ FM_TICK ], fresh2[ FM_TICK ];
	int f, c, mism, pos;
	TASK_CHECK( m != NULL && mix );
	if( !m || !mix ) {
		free( mix ); dispose_module( m );
		return 1;
	}

	/* Linear reference: 18 delivered frames from zero. */
	lin = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( lin != NULL );
	for( f = 0; f < 18; f++ ) {
		replay_get_audio( lin, mix, 0 );
		TASK_CHECK( replay_fm_frame( lin, 1, lin1 + f * FM_TICK, FM_TICK ) == FM_TICK );
		TASK_CHECK( replay_fm_frame( lin, 2, lin2 + f * FM_TICK, FM_TICK ) == FM_TICK );
	}

	/* Cross-tick seek to exactly 17 tick lengths: return stays aligned and
	   the first post-seek frame equals linear frame 17. */
	seek = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( seek != NULL );
	pos = replay_seek( seek, 17 * FM_TICK );
	TASK_CHECK( pos == 17 * FM_TICK );
	replay_get_audio( seek, mix, 0 );
	TASK_CHECK( replay_fm_frame( seek, 1, post1, FM_TICK ) == FM_TICK );
	TASK_CHECK( replay_fm_frame( seek, 2, post2, FM_TICK ) == FM_TICK );
	mism = 0;
	for( c = 0; c < FM_TICK; c++ ) {
		if( post1[ c ] != lin1[ 17 * FM_TICK + c ] ) { mism++; }
		if( post2[ c ] != lin2[ 17 * FM_TICK + c ] ) { mism++; }
	}
	TASK_CHECK( mism == 0 );
	printf( "  seek 17 ticks parity mismatches=%d returned=%d\n", mism, pos );

	/* Unaligned target keeps the original downward-aligned return rule;
	   seeking to 10000 (tick 640) returns 9600 = 15 ticks and the next frame
	   matches linear frame 15. */
	seek2 = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( seek2 != NULL );
	pos = replay_seek( seek2, 10000 );
	TASK_CHECK( pos == 9600 );
	replay_get_audio( seek2, mix, 0 );
	TASK_CHECK( replay_fm_frame( seek2, 1, post1, FM_TICK ) == FM_TICK );
	TASK_CHECK( replay_fm_frame( seek2, 2, post2, FM_TICK ) == FM_TICK );
	mism = 0;
	for( c = 0; c < FM_TICK; c++ ) {
		if( post1[ c ] != lin1[ 15 * FM_TICK + c ] ) { mism++; }
		if( post2[ c ] != lin2[ 15 * FM_TICK + c ] ) { mism++; }
	}
	TASK_CHECK( mism == 0 );
	/* Target below one tick returns 0. */
	seek3 = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( seek3 != NULL );
	TASK_CHECK( replay_seek( seek3, 100 ) == 0 );
	/* Exact one-tick seek lands on linear frame 1. */
	TASK_CHECK( replay_seek( seek3, FM_TICK ) == FM_TICK );
	replay_get_audio( seek3, mix, 0 );
	TASK_CHECK( replay_fm_frame( seek3, 1, post1, FM_TICK ) == FM_TICK );
	mism = 0;
	for( c = 0; c < FM_TICK; c++ ) {
		if( post1[ c ] != lin1[ 1 * FM_TICK + c ] ) { mism++; }
	}
	TASK_CHECK( mism == 0 );

	/* replay_set_sequence_pos resets the FM现场: after a few frames, reset
	   and render one frame; it must equal a brand-new replay's first frame. */
	rr = new_replay( m, FM_RATE, 1 );
	fresh = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( rr && fresh );
	for( f = 0; f < 6; f++ ) {
		replay_get_audio( rr, mix, 0 );
	}
	replay_set_sequence_pos( rr, 0 );
	replay_get_audio( rr, mix, 0 );
	replay_get_audio( fresh, mix, 0 );
	TASK_CHECK( replay_fm_frame( rr, 1, reset1, FM_TICK ) == FM_TICK );
	TASK_CHECK( replay_fm_frame( rr, 2, reset2, FM_TICK ) == FM_TICK );
	TASK_CHECK( replay_fm_frame( fresh, 1, fresh1, FM_TICK ) == FM_TICK );
	TASK_CHECK( replay_fm_frame( fresh, 2, fresh2, FM_TICK ) == FM_TICK );
	TASK_CHECK( memcmp( reset1, fresh1, ( size_t ) FM_TICK * sizeof( int16_t ) ) == 0 );
	TASK_CHECK( memcmp( reset2, fresh2, ( size_t ) FM_TICK * sizeof( int16_t ) ) == 0 );

	dispose_replay( lin );
	dispose_replay( seek );
	dispose_replay( seek2 );
	dispose_replay( seek3 );
	dispose_replay( rr );
	dispose_replay( fresh );
	free( mix );
	dispose_module( m );
	return 0;
}

/* ---- seek_compat: A/T tempo change in the shared clock + seek ----------- */

static int build_clock_s3m( unsigned char *f, int cap ) {
	int i, pos;
	memset( f, 0, ( size_t ) cap );
	memcpy( f + 0, "CLKFM", 6 );
	fx_w16( f, 32, 1 );
	fx_w16( f, 34, 1 );			/* one FM instrument */
	fx_w16( f, 36, 1 );
	fx_w16( f, 38, 0 );
	fx_w16( f, 40, 0x1300 );
	fx_w16( f, 42, 1 );
	fx_w32( f, 44, 0x4D524353 );
	fx_w8( f, 48, 64 );
	fx_w8( f, 49, 6 );			/* speed 6 */
	fx_w8( f, 50, 125 );			/* tempo 125 -> 640 samples/tick */
	fx_w8( f, 51, 0x80 | 64 );
	fx_w8( f, 53, 0xFC );
	for( i = 0; i < 32; i++ ) {
		fx_w8( f, 64 + i, 0xFF );
	}
	fx_w8( f, 64, 0x00 );			/* slot 0 PCM (compact channel 0, silent) */
	fx_w8( f, 65, 16 );			/* slot 1 FM (compact channel 1) */
	fx_w8( f, 96, 0 );
	fx_w16( f, 97, 0x18 );			/* instrument @ 0x180 */
	fx_w16( f, 99, 0x50 );			/* pattern tokens @ 0x502 */
	{
		int i2 = 0x180;
		fx_w8( f, i2 + 0, 2 );
		memcpy( f + i2 + 16, TIM_A, 11 );
		fx_w8( f, i2 + 28, 64 );
		fx_w32( f, i2 + 32, 8363 );
		memcpy( f + i2 + 48, "CLOCKFM", 7 );
		memcpy( f + i2 + 76, "SCRI", 4 );
	}
	pos = 0x502;
	/* Row 0: plain FM attack on slot 1. */
	f[ pos++ ] = 0x21; f[ pos++ ] = 0x40; f[ pos++ ] = 0x01;
	f[ pos++ ] = 0;
	/* Row 1: FM note + T tempo=100 (effect code 0x14, param 0x64), which
	   changes tick length from 640 to 800 from frame 6 onward. */
	f[ pos++ ] = 0xA1; f[ pos++ ] = 0x40; f[ pos++ ] = 0x01;
	f[ pos++ ] = 0x14; f[ pos++ ] = 0x64;
	f[ pos++ ] = 0;
	for( i = 2; i < 64; i++ ) {
		f[ pos++ ] = 0;
	}
	return pos;
}

static int case_tempo_clock( void ) {
	static unsigned char buf[ 4096 ];
	static int16_t lin_fm[ 640 * 6 + 800 * 7 ];
	char msg[ 64 ] = { 0 };
	struct data d;
	struct module *m;
	struct replay *lin, *seek;
	int mixlen = calculate_mix_buf_len( FM_RATE );
	int *mix = calloc( mixlen, sizeof( int ) );
	int nlen[ 13 ];
	int f, off = 0, total = 0, mism, pos, ns, s;
	static int16_t seek_fm[ 800 ];
	int cum9 = 6 * FM_TICK + 3 * 800;	/* samples of linear frames 0..8 */

	int len = build_clock_s3m( buf, ( int ) sizeof( buf ) );
	d.buffer = ( char * ) buf;
	d.length = len;
	m = module_load( &d, msg );
	TASK_CHECK( m != NULL && mix != NULL );
	if( !m || !mix ) {
		printf( "  tempo fixture load failed: %s\n", msg );
		free( mix ); dispose_module( m );
		return 1;
	}
	TASK_CHECK( m->num_channels == 2 );
	TASK_CHECK( m->fm_channels[ 0 ] == 0 && m->fm_channels[ 1 ] == 1 );

	lin = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( lin != NULL );
	replay_fm_set_trace( lin, 1 );
	replay_set_sequence_pos( lin, 0 );
	for( f = 0; f < 13; f++ ) {
		nlen[ f ] = replay_get_audio( lin, mix, 0 );
		TASK_CHECK( nlen[ f ] == ( f < 6 ? 640 : 800 ) );
		TASK_CHECK( replay_fm_frame( lin, 1, lin_fm + off,
			( int )( sizeof( lin_fm ) / sizeof( lin_fm[ 0 ] ) - off ) ) == nlen[ f ] );
		off += nlen[ f ];
	}
	TASK_CHECK( nlen[ 0 ] == 640 && nlen[ 5 ] == 640 && nlen[ 6 ] == 800 );
	mism = trace_reference_compare( lin, 1, lin_fm, &total );
	TASK_CHECK( mism == 0 );
	TASK_CHECK( total == off );

	/* Seek across the tempo change to the start of linear frame 9; the silent
	   advance must use the recomputed 800-sample ticks and match frame 9. */
	seek = new_replay( m, FM_RATE, 1 );
	TASK_CHECK( seek != NULL );
	pos = replay_seek( seek, cum9 );
	TASK_CHECK( pos == cum9 );
	ns = replay_get_audio( seek, mix, 0 );
	TASK_CHECK( ns == 800 );
	TASK_CHECK( replay_fm_frame( seek, 1, seek_fm, 800 ) == 800 );
	mism = 0;
	for( s = 0; s < 800; s++ ) {
		if( seek_fm[ s ] != lin_fm[ cum9 + s ] ) {
			mism++;
		}
	}
	TASK_CHECK( mism == 0 );
	printf( "  T clock tick_len 640->800; seek across tempo pos=%d parity mism=%d\n",
		pos, mism );

	dispose_replay( lin );
	dispose_replay( seek );
	free( mix );
	dispose_module( m );
	return 0;
}

/* ---- case registration (task_support/driver.c) --------------------------- */

const struct task_case task_cases[ ] = {
	{ "instruments", "s3m_fm_instrument_contract", case_instruments },
	{ "instruments", "legacy_mod_pcm_regression",  case_legacy_mod },
	{ "timing",      "fm_sample_timeline",        case_timeline },
	{ "timing",      "shared_module_dual_replay", case_dual_instances },
	{ "seek_compat", "seek_cross_tick_reset",      case_seek_compat },
	{ "seek_compat", "tempo_clock_across_seek",    case_tempo_clock },
};

const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[ 0 ] );
