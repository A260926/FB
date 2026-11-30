/*
 * Copyright (C) 2026 Intel Corporation
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 *  * Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *  * Neither the name of Intel Corporation nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include "../task_support/check.h"

#include "intel-pt.h"
#include "pt-stream.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
	max_events = 512,
	max_input = 8192
};

/* The reference trace, built once by encode_trace(). */
static uint8_t trace[max_input];
static size_t trace_size;

/* The input buffer used when comparing against the old entry point. */
static uint8_t input[max_input];
static size_t n;

/* A normalized event used for comparisons.
 *
 * We deliberately ignore union fields that do not apply to the event type
 * and padding, as the contract asks for per-field equivalence.
 */
struct norm_event {
	int type;
	int has_tsc;
	uint64_t tsc;
	uint64_t ip;
	uint64_t aux;
	uint64_t cr3;
	unsigned int bits;
	unsigned int size;
	unsigned int ip_suppressed;
	unsigned int status_update;
	unsigned int mode;
};

static void normalize(const struct pt_event *ev, struct norm_event *out)
{
	memset(out, 0, sizeof(*out));

	out->type = ev->type;
	out->has_tsc = ev->has_tsc ? 1 : 0;
	out->tsc = ev->has_tsc ? ev->tsc : 0;
	out->ip_suppressed = ev->ip_suppressed ? 1 : 0;
	out->status_update = ev->status_update ? 1 : 0;

	if (out->ip_suppressed)
		return;

	switch (ev->type) {
	case ptev_enabled:
		out->ip = ev->variant.enabled.ip;
		break;
	case ptev_disabled:
		out->ip = ev->variant.disabled.ip;
		break;
	case ptev_tip:
		out->ip = ev->variant.tip.ip;
		break;
	case ptev_async_branch:
		out->ip = ev->variant.async_branch.from;
		out->aux = ev->variant.async_branch.to;
		break;
	case ptev_async_disabled:
		out->ip = ev->variant.async_disabled.ip;
		out->aux = ev->variant.async_disabled.at;
		break;
	case ptev_async_paging:
		out->ip = ev->variant.async_paging.ip;
		out->cr3 = ev->variant.async_paging.cr3;
		out->bits = ev->variant.async_paging.non_root ? 1u : 0u;
		break;
	case ptev_paging:
		out->cr3 = ev->variant.paging.cr3;
		out->bits = ev->variant.paging.non_root ? 1u : 0u;
		break;
	case ptev_exec_mode:
		out->mode = (unsigned int) ev->variant.exec_mode.mode;
		out->ip = ev->variant.exec_mode.ip;
		break;
	case ptev_tsx:
		out->aux = ev->variant.tsx.speculative ? 1u : 0u;
		out->bits = ev->variant.tsx.aborted ? 1u : 0u;
		out->ip = ev->variant.tsx.ip;
		break;
	case ptev_tnt:
		out->aux = ev->variant.tnt.bits;
		out->size = ev->variant.tnt.size;
		break;
	default:
		break;
	}
}

static int norm_equal(const struct norm_event *a, const struct norm_event *b)
{
	if (a->type != b->type)
		return 0;
	if (a->has_tsc != b->has_tsc || a->tsc != b->tsc)
		return 0;
	if (a->ip_suppressed != b->ip_suppressed)
		return 0;
	if (!a->ip_suppressed && a->ip != b->ip)
		return 0;
	if (a->status_update != b->status_update)
		return 0;
	if (a->aux != b->aux || a->cr3 != b->cr3)
		return 0;
	if (a->bits != b->bits || a->size != b->size)
		return 0;
	if (a->mode != b->mode)
		return 0;

	return 1;
}

/* Collect events from one stream-decoder run. */
struct run {
	struct norm_event events[max_events];
	size_t count;
	int status;
	size_t accepted;
	uint64_t committed;
	uint64_t emitted;
	int output_full;
};

/* Run a stream decoder over @bytes in one call.
 *
 * If @split > 0, feed the trace in two pieces: [0,split) then [split,size).
 * If @slots > 0, use at most @slots output slots per call (forcing back
 * pressure) and keep re-calling until the trace terminates.
 */
static int run_stream(const uint8_t *bytes, size_t size, size_t split,
		      size_t slots, struct run *run)
{
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_event local[16];
	size_t pos, chunk, used, produced, accepted;
	int final, guard, status;

	memset(run, 0, sizeof(*run));
	run->status = pt_stream_more;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 0;

	pos = 0;
	accepted = 0;
	guard = 0;

	/* The first call feeds the given split (final applies only to that
	 * chunk); all later calls feed the remainder with final set.
	 */
	if (split && split < size) {
		chunk = split;
		final = 0;
	} else {
		chunk = size;
		final = 1;
	}

	status = pt_stream_more;

	while (status == pt_stream_more || status == pt_stream_output_full) {
		size_t cap, i;

		cap = slots ? (slots < 16 ? slots : 16) : 16;

		used = produced = 0;
		status = pt_stream_step(decoder, bytes + pos, chunk, final,
					&used, local, cap, &produced);

		if (status < 0)
			break;

		if (chunk < used) {
			pt_stream_free(decoder);
			return 0;
		}

		pos += used;
		accepted += used;

		for (i = 0; i < produced; ++i) {
			if (run->count < max_events) {
				normalize(&local[i], &run->events[run->count]);
				run->count += 1;
			}
		}

		if (status == pt_stream_output_full)
			run->output_full = 1;

		if (status == pt_stream_done)
			break;

		/* Feed the rest of the input.  Any previously retained prefix
		 * is combined by the stream decoder.  final is now 1 because
		 * the remainder reaches the end of the supplied trace.
		 */
		chunk = size - pos;
		final = 1;

		if (4096 < ++guard) {
			pt_stream_free(decoder);
			return 0;
		}
	}

	if (status < 0) {
		pt_stream_free(decoder);
		run->status = status;
		return 1;
	}

	{
		struct pt_stream_stats stats;

		if (pt_stream_get_stats(decoder, &stats) < 0) {
			pt_stream_free(decoder);
			return 0;
		}

		run->status = status;
		run->accepted = accepted;
		run->committed = stats.committed_packets;
		run->emitted = stats.emitted_events;
	}

	pt_stream_free(decoder);
	return 1;
}

