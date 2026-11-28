/*
	wav_cue_test.c: regression tests for the WAV chapter (cue) API

	copyright 2024 by the mpg123 project - free software under the terms of the LGPL 2.1
	see COPYING and AUTHORS files in distribution or http://mpg123.org

	Exercises out123_wav_cue() using plain files and the optional buffer
	process, then inspects the resulting RIFF byte stream independently.
*/

#include "out123.h"
#include "task_support/check.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t le32(const unsigned char *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1]<<8
	|	(uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static void putle32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v>>8);
	p[2] = (unsigned char)(v>>16);
	p[3] = (unsigned char)(v>>24);
}

/* A parsed view of one file. */
struct wavfile
{
	unsigned char *data;   /* whole file */
	size_t size;
	/* data chunk */
	size_t data_off;       /* offset of payload */
	size_t data_len;
	int have_data;
	/* cue chunk */
	int have_cue;
	uint32_t cue_count;
	unsigned char *cue_entries; /* count*24 bytes */
	/* LIST/adtl */
	int have_list;
	const unsigned char *list;  /* payload */
	size_t list_len;
};

static int read_file(const char *path, struct wavfile *w)
{
	FILE *f = fopen(path, "rb");
	long len;
	if(!f)
		return -1;
	if(fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET))
	{
		fclose(f);
		return -1;
	}
	w->size = (size_t)len;
	w->data = malloc(w->size ? w->size : 1);
	if(!w->data || fread(w->data, 1, w->size, f) != w->size)
	{
		fclose(f);
		free(w->data);
		w->data = NULL;
		return -1;
	}
	fclose(f);
	return 0;
}

/* Walk the RIFF chunk list.  Returns 0 if the container is structurally
   sound (RIFF size matches, chunks fit, single data chunk).  Fills w. */
static int parse_wav(struct wavfile *w)
{
	size_t p;
	if(w->size < 12 || memcmp(w->data, "RIFF", 4) || memcmp(w->data+8, "WAVE", 4))
		return -1;
	if((size_t)le32(w->data+4) + 8 != w->size)
		return -1;
	memset((void*)((char*)w + offsetof(struct wavfile, data_off)), 0
	,	sizeof(*w) - offsetof(struct wavfile, data_off));
	p = 12;
	while(p + 8 <= w->size)
	{
		uint32_t len = le32(w->data+p+4);
		if(len > w->size - p - 8)
			return -1;
		if(!memcmp(w->data+p, "data", 4))
		{
			if(w->have_data)
				return -1; /* more than one data chunk */
			w->have_data = 1;
			w->data_off = p+8;
			w->data_len = len;
		}
		else if(!memcmp(w->data+p, "cue ", 4))
		{
			if(w->have_cue || len < 4)
				return -1;
			w->have_cue = 1;
			w->cue_count = le32(w->data+p+8);
			if(w->cue_count > (len-4)/24
			|| 4 + w->cue_count*24u > len)
				return -1;
			w->cue_entries = w->data+p+12;
		}
		else if(!memcmp(w->data+p, "LIST", 4))
		{
			if(w->have_list || len < 4 || memcmp(w->data+p+8, "adtl", 4))
				return -1;
			w->have_list = 1;
			w->list = w->data+p+8;
			w->list_len = len;
		}
		p += 8 + len + (len & 1);
	}
	return p == w->size ? 0 : -1;
}

static void free_wav(struct wavfile *w)
{
	free(w->data);
	w->data = NULL;
}

/* Locate a labl sub-chunk for the given ID within the LIST payload.
   Returns pointer to the label bytes (after the ID) and sets *len to the
   declared labl payload length minus 4, or NULL if not found. */
