#pragma once

/* Internal header for the compression-domain repack implementation.
   Not part of the public LibAtrac9 API; used by the repack tests to
   independently exercise the scale-factor optimizer and to inspect parsed
   frames for bit-level invariance checks. */

#include <stddef.h>

#define RP_MAX_BLOCKS 5
#define RP_MAX_CHANNELS 2
#define RP_MAX_UNITS 31

enum RpStatus {
	RP_OK = 0,
	RP_ERR_ARG = 1,
	RP_ERR_CONFIG = 2,
	RP_ERR_GEOMETRY = 3,
	RP_ERR_FORMAT = 4,
	RP_ERR_PARSE = 5,
	RP_ERR_CAPACITY = 6,
	RP_ERR_UNREPRESENTABLE = 7,
	RP_ERR_INTERNAL = 8
};

typedef struct {
	int type;                 /* 0 = Mono, 1 = Stereo, 2 = LFE */
	int first_in_superframe;
	int reuse_band_params;
	int band_count;
	int stereo_band;
	int quant_units;          /* QuantizationUnitCount */
	int stereo_quant_units;   /* StereoQuantizationUnit */
	int extension_unit;        /* ExtensionUnit (== quant_units without BEX) */

	int gradient_mode;
	int gradient_start_unit;
	int gradient_start_value;
	int gradient_end_unit;
	int gradient_end_value;
	int gradient_boundary;

	int primary_channel_index;
	int has_joint_stereo_signs;
	int joint_stereo_signs[RP_MAX_UNITS];

	int has_extension_data;

	int channel_count;
	int scale_factors[RP_MAX_CHANNELS][RP_MAX_UNITS];

	/* Bit positions (relative to the inspected superframe buffer) of the
	   start/end of the per-channel spectral region (coarse + fine bits). */
	int spectrum_start_bit[RP_MAX_CHANNELS];
	int spectrum_end_bit[RP_MAX_CHANNELS];
} RpBlockInfo;

typedef struct {
	int frame_start_bit;
	int frame_end_bit;
	int block_count;
	RpBlockInfo blocks[RP_MAX_BLOCKS];
} RpFrameInfo;

/* Parse all frames of one complete superframe blob using the given 4-byte
   config. Frames are read contiguously and byte aligned. Returns RP_OK or
   an RP_ERR_* code. On success up to max_frames frame infos are filled and
   *out_frame_count receives the configured frames-per-superframe. */
int At9RepackInspectSuperframe(const unsigned char config[4],
                               const unsigned char *superframe,
                               size_t superframe_bytes,
                               RpFrameInfo *frames, int max_frames,
                               int *out_frame_count);

/* Exhaustive minimum-bit scale-factor field selector.
   channel_index is 0/1 within the block; E is the number of scale factors;
   target[] holds the exact reconstructed values (0..31). allow_time permits
   modes that predict from the previous frame of the same channel
   (time_base/time_base_len). cur0 is the current block channel-0 sequence
   used by channel 1's current-channel prediction modes (may be NULL for
   channel 0). The winning complete field bit string (including the 2-bit
   mode) is written MSB-first into out_bits and its bit count into
   *out_bit_count. Returns RP_OK or an error code. */
int At9RepackOptimizeScaleFactors(int channel_index, int E,
                                  const int *target, int allow_time,
                                  const int *time_base, int time_base_len,
                                  const int *cur0,
                                  unsigned char *out_bits, size_t out_capacity,
                                  int *out_bit_count);