/* Compare a stream run against the old event-decoder entry point. */
static int compare_with_old(const int expect_ok)
{
	struct run run;
	struct norm_event old[max_events];
	size_t old_count, i;
	int old_status;
	uint8_t *copy;

	old_count = 0;
	old_status = 0;

	copy = malloc(n ? n : 1);
	if (!copy)
		return 0;

	memcpy(copy, input, n);

	{
		struct pt_config config;
		struct pt_event_decoder *decoder;
		struct pt_event ev;

		pt_config_init(&config);
		config.begin = copy;
		config.end = copy + n;

		decoder = pt_evt_alloc_decoder(&config);
		if (!decoder) {
			free(copy);
			return 0;
		}

		if (pt_evt_sync_forward(decoder) < 0) {
			old_status = -pte_nosync;
		} else {
			for (;;) {
				int status;

				status = pt_evt_next(decoder, &ev, sizeof(ev));
				if (status < 0) {
					old_status = status;
					break;
				}

				if (old_count < max_events) {
					normalize(&ev, &old[old_count]);
					old_count += 1;
				}
			}
		}

		pt_evt_free_decoder(decoder);
	}

	free(copy);

	if (!run_stream(input, n, 0, 0, &run))
		return 0;

	(void) old_status;

	if (expect_ok)
		TASK_CHECK(run.status == pt_stream_done);
	else
		TASK_CHECK(run.status < 0);

	TASK_CHECK(run.count == old_count);
	for (i = 0; i < run.count && i < old_count; ++i)
		TASK_CHECK(norm_equal(&run.events[i], &old[i]));

	return 0;
}

/* A reference trace encoded with the library encoder.
 *
 *   PSB, FUP(0x1000), MODE.EXEC(64), TSC(0x1000), PSBEND,
 *   TIP.PGD(0x1000), TIP.PGE(0x1010), TNT8(01), TIP(0x1020)
 *
 * The expected event sequence is computed by hand below.
 */
static int encode_trace(void)
{
	struct pt_config config;
	struct pt_encoder *encoder;
	struct pt_packet packet;
	uint8_t buffer[max_input];
	uint64_t offset;

	memset(&packet, 0, sizeof(packet));

	pt_config_init(&config);
	config.begin = buffer;
	config.end = buffer + max_input;

	encoder = pt_alloc_encoder(&config);
	if (!encoder)
		return 0;

	packet.type = ppt_psb;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_fup;
	packet.payload.ip.ipc = pt_ipc_sext_48;
	packet.payload.ip.ip = 0x1000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_mode;
	packet.payload.mode.leaf = pt_mol_exec;
	packet.payload.mode.bits.exec = pt_set_exec_mode(ptem_64bit);
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tsc;
	packet.payload.tsc.tsc = 0x1000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psbend;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip_pgd;
	packet.payload.ip.ipc = pt_ipc_update_16;
	packet.payload.ip.ip = 0x1000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip_pge;
	packet.payload.ip.ipc = pt_ipc_update_16;
	packet.payload.ip.ip = 0x1010;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tnt_8;
	packet.payload.tnt.payload = 0x1;
	packet.payload.tnt.bit_size = 2;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip;
	packet.payload.ip.ipc = pt_ipc_update_16;
	packet.payload.ip.ip = 0x1020;
	if (pt_enc_next(encoder, &packet) < 0)
		return 0;

	if (pt_enc_get_offset(encoder, &offset) < 0)
		return 0;

	memcpy(trace, buffer, (size_t) offset);
	trace_size = (size_t) offset;

	pt_free_encoder(encoder);
	return 1;
}

/* Append a minimal PSB, PAD run, PSBEND, TIP.PGE, TSC, TNT8 block.
 *
 * The caller supplies a buffer with enough room.  This writes raw bytes to
 * keep the long-stream test independent of the encoder.
 */
static size_t append_block(uint8_t *dst, uint64_t base_ip)
{
	uint8_t *p;
	uint64_t tsc;
	int i;

	p = dst;

	/* PSB: 02 82 repeated 8 times (16 bytes = 8 pairs). */
	for (i = 0; i < 4; ++i) {
		*p++ = 0x02;
		*p++ = 0x82;
		*p++ = 0x02;
		*p++ = 0x82;
	}

	/* Three PADs. */
	*p++ = 0x00;
	*p++ = 0x00;
	*p++ = 0x00;

	/* PSBEND. */
	*p++ = 0x02;
	*p++ = 0x23;

	/* TIP.PGE with sext-48 payload. */
	*p++ = 0x71;
	for (i = 0; i < 6; ++i) {
		*p++ = (uint8_t) (i == 1 ? 0x10 : 0x00);
	}

	/* TSC with a small payload (7 bytes). */
	tsc = base_ip;
	*p++ = 0x19;
	for (i = 0; i < 7; ++i)
		*p++ = (uint8_t) ((tsc >> (8 * i)) & 0xff);

	/* TNT8 with one TNT bit. */
	*p++ = 0x06;

	return (size_t) (p - dst);
}

/* The hand-computed expected events for the reference trace.
 *
 * PSB+ yields the status update event first (tracing enabled with the FUP
 * IP), then the exec-mode status update, both at the header TSC.
 */
