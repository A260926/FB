
/*
 * s3m_fm.c - S3M type-2 ("SCRI") FM adapter for ibxm-ac.
 *
 * See s3m_fm.h for the full sound contract.  This file is the only new
 * production glue between the ibxm tracker clock and the vendored Nuked OPL3
 * core; the OPL core itself (vendor/nuked-opl3/opl3.c) is used unmodified.
 */

#include <stdlib.h>
#include <string.h>

#include "s3m_fm.h"

/* OPL native sample clock used by the f-number formula. */
#define S3M_FM_OPL_CLOCK 49716
/* The tracker pitch value is 32 times the musical frequency in Hz. */
#define S3M_FM_FREQ_DIV 32

/* Register addresses for voice 0: modulator is slot 0, carrier is slot 3.
   Instrument bytes 0..4 hold the modulator 20/40/60/80/E0 values and
   bytes 5..9 the carrier 20/40/60/80/E0 values; byte 10 is 0xC0. */
static const unsigned short fm_reg_addr[ 11 ] = {
	0x20, 0x40, 0x60, 0x80, 0xE0,
	0x23, 0x43, 0x63, 0x83, 0xE3,
	0xC0
};

static void fm_trace_write( struct s3m_fm_voice *voice, unsigned short reg, unsigned char val ) {
	if( voice->trace_on ) {
		if( voice->trace_count >= voice->trace_cap ) {
			int cap = voice->trace_cap ? voice->trace_cap * 2 : 1024;
			struct s3m_fm_trace_entry *trace = realloc( voice->trace,
				( size_t ) cap * sizeof( *trace ) );
			if( trace ) {
				voice->trace = trace;
				voice->trace_cap = cap;
			} else {
				voice->trace_on = 0;
			}
		}
		if( voice->trace_on ) {
			voice->trace[ voice->trace_count ].reg = reg;
			voice->trace[ voice->trace_count ].val = val;
			voice->trace_count++;
		}
	}
}

/* Immediate register write, optionally recorded on the timeline. */
static void fm_write( struct s3m_fm_voice *voice, unsigned short reg, unsigned char val ) {
	OPL3_WriteReg( &voice->opl, reg, val );
	fm_trace_write( voice, reg, val );
}

void s3m_fm_select_fnumber( int freq_q32, int *block_out, int *fnum_out ) {
	/* f_number = round( (freq_q32 / 32) * 2^(20-block) / 49716 )
	          = round( freq_q32 * 2^(20-block) / (32 * 49716) ) */
	long long numerator;
	long long denominator = ( long long ) S3M_FM_FREQ_DIV * S3M_FM_OPL_CLOCK;
	int block;
	int fnum = 1023;
	if( freq_q32 < 1 ) {
		freq_q32 = 1;
	}
	for( block = 0; block <= 7; block++ ) {
		numerator = ( long long ) freq_q32 * ( 1LL << ( 20 - block ) );
		fnum = ( int )( ( numerator + denominator / 2 ) / denominator );
		if( fnum <= 1023 ) {
			if( block_out ) {
				*block_out = block;
			}
			if( fnum_out ) {
				*fnum_out = fnum;
			}
			return;
		}
	}
	/* Too high even at block 7: clamp. */
	if( block_out ) {
		*block_out = 7;
	}
	if( fnum_out ) {
		*fnum_out = 1023;
	}
}

struct s3m_fm_engine* s3m_fm_engine_create( int num_channels, int sample_rate,
		const unsigned char *fm_flags ) {
	struct s3m_fm_engine *engine;
	int idx;
	if( num_channels < 1 || sample_rate < 1 ) {
		return NULL;
	}
	engine = calloc( 1, sizeof( *engine ) );
	if( !engine ) {
		return NULL;
	}
	engine->sample_rate = sample_rate;
	engine->num_channels = num_channels;
	engine->voice = calloc( ( size_t ) num_channels, sizeof( *engine->voice ) );
	if( !engine->voice ) {
		free( engine );
		return NULL;
	}
	for( idx = 0; idx < num_channels; idx++ ) {
		engine->voice[ idx ].is_fm = fm_flags && fm_flags[ idx ] ? 1 : 0;
		engine->voice[ idx ].sample_rate = sample_rate;
	}
	return engine;
}

void s3m_fm_engine_destroy( struct s3m_fm_engine *engine ) {
	int idx;
	if( !engine ) {
		return;
	}
	if( engine->voice ) {
		for( idx = 0; idx < engine->num_channels; idx++ ) {
			free( engine->voice[ idx ].frame );
			free( engine->voice[ idx ].trace );
			free( engine->voice[ idx ].marks );
		}
		free( engine->voice );
	}
	free( engine );
}

void s3m_fm_engine_reset( struct s3m_fm_engine *engine ) {
	int idx;
	if( !engine ) {
		return;
	}
	for( idx = 0; idx < engine->num_channels; idx++ ) {
		struct s3m_fm_voice *voice = &engine->voice[ idx ];
		if( !voice->is_fm ) {
			continue;
		}
		/* Start a fresh timeline for this live field. */
		voice->trace_count = 0;
		voice->mark_count = 0;
		/* Reset the core at the replay rate and enable waveform selection. */
		OPL3_Reset( &voice->opl, ( uint32_t ) engine->sample_rate );
		fm_write( voice, 0x01, 0x20 );
		voice->block = 0;
		voice->fnum = 0;
		voice->key = 0;
		voice->last_freq = 0;
		voice->attack_pending = 0;
		voice->timbre_loaded = 0;
		memset( voice->regs, 0, sizeof( voice->regs ) );
		voice->frame_len = 0;
		voice->last_l_gain = voice->last_r_gain = 0;
	}
}

