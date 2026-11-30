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

#include "pt-stream.h"

#include "pt_event_decoder.h"
#include "pt_packet.h"
#include "pt_opcodes.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

/* The maximal size of an incomplete raw packet we retain.
 *
 * Every packet we support fits into this.  A packet that would not fit is
 * a structural error instead of being retained indefinitely.
 */
enum {
	pt_stream_max_raw = 32
};

/* The stream decoder phases. */
enum pt_stream_phase {
	/* Read the next packet from the input. */
	pt_phase_packet,

	/* Let the event decoder process the current packet. */
	pt_phase_decode,

	/* Drain the events bound to PSBEND. */
	pt_phase_psbend
};

struct pt_stream_decoder {
	/* The configuration consulted by the event decoder.
	 *
	 * The trace buffer bounds are filled with a dummy window: the
	 * event decoder insists on them but the streaming layer never uses
	 * them to read caller data.
	 */
	struct pt_config config;

	/* The regular event decoder.
	 *
	 * It owns the last-ip, timing, PSB+ state, and the native event
	 * queue, so both entry points share the binding rules.
	 */
	struct pt_event_decoder evdec;

	/* A two-byte dummy trace window.
	 *
	 * Internal packet fetches fail with -pte_eos once this is used up.
	 */
	uint8_t window[2];

	/* The incomplete raw packet prefix retained from previous calls. */
	uint8_t raw[pt_stream_max_raw];

	size_t raw_len;

	/* Statistics. */
	uint64_t accepted_bytes;
	uint64_t committed_packets;
	uint64_t emitted_events;
	size_t peak_retained_raw;

	/* The current phase. */
	enum pt_stream_phase phase;

	/* Whether the initial PSB has been seen. */
	unsigned int started:1;

	/* Whether the stream completed. */
	unsigned int done:1;

	/* The sticky status; negative after a structural error. */
	int status;
};

/* Copy the configuration fields that we keep.
 *
 * We accept callers that pass a zero-initialized config with NULL trace
 * buffer bounds; streaming input is provided per call.  We never keep
 * pointers into caller memory.
 */
static int pt_stream_config(struct pt_config *config,
			    const struct pt_config *uconfig)
{
	size_t size;

	if (!config)
		return -pte_internal;

	if (!uconfig)
		return -pte_invalid;

	size = uconfig->size;
	if (size < offsetof(struct pt_config, decode))
		return -pte_bad_config;

	if (sizeof(*config) < size)
		size = sizeof(*config);

	memset(config, 0, sizeof(*config));
	memcpy(config, uconfig, size);
	config->size = sizeof(*config);

	/* Ignore the trace buffer and the unknown-packet callback. */
	config->begin = NULL;
	config->end = NULL;
	memset(&config->decode, 0, sizeof(config->decode));

	return 0;
}

/* Check that we got default flags and no errata. */
static int pt_stream_check_config(const struct pt_config *config)
{
	static const struct pt_errata no_errata;
	static const struct pt_conf_flags no_flags;

	if (!config)
		return -pte_internal;

	if (memcmp(&config->errata, &no_errata, sizeof(config->errata)) != 0)
		return -pte_bad_config;

	if (memcmp(&config->flags, &no_flags, sizeof(config->flags)) != 0)
		return -pte_bad_config;

	return 0;
}

/* Install the empty packet window used by internal packet fetches. */
static void pt_stream_window(struct pt_stream_decoder *decoder)
{
	struct pt_packet_decoder *pacdec;

	pacdec = &decoder->evdec.pacdec;
	pacdec->config.begin = decoder->window;
	pacdec->config.end = decoder->window + sizeof(decoder->window);
	pacdec->pos = pacdec->config.end;
}

static void pt_stream_reset_state(struct pt_stream_decoder *decoder)
{
	decoder->raw_len = 0;
	decoder->accepted_bytes = 0;
	decoder->committed_packets = 0;
	decoder->emitted_events = 0;
	decoder->peak_retained_raw = 0;
	decoder->phase = pt_phase_packet;
	decoder->started = 0;
	decoder->done = 0;
	decoder->status = 0;

	pt_evt_reset(&decoder->evdec);
	pt_stream_window(decoder);
}