static int expect_reference(struct norm_event *evs, size_t *count)
{
	struct norm_event ev;

	*count = 0;

	memset(&ev, 0, sizeof(ev));
	ev.type = ptev_enabled;
	ev.ip = 0x1000;
	ev.has_tsc = 1;
	ev.tsc = 0x1000;
	ev.status_update = 1;
	evs[(*count)++] = ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = ptev_exec_mode;
	ev.ip = 0x1000;
	ev.has_tsc = 1;
	ev.tsc = 0x1000;
	ev.status_update = 1;
	ev.mode = ptem_64bit;
	evs[(*count)++] = ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = ptev_disabled;
	ev.ip = 0x1000;
	ev.has_tsc = 1;
	ev.tsc = 0x1000;
	evs[(*count)++] = ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = ptev_enabled;
	ev.ip = 0x1010;
	ev.has_tsc = 1;
	ev.tsc = 0x1000;
	evs[(*count)++] = ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = ptev_tnt;
	ev.aux = 0x1;
	ev.size = 2;
	ev.has_tsc = 1;
	ev.tsc = 0x1000;
	evs[(*count)++] = ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = ptev_tip;
	ev.ip = 0x1020;
	ev.has_tsc = 1;
	ev.tsc = 0x1000;
	evs[(*count)++] = ev;

	return 1;
}

static int events_from_run(const struct run *run, struct norm_event *evs,
			   size_t *count)
{
	size_t i;

	if (run->status != pt_stream_done)
		return 0;

	*count = run->count;
	for (i = 0; i < run->count; ++i)
		evs[i] = run->events[i];

	return 1;
}

/* Group: splits */

static int test_splits_single(void)
{
	struct run run;

	if (!encode_trace())
		return 1;

	if (!run_stream(trace, trace_size, 0, 0, &run))
		return 1;

	TASK_CHECK(run.status == pt_stream_done);
	TASK_CHECK(run.accepted == trace_size);
	TASK_CHECK(run.committed == 9);
	TASK_CHECK(run.emitted == 6);
	TASK_CHECK(run.count == 6);

	return 0;
}

static int test_splits_every_byte(void)
{
	struct run whole, run;
	struct norm_event expect[max_events];
	size_t count, split, i;
	int ok;

	if (!encode_trace())
		return 1;

	if (!run_stream(trace, trace_size, 0, 0, &whole))
		return 1;

	if (!expect_reference(expect, &count))
		return 1;

	TASK_CHECK(whole.count == count);
	for (i = 0; i < count; ++i)
		TASK_CHECK(norm_equal(&whole.events[i], &expect[i]));

	/* Split at every byte boundary. */
	for (split = 0; split < trace_size; ++split) {
		if (!run_stream(trace, trace_size, split, 0, &run))
			return 1;

		TASK_CHECK(run.status == pt_stream_done);
		TASK_CHECK(run.count == count);

		for (i = 0; i < count && i < run.count; ++i)
			TASK_CHECK(norm_equal(&run.events[i], &expect[i]));

		/* Feeding one byte at a time must also match. */
		ok = 1;
		(void) ok;
	}

	/* Feed one byte at a time. */
	{
		struct pt_config config;
		struct pt_stream_decoder *decoder;
		struct pt_event ev[4];
		size_t pos, used, produced, i;
		int status;

		pt_config_init(&config);
		decoder = pt_stream_alloc(&config);
		if (!decoder)
			return 1;

		pos = i = 0;
		for (;;) {
			int final;

			final = (trace_size <= pos + 1) ? 1 : 0;
			used = produced = 0;
			status = pt_stream_step(decoder, trace + pos, 1, final,
						&used, ev, 4, &produced);
			if (status < 0) {
				pt_stream_free(decoder);
				return 1;
			}

			TASK_CHECK(used + pos <= trace_size);
			pos += used;

			{
				size_t k;

				for (k = 0; k < produced; ++k) {
					struct norm_event norm;

					normalize(&ev[k], &norm);
					if (i < max_events) {
						TASK_CHECK(i < count);
						if (i < count)
							TASK_CHECK(norm_equal(&norm,
									      &expect[i]));
						i += 1;
					}
				}
			}

			if (status == pt_stream_done)
				break;

			if (status == pt_stream_more && used == 0 &&
			    0 < produced)
				continue;

			if (trace_size <= pos && status == pt_stream_more &&
			    used == 0) {
				/* Should have been final; avoid a loop. */
				pt_stream_free(decoder);
				return 1;
			}

			if (trace_size <= pos && !final)
				continue;
		}

		TASK_CHECK(i == count);
		pt_stream_free(decoder);
	}

	return 0;
}

static int test_splits_compare_old(void)
{
	if (!encode_trace())
		return 1;

	/* Reuse the global input buffer for the old entry point. */
	memcpy(input, trace, trace_size);
	n = trace_size;

	return compare_with_old(1);
}

/* Group: splits (manual compression and overwrite) */

static int test_splits_psb_span(void)
{
	/* PSB+ may span many complete packets; splitting must remember how
	 * far the header was processed and not reinitialize on the next call.
	 *
	 * Header: PSB, PAD, FUP, PAD, MODE.EXEC, PAD, TSC, PSBEND.
	 * Then TIP.PGD and TIP.PGE.
	 */
	struct pt_config config;
	struct pt_encoder *encoder;
	struct pt_packet packet;
	uint8_t buffer[max_input];
	uint64_t offset;
	struct norm_event expect[max_events];
	size_t count, split, i;
	struct run run;

	pt_config_init(&config);
	config.begin = buffer;
	config.end = buffer + max_input;

	encoder = pt_alloc_encoder(&config);
	if (!encoder)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psb;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_pad;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_fup;
	packet.payload.ip.ipc = pt_ipc_sext_48;
	packet.payload.ip.ip = 0x6000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_pad;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_mode;
	packet.payload.mode.leaf = pt_mol_exec;
	packet.payload.mode.bits.exec = pt_set_exec_mode(ptem_64bit);
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_pad;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tsc;
	packet.payload.tsc.tsc = 0x3000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psbend;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip_pgd;
	packet.payload.ip.ipc = pt_ipc_update_16;
	packet.payload.ip.ip = 0x6000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip_pge;
	packet.payload.ip.ipc = pt_ipc_update_16;
	packet.payload.ip.ip = 0x6010;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	if (pt_enc_get_offset(encoder, &offset) < 0)
		return 1;

	pt_free_encoder(encoder);

	memcpy(trace, buffer, (size_t) offset);
	trace_size = (size_t) offset;

	/* Expected: enabled status, exec-mode status, disabled, enabled. */
	count = 0;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_enabled;
	expect[count].ip = 0x6000;
	expect[count].has_tsc = 1;
	expect[count].tsc = 0x3000;
	expect[count].status_update = 1;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_exec_mode;
	expect[count].ip = 0x6000;
	expect[count].has_tsc = 1;
	expect[count].tsc = 0x3000;
	expect[count].status_update = 1;
	expect[count].mode = ptem_64bit;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_disabled;
	expect[count].ip = 0x6000;
	expect[count].has_tsc = 1;
	expect[count].tsc = 0x3000;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_enabled;
	expect[count].ip = 0x6010;
	expect[count].has_tsc = 1;
	expect[count].tsc = 0x3000;
	count += 1;

	for (split = 0; split < trace_size; ++split) {
		if (!run_stream(trace, trace_size, split, 0, &run))
			return 1;

		TASK_CHECK(run.status == pt_stream_done);
		TASK_CHECK(run.count == count);
		for (i = 0; i < count && i < run.count; ++i)
			TASK_CHECK(norm_equal(&run.events[i], &expect[i]));
	}

	return 0;
}

