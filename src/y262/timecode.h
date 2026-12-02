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
POSSIBILITY OF SUCH DAMAGE.
*/

/*
mpeg-2 gop time code helpers.

the time code label runs at the nominal frame rate of the target ( for example
30 labels per second for 30000/1001 ), optionally with the 29.97/59.94 drop
frame numbering where frame labels 00 and 01 ( 00..03 for 59.94 ) are skipped
at the start of every minute whose number is not a multiple of ten.
*/

/* number of frame labels per second for the given nominal rate ( 24, 25, 30, 50 or 60 ) */
int32_t y262_timecode_frames_per_second( int32_t i_nominal_fps );

/* nominal frame label rate ( 24, 25, 30, 50 or 60 ) for an mpeg frame rate code, 0 if unknown */
int32_t y262_timecode_nominal_fps_for_frame_rate_code( int32_t i_frame_rate_code );

/* 0 if the label is a valid time code for the nominal rate and drop frame setting, -1 otherwise */
int32_t y262_timecode_is_valid( int32_t i_nominal_fps, int32_t b_drop_frame,
	int32_t i_hours, int32_t i_minutes, int32_t i_seconds, int32_t i_frames );

/*
advances a valid time code label by i64_num_frames frame labels, wrapping at 24 hours.
returns 0 on success, -1 if the input label is invalid.
*/
int32_t y262_timecode_advance( int32_t i_nominal_fps, int32_t b_drop_frame,
	int32_t i_hours, int32_t i_minutes, int32_t i_seconds, int32_t i_frames,
	int64_t i64_num_frames,
	int32_t *pi_hours, int32_t *pi_minutes, int32_t *pi_seconds, int32_t *pi_frames );