/* Check whether a packet type is supported.
 *
 * This is the set documented for the streaming entry point.  Recognizable
 * packets outside this set are reported as -pte_bad_opc rather than being
 * silently skipped.
 */
static int pt_stream_supported(const struct pt_packet *packet)
{
	if (!packet)
		return -pte_internal;

	switch (packet->type) {
	case ppt_pad:
	case ppt_psb:
	case ppt_psbend:
	case ppt_tip:
	case ppt_tip_pge:
	case ppt_tip_pgd:
	case ppt_fup:
	case ppt_tnt_8:
	case ppt_tnt_64:
	case ppt_mode:
	case ppt_tsc:
		return 1;

	default:
		return 0;
	}
}

/* Parse the next packet.
 *
 * Combines the retained raw prefix and up to the remaining input into a
 * bounded staging buffer and decodes one complete packet.
 *
 * On success, provides @packet and the number of current-input bytes
 * consumed in @taken.
 * Returns -pte_eos if more input is needed; the retained prefix is updated
 * and @taken reports the bytes now retained.
 * Returns a negative error code otherwise.
 */
static int pt_stream_read(struct pt_stream_decoder *decoder,
			  const uint8_t *bytes, size_t size, size_t pos,
			  struct pt_packet *packet, size_t *taken)
{
	uint8_t stage[pt_stream_max_raw];
	struct pt_packet_decoder pacdec;
	size_t stable, take, staged;
	int status;

	if (!decoder || !packet || !taken)
		return -pte_internal;

	if (size < pos)
		return -pte_internal;

	stable = decoder->raw_len;
	take = size - pos;
	if (pt_stream_max_raw <= stable + take)
		take = (size_t) pt_stream_max_raw - stable;

	memcpy(stage, decoder->raw, stable);
	if (take)
		memcpy(stage + stable, bytes + pos, take);

	staged = stable + take;

	memset(&pacdec, 0, sizeof(pacdec));
	pacdec.config = decoder->config;
	pacdec.config.begin = stage;
	pacdec.config.end = stage + staged;
	pacdec.pos = stage;

	status = pt_pkt_next(&pacdec, packet, sizeof(*packet));

	*taken = 0;

	if (status == -pte_eos) {
		/* The packet does not fit into the staging buffer.  Nothing
		 * we support is that large.
		 */
		if (pt_stream_max_raw <= staged)
			return -pte_bad_packet;

		memcpy(decoder->raw, stage, staged);
		decoder->raw_len = staged;
		if (decoder->peak_retained_raw < staged)
			decoder->peak_retained_raw = staged;

		*taken = take;
		return -pte_eos;
	}

	if (status < 0)
		return status;

	if ((size_t) status < stable)
		return -pte_internal;

	decoder->raw_len = 0;

	*taken = (size_t) status - stable;
	if (take < *taken)
		return -pte_internal;

	return status;
}

/* Finish the stream.
 *
 * Returns pt_stream_done if the stream is complete.  Returns
 * -pte_bad_packet for a trailing partial packet, an unterminated PSB+
 * header, or events still waiting for their binding packet.
 */
static int pt_stream_finish(struct pt_stream_decoder *decoder)
{
	int pending;

	if (decoder->raw_len)
		return -pte_bad_packet;

	if (decoder->evdec.psb_conv)
		return -pte_bad_packet;

	pending = pt_evq_pending(&decoder->evdec.evq, UINT32_MAX);
	if (pending < 0)
		return pending;

	if (pending)
		return -pte_bad_packet;

	decoder->done = 1;

	return pt_stream_done;
}

/* Publish the event currently held by the event decoder.
 *
 * Returns pt_stream_output_full (a positive value) if there is no output
 * space; the event stays in the event decoder's fixed storage.
 */
static int pt_stream_publish(struct pt_stream_decoder *decoder,
			     struct pt_event *events, size_t capacity,
			     size_t *produced)
{
	int status;

	if (!decoder->evdec.event)
		return -pte_internal;

	if (capacity <= *produced)
		return pt_stream_output_full;

	status = pt_evt_stream_event(&decoder->evdec, &events[*produced],
				     sizeof(struct pt_event),
				     &decoder->config);
	if (status < 0)
		return status;

	*produced += 1;
	decoder->emitted_events += 1;

	return 0;
}