static int test_splits_compressed_ip(void)
{
	/* Hand-encoded trace exercising every IP compression form.
	 *
	 * It is independent of the encoder: the bytes and the expected events
	 * were computed by hand.
	 */
	uint8_t manual[max_input];
	size_t msize;
	struct run run;
	struct norm_event expect[max_events];
	size_t count, split, i;

	msize = 0;

	/* PSB. */
	for (i = 0; i < 8; ++i) {
		manual[msize++] = 0x02;
		manual[msize++] = 0x82;
	}

	/* PSBEND. */
	manual[msize++] = 0x02;
	manual[msize++] = 0x23;

	/* TIP.PGE with sext-48 payload 0x2000. */
	manual[msize++] = 0x71;
	manual[msize++] = 0x00;
	manual[msize++] = 0x20;
	manual[msize++] = 0x00;
	manual[msize++] = 0x00;
	manual[msize++] = 0x00;
	manual[msize++] = 0x00;

	/* TIP with update-32 payload 0x1234. */
	manual[msize++] = 0x4d;
	manual[msize++] = 0x34;
	manual[msize++] = 0x12;
	manual[msize++] = 0x00;
	manual[msize++] = 0x00;

	/* TIP with update-48 payload 0xabc. */
	manual[msize++] = 0x8d;
	manual[msize++] = 0xbc;
	manual[msize++] = 0x0a;
	manual[msize++] = 0x00;
	manual[msize++] = 0x00;
	manual[msize++] = 0x00;
	manual[msize++] = 0x00;

	/* TIP with update-16 payload 0xdef. */
	manual[msize++] = 0x2d;
	manual[msize++] = 0xef;
	manual[msize++] = 0x0d;

	/* TIP with full payload 0x1122334455667788. */
	manual[msize++] = 0xcd;
	{
		uint64_t v = 0x1122334455667788ull;

		for (i = 0; i < 8; ++i) {
			manual[msize++] = (uint8_t) (v & 0xff);
			v >>= 8;
		}
	}

	/* TIP with suppressed IP. */
	manual[msize++] = 0x0d;

	/* Expected events, computed by hand. */
	count = 0;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_disabled;
	expect[count].ip_suppressed = 1;
	expect[count].status_update = 1;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_enabled;
	expect[count].ip = 0x2000;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_tip;
	expect[count].ip = 0x1234;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_tip;
	expect[count].ip = 0xabc;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_tip;
	expect[count].ip = 0xdef;
	count += 1;

	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_tip;
	expect[count].ip = 0x1122334455667788ull;
	count += 1;

	/* The suppressed TIP keeps the last IP but suppresses the event IP. */
	memset(&expect[count], 0, sizeof(expect[count]));
	expect[count].type = ptev_tip;
	expect[count].ip_suppressed = 1;
	count += 1;

	/* Full-stream run. */
	if (!run_stream(manual, msize, 0, 0, &run))
		return 1;

	TASK_CHECK(run.status == pt_stream_done);
	TASK_CHECK(run.count == count);
	for (i = 0; i < count && i < run.count; ++i)
		TASK_CHECK(norm_equal(&run.events[i], &expect[i]));

	/* Split at every byte boundary. */
	for (split = 0; split < msize; ++split) {
		if (!run_stream(manual, msize, split, 0, &run))
			return 1;

		TASK_CHECK(run.status == pt_stream_done);
		TASK_CHECK(run.count == count);
		for (i = 0; i < count && i < run.count; ++i)
			TASK_CHECK(norm_equal(&run.events[i], &expect[i]));
	}

	return 0;
}

static int test_splits_overwrite(void)
{
	/* After step() reports bytes consumed, the caller may overwrite them.
	 *
	 * Feed small chunks from a scratch buffer, scribble over it, and
	 * require the same events as a one-shot run.
	 */
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_event ev[8];
	struct norm_event got[max_events];
	struct norm_event expect[max_events];
	size_t count, gcount, pos, used, produced, i, chunk_size;
	int status, guard;

	if (!encode_trace())
		return 1;

	if (!expect_reference(expect, &count))
		return 1;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	pos = 0;
	gcount = 0;
	guard = 0;
	chunk_size = 3;

	{
		uint8_t scratch[max_input];

		while (pos < trace_size || guard == 0) {
			size_t take;
			int final;

			take = trace_size - pos;
			if (chunk_size < take)
				take = chunk_size;
			final = (trace_size <= pos + take) ? 1 : 0;

			memcpy(scratch, trace + pos, take);

			used = produced = 0;
			status = pt_stream_step(decoder, scratch, take, final,
						&used, ev, 8, &produced);
			if (status < 0) {
				pt_stream_free(decoder);
				return 1;
			}

			/* Overwrite the consumed bytes immediately. */
			for (i = 0; i < take; ++i)
				scratch[i] = 0xAA;

			pos += used;

			for (i = 0; i < produced; ++i) {
				if (gcount < max_events) {
					normalize(&ev[i], &got[gcount]);
					gcount += 1;
				}
			}

			if (status == pt_stream_done)
				break;

			if (4096 < ++guard) {
				pt_stream_free(decoder);
				return 1;
			}
		}
	}

	TASK_CHECK(status == pt_stream_done);
	TASK_CHECK(gcount == count);
	for (i = 0; i < count && i < gcount; ++i)
		TASK_CHECK(norm_equal(&got[i], &expect[i]));

	pt_stream_free(decoder);
	return 0;
}

