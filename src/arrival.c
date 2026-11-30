/* librist. Copyright © 2026 SipRadius LLC. All right reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Estimated-arrival send scheduling.
 *
 * See include/librist/arrival.h for the public contract and the design
 * overview, and arrival-scheduler.h for the internal wiring. The mode
 * is optional: unless a sender explicitly enables it, none of this
 * file's state is consulted and the legacy weighted-balancing path is
 * unchanged.
 */

#include "arrival-scheduler.h"
#include "rist-private.h"
#include "udp-private.h"
#include "log-private.h"
#include "proto/rist_time.h"
#include "proto/gre.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <inttypes.h>

/* ------------------------------------------------------------------ */
/* Saturated integer math                                              */
/* ------------------------------------------------------------------ */

uint64_t rist_arrival_sat_mul(uint64_t a, uint64_t b)
{
	if (a != 0 && b > UINT64_MAX / a)
		return UINT64_MAX;
	return a * b;
}

uint64_t rist_arrival_sat_add(uint64_t a, uint64_t b)
{
	if (a > UINT64_MAX - b)
		return UINT64_MAX;
	return a + b;
}

/* NTP ticks per millisecond (RIST_CLOCK == 2^32/1000). Conversions
 * multiply first and divide last, with saturation, so no precision is
 * lost to a truncated ticks-per-microsecond constant. */

uint64_t rist_arrival_us_to_ticks(uint64_t us)
{
	/* ticks = us * RIST_CLOCK / 1000. */
	uint64_t scaled = rist_arrival_sat_mul(us, (uint64_t)RIST_CLOCK);
	if (scaled == UINT64_MAX)
		return UINT64_MAX;
	return scaled / 1000ULL;
}

static uint64_t rist_arrival_ticks_to_us(uint64_t ticks)
{
	/* us = ticks * 1000 / RIST_CLOCK. */
	uint64_t scaled = rist_arrival_sat_mul(ticks, 1000ULL);
	if (scaled == UINT64_MAX)
		return UINT64_MAX;
	return scaled / (uint64_t)RIST_CLOCK;
}

uint64_t rist_arrival_serialize_us(size_t wire_len, uint64_t rate_bit_s)
{
	/* ceil(8 * L * 1000000 / R), all in integer microseconds. The
	 * numerator is saturated first so pathological inputs clamp to
	 * UINT64_MAX instead of wrapping and making a huge packet look
	 * instant to send. rate_bit_s is guaranteed > 0 by the gate. */
	uint64_t numerator = rist_arrival_sat_mul((uint64_t)wire_len,
	                                          8ULL * 1000000ULL);
	if (numerator == UINT64_MAX)
		return UINT64_MAX;
	uint64_t bumped = rist_arrival_sat_add(numerator, rate_bit_s - 1);
	if (bumped == UINT64_MAX)
		return UINT64_MAX;
	return bumped / rate_bit_s;
}

uint64_t rist_arrival_half_rtt_us(const struct rist_peer *peer)
{
	/* RTT samples and the configured floor live in NTP ticks. Use the
	 * most recent valid sample; a peer without one falls back to
	 * recovery_rtt_min. Convert to microseconds with the in-repo clock
	 * unit, then take the half trip rounded down. */
	uint64_t rtt_ticks = peer->last_rtt;
	if (rtt_ticks == 0)
		rtt_ticks = peer->config.recovery_rtt_min;
	return rist_arrival_ticks_to_us(rtt_ticks) / 2;
}

/* ------------------------------------------------------------------ */
/* Per-peer state lifecycle                                            */
/* ------------------------------------------------------------------ */

void rist_arrival_peer_reset(struct rist_peer *peer)
{
	if (!peer)
		return;
	/* Drop only the accumulated scheduling debt. The configured rate
	 * is peer configuration and survives re-authentication; a removed
	 * peer takes its whole struct away anyway. */
	peer->arrival_tail = 0;
	peer->arrival_armed = false;
}

void rist_arrival_peer_arm(struct rist_peer *peer, uint64_t now)
{
	if (!peer || !peer->sender_ctx ||
	    !rist_arrival_enabled(peer->sender_ctx) || peer->arrival_rate == 0)
		return;
	/* Re-entering the candidate set starts the virtual tail at "now":
	 * no inherited debt, no banked idle credit. An already-armed peer
	 * keeps its tail. */
	if (!peer->arrival_armed) {
		peer->arrival_tail = now;
		peer->arrival_armed = true;
	}
}