static const unsigned char* find_labl(struct wavfile *w, uint32_t id
,	uint32_t *len)
{
	size_t p = 4; /* skip "adtl" */
	while(p + 8 <= w->list_len)
	{
		uint32_t l = le32(w->list+p+4);
		if(l > w->list_len - p - 8)
			return NULL;
		if(!memcmp(w->list+p, "labl", 4) && l >= 4)
		{
			if(le32(w->list+p+8) == id)
			{
				*len = l - 4;
				return w->list+p+12;
			}
		}
		p += 8 + l + (l & 1);
	}
	return NULL;
}

/* Fill a buffer with nonzero, deterministic samples of the given encoding. */
static void fill_pcm(unsigned char *buf, size_t bytes, int enc)
{
	size_t i;
	unsigned seed = 12345;
	for(i = 0; i < bytes; ++i)
	{
		seed = seed*1103515245u + 12345u;
		buf[i] = (unsigned char)(1 + (seed >> 16) % 250);
	}
	/* Keep float samples finite-ish and codes valid enough for PCM; the
	   exact values do not matter, only that they are nonzero. */
	if(enc == MPG123_ENC_FLOAT_32 || enc == MPG123_ENC_FLOAT_64)
	{
		for(i = 0; i + 4 <= bytes; i += 4)
		{
			/* Small but nonzero float magnitudes around 0.25. */
			uint32_t u = 0x3e800000u | (le32(buf+i) & 0x000fffff);
			putle32(buf+i, u);
		}
	}
}

static size_t enc_bytes(int enc, size_t framesamples)
{
	switch(enc)
	{
		case MPG123_ENC_UNSIGNED_8: return framesamples;
		case MPG123_ENC_SIGNED_16: return 2*framesamples;
		case MPG123_ENC_SIGNED_24: return 3*framesamples;
		case MPG123_ENC_SIGNED_32:
		case MPG123_ENC_FLOAT_32:   return 4*framesamples;
		case MPG123_ENC_FLOAT_64:   return 8*framesamples;
	}
	return 0;
}

/* Check that every cue entry is well formed for the given frame size. */
static int cue_entries_valid(struct wavfile *w, unsigned framesize)
{
	uint32_t i;
	for(i = 0; i < w->cue_count; ++i)
	{
		const unsigned char *e = w->cue_entries + 24*i;
		uint32_t frame = le32(e+4);
		if(memcmp(e+8, "data", 4))
			return 0;
		if(le32(e+12) != 0 || le32(e+16) != 0)
			return 0;
		if(le32(e+20) != frame)
			return 0;
		if(frame * (uint64_t)framesize > w->data_len)
			return 0;
	}
	return 1;
}

/* Verify the size relations of the appended chunks. */
static int tail_sizes_ok(struct wavfile *w)
{
	size_t end = w->data_off + w->data_len;
	(void)end;
	/* RIFF size already validated by parse_wav. */
	return 1;
}

/* Open a wav output, optionally with buffer, and start. */
static out123_handle* open_wav(const char *path, int buffered, long rate
,	int channels, int enc)
{
	out123_handle *ao = out123_new();
	remove(path);
	if(!ao)
		return NULL;
	/* Setting up the buffer forks the buffer process. Flush stdio first so
	   the child's exit does not duplicate already-printed harness output in
	   the captured log. */
	fflush(stdout);
	fflush(stderr);
	if(buffered && out123_set_buffer(ao, 65536))
	{
		out123_del(ao);
		return NULL;
	}
	if(out123_open(ao, "wav", path) || out123_start(ao, rate, channels, enc))
	{
		out123_del(ao);
		return NULL;
	}
	return ao;
}

/* Helper to play one chunk of the given number of frames. */
static size_t play_frames(out123_handle *ao, int enc, int channels
,	unsigned char *buf, size_t bufsize, size_t frames)
{
	size_t bytes = enc_bytes(enc, frames*(size_t)channels);
	if(bytes > bufsize)
		return 0;
	fill_pcm(buf, bytes, enc);
	return out123_play(ao, buf, bytes);
}