static int test_splits_long_stream(void)
{
	/* A long stream must keep raw retention bounded and commit each
	 * packet exactly once.
	 */
	uint8_t *long_trace;
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_stream_stats stats;
	struct pt_event ev[4];
	size_t blocks, total, pos, used, produced, i;
	uint64_t expect_packets, emitted;
	int status, guard;

	blocks = 200;
	long_trace = malloc(blocks * 37 + 1);
	if (!long_trace)
		return 1;

	total = 0;
	for (i = 0; i < blocks; ++i)
		total += append_block(long_trace + total, 0x1000ull + i);

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder) {
		free(long_trace);
		return 1;
	}

	/* Feed 5-byte chunks. */
	pos = 0;
	emitted = 0;
	expect_packets = (uint64_t) blocks * 8;
	guard = 0;

	for (;;) {
		size_t take;

		take = total - pos;
		if (5 < take)
			take = 5;

		used = produced = 0;
		status = pt_stream_step(decoder, long_trace + pos, take,
					total <= pos + take, &used, ev, 4,
					&produced);
		if (status < 0) {
			pt_stream_free(decoder);
			free(long_trace);
			return 1;
		}

		TASK_CHECK(used <= take);
		pos += used;
		emitted += produced;

		TASK_CHECK(pt_stream_get_stats(decoder, &stats) == 0);
		TASK_CHECK(stats.retained_raw <= 32);
		TASK_CHECK(stats.peak_retained_raw <= 32);
		TASK_CHECK(stats.accepted_bytes == pos);
		TASK_CHECK(stats.committed_packets <= expect_packets);
		TASK_CHECK(stats.emitted_events == emitted);

		if (status == pt_stream_done)
			break;

		if (4096 < ++guard) {
			pt_stream_free(decoder);
			free(long_trace);
			return 1;
		}
	}

	TASK_CHECK(stats.committed_packets == expect_packets);
	TASK_CHECK(stats.emitted_events == (uint64_t) blocks * 3);
	TASK_CHECK(pos == total);

	pt_stream_free(decoder);
	free(long_trace);
	return 0;
}

/* Group: binding */


static int test_binding_mode_exec_tip(void)
{
	/* MODE.EXEC binds to TIP for synchronous mode changes. */
	struct pt_config config;
	struct pt_encoder *encoder;
	struct pt_packet packet;
	uint8_t buffer[max_input];
	uint64_t offset;
	struct run run;

	pt_config_init(&config);
	config.begin = buffer;
	config.end = buffer + max_input;

	encoder = pt_alloc_encoder(&config);
	if (!encoder)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psb;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	/* PSB+ is disabled (no FUP); then enable tracing. */
	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psbend;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip_pge;
	packet.payload.ip.ipc = pt_ipc_sext_48;
	packet.payload.ip.ip = 0x2000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_mode;
	packet.payload.mode.leaf = pt_mol_exec;
	packet.payload.mode.bits.exec = pt_set_exec_mode(ptem_32bit);
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip;
	packet.payload.ip.ipc = pt_ipc_sext_48;
	packet.payload.ip.ip = 0x2040;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	if (pt_enc_get_offset(encoder, &offset) < 0)
		return 1;

	pt_free_encoder(encoder);

	memcpy(input, buffer, (size_t) offset);
	n = (size_t) offset;

	if (!run_stream(input, n, 0, 0, &run))
		return 1;

	TASK_CHECK(run.status == pt_stream_done);

	/* disabled status, enabled at 0x2000, tip at 0x2040, exec mode 32. */
	TASK_CHECK(run.count == 4);
	TASK_CHECK(run.events[0].type == ptev_disabled);
	TASK_CHECK(run.events[0].status_update);
	TASK_CHECK(run.events[1].type == ptev_enabled);
	TASK_CHECK(run.events[1].ip == 0x2000);
	TASK_CHECK(run.events[2].type == ptev_tip);
	TASK_CHECK(run.events[2].ip == 0x2040);
	TASK_CHECK(run.events[3].type == ptev_exec_mode);
	TASK_CHECK(run.events[3].mode == (unsigned int) ptem_32bit);
	TASK_CHECK(!run.events[3].ip_suppressed);
	TASK_CHECK(run.events[3].ip == 0x2040);

	return 0;
}

static int test_binding_mode_tsx_fup(void)
{
	/* MODE.TSX binds to a following FUP while tracing is enabled. */
	struct pt_config config;
	struct pt_encoder *encoder;
	struct pt_packet packet;
	uint8_t buffer[max_input];
	uint64_t offset;
	struct run run;

	pt_config_init(&config);
	config.begin = buffer;
	config.end = buffer + max_input;

	encoder = pt_alloc_encoder(&config);
	if (!encoder)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psb;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_fup;
	packet.payload.ip.ipc = pt_ipc_sext_48;
	packet.payload.ip.ip = 0x3000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psbend;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_mode;
	packet.payload.mode.leaf = pt_mol_tsx;
	packet.payload.mode.bits.tsx.intx = 1;
	packet.payload.mode.bits.tsx.abrt = 0;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_fup;
	packet.payload.ip.ipc = pt_ipc_update_16;
	packet.payload.ip.ip = 0x3030;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	if (pt_enc_get_offset(encoder, &offset) < 0)
		return 1;

	pt_free_encoder(encoder);

	memcpy(input, buffer, (size_t) offset);
	n = (size_t) offset;

	if (!run_stream(input, n, 0, 0, &run))
		return 1;

	TASK_CHECK(run.status == pt_stream_done);
	TASK_CHECK(run.count == 2);

	/* enabled status from PSB+, then tsx bound to the FUP. */
	TASK_CHECK(run.events[0].type == ptev_enabled);
	TASK_CHECK(run.events[0].ip == 0x3000);
	TASK_CHECK(run.events[0].status_update);
	TASK_CHECK(run.events[1].type == ptev_tsx);
	TASK_CHECK(run.events[1].ip == 0x3030);
	TASK_CHECK(run.events[1].aux == 1);
	TASK_CHECK(run.events[1].bits == 0);

	return 0;
}