bool rist_arrival_enabled(const struct rist_sender *ctx)
{
	return ctx != NULL && ctx->arrival_scheduling;
}

bool rist_arrival_peer_eligible(const struct rist_peer *peer)
{
	if (!peer || !peer->is_data || peer->parent || peer->listening ||
	    peer->multicast_sender || peer->multicast_receiver ||
	    peer->receiver_mode || !peer->sender_ctx)
		return false;
	/* Duplicate-weight mirrors receive their own copies in the
	 * balancer but never compete for the primary transmission. */
	if (peer->config.weight == RIST_PEER_WEIGHT_DUPLICATE)
		return false;
	if (!peer->authenticated ||
	    atomic_load_explicit(&peer->shutdown, memory_order_acquire))
		return false;
	/* Match the hard-dead rule of the weighted balancer. */
	uint64_t now = timestampNTP_u64();
	bool hard_dead = peer->dead &&
		(peer->dead_since + peer->recovery_buffer_ticks) < now;
	if (hard_dead)
		return false;
	if (peer->arrival_rate == 0)
		return false;
	return true;
}

int rist_arrival_validate_peer(const struct rist_peer *peer)
{
	struct rist_common_ctx *cctx = peer ? get_cctx((struct rist_peer *)peer)
	                                   : NULL;
	if (!peer || !cctx)
		return -1;

	/* Only authenticated, non-listening unicast data peers may take
	 * part. Listener parent/child trees keep their own behavior. */
	if (!peer->is_data || peer->parent || peer->listening ||
	    peer->multicast_sender || peer->multicast_receiver) {
		rist_log_priv(cctx, RIST_LOG_ERROR,
			"Arrival scheduling: only authenticated non-listening unicast "
			"data peers are supported (peer %"PRIu32" rejected)\n",
			peer->adv_peer_id);
		return -1;
	}
	if (peer->config.key_size > 0 || peer->config.secret[0] != '\0' ||
	    peer->eap_ctx != NULL) {
		rist_log_priv(cctx, RIST_LOG_ERROR,
			"Arrival scheduling: encryption must be disabled "
			"(peer %"PRIu32" rejected)\n", peer->adv_peer_id);
		return -1;
	}
	if (peer->compression) {
		rist_log_priv(cctx, RIST_LOG_ERROR,
			"Arrival scheduling: compression must be disabled "
			"(peer %"PRIu32" rejected)\n", peer->adv_peer_id);
		return -1;
	}
	if (peer->sender_ctx && peer->sender_ctx->simulate_loss) {
		rist_log_priv(cctx, RIST_LOG_ERROR,
			"Arrival scheduling: simulated packet loss must be disabled "
			"(peer %"PRIu32" rejected)\n", peer->adv_peer_id);
		return -1;
	}
	return 0;
}