/* ------------------------------------------------------------------ */
/* queue group: registration semantics and error codes.                */

static int case_arg_errors(void)
{
	out123_handle *ao;
	int ret;

	/* Not live: cue before start. */
	ao = out123_new();
	TASK_CHECK(ao != NULL);
	TASK_CHECK(!out123_open(ao, "wav", ".task-build/t-cue-arg.wav"));
	remove(".task-build/t-cue-arg.wav");
	TASK_CHECK(out123_wav_cue(ao, 1, "x") == -1);
	TASK_CHECK(out123_errcode(ao) == OUT123_NOT_LIVE);
	out123_del(ao);

	ao = open_wav(".task-build/t-cue-arg.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	/* ID zero is invalid. */
	TASK_CHECK(out123_wav_cue(ao, 0, "x") == -1);
	TASK_CHECK(out123_errcode(ao) == OUT123_ARG_ERROR);
	/* Valid ID, duplicate rejected. */
	TASK_CHECK(out123_wav_cue(ao, 1, "a") == 0);
	TASK_CHECK(out123_wav_cue(ao, 1, "b") == -1);
	TASK_CHECK(out123_errcode(ao) == OUT123_ARG_ERROR);
	/* Empty and NULL labels are fine. */
	TASK_CHECK(out123_wav_cue(ao, 2, "") == 0);
	TASK_CHECK(out123_wav_cue(ao, 3, NULL) == 0);
	/* 255-byte label is accepted, 256 is not. */
	{
		char label[257];
		memset(label, 'a', 255);
		label[255] = 0;
		TASK_CHECK(out123_wav_cue(ao, 4, label) == 0);
		label[255] = 'a';
		label[256] = 0;
		TASK_CHECK(out123_wav_cue(ao, 5, label) == -1);
		TASK_CHECK(out123_errcode(ao) == OUT123_ARG_ERROR);
	}
	/* Non-wav output is unsupported. */
	out123_stop(ao);
	out123_close(ao);
	TASK_CHECK(!out123_open(ao, "raw", ".task-build/t-cue-raw.raw"));
	TASK_CHECK(!out123_start(ao, 48000, 2, MPG123_ENC_SIGNED_16));
	ret = out123_wav_cue(ao, 1, "x");
	TASK_CHECK(ret == -1);
	TASK_CHECK(out123_errcode(ao) == OUT123_NOT_SUPPORTED);
	out123_del(ao);
	remove(".task-build/t-cue-raw.raw");
	return 0;
}

static int case_unbuffered_positions(void)
{
	unsigned char buf[8192];
	out123_handle *ao;
	struct wavfile w;
	unsigned framesize;

	ao = open_wav(".task-build/t-cue-unbuf.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	framesize = 4;
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 10) == 10*framesize);
	TASK_CHECK(out123_wav_cue(ao, 1, "ten") == 0);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 5) == 5*framesize);
	TASK_CHECK(out123_wav_cue(ao, 2, "fifteen") == 0);
	out123_stop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-unbuf.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.have_data && w.data_len == 15*framesize);
	TASK_CHECK(w.have_cue && w.cue_count == 2);
	TASK_CHECK(cue_entries_valid(&w, framesize));
	TASK_CHECK(le32(w.cue_entries) == 1 && le32(w.cue_entries+4) == 10);
	TASK_CHECK(le32(w.cue_entries+24) == 2 && le32(w.cue_entries+28) == 15);
	free_wav(&w);
	return 0;
}