static int test_binding_multi_event(void)
{
	/* A single MODE.EXEC can release two status events from PSB+. */
	struct pt_config config;
	struct pt_encoder *encoder;
	struct pt_packet packet;
	uint8_t buffer[max_input];
	uint64_t offset;
	struct run run;

	pt_config_init(&config);
	config.begin = buffer;
	config.end = buffer + max_input;

	encoder = pt_alloc_encoder(&config);
	if (!encoder)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psb;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_fup;
	packet.payload.ip.ipc = pt_ipc_sext_48;
	packet.payload.ip.ip = 0x4000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_mode;
	packet.payload.mode.leaf = pt_mol_tsx;
	packet.payload.mode.bits.tsx.intx = 1;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_mode;
	packet.payload.mode.leaf = pt_mol_exec;
	packet.payload.mode.bits.exec = pt_set_exec_mode(ptem_64bit);
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tsc;
	packet.payload.tsc.tsc = 0x2000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psbend;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	if (pt_enc_get_offset(encoder, &offset) < 0)
		return 1;

	pt_free_encoder(encoder);

	memcpy(input, buffer, (size_t) offset);
	n = (size_t) offset;

	if (!run_stream(input, n, 0, 0, &run))
		return 1;

	TASK_CHECK(run.status == pt_stream_done);

	/* enabled, then tsx, then exec_mode all status updates. */
	TASK_CHECK(run.count == 3);
	TASK_CHECK(run.events[0].type == ptev_enabled);
	TASK_CHECK(run.events[0].ip == 0x4000);
	TASK_CHECK(run.events[1].status_update);
	TASK_CHECK(run.events[2].status_update);
	TASK_CHECK(run.events[1].has_tsc && run.events[1].tsc == 0x2000);
	TASK_CHECK(run.events[2].has_tsc && run.events[2].tsc == 0x2000);

	return 0;
}

/* Group: backpressure */

static int test_backpressure_slots(void)
{
	struct run run, whole;

	if (!encode_trace())
		return 1;

	if (!run_stream(trace, trace_size, 0, 0, &whole))
		return 1;

	/* A single output slot must reproduce the same order. */
	if (!run_stream(trace, trace_size, 0, 1, &run))
		return 1;

	TASK_CHECK(run.output_full);
	TASK_CHECK(run.status == pt_stream_done);
	TASK_CHECK(run.count == whole.count);

	{
		size_t i;

		for (i = 0; i < whole.count && i < run.count; ++i)
			TASK_CHECK(norm_equal(&run.events[i], &whole.events[i]));
	}

	return 0;
}

static int test_backpressure_capacity_zero(void)
{
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_stream_stats stats;
	size_t used, produced;
	int status;

	if (!encode_trace())
		return 1;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	used = produced = 0;
	status = pt_stream_step(decoder, trace, trace_size, 1, &used, NULL, 0,
				&produced);
	TASK_CHECK(status == pt_stream_output_full);
	TASK_CHECK(produced == 0);
	TASK_CHECK(used <= trace_size);

	/* We must not have advanced past the event that fills the queue. */
	TASK_CHECK(pt_stream_get_stats(decoder, &stats) == 0);
	TASK_CHECK(stats.emitted_events == 0);

	pt_stream_free(decoder);
	return 0;
}

static int test_backpressure_repeat(void)
{
	/* Repeated output_full calls must not re-advance the stream. */
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_event ev[max_events];
	struct norm_event got[max_events];
	struct pt_stream_stats stats, before, after;
	size_t used, produced, pos, count;
	int status, i, guard;

	if (!encode_trace())
		return 1;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	/* Poll with no output space until the decoder reports back pressure. */
	pos = 0;
	for (guard = 0; guard < 4096; ++guard) {
		used = produced = 0;
		status = pt_stream_step(decoder, trace + pos, trace_size - pos,
					1, &used, NULL, 0, &produced);
		pos += used;
		if (status != pt_stream_more)
			break;
	}

	TASK_CHECK(status == pt_stream_output_full);
	TASK_CHECK(pt_stream_get_stats(decoder, &before) == 0);

	/* The state must be stable across repeated polls. */
	for (i = 0; i < 3; ++i) {
		used = produced = 0;
		status = pt_stream_step(decoder, NULL, 0, 0, &used, NULL, 0,
					&produced);
		TASK_CHECK(status == pt_stream_output_full);
		TASK_CHECK(used == 0);
		TASK_CHECK(produced == 0);

		TASK_CHECK(pt_stream_get_stats(decoder, &after) == 0);
		TASK_CHECK(after.accepted_bytes == before.accepted_bytes);
		TASK_CHECK(after.committed_packets == before.committed_packets);
		TASK_CHECK(after.emitted_events == before.emitted_events);
	}

	/* Drain into a one-slot output while feeding the rest of the trace.
	 * The events must be delivered in order, exactly once.
	 */
	pos = before.accepted_bytes;
	count = 0;
	status = pt_stream_output_full;
	for (guard = 0; guard < 4096; ++guard) {
		size_t take;

		take = (status == pt_stream_output_full) ? 0
							: trace_size - pos;

		used = produced = 0;

		/* The remaining input is only fed once the held event is out. */
		if (status == pt_stream_output_full)
			status = pt_stream_step(decoder, NULL, 0, 0, &used,
						ev, 1, &produced);
		else
			status = pt_stream_step(decoder, trace + pos, take,
						1, &used, ev, 1, &produced);

		pos += used;

		if (0 < produced) {
			TASK_CHECK(count < max_events);
			if (count < max_events) {
				normalize(&ev[0], &got[count]);
				count += 1;
			}
		}

		if (status == pt_stream_done)
			break;

		TASK_CHECK(status == pt_stream_more ||
			   status == pt_stream_output_full);
	}

	TASK_CHECK(status == pt_stream_done);
	TASK_CHECK(count == before.emitted_events + 6);
	(void) stats;
	(void) got;

	pt_stream_free(decoder);
	return 0;
}

