
/* ibxm/ac mod/xm/s3m replay (c)mumart@gmail.com */

extern const char *IBXM_VERSION;

/* Forward declaration of the per-channel OPL2-style FM voice defined in
   ibxm-ac/s3m_fm.h (S3M type-2 "SCRI" instruments). */
struct s3m_fm_voice;

struct data {
	char *buffer;
	int length;
};

struct sample {
	char name[ 32 ];
	int loop_start, loop_length;
	short volume, panning, rel_note, fine_tune, *data;
};

struct envelope {
	char enabled, sustain, looped, num_points;
	short sustain_tick, loop_start_tick, loop_end_tick;
	short points_tick[ 16 ], points_ampl[ 16 ];
};

struct instrument {
	int num_samples, vol_fadeout;
	char name[ 32 ], key_to_sample[ 97 ];
	char vib_type, vib_sweep, vib_depth, vib_rate;
	struct envelope vol_env, pan_env;
	struct sample *samples;
	/* S3M type-2 "SCRI" FM instrument support.  fm != 0 marks an FM
	   instrument; fm_regs holds the eleven header bytes at offsets 16..26
	   (modulator/carrier 20/40/60/80/E0 pairs followed by C0) and
	   fm_c2spd is the C2 speed at offset 32 (0 is normalised to 8363).
	   These fields are immutable after module_load(). */
	unsigned char fm;
	unsigned char fm_regs[ 11 ];
	int fm_c2spd;
};

struct pattern {
	int num_channels, num_rows;
	char *data;
};

struct module {
	char name[ 32 ];
	int num_channels, num_instruments;
	int num_patterns, sequence_len, restart_pos;
	int default_gvol, default_speed, default_tempo, c2_rate, gain;
	int linear_periods, fast_vol_slides;
	unsigned char *default_panning, *sequence;
	/* fm_channels[chan] != 0 when compacted module channel chan is an S3M
	   FM slot (channel setting byte 16..24).  NULL for MOD/XM/PCM-only S3M. */
	unsigned char *fm_channels;
	struct pattern *patterns;
	struct instrument *instruments;
};

/* Allocate and initialize a module from the specified data, returns NULL on error.
   Message must point to a 64-character buffer to receive error messages. */
struct module* module_load( struct data *data, char *message );
/* Deallocate the specified module. */
void dispose_module( struct module *module );
/* Allocate and initialize a replay with the specified module and sampling rate. */
struct replay* new_replay( struct module *module, int sample_rate, int interpolation );
/* Deallocate the specified replay. */
void dispose_replay( struct replay *replay );
/* Returns the song duration in samples at the current sampling rate. */
int replay_calculate_duration( struct replay *replay );
/* Seek to approximately the specified sample position.
   The actual sample position reached is returned. */
int replay_seek( struct replay *replay, int sample_pos );
/* Set the pattern in the sequence to play. The tempo is reset to the default. */
void replay_set_sequence_pos( struct replay *replay, int pos );
/* Generates audio and returns the number of stereo samples written into mix_buf.
   Individual channels may be excluded using the mute bitmask. */
int replay_get_audio( struct replay *replay, int *mix_buf, int mute );
/* Returns the currently playing pattern in the sequence.*/
int replay_get_sequence_pos( struct replay *replay );
/* Returns the currently playing row in the pattern. */
int replay_get_row( struct replay *replay );
/* Returns the length of the output buffer required by replay_get_audio(). */
int calculate_mix_buf_len( int sample_rate );

/* ---------------------------------------------------------------------------
 * S3M FM (type-2 "SCRI") inspection interface.
 *
 * FM synthesis is integrated transparently into replay_get_audio(): an S3M
 * with channel settings 16..24 and type-2/SCRI instruments is replayed with
 * one independent OPL2-style core per compacted FM channel, and the core's
 * left output is mixed into the returned stereo buffer with the same gain and
 * panning fixed-point maths as PCM channels.  The mute bitmask keeps its
 * meaning (bit i -> compacted module channel i); muting an FM channel only
 * suppresses its overlay, the core and tracker effects keep advancing.
 *
 * The following functions let a previewer or the checks inspect the FM
 * component without touching the private replay/channel definitions.  The
 * detailed adapter contract and the s3m_fm_voice structure are documented in
 * ibxm-ac/s3m_fm.h.
 * ------------------------------------------------------------------------- */

/* Returns 1 if compacted module channel chan is an FM channel. */
int replay_fm_is_fm( struct replay *replay, int chan );
/* Returns the per-channel FM voice (own OPL core and trace state), or NULL.
   The returned pointer is owned by the replay and stays valid until
   dispose_replay(). */
struct s3m_fm_voice* replay_fm_voice( struct replay *replay, int chan );
/* Copy the most recently delivered FM frame's core-left samples (int16) for
   channel chan into out (at most max_samples).  Returns the number of samples
   copied, or 0 when the channel is not FM / no frame has been rendered. */
int replay_fm_frame( struct replay *replay, int chan, short *out, int max_samples );
/* Enable or disable recording of the immediate OPL register-write timeline
   and per-frame markers on every FM voice (used by checks/s3m_fm.c). */
void replay_fm_set_trace( struct replay *replay, int on );
/* Return the fixed-point left/right overlay gains used for the most recent
   delivered FM frame (the same values the PCM resampler uses).  Returns the
   frame length, or 0 when the channel is not FM. */
int replay_fm_overlay_gain( struct replay *replay, int chan, int *l_gain, int *r_gain );