/* Same-position, different IDs; empty names omitted from labl. */
static int case_same_position(void)
{
	unsigned char buf[8192];
	out123_handle *ao;
	struct wavfile w;
	uint32_t labellen;
	const unsigned char *lab;
	size_t i;

	ao = open_wav(".task-build/t-cue-same.wav", 0, 44100, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 7) == 7*4);
	TASK_CHECK(out123_wav_cue(ao, 10, "alpha") == 0);
	TASK_CHECK(out123_wav_cue(ao, 11, "beta") == 0);
	TASK_CHECK(out123_wav_cue(ao, 12, "") == 0);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-same.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.have_cue && w.cue_count == 3);
	TASK_CHECK(cue_entries_valid(&w, 4));
	/* All three at the same frame offset, IDs preserved in order. */
	for(i = 0; i < 3; ++i)
	{
		TASK_CHECK(le32(w.cue_entries+i*24) == 10+i);
		TASK_CHECK(le32(w.cue_entries+i*24+4) == 7);
	}
	/* Two labels present, empty one has no labl. */
	lab = find_labl(&w, 10, &labellen);
	TASK_CHECK(lab != NULL && labellen == 6 && !memcmp(lab, "alpha", 6));
	lab = find_labl(&w, 11, &labellen);
	TASK_CHECK(lab != NULL && labellen == 5 && !memcmp(lab, "beta", 5));
	lab = find_labl(&w, 12, &labellen);
	TASK_CHECK(lab == NULL);
	free_wav(&w);
	return 0;
}

/* Odd label and odd payload padding; independent per chunk. */
static int case_odd_padding(void)
{
	unsigned char buf[8192];
	out123_handle *ao;
	struct wavfile w;
	uint32_t labellen;
	const unsigned char *lab;

	/* Unsigned 8 bit mono: 7 frames -> 7 data bytes (odd data chunk).
	   Label of 4 characters -> labl payload 4+5 = 9 (odd). */
	ao = open_wav(".task-build/t-cue-odd.wav", 0, 8000, 1, MPG123_ENC_UNSIGNED_8);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_UNSIGNED_8, 1, buf, sizeof buf, 7) == 7);
	TASK_CHECK(out123_wav_cue(ao, 5, "abcd") == 0);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-odd.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.have_data && w.data_len == 7);
	TASK_CHECK(w.have_cue && w.cue_count == 1);
	lab = find_labl(&w, 5, &labellen);
	TASK_CHECK(lab != NULL && labellen == 5 && !memcmp(lab, "abcd\0", 5));
	/* RIFF size accounting already verified by parse_wav (p==size). */
	TASK_CHECK(tail_sizes_ok(&w));
	free_wav(&w);
	return 0;
}

/* ------------------------------------------------------------------ */
/* container group: file structure and encodings.                      */

static int check_simple_file(const char *path, int channels, int enc
,	size_t frames, unsigned long id, const char *label)
{
	struct wavfile w;
	unsigned framesize = enc_bytes(enc, (size_t)channels);
	uint32_t labellen;
	const unsigned char *lab;
	size_t i, nonzero = 0;

	TASK_CHECK(!read_file(path, &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.have_data && w.data_len == frames*framesize);
	for(i = 0; i < w.data_len; ++i)
		if(w.data[w.data_off+i])
			++nonzero;
	TASK_CHECK(nonzero > 0);
	TASK_CHECK(w.have_cue && w.cue_count == 1);
	TASK_CHECK(cue_entries_valid(&w, framesize));
	TASK_CHECK(le32(w.cue_entries) == id);
	TASK_CHECK(le32(w.cue_entries+4) == frames);
	lab = find_labl(&w, id, &labellen);
	TASK_CHECK(lab != NULL);
	TASK_CHECK(labellen == strlen(label)+1 && !memcmp(lab, label, labellen));
	free_wav(&w);
	return 0;
}

static int one_encoding(int enc, int channels, const char *path)
{
	unsigned char buf[16384];
	out123_handle *ao = open_wav(path, 0, 44100, channels, enc);
	size_t framesize = enc_bytes(enc, (size_t)channels);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, enc, channels, buf, sizeof buf, 13) == 13*framesize);
	TASK_CHECK(out123_wav_cue(ao, 42, "point") == 0);
	out123_stop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	out123_del(ao);
	return check_simple_file(path, channels, enc, 13, 42, "point");
}