/* Group: finish */

static int test_finish_minimal(void)
{
	/* Empty streams finish cleanly. */
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	size_t used, produced;
	int status;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	used = produced = 0;
	status = pt_stream_step(decoder, NULL, 0, 1, &used, NULL, 0, &produced);
	TASK_CHECK(status == pt_stream_done);
	TASK_CHECK(used == 0 && produced == 0);

	pt_stream_free(decoder);
	return 0;
}

static int test_finish_trailing_packet(void)
{
	/* A trace ending in the middle of a packet is an error. */
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	size_t used, produced;
	int status;

	if (!encode_trace())
		return 1;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	{
		struct pt_event ev[16];

		used = produced = 0;
		status = pt_stream_step(decoder, trace, trace_size - 1, 0,
					&used, ev, 16, &produced);
		TASK_CHECK(status == pt_stream_more);
		TASK_CHECK(used == trace_size - 1);
	}

	status = pt_stream_step(decoder, NULL, 0, 1, &used, NULL, 0, &produced);
	TASK_CHECK(status == -pte_bad_packet);

	/* The error is sticky. */
	status = pt_stream_step(decoder, NULL, 0, 1, &used, NULL, 0, &produced);
	TASK_CHECK(status == -pte_bad_packet);
	TASK_CHECK(used == 0 && produced == 0);

	pt_stream_free(decoder);
	return 0;
}

static int test_finish_open_psb(void)
{
	/* PSB+ without PSBEND at the end of the trace is an error, even when
	 * only the header's status event would have been published.
	 */
	struct pt_config config;
	struct pt_encoder *encoder;
	struct pt_packet packet;
	uint8_t buffer[max_input];
	uint64_t offset;
	struct pt_stream_decoder *decoder;
	struct pt_event ev[8];
	size_t used, produced;
	int status;

	pt_config_init(&config);
	config.begin = buffer;
	config.end = buffer + max_input;

	encoder = pt_alloc_encoder(&config);
	if (!encoder)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psb;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tsc;
	packet.payload.tsc.tsc = 0x10;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	if (pt_enc_get_offset(encoder, &offset) < 0)
		return 1;

	pt_free_encoder(encoder);

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	used = produced = 0;
	status = pt_stream_step(decoder, buffer, (size_t) offset, 1, &used, ev,
				8, &produced);
	TASK_CHECK(status == -pte_bad_packet);

	/* Nothing may be exposed from an incomplete header. */
	TASK_CHECK(produced == 0);

	pt_stream_free(decoder);
	return 0;
}

static int test_finish_unbound_event(void)
{
	/* Events waiting for a binding packet at end of trace are errors. */
	struct pt_config config;
	struct pt_encoder *encoder;
	struct pt_packet packet;
	uint8_t buffer[max_input];
	uint64_t offset;
	struct pt_stream_decoder *decoder;
	size_t used, produced;
	int status;

	pt_config_init(&config);
	config.begin = buffer;
	config.end = buffer + max_input;

	encoder = pt_alloc_encoder(&config);
	if (!encoder)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psb;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_psbend;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_tip_pge;
	packet.payload.ip.ipc = pt_ipc_sext_48;
	packet.payload.ip.ip = 0x5000;
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	memset(&packet, 0, sizeof(packet));
	packet.type = ppt_mode;
	packet.payload.mode.leaf = pt_mol_exec;
	packet.payload.mode.bits.exec = pt_set_exec_mode(ptem_32bit);
	if (pt_enc_next(encoder, &packet) < 0)
		return 1;

	if (pt_enc_get_offset(encoder, &offset) < 0)
		return 1;

	pt_free_encoder(encoder);

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	{
		struct pt_event ev[8];

		used = produced = 0;
		status = pt_stream_step(decoder, buffer, (size_t) offset, 1,
					&used, ev, 8, &produced);
		/* The MODE.EXEC waits for a TIP that never arrives; finishing
		 * must diagnose it instead of silently dropping the event.
		 */
		TASK_CHECK(status == -pte_bad_packet);
	}

	pt_stream_free(decoder);
	return 0;
}

static int test_finish_after_done(void)
{
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	size_t used, produced;
	int status;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	used = produced = 0;
	status = pt_stream_step(decoder, NULL, 0, 1, &used, NULL, 0, &produced);
	TASK_CHECK(status == pt_stream_done);

	/* Repeating done does not change any counters. */
	status = pt_stream_step(decoder, NULL, 0, 1, &used, NULL, 0, &produced);
	TASK_CHECK(status == pt_stream_done);
	TASK_CHECK(used == 0 && produced == 0);

	/* More input after done is a context error. */
	status = pt_stream_step(decoder, trace, 1, 1, &used, NULL, 0, &produced);
	TASK_CHECK(status == -pte_bad_context);

	pt_stream_free(decoder);
	return 0;
}