/* Process one regular packet via the event decoder.
 *
 * This mirrors the event decoder's packet loop, but fetches packets from
 * the stream layer instead of a trace buffer.  Our dummy window makes any
 * internal fetch fail with -pte_eos after the packet has been processed.
 *
 * Returns one if the packet is fully processed.
 * Returns zero if an event was produced and the packet may need another
 * round.
 * Returns a negative error code otherwise.
 */
static int pt_stream_decode_packet(struct pt_stream_decoder *decoder)
{
	int status;

	/* The previous round finished this packet and its decode function
	 * asked for the next packet.  Our dummy window reports that as
	 * -pte_eos; that is the normal end of the packet, not an error.
	 */
	if (decoder->evdec.packet.type == ppt_invalid) {
		if (decoder->evdec.status < 0 &&
		    decoder->evdec.status != -pte_eos)
			return decoder->evdec.status;

		decoder->evdec.bound = 0;
		decoder->evdec.status = 0;

		return 1;
	}

	status = pt_evt_stream_decode(&decoder->evdec, &decoder->config);
	if (status < 0)
		return status;

	if (0 < status) {
		/* The packet is fully processed. */
		decoder->evdec.bound = 0;
		decoder->evdec.status = 0;

		return 1;
	}

	/* An event was produced.  The packet may need another round, e.g. a
	 * TIP binding a MODE.EXEC event, or one of several bound events.
	 *
	 * Keep any stored fetch status: if the decode function fetched past
	 * the packet, @packet became ppt_invalid and the next round finishes
	 * the packet; our dummy window only ever produces -pte_eos.
	 */
	return 0;
}

static int pt_stream_step_internal(struct pt_stream_decoder *decoder,
				   const uint8_t *bytes, size_t size,
				   int final, size_t *used,
				   struct pt_event *events, size_t capacity,
				   size_t *produced)
{
	size_t pos;
	int errcode;

	pos = 0;

	for (;;) {
		int status;

		/* Publish any event produced earlier. */
		if (decoder->evdec.event) {
			errcode = pt_stream_publish(decoder, events, capacity,
						    produced);
			if (errcode < 0) {
				*used = pos;
				return errcode;
			}

			if (errcode == pt_stream_output_full) {
				*used = pos;
				return errcode;
			}

			continue;
		}

		switch (decoder->phase) {
		case pt_phase_decode:
			status = pt_stream_decode_packet(decoder);
			if (status < 0) {
				*used = pos;
				return status;
			}

			if (0 < status)
				decoder->phase = pt_phase_packet;

			continue;

		case pt_phase_psbend: {
			struct pt_packet packet;

			memset(&packet, 0, sizeof(packet));
			packet.type = ppt_psbend;
			packet.size = (uint8_t) ptps_psbend;

			decoder->evdec.packet = packet;
			decoder->evdec.status = 0;
			pt_stream_window(decoder);

			status = pt_evt_stream_decode(&decoder->evdec,
						      &decoder->config);
			if (status < 0) {
				*used = pos;
				return status;
			}

			if (0 < status) {
				decoder->evdec.bound = 0;
				decoder->phase = pt_phase_packet;
			}

			continue;
		}

		case pt_phase_packet:
			break;
		}

		/* Read the next packet, if any input is available or a prefix
		 * is retained.
		 */
		if (pos < size || decoder->raw_len) {
			struct pt_packet packet;
			size_t take;

			status = pt_stream_read(decoder, bytes, size, pos,
						&packet, &take);
			if (status == -pte_eos) {
				/* A trailing incomplete packet is not consumed
				 * and not counted; the stream is in error.
				 * Bytes retained from before are internal only.
				 */
				if (final) {
					*used = pos;
					return -pte_bad_packet;
				}

				/* The staged bytes are consumed and retained. */
				pos += take;
				decoder->accepted_bytes += take;

				*used = pos;
				return pt_stream_more;
			}

			if (status < 0) {
				*used = pos;
				return status;
			}

			/* The stream must begin with a PSB. */
			if (!decoder->started && packet.type != ppt_psb) {
				*used = pos;
				return -pte_bad_context;
			}

			if (!pt_stream_supported(&packet)) {
				*used = pos;
				return -pte_bad_opc;
			}

			/* The packet is complete and supported: consume it. */
			pos += take;
			decoder->accepted_bytes += take;
			decoder->committed_packets += 1;

			if (packet.type == ppt_psb) {
				if (decoder->evdec.psb_conv) {
					*used = pos;
					return -pte_bad_context;
				}

				decoder->started = 1;

				errcode = pt_evt_stream_begin(&decoder->evdec,
							      &decoder->config);
				if (errcode < 0) {
					*used = pos;
					return errcode;
				}

				pt_stream_window(decoder);
			} else if (packet.type == ppt_psbend &&
				   decoder->evdec.psb_conv) {
				errcode = pt_evt_stream_psbend(&decoder->evdec,
							       &decoder->config);
				if (errcode < 0) {
					*used = pos;
					return errcode;
				}

				decoder->phase = pt_phase_psbend;
			} else if (decoder->evdec.psb_conv) {
				errcode = pt_evt_stream_header(&decoder->evdec,
							       &packet,
							       &decoder->config);
				if (errcode < 0) {
					*used = pos;
					return errcode;
				}
			} else {
				decoder->evdec.packet = packet;
				decoder->evdec.status = 0;
				decoder->phase = pt_phase_decode;
			}

			continue;
		}

		/* No more input available in this call. */
		if (!final) {
			*used = pos;
			return pt_stream_more;
		}

		*used = pos;

		errcode = pt_stream_finish(decoder);
		if (errcode < 0)
			return errcode;

		return errcode;
	}
}