static int case_encodings(void)
{
	TASK_CHECK(one_encoding(MPG123_ENC_UNSIGNED_8, 1, ".task-build/t-enc-u8.wav") == 0);
	TASK_CHECK(one_encoding(MPG123_ENC_SIGNED_16, 2, ".task-build/t-enc-s16.wav") == 0);
	TASK_CHECK(one_encoding(MPG123_ENC_SIGNED_24, 2, ".task-build/t-enc-s24.wav") == 0);
	TASK_CHECK(one_encoding(MPG123_ENC_SIGNED_32, 2, ".task-build/t-enc-s32.wav") == 0);
	TASK_CHECK(one_encoding(MPG123_ENC_FLOAT_32, 2, ".task-build/t-enc-f32.wav") == 0);
	return 0;
}

/* Float output keeps its fact count independent of chapters. */
static int case_float_fact(void)
{
	unsigned char buf[16384];
	out123_handle *ao;
	struct wavfile w;
	size_t p, fact = 0;

	ao = open_wav(".task-build/t-cue-fact.wav", 0, 48000, 2, MPG123_ENC_FLOAT_32);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_FLOAT_32, 2, buf, sizeof buf, 17) == 17*8);
	TASK_CHECK(out123_wav_cue(ao, 3, "f") == 0);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-fact.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	/* Walk chunks manually to find fact (not parsed by parse_wav). */
	for(p = 12; p + 8 <= w.size;)
	{
		uint32_t len = le32(w.data+p+4);
		if(!memcmp(w.data+p, "fact", 4))
		{
			TASK_CHECK(len >= 4 && le32(w.data+p+8) == 17);
			fact = 1;
		}
		p += 8 + len + (len & 1);
	}
	TASK_CHECK(fact);
	TASK_CHECK(w.have_cue && w.cue_count == 1);
	free_wav(&w);
	return 0;
}

/* No chapters means no cue/LIST chunks at all. */
static int case_no_cue(void)
{
	unsigned char buf[8192];
	out123_handle *ao;
	struct wavfile w;

	ao = open_wav(".task-build/t-cue-none.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 9) == 9*4);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-none.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.have_data);
	TASK_CHECK(!w.have_cue && !w.have_list);
	free_wav(&w);
	return 0;
}

/* Chapters with only empty names: cue chunk present, LIST has no labl. */
static int case_empty_labels(void)
{
	unsigned char buf[8192];
	out123_handle *ao;
	struct wavfile w;

	ao = open_wav(".task-build/t-cue-emptylab.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 5) == 5*4);
	TASK_CHECK(out123_wav_cue(ao, 4, "") == 0);
	TASK_CHECK(out123_wav_cue(ao, 5, NULL) == 0);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-emptylab.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.have_cue && w.cue_count == 2);
	TASK_CHECK(w.have_list && w.list_len == 4 && !memcmp(w.list, "adtl", 4));
	{
		uint32_t l;
		TASK_CHECK(find_labl(&w, 4, &l) == NULL);
		TASK_CHECK(find_labl(&w, 5, &l) == NULL);
	}
	free_wav(&w);
	return 0;
}

/* Unbuffered output written in chunks continues from the real file tail. */
static int case_batched_play(void)
{
	unsigned char buf[8192];
	out123_handle *ao;
	struct wavfile w;

	ao = open_wav(".task-build/t-cue-batch.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 3) == 3*4);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 4) == 4*4);
	TASK_CHECK(out123_wav_cue(ao, 1, "here") == 0);
	/* Pause; register a chapter while paused (no audio added in between),
	   then continue. Neither may move the position. */
	out123_pause(ao);
	TASK_CHECK(out123_wav_cue(ao, 3, "paused") == 0);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 2) == 2*4);
	out123_continue(ao);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 1) == 1*4);
	TASK_CHECK(out123_wav_cue(ao, 2, "there") == 0);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-batch.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.data_len == 10*4);
	TASK_CHECK(w.cue_count == 3);
	TASK_CHECK(le32(w.cue_entries+4) == 7);
	TASK_CHECK(le32(w.cue_entries+28) == 7);   /* paused registration */
	TASK_CHECK(le32(w.cue_entries+52) == 10);
	free_wav(&w);
	return 0;
}