int rist_arrival_validate_context(struct rist_sender *sctx)
{
	if (!sctx)
		return -1;
	struct rist_common_ctx *cctx = &sctx->common;
	if (cctx->profile != RIST_PROFILE_SIMPLE) {
		rist_log_priv(cctx, RIST_LOG_ERROR,
			"Arrival scheduling is only supported on Simple profile senders\n");
		return -1;
	}
	if (sctx->simulate_loss) {
		rist_log_priv(cctx, RIST_LOG_ERROR,
			"Arrival scheduling: simulated packet loss must be disabled\n");
		return -1;
	}
	for (struct rist_peer *p = cctx->PEERS; p; p = p->next) {
		/* Simple profile couples each data peer with an RTCP peer;
		 * only the data peer carries media and participates. */
		if (p->is_rtcp)
			continue;
		if (rist_arrival_validate_peer(p) < 0)
			return -1;
		/* Duplicate-weight mirrors stay out of primary competition;
		 * they need no rate and are checked only for the global
		 * feature restrictions above. */
		if (p->config.weight == RIST_PEER_WEIGHT_DUPLICATE)
			continue;
		if (p->arrival_rate == 0) {
			rist_log_priv(cctx, RIST_LOG_ERROR,
				"Arrival scheduling: participating peer %"PRIu32" has no "
				"positive estimated send rate; call "
				"rist_peer_arrival_rate_set() before enabling the mode\n",
				p->adv_peer_id);
			return -1;
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Selection and accounting                                            */
/* ------------------------------------------------------------------ */

/* On-wire datagram length for a Simple-profile reduced-overhead send,
 * mirroring the len computation in rist_send_seq_rtcp(). */
static size_t wire_len_for_buffer(const struct rist_buffer *buffer)
{
	if (buffer->type == RIST_PAYLOAD_TYPE_DATA_OOB)
		return buffer->size;
	return buffer->size + sizeof(struct rist_protocol_hdr)
	       - RIST_GRE_PROTOCOL_REDUCED_SIZE;
}

/* Estimated arrival instant, in NTP ticks, of a datagram of wire_len
 * on peer, given the explicit now. Pure computation: it never mutates
 * the tail. Saturates rather than wrapping. */
static uint64_t estimate_arrival_ticks(const struct rist_peer *peer,
                                       size_t wire_len, uint64_t now)
{
	uint64_t start = peer->arrival_tail > now ? peer->arrival_tail : now;
	uint64_t ser_ticks = rist_arrival_us_to_ticks(
		rist_arrival_serialize_us(wire_len, peer->arrival_rate));
	uint64_t half_ticks = rist_arrival_us_to_ticks(
		rist_arrival_half_rtt_us(peer));
	uint64_t arrival = rist_arrival_sat_add(start, ser_ticks);
	return rist_arrival_sat_add(arrival, half_ticks);
}

/* Advance the virtual send tail after a fully-accepted datagram:
 * F = max(now, F) + serialization time. */
static void advance_tail(struct rist_peer *peer, size_t wire_len,
                         uint64_t now)
{
	uint64_t start = peer->arrival_tail > now ? peer->arrival_tail : now;
	uint64_t ser_ticks = rist_arrival_us_to_ticks(
		rist_arrival_serialize_us(wire_len, peer->arrival_rate));
	peer->arrival_tail = rist_arrival_sat_add(start, ser_ticks);
	peer->arrival_armed = true;
}

void rist_arrival_account_retx(struct rist_peer *peer, size_t wire_len,
                               uint64_t now)
{
	if (!peer || !peer->sender_ctx ||
	    !rist_arrival_enabled(peer->sender_ctx) || peer->arrival_rate == 0)
		return;
	/* Retransmissions occupy the same physical link and therefore
	 * carry serialization debt, but they keep going to the requester;
	 * nothing here re-selects a path. */
	advance_tail(peer, wire_len, now);
}

struct rist_peer *
rist_arrival_send_at(struct rist_sender *ctx, struct rist_buffer *buffer,
                     uint32_t wire_seq, size_t wire_len, uint64_t now)
{
	/* Clear the per-datagram skip markers and drop state for peers
	 * that are no longer eligible. Iterating the list (rather than a
	 * fixed stack array) keeps the mode correct for any peer count. */
	size_t ncand = 0;
	for (struct rist_peer *p = ctx->common.PEERS; p; p = p->next) {
		if (p->is_rtcp)
			continue;
		p->arrival_skipped = false;
		if (!rist_arrival_peer_eligible(p)) {
			/* Losing authentication or being judged unusable drops
			 * the scheduling state; recovery starts clean at now. */
			if (p->arrival_armed)
				rist_arrival_peer_reset(p);
			continue;
		}
		ncand++;
	}

	for (size_t attempt = 0; attempt < ncand; attempt++) {
		struct rist_peer *best = NULL;
		uint64_t best_arrival = UINT64_MAX;
		for (struct rist_peer *p = ctx->common.PEERS; p; p = p->next) {
			if (p->is_rtcp || p->arrival_skipped ||
			    !rist_arrival_peer_eligible(p))
				continue;
			uint64_t arrival = estimate_arrival_ticks(p, wire_len, now);
			if (arrival < best_arrival ||
			    (arrival == best_arrival &&
			     (best == NULL || p->adv_peer_id < best->adv_peer_id))) {
				best = p;
				best_arrival = arrival;
			}
		}
		if (!best)
			break;

		uint8_t *payload = buffer->data;
		ssize_t status = rist_send_common_rtcp(best, buffer->type,
		                                       &payload[RIST_MAX_PAYLOAD_OFFSET],
		                                       buffer->size, buffer->source_time,
		                                       buffer->src_port, buffer->dst_port,
		                                       wire_seq,
		                                       buffer->ts_null_bytes);
		if (status > 0) {
			/* The full datagram was accepted by the transport: only
			 * now does the virtual tail move. */
			advance_tail(best, wire_len, now);
			return best;
		}
		/* Primary failure: leave this peer's tail and success stats
		 * untouched, do not retry it for this datagram, and let
		 * another eligible path carry the same sequence and payload. */
		best->arrival_skipped = true;
	}

	/* Every candidate failed: mirror the weighted path's outcome (no
	 * busy wait, no tail movement, no success accounting). */
	return NULL;
}

size_t rist_arrival_wire_len(const struct rist_buffer *buffer)
{
	return wire_len_for_buffer(buffer);
}

/* ------------------------------------------------------------------ */
/* Public configuration API                                            */
/* ------------------------------------------------------------------ */

int rist_sender_arrival_scheduling_enable(struct rist_ctx *ctx)
{
	if (!ctx || ctx->mode != RIST_SENDER_MODE || !ctx->sender_ctx) {
		rist_log_priv3(RIST_LOG_ERROR,
			"rist_sender_arrival_scheduling_enable requires a sender context\n");
		return -1;
	}
	struct rist_sender *sctx = ctx->sender_ctx;
	struct rist_common_ctx *cctx = &sctx->common;
	pthread_mutex_lock(&cctx->peerlist_lock);
	if (atomic_load_explicit(&cctx->startup_complete,
	                          memory_order_acquire)) {
		rist_log_priv(cctx, RIST_LOG_ERROR,
			"Arrival scheduling must be enabled before rist_start()\n");
		pthread_mutex_unlock(&cctx->peerlist_lock);
		return -1;
	}
	if (sctx->arrival_scheduling) {
		pthread_mutex_unlock(&cctx->peerlist_lock);
		return 0;
	}
	if (rist_arrival_validate_context(sctx) < 0) {
		pthread_mutex_unlock(&cctx->peerlist_lock);
		return -1;
	}
	sctx->arrival_scheduling = true;
	/* Peers present at enable time start with a clean tail; each is
	 * (re)armed at the current instant on its first scheduling pass. */
	uint64_t now = timestampNTP_u64();
	for (struct rist_peer *p = cctx->PEERS; p; p = p->next) {
		if (p->is_rtcp || p->arrival_rate == 0)
			continue;
		p->arrival_tail = now;
		p->arrival_armed = true;
	}
	pthread_mutex_unlock(&cctx->peerlist_lock);
	return 0;
}

int rist_sender_arrival_scheduling_get(const struct rist_ctx *ctx,
                                       bool *enabled)
{
	if (!ctx || !enabled || ctx->mode != RIST_SENDER_MODE ||
	    !ctx->sender_ctx)
		return -1;
	*enabled = ctx->sender_ctx->arrival_scheduling;
	return 0;
}

int rist_peer_arrival_rate_set(struct rist_ctx *ctx, struct rist_peer *peer,
                               uint64_t rate_bit_s)
{
	if (!ctx || !peer || ctx->mode != RIST_SENDER_MODE ||
	    !ctx->sender_ctx)
		return -1;
	if (rate_bit_s == 0) {
		rist_log_priv3(RIST_LOG_ERROR,
			"Arrival scheduling rate must be positive (bit/s)\n");
		return -1;
	}
	struct rist_sender *sctx = ctx->sender_ctx;
	struct rist_common_ctx *cctx = &sctx->common;
	pthread_mutex_lock(&cctx->peerlist_lock);
	if (sctx->arrival_scheduling && rist_arrival_validate_peer(peer) < 0) {
		pthread_mutex_unlock(&cctx->peerlist_lock);
		return -1;
	}
	/* Runtime rate changes preserve the already-formed tail: only
	 * later serialization estimates use the new rate. */
	peer->arrival_rate = rate_bit_s;
	pthread_mutex_unlock(&cctx->peerlist_lock);
	return 0;
}

int rist_peer_arrival_rate_get(const struct rist_ctx *ctx,
                               const struct rist_peer *peer,
                               uint64_t *rate_bit_s)
{
	if (!ctx || !peer || !rate_bit_s ||
	    ctx->mode != RIST_SENDER_MODE || !ctx->sender_ctx)
		return -1;
	*rate_bit_s = peer->arrival_rate;
	return 0;
}
