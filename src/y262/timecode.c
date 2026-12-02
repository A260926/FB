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

#include "y262.h"

int32_t y262_timecode_frames_per_second( int32_t i_nominal_fps )
{
	if( i_nominal_fps >= 60 )
	{
		return 60;
	}
	if( i_nominal_fps >= 50 )
	{
		return 50;
	}
	if( i_nominal_fps >= 30 )
	{
		return 30;
	}
	if( i_nominal_fps >= 25 )
	{
		return 25;
	}
	return 24;
}

int32_t y262_timecode_nominal_fps_for_frame_rate_code( int32_t i_frame_rate_code )
{
	/* mpeg-2 frame rate codes 1..8, see tables.c */
	static const int32_t rgi_nominal_fps[ 9 ] = { 0, 24, 24, 25, 30, 30, 50, 60, 60 };

	if( i_frame_rate_code < 1 || i_frame_rate_code > 8 )
	{
		return 0;
	}
	return rgi_nominal_fps[ i_frame_rate_code ];
}

/* number of frame labels dropped at the start of every non tenth minute */
static int32_t y262_timecode_drop_count( int32_t i_nominal_fps )
{
	return i_nominal_fps >= 60 ? 4 : 2;
}

/* actual frames in ten minutes ( ten minutes of labels minus the dropped ones ) */
static int64_t y262_timecode_frames_per_10_minutes( int32_t i_nominal_fps )
{
	int32_t i_drop;

	i_drop = y262_timecode_drop_count( i_nominal_fps );
	return ( int64_t )i_nominal_fps * 600 - ( int64_t )i_drop * 9;
}

/* actual frames in 24 hours */
static int64_t y262_timecode_frames_per_day( int32_t i_nominal_fps, int32_t b_drop_frame )
{
	if( b_drop_frame )
	{
		return y262_timecode_frames_per_10_minutes( i_nominal_fps ) * 144;
	}
	return ( int64_t )i_nominal_fps * 60 * 60 * 24;
}

/* frame label to an actual frame number in [ 0, frames_per_day ), -1 if invalid */
static int64_t y262_timecode_to_frame_number( int32_t i_nominal_fps, int32_t b_drop_frame,
	int32_t i_hours, int32_t i_minutes, int32_t i_seconds, int32_t i_frames )
{
	int64_t i64_frame_number, i64_total_minutes;

	if( y262_timecode_is_valid( i_nominal_fps, b_drop_frame, i_hours, i_minutes, i_seconds, i_frames ) != 0 )
	{
		return -1;
	}

	i64_total_minutes = ( int64_t )i_hours * 60 + i_minutes;
	i64_frame_number = ( i64_total_minutes * 60 + i_seconds ) * i_nominal_fps + i_frames;
	if( b_drop_frame )
	{
		int64_t i64_dropped;
		int32_t i_drop;

		i_drop = y262_timecode_drop_count( i_nominal_fps );
		i64_dropped = i64_total_minutes - ( i64_total_minutes / 10 );
		i64_frame_number -= i64_dropped * i_drop;
	}
	return i64_frame_number;
}

/* actual frame number in [ 0, frames_per_day ) to a frame label */
static void y262_timecode_from_frame_number( int32_t i_nominal_fps, int32_t b_drop_frame,
	int64_t i64_frame_number,
	int32_t *pi_hours, int32_t *pi_minutes, int32_t *pi_seconds, int32_t *pi_frames )
{
	int64_t i64_label_frame;

	i64_label_frame = i64_frame_number;
	if( b_drop_frame )
	{
		int64_t i64_frames_per_10_minutes, i64_frames_per_minute, i64_chunks, i64_in_chunk;
		int32_t i_drop;

		i_drop = y262_timecode_drop_count( i_nominal_fps );
		i64_frames_per_10_minutes = y262_timecode_frames_per_10_minutes( i_nominal_fps );
		i64_frames_per_minute = ( int64_t )i_nominal_fps * 60 - i_drop;

		i64_chunks = i64_frame_number / i64_frames_per_10_minutes;
		i64_in_chunk = i64_frame_number % i64_frames_per_10_minutes;

		/* add back the labels that are not present in the actual frame count */
		if( i64_in_chunk > i_drop )
		{
			i64_label_frame += ( int64_t )i_drop * 9 * i64_chunks +
				( int64_t )i_drop * ( ( i64_in_chunk - i_drop ) / i64_frames_per_minute );
		}
		else
		{
			i64_label_frame += ( int64_t )i_drop * 9 * i64_chunks;
		}
	}

	*pi_frames = ( int32_t )( i64_label_frame % i_nominal_fps );
	i64_label_frame /= i_nominal_fps;
	*pi_seconds = ( int32_t )( i64_label_frame % 60 );
	i64_label_frame /= 60;
	*pi_minutes = ( int32_t )( i64_label_frame % 60 );
	*pi_hours = ( int32_t )( ( i64_label_frame / 60 ) % 24 );
}

int32_t y262_timecode_is_valid( int32_t i_nominal_fps, int32_t b_drop_frame,
	int32_t i_hours, int32_t i_minutes, int32_t i_seconds, int32_t i_frames )
{
	i_nominal_fps = y262_timecode_frames_per_second( i_nominal_fps );

	if( i_hours < 0 || i_hours > 23 ||
		i_minutes < 0 || i_minutes > 59 ||
		i_seconds < 0 || i_seconds > 59 ||
		i_frames < 0 || i_frames >= i_nominal_fps )
	{
		return -1;
	}

	if( b_drop_frame )
	{
		int32_t i_drop;

		i_drop = y262_timecode_drop_count( i_nominal_fps );
		if( i_nominal_fps != 30 && i_nominal_fps != 60 )
		{
			return -1;
		}
		/* frame labels 00/01 ( 00..03 at 59.94 ) do not exist at non tenth minutes */
		if( ( i_minutes % 10 ) != 0 && i_frames < i_drop )
		{
			return -1;
		}
	}

	return 0;
}

int32_t y262_timecode_advance( int32_t i_nominal_fps, int32_t b_drop_frame,
	int32_t i_hours, int32_t i_minutes, int32_t i_seconds, int32_t i_frames,
	int64_t i64_num_frames,
	int32_t *pi_hours, int32_t *pi_minutes, int32_t *pi_seconds, int32_t *pi_frames )
{
	int64_t i64_frame_number, i64_frames_per_day;

	i_nominal_fps = y262_timecode_frames_per_second( i_nominal_fps );

	i64_frame_number = y262_timecode_to_frame_number( i_nominal_fps, b_drop_frame,
		i_hours, i_minutes, i_seconds, i_frames );
	if( i64_frame_number < 0 )
	{
		return -1;
	}

	i64_frames_per_day = y262_timecode_frames_per_day( i_nominal_fps, b_drop_frame );
	i64_frame_number += i64_num_frames;
	i64_frame_number %= i64_frames_per_day;
	if( i64_frame_number < 0 )
	{
		i64_frame_number += i64_frames_per_day;
	}

	y262_timecode_from_frame_number( i_nominal_fps, b_drop_frame, i64_frame_number,
		pi_hours, pi_minutes, pi_seconds, pi_frames );

	return 0;
}