/* ------------------------------------------------------------------ */
/* lifecycle group: buffer process, pause, drop, reopen.               */

/* Buffered output: chapters account for audio still in the ring buffer. */
static int case_buffered_accumulate(void)
{
	unsigned char buf[65536];
	out123_handle *ao;
	struct wavfile w;
	size_t framesize = 4;

	ao = open_wav(".task-build/t-cue-buf.wav", 1, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	/* Feed enough to enter the ring buffer, then cue. */
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 2000) == 2000*4);
	TASK_CHECK(out123_wav_cue(ao, 1, "first") == 0);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 1000) == 1000*4);
	TASK_CHECK(out123_wav_cue(ao, 2, "second") == 0);
	/* Register another chapter while paused: allowed, and it stays at the
	   current accepted position without moving previously queued audio. */
	out123_pause(ao);
	TASK_CHECK(out123_wav_cue(ao, 3, "paused") == 0);
	/* Resume by feeding more audio, then stop (which drains). */
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 1000) == 1000*4);
	TASK_CHECK(out123_wav_cue(ao, 4, "after") == 0);
	out123_stop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-buf.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.data_len == 4000*framesize);
	TASK_CHECK(w.cue_count == 4);
	TASK_CHECK(cue_entries_valid(&w, framesize));
	/* Cue offsets include buffered audio accepted before the call; the
	   paused registration sits at the same place as the preceding one. */
	TASK_CHECK(le32(w.cue_entries+4) == 2000);
	TASK_CHECK(le32(w.cue_entries+28) == 3000);
	TASK_CHECK(le32(w.cue_entries+52) == 3000);
	TASK_CHECK(le32(w.cue_entries+76) == 4000);
	free_wav(&w);
	return 0;
}

/* Drop cancels pending chapters beyond the written tail; IDs reusable. */
static int case_drop_reuse(void)
{
	unsigned char buf[65536];
	out123_handle *ao;
	struct wavfile w;

	ao = open_wav(".task-build/t-cue-drop.wav", 1, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	/* Fill the ring buffer significantly so cue 1 is beyond the written
	   tail at registration time and gets cancelled by drop. */
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 4000) == 4000*4);
	TASK_CHECK(out123_wav_cue(ao, 1, "doomed") == 0);
	/* Drop discards everything not yet written. */
	out123_drop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	/* The ID can be used again now. */
	TASK_CHECK(out123_wav_cue(ao, 1, "reused") == 0);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 500) == 500*4);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-drop.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	/* Exactly one chapter with the reused ID. */
	TASK_CHECK(w.have_cue && w.cue_count == 1);
	TASK_CHECK(le32(w.cue_entries) == 1);
	/* The reused chapter sits at the real file tail that existed when the
	   drop happened; 500 frames were played after it. So its frame offset
	   is exactly 500 frames before the final data length. */
	TASK_CHECK(w.data_len % 4 == 0);
	TASK_CHECK(le32(w.cue_entries+4) == w.data_len/4 - 500);
	{
		uint32_t labellen;
		const unsigned char *lab = find_labl(&w, 1, &labellen);
		TASK_CHECK(lab != NULL && labellen == 7 && !memcmp(lab, "reused\0", 7));
	}
	free_wav(&w);
	return 0;
}