int pt_stream_step(struct pt_stream_decoder *decoder, const uint8_t *bytes,
		   size_t size, int final, size_t *used,
		   struct pt_event *events, size_t capacity, size_t *produced)
{
	int errcode;

	if (used)
		*used = 0;
	if (produced)
		*produced = 0;

	if (!decoder || !used || !produced)
		return -pte_invalid;

	if (final != 0 && final != 1)
		return -pte_invalid;

	if (size && !bytes)
		return -pte_invalid;

	if (capacity && !events)
		return -pte_invalid;

	if (decoder->status < 0)
		return decoder->status;

	if (decoder->done) {
		/* Repeated completion steps are idempotent. */
		if (size || !final)
			return -pte_bad_context;

		return pt_stream_done;
	}

	errcode = pt_stream_step_internal(decoder, bytes, size, final, used,
					  events, capacity, produced);

	if (errcode < 0)
		decoder->status = errcode;

	return errcode;
}

int pt_stream_get_stats(const struct pt_stream_decoder *decoder,
			struct pt_stream_stats *stats)
{
	if (stats)
		*stats = (struct pt_stream_stats) { 0, 0, 0, 0, 0 };

	if (!decoder || !stats)
		return -pte_invalid;

	*stats = (struct pt_stream_stats) {
		.accepted_bytes = decoder->accepted_bytes,
		.committed_packets = decoder->committed_packets,
		.emitted_events = decoder->emitted_events,
		.retained_raw = decoder->raw_len,
		.peak_retained_raw = decoder->peak_retained_raw
	};

	return 0;
}

int pt_stream_reset(struct pt_stream_decoder *decoder)
{
	if (!decoder)
		return -pte_invalid;

	pt_stream_reset_state(decoder);

	return 0;
}

struct pt_stream_decoder *pt_stream_alloc(const struct pt_config *uconfig)
{
	struct pt_stream_decoder *decoder;
	struct pt_config config;
	int errcode;

	if (!uconfig)
		return NULL;

	errcode = pt_stream_config(&config, uconfig);
	if (errcode < 0)
		return NULL;

	errcode = pt_stream_check_config(&config);
	if (errcode < 0)
		return NULL;

	decoder = malloc(sizeof(*decoder));
	if (!decoder)
		return NULL;

	memset(decoder, 0, sizeof(*decoder));
	decoder->config = config;

	config.begin = decoder->window;
	config.end = decoder->window + sizeof(decoder->window);

	errcode = pt_evt_decoder_init(&decoder->evdec, &config);
	if (errcode < 0) {
		free(decoder);
		return NULL;
	}

	pt_stream_reset_state(decoder);

	return decoder;
}

void pt_stream_free(struct pt_stream_decoder *decoder)
{
	if (!decoder)
		return;

	pt_evt_decoder_fini(&decoder->evdec);

	free(decoder);
}

