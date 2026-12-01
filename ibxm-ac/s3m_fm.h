
/*
 * s3m_fm.h - S3M type-2 ("SCRI") FM instrument playback for ibxm-ac.
 *
 * This module extends the ibxm-ac load/replay chain with offline OPL2-style
 * FM voices for Scream Tracker 3 files that use channel settings 16..24 and
 * instrument headers with type == 2 and the "SCRI" marker at offset 76.
 *
 * Sound contract (see task specification):
 *
 *  - Every compacted module channel classified as an FM channel owns an
 *    INDEPENDENT opl3_chip (the vendored Nuked OPL3 core used in OPL2
 *    compatibility mode).  Two replays sharing one struct module never share
 *    a chip, and the immutable instrument bytes stored in struct module are
 *    never modified at runtime.
 *
 *  - Each chip is initialised with OPL3_Reset(chip, replay_sample_rate) and
 *    the waveform-select enable register 0x01 is written with 0x20.  Only
 *    voice 0 of the core is used: operator slots 0 (modulator) and 3
 *    (carrier), channel registers 0x20/0x40/0x60/0x80/0xE0 for slot 0,
 *    0x23/0x43/0x63/0x83/0xE3 for slot 3 and 0xC0 for the feedback /
 *    connection byte.  All writes go through the immediate OPL3_WriteReg().
 *
 *  - The eleven instrument bytes at header offsets 16..26 are mapped as:
 *        regs[0..4]  -> 0x20, 0x40, 0x60, 0x80, 0xE0 of the modulator (slot 0)
 *        regs[5..9]  -> 0x23, 0x43, 0x63, 0x83, 0xE3 of the carrier   (slot 3)
 *        regs[10]    -> 0xC0 (feedback / connection)
 *    Byte 28 is the instrument default volume; the C2 speed u32 at offset 32
 *    (0 means 8363) feeds the existing tracker tuning chain at load time.
 *
 *  - Pitch comes from the existing tracker pitch calculation: the integer
 *    channel->freq value represents 32 times the musical frequency in Hz, so
 *    the OPL frequency is freq_q32 / 32.  The OPL f-number is
 *        f_number = round( (freq_q32 / 32) * 2^(20 - block) / 49716 )
 *    and the smallest block (0..7) for which the rounded f-number is <= 1023
 *    is selected.  If block 7 still overflows, block 7 / f-number 1023 is
 *    used.  49716 is the Nuked OPL3 native sample clock, i.e. one
 *    OPL3_Generate() call advances the core by one synthesis sample.
 *
 *  - A new note performs the key protocol: key-off (0xB0 key bit clear),
 *    write the eleven timbre bytes, write A0/B0 pitch (key still clear) and
 *    finally B0 with the key-on bit set.  Tone portamento (G/L) and vibrato
 *    (H/K) only rewrite pitch registers and never re-key; Q retrigger emits a
 *    genuine key-off/key-on pair; note delay and note cut keep their original
 *    tick scheduling; note key 0xFE writes key-off and lets the core release
 *    its envelope.
 *
 *  - Exactly one s3m_fm_voice_render() call is made per delivered
 *    replay_get_audio() frame, for exactly tick_len samples (the PCM path's
 *    extra lookahead/preview frames are never sent to the FM cores).  The
 *    core's left output (OPL3_Generate() buf[0]) is overlaid onto the existing
 *    PCM mix with the same gain/panning fixed-point maths as the PCM
 *    resampler.  FM release keeps the volume gain (the PCM key_on zeroing is
 *    not applied to FM).  Mute bits still index compacted module channels:
 *    muting only suppresses the overlay, the chips and the tracker effects
 *    keep running.
 *
 * The adapter is plain C99 and depends only on the vendored Nuked OPL3 core
 * (vendor/nuked-opl3/opl3.[ch]); it does not use a sound library, sound card
 * or SDL.
 */

#ifndef IBXM_AC_S3M_FM_H
#define IBXM_AC_S3M_FM_H

#include <stdint.h>

#include "vendor/nuked-opl3/opl3.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One independent OPL2-style core per compacted FM module channel. */
struct s3m_fm_voice {
	opl3_chip opl;                 /* the private synthesis core */
	int is_fm;                     /* 1 for channels classified as FM */
	int sample_rate;               /* rate passed to OPL3_Reset */

