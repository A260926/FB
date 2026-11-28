/*
	wav.c: write wav/au/cdr files (and headerless raw)

	copyright ?-2015 by the mpg123 project - free software under the terms of the LGPL 2.1
	see COPYING and AUTHORS files in distribution or http://mpg123.org
	initially extracted of out123_int.h, formerly audio.h, by Thomas Orgis
*/

#ifndef _MPG123_WAV_H_
#define _MPG123_WAV_H_

/* Could get away without any header, as only pointers declared. */
#include "out123.h"

/* Interfaces from wav.c, variants of file writing, to be combined into
   fake modules by the main library code.  */

int INT123_au_open(out123_handle *);
int INT123_cdr_open(out123_handle *);
int INT123_raw_open(out123_handle *);
int INT123_wav_open(out123_handle *);
int INT123_wav_write(out123_handle *, unsigned char *buf, int len);
int INT123_wav_close(out123_handle *);
int INT123_au_close(out123_handle *);
int INT123_raw_close(out123_handle *);
int INT123_cdr_formats(out123_handle *);
int INT123_au_formats(out123_handle *);
int INT123_raw_formats(out123_handle *);
int INT123_wav_formats(out123_handle *);
void INT123_wav_drain(out123_handle *);

/* Write cue/LIST chunks for the chapters registered in the handle after the
   PCM data and patch the header sizes to cover them.  Intended for the WAV
   close path.  Returns 0 on success (also when there is nothing to write), -1
   on error. */
int INT123_wav_write_cues(out123_handle *ao);

/* PCM bytes actually written to the WAV file, -1 if not a WAV writer. */
long long INT123_wav_written(out123_handle *ao);
/* Nonzero if this is a started WAV writer able to hold cue chunks. */
int INT123_wav_cue_ready(out123_handle *ao);

#endif