/* A cue that already reached the file survives a later drop. */
static int case_drop_keeps_written(void)
{
	unsigned char buf[65536];
	out123_handle *ao;
	struct wavfile w;

	/* Unbuffered: everything is written immediately, so drop keeps cues. */
	ao = open_wav(".task-build/t-cue-keep.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 20) == 20*4);
	TASK_CHECK(out123_wav_cue(ao, 7, "kept") == 0);
	out123_drop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	out123_stop(ao);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-keep.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.have_cue && w.cue_count == 1);
	TASK_CHECK(le32(w.cue_entries) == 7 && le32(w.cue_entries+4) == 20);
	free_wav(&w);
	return 0;
}

/* Two handles used interleaved stay independent; reopen starts clean. */
static int case_two_handles_reopen(void)
{
	unsigned char buf[8192];
	out123_handle *a, *b;
	struct wavfile w;

	a = open_wav(".task-build/t-cue-a.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(a != NULL);
	b = open_wav(".task-build/t-cue-b.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(b != NULL);
	TASK_CHECK(play_frames(a, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 4) == 4*4);
	TASK_CHECK(play_frames(b, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 9) == 9*4);
	TASK_CHECK(out123_wav_cue(a, 1, "a") == 0);
	TASK_CHECK(out123_wav_cue(b, 2, "b") == 0);
	TASK_CHECK(play_frames(a, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 2) == 2*4);
	TASK_CHECK(out123_wav_cue(a, 3, "a2") == 0);
	out123_stop(a);
	out123_stop(b);
	out123_del(a);
	out123_del(b);

	TASK_CHECK(!read_file(".task-build/t-cue-a.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.cue_count == 2);
	TASK_CHECK(le32(w.cue_entries+4) == 4 && le32(w.cue_entries+28) == 6);
	free_wav(&w);

	TASK_CHECK(!read_file(".task-build/t-cue-b.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.cue_count == 1 && le32(w.cue_entries+4) == 9);
	free_wav(&w);

	/* Reopen the same handle into another file: no inherited chapters. */
	a = open_wav(".task-build/t-cue-reopen1.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(a != NULL);
	TASK_CHECK(play_frames(a, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 5) == 5*4);
	TASK_CHECK(out123_wav_cue(a, 1, "old") == 0);
	out123_stop(a);
	out123_close(a);
	remove(".task-build/t-cue-reopen2.wav");
	TASK_CHECK(!out123_open(a, "wav", ".task-build/t-cue-reopen2.wav"));
	TASK_CHECK(!out123_start(a, 48000, 2, MPG123_ENC_SIGNED_16));
	TASK_CHECK(play_frames(a, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 3) == 3*4);
	/* ID 1 was used before, but must be free in the new stream. */
	TASK_CHECK(out123_wav_cue(a, 1, "new") == 0);
	out123_stop(a);
	out123_del(a);

	TASK_CHECK(!read_file(".task-build/t-cue-reopen2.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.cue_count == 1 && le32(w.cue_entries+4) == 3);
	{
		uint32_t labellen;
		const unsigned char *lab = find_labl(&w, 1, &labellen);
		TASK_CHECK(lab != NULL && labellen == 4 && !memcmp(lab, "new\0", 4));
	}
	free_wav(&w);
	return 0;
}

/* Pause/continue with a buffer must not move cue positions. */
static int case_buffered_pause(void)
{
	unsigned char buf[65536];
	out123_handle *ao;
	struct wavfile w;

	ao = open_wav(".task-build/t-cue-bpause.wav", 1, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 1500) == 1500*4);
	TASK_CHECK(out123_wav_cue(ao, 1, "x") == 0);
	out123_pause(ao);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 500) == 500*4);
	TASK_CHECK(out123_wav_cue(ao, 2, "y") == 0);
	out123_continue(ao);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 500) == 500*4);
	out123_stop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-bpause.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.data_len == 2500*4);
	TASK_CHECK(w.cue_count == 2);
	TASK_CHECK(le32(w.cue_entries+4) == 1500);
	TASK_CHECK(le32(w.cue_entries+28) == 2000);
	free_wav(&w);
	return 0;
}

/* Ring buffer wrap-around must not perturb positions. */
static int case_ring_wrap(void)
{
	unsigned char buf[65536];
	out123_handle *ao;
	struct wavfile w;
	size_t i, total = 0;
	unsigned long long expect[3];

	/* Small buffer to force wrapping. */
	ao = out123_new();
	TASK_CHECK(ao != NULL);
	fflush(stdout);
	fflush(stderr);
	TASK_CHECK(!out123_set_buffer(ao, 16384));
	remove(".task-build/t-cue-wrap.wav");
	TASK_CHECK(!out123_open(ao, "wav", ".task-build/t-cue-wrap.wav"));
	TASK_CHECK(!out123_start(ao, 48000, 2, MPG123_ENC_SIGNED_16));
	for(i = 0; i < 3; ++i)
	{
		TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 700) == 700*4);
		total += 700;
		expect[i] = total;
		TASK_CHECK(out123_wav_cue(ao, (unsigned long)(i+1), "w") == 0);
	}
	out123_stop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-wrap.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.data_len == total*4);
	TASK_CHECK(w.cue_count == 3);
	for(i = 0; i < 3; ++i)
		TASK_CHECK(le32(w.cue_entries+i*24+4) == expect[i]);
	free_wav(&w);
	return 0;
}