	/* Current pitch register image and logical key state. */
	int block;                     /* selected OPL block 0..7 */
	int fnum;                      /* selected f-number 0..1023 */
	int key;                       /* last key-on bit written to 0xB0 */
	int last_freq;                 /* last channel->freq value (q32 Hz) */

	int attack_pending;            /* attack sequence: pitch write still pending */
	int timbre_loaded;             /* at least one timbre has been written */
	unsigned char regs[ 11 ];      /* immutable copy of the instrument bytes */

	/* Most recently rendered core-left frame (frame_len samples). */
	int16_t *frame;
	int frame_cap;
	int frame_len;

	/* Fixed-point overlay gains used by the last replay_get_audio() frame. */
	int last_l_gain, last_r_gain;

	/* Optional register-write timeline used by checks/s3m_fm.c.  Disabled by
	   default; s3m_fm_engine_set_trace() turns recording on. */
	int trace_on;
	struct s3m_fm_trace_entry *trace;
	int trace_count, trace_cap;
	struct s3m_fm_frame_mark *marks;
	int mark_count, mark_cap;
};

struct s3m_fm_trace_entry {
	unsigned short reg;            /* OPL register address written */
	unsigned char val;             /* value written */
};

struct s3m_fm_frame_mark {
	int trace_index;               /* trace_count at render start */
	int samples;                   /* number of core samples rendered */
};

/* Per-replay FM engine: one voice slot per compacted module channel. */
struct s3m_fm_engine {
	int sample_rate;
	int num_channels;
	struct s3m_fm_voice *voice;    /* calloc'd array of num_channels */
};

/* Allocate an engine.  fm_flags[chan] != 0 marks compacted channel chan as an
   FM channel; its chip is reset lazily by s3m_fm_engine_reset(). */
struct s3m_fm_engine* s3m_fm_engine_create( int num_channels, int sample_rate,
		const unsigned char *fm_flags );
/* Free the engine and all voice buffers.  NULL is accepted. */
void s3m_fm_engine_destroy( struct s3m_fm_engine *engine );
/* Reset every FM chip to its initial state (OPL3_Reset at the replay rate,
   waveform enable write) and clear per-voice runtime state.  Trace buffers are
   kept but their counts are cleared when tracing is enabled. */
void s3m_fm_engine_reset( struct s3m_fm_engine *engine );
/* Return the voice for compacted channel chan, or NULL. */
struct s3m_fm_voice* s3m_fm_engine_voice( struct s3m_fm_engine *engine, int chan );
/* Enable/disable recording of the immediate WriteReg timeline and frame
   markers for all FM voices. */
void s3m_fm_engine_set_trace( struct s3m_fm_engine *engine, int on );

/* Contract pitch conversion: freq_q32 is ibxm's channel->freq; the musical
   OPL frequency is freq_q32 / 32 Hz.  Returns the smallest block whose
   rounded f-number is <= 1023 (clamped to block 7 / 1023 on overflow). */
void s3m_fm_select_fnumber( int freq_q32, int *block_out, int *fnum_out );

/* New-note protocol: key-off, then write the eleven timbre bytes to slots
   0/3 and C0.  The pitch/key-on step is completed by the following
   s3m_fm_voice_pitch() call (ibxm computes channel->freq after channel_trigger
   returns, including row effects such as vibrato). */
void s3m_fm_voice_attack( struct s3m_fm_voice *voice, const unsigned char regs[ 11 ] );
/* Apply the current tracker pitch: rewrites A0/B0.  When an attack is
   pending this writes the pitch with the key bit clear and then issues the
   key-on B0 write, completing the attack protocol.  Otherwise it only moves
   the pitch while preserving the current key state (portamento/vibrato). */
void s3m_fm_voice_pitch( struct s3m_fm_voice *voice, int freq_q32 );
/* Write 0xB0 with the key-on bit clear; the core releases its envelope. */
void s3m_fm_voice_key_off( struct s3m_fm_voice *voice );
/* Q retrigger: genuine key-off then key-on using the current pitch, without
   rewriting the timbre. */
void s3m_fm_voice_retrigger( struct s3m_fm_voice *voice );
/* Advance the core by n samples and store the left output in voice->frame.
   If out is non-NULL the n int16 samples are also copied there.  This is the
   only synthesis advancement point for a delivered frame (or for a silent
   seek tick). */
void s3m_fm_voice_render( struct s3m_fm_voice *voice, int16_t *out, int n );

#ifdef __cplusplus
}
#endif

#endif