struct s3m_fm_voice* s3m_fm_engine_voice( struct s3m_fm_engine *engine, int chan ) {
	if( !engine || chan < 0 || chan >= engine->num_channels ) {
		return NULL;
	}
	return &engine->voice[ chan ];
}

void s3m_fm_engine_set_trace( struct s3m_fm_engine *engine, int on ) {
	int idx;
	if( !engine ) {
		return;
	}
	for( idx = 0; idx < engine->num_channels; idx++ ) {
		struct s3m_fm_voice *voice = &engine->voice[ idx ];
		if( !voice->is_fm ) {
			continue;
		}
		voice->trace_on = on ? 1 : 0;
		if( on ) {
			if( !voice->trace ) {
				voice->trace = calloc( 1024, sizeof( *voice->trace ) );
				if( voice->trace ) {
					voice->trace_cap = 1024;
				} else {
					voice->trace_on = 0;
				}
			}
			if( !voice->marks ) {
				voice->marks = calloc( 256, sizeof( *voice->marks ) );
				if( voice->marks ) {
					voice->mark_cap = 256;
				}
			}
		}
	}
}

static void fm_write_pitch( struct s3m_fm_voice *voice, int key_on ) {
	unsigned char b0 = ( unsigned char )( ( voice->block << 2 )
		| ( ( voice->fnum >> 8 ) & 0x03 ) | ( key_on ? 0x20 : 0x00 ) );
	fm_write( voice, 0xA0, ( unsigned char )( voice->fnum & 0xFF ) );
	fm_write( voice, 0xB0, b0 );
	voice->key = key_on ? 1 : 0;
}

void s3m_fm_voice_attack( struct s3m_fm_voice *voice, const unsigned char regs[ 11 ] ) {
	int idx;
	if( !voice || !voice->is_fm || !regs ) {
		return;
	}
	/* New note: key off first (using the current pitch image), then write the
	   timbre bytes.  Pitch and key-on follow via s3m_fm_voice_pitch(). */
	fm_write_pitch( voice, 0 );
	memcpy( voice->regs, regs, sizeof( voice->regs ) );
	for( idx = 0; idx < 11; idx++ ) {
		fm_write( voice, fm_reg_addr[ idx ], regs[ idx ] );
	}
	voice->attack_pending = 1;
	voice->timbre_loaded = 1;
}

void s3m_fm_voice_pitch( struct s3m_fm_voice *voice, int freq_q32 ) {
	if( !voice || !voice->is_fm ) {
		return;
	}
	s3m_fm_select_fnumber( freq_q32, &voice->block, &voice->fnum );
	voice->last_freq = freq_q32;
	if( voice->attack_pending ) {
		/* Write pitch with the key clear, then open the key. */
		fm_write_pitch( voice, 0 );
		fm_write_pitch( voice, 1 );
		voice->attack_pending = 0;
	} else if( voice->timbre_loaded ) {
		/* Glide/vibrato/arpeggio: pitch only, key state preserved so the
		   envelope is not restarted. */
		fm_write_pitch( voice, voice->key );
	}
}

void s3m_fm_voice_key_off( struct s3m_fm_voice *voice ) {
	if( !voice || !voice->is_fm ) {
		return;
	}
	voice->attack_pending = 0;
	/* 0xB0 with the key-on bit clear; the core releases the envelope over
	   the following rendered samples. */
	fm_write_pitch( voice, 0 );
}

void s3m_fm_voice_retrigger( struct s3m_fm_voice *voice ) {
	if( !voice || !voice->is_fm || !voice->timbre_loaded ) {
		return;
	}
	/* Q: a genuine key-off/key-on pair on the current pitch.  The timbre is
	   left untouched. */
	fm_write_pitch( voice, 0 );
	fm_write_pitch( voice, 1 );
}

void s3m_fm_voice_render( struct s3m_fm_voice *voice, int16_t *out, int n ) {
	int idx;
	int16_t samples[ 2 ];
	if( !voice || !voice->is_fm || n <= 0 ) {
		return;
	}
	if( n > voice->frame_cap ) {
		int cap = voice->frame_cap ? voice->frame_cap * 2 : 1024;
		int16_t *frame;
		while( cap < n ) {
			cap *= 2;
		}
		frame = realloc( voice->frame, ( size_t ) cap * sizeof( *frame ) );
		if( !frame ) {
			return;
		}
		voice->frame = frame;
		voice->frame_cap = cap;
	}
	if( voice->trace_on ) {
		if( voice->mark_count >= voice->mark_cap ) {
			int cap = voice->mark_cap ? voice->mark_cap * 2 : 256;
			struct s3m_fm_frame_mark *marks = realloc( voice->marks,
				( size_t ) cap * sizeof( *marks ) );
			if( marks ) {
				voice->marks = marks;
				voice->mark_cap = cap;
			}
		}
		if( voice->mark_count < voice->mark_cap ) {
			voice->marks[ voice->mark_count ].trace_index = voice->trace_count;
			voice->marks[ voice->mark_count ].samples = n;
			voice->mark_count++;
		}
	}
	for( idx = 0; idx < n; idx++ ) {
		OPL3_Generate( &voice->opl, samples );
		voice->frame[ idx ] = samples[ 0 ]; /* core left output */
	}
	voice->frame_len = n;
	if( out ) {
		memcpy( out, voice->frame, ( size_t ) n * sizeof( int16_t ) );
	}
}