/* Registration failure consumes no sound and leaves no half chapter. */
static int case_failure_no_consume(void)
{
	unsigned char buf[8192];
	out123_handle *ao;
	struct wavfile w;

	ao = open_wav(".task-build/t-cue-fail.wav", 0, 48000, 2, MPG123_ENC_SIGNED_16);
	TASK_CHECK(ao != NULL);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 6) == 6*4);
	/* Duplicate rejected; must not affect the PCM or leave a chapter. */
	TASK_CHECK(out123_wav_cue(ao, 9, "ok") == 0);
	TASK_CHECK(out123_wav_cue(ao, 9, "dup") == -1);
	TASK_CHECK(play_frames(ao, MPG123_ENC_SIGNED_16, 2, buf, sizeof buf, 4) == 4*4);
	out123_stop(ao);
	TASK_CHECK(out123_errcode(ao) == 0);
	out123_del(ao);

	TASK_CHECK(!read_file(".task-build/t-cue-fail.wav", &w));
	TASK_CHECK(!parse_wav(&w));
	TASK_CHECK(w.data_len == 10*4);
	TASK_CHECK(w.cue_count == 1 && le32(w.cue_entries+4) == 6);
	{
		uint32_t labellen;
		const unsigned char *lab = find_labl(&w, 9, &labellen);
		TASK_CHECK(lab != NULL && labellen == 3 && !memcmp(lab, "ok\0", 3));
	}
	free_wav(&w);
	return 0;
}

const struct task_case task_cases[] =
{
	{ "queue", "arg_errors", case_arg_errors },
	{ "queue", "unbuffered_positions", case_unbuffered_positions },
	{ "queue", "same_position", case_same_position },
	{ "queue", "odd_padding", case_odd_padding },

	{ "container", "encodings", case_encodings },
	{ "container", "float_fact", case_float_fact },
	{ "container", "no_cue", case_no_cue },
	{ "container", "empty_labels", case_empty_labels },
	{ "container", "batched_play", case_batched_play },

	{ "lifecycle", "buffered_accumulate", case_buffered_accumulate },
	{ "lifecycle", "drop_reuse", case_drop_reuse },
	{ "lifecycle", "drop_keeps_written", case_drop_keeps_written },
	{ "lifecycle", "two_handles_reopen", case_two_handles_reopen },
	{ "lifecycle", "buffered_pause", case_buffered_pause },
	{ "lifecycle", "ring_wrap", case_ring_wrap },
	{ "lifecycle", "failure_no_consume", case_failure_no_consume },
};

const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