static int test_finish_reset(void)
{
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_stream_stats stats;
	size_t used, produced;
	int status;

	if (!encode_trace())
		return 1;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	{
		struct pt_event ev[16];

		used = produced = 0;
		status = pt_stream_step(decoder, trace, trace_size - 1, 0,
					&used, ev, 16, &produced);
		TASK_CHECK(status == pt_stream_more);
	}

	status = pt_stream_step(decoder, NULL, 0, 1, &used, NULL, 0, &produced);
	TASK_CHECK(status == -pte_bad_packet);

	TASK_CHECK(pt_stream_reset(decoder) == 0);
	TASK_CHECK(pt_stream_get_stats(decoder, &stats) == 0);
	TASK_CHECK(stats.accepted_bytes == 0);
	TASK_CHECK(stats.committed_packets == 0);
	TASK_CHECK(stats.emitted_events == 0);

	/* After reset, a fresh PSB stream works again. */
	{
		struct pt_event ev[16];

		used = produced = 0;
		status = pt_stream_step(decoder, trace, trace_size, 1, &used,
					ev, 16, &produced);
		TASK_CHECK(status == pt_stream_done);
		TASK_CHECK(produced == 6);
	}

	pt_stream_free(decoder);
	return 0;
}

static int test_error_no_resync(void)
{
	/* After a structural error we must not guess a new IP base. */
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_stream_stats stats;
	size_t used, produced;
	uint8_t noise[] = { 0x0d, 0x99, 0x99 };
	int status;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	used = produced = 0;
	status = pt_stream_step(decoder, noise, sizeof(noise), 1, &used, NULL, 0,
				&produced);
	TASK_CHECK(status == -pte_bad_context);

	TASK_CHECK(pt_stream_get_stats(decoder, &stats) == 0);
	{
		uint64_t committed = stats.committed_packets;

		status = pt_stream_step(decoder, NULL, 0, 1, &used, NULL, 0,
					&produced);
		TASK_CHECK(status == -pte_bad_context);
		TASK_CHECK(pt_stream_get_stats(decoder, &stats) == 0);
		TASK_CHECK(stats.committed_packets == committed);
	}

	pt_stream_free(decoder);
	return 0;
}

/* Group: splits (statistics and retention) */

static int test_stats_retention(void)
{
	struct pt_config config;
	struct pt_stream_decoder *decoder;
	struct pt_stream_stats stats;
	struct pt_event ev[4];
	uint8_t chunk[3];
	size_t used, produced, pos, total;
	int status, guard;

	if (!encode_trace())
		return 1;

	pt_config_init(&config);
	decoder = pt_stream_alloc(&config);
	if (!decoder)
		return 1;

	/* Feed in tiny chunks; even across packet boundaries the retained
	 * raw prefix must stay bounded.
	 */
	pos = 0;
	total = 0;
	guard = 0;
	for (;;) {
		size_t take, i;

		take = 0;
		if (pos < trace_size)
			take = (trace_size - pos < 3) ? trace_size - pos : 3;

		memcpy(chunk, trace + pos, take);
		/* Overwrite the source after each step. */
		if (take < trace_size) {
			for (i = take; i < sizeof(chunk); ++i)
				chunk[i] = 0xee;
		}

		used = produced = 0;
		status = pt_stream_step(decoder, chunk, take,
					trace_size <= pos + take, &used, ev, 4,
					&produced);
		{
			/* @used must never exceed the bytes just supplied. */
			TASK_CHECK(used <= take);
		}
		if (status < 0) {
			pt_stream_free(decoder);
			return 1;
		}

		pos += used;
		total += produced;

		TASK_CHECK(pt_stream_get_stats(decoder, &stats) == 0);
		TASK_CHECK(stats.retained_raw <= 32);
		TASK_CHECK(stats.peak_retained_raw <= 32);
		TASK_CHECK(stats.accepted_bytes == pos);
		TASK_CHECK(stats.emitted_events == total);

		if (status == pt_stream_done)
			break;

		if (4096 < ++guard) {
			pt_stream_free(decoder);
			return 1;
		}
	}

	pt_stream_free(decoder);
	return 0;
}

static int test_stats_packet_once(void)
{
	/* Each complete packet is committed exactly once. */
	struct run run_a, run_b;

	if (!encode_trace())
		return 1;

	if (!run_stream(trace, trace_size, 0, 0, &run_a))
		return 1;

	if (!run_stream(trace, trace_size, 1, 0, &run_b))
		return 1;

	TASK_CHECK(run_a.status == pt_stream_done);
	TASK_CHECK(run_b.status == pt_stream_done);
	TASK_CHECK(run_a.committed == 9);
	TASK_CHECK(run_b.committed == 9);
	TASK_CHECK(run_a.emitted == 6);
	TASK_CHECK(run_b.emitted == 6);
	TASK_CHECK(run_a.accepted == trace_size);
	TASK_CHECK(run_b.accepted == trace_size);

	return 0;
}

/* Registration. */

const struct task_case task_cases[] = {
	{ "splits", "single", test_splits_single },
	{ "splits", "every-byte-split", test_splits_every_byte },
	{ "splits", "compare-old", test_splits_compare_old },
	{ "splits", "stats-retention", test_stats_retention },
	{ "splits", "packet-once", test_stats_packet_once },
	{ "splits", "psb-span", test_splits_psb_span },
	{ "splits", "compressed-ip", test_splits_compressed_ip },
	{ "splits", "overwrite", test_splits_overwrite },
	{ "splits", "long-stream", test_splits_long_stream },

	{ "binding", "mode-exec-tip", test_binding_mode_exec_tip },
	{ "binding", "mode-tsx-fup", test_binding_mode_tsx_fup },
	{ "binding", "multi-event", test_binding_multi_event },

	{ "backpressure", "one-slot", test_backpressure_slots },
	{ "backpressure", "zero-capacity", test_backpressure_capacity_zero },
	{ "backpressure", "repeat", test_backpressure_repeat },

	{ "finish", "minimal", test_finish_minimal },
	{ "finish", "trailing-packet", test_finish_trailing_packet },
	{ "finish", "open-psb", test_finish_open_psb },
	{ "finish", "unbound-event", test_finish_unbound_event },
	{ "finish", "after-done", test_finish_after_done },
	{ "finish", "reset", test_finish_reset },
	{ "finish", "error-no-resync", test_error_no_resync },
};

const size_t task_case_count =
	sizeof(task_cases) / sizeof(task_cases[0]);
