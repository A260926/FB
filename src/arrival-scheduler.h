/* librist. Copyright © 2026 SipRadius LLC. All right reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#ifndef RIST_ARRIVAL_SCHEDULER_H
#define RIST_ARRIVAL_SCHEDULER_H

#include "common/attributes.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

struct rist_peer;
struct rist_sender;
struct rist_common_ctx;
struct rist_buffer;
struct rist_ctx;

/*
 * Estimated-arrival send scheduler internals.
 *
 * The public configuration surface lives in librist/arrival.h. This
 * header is the wiring between the scheduler, the weighted-balancing
 * sender path (rist-common.c) and the transport output path (udp.c).
 *
 * Time domain: all scheduler instants ("now", virtual send tails F,
 * serialization delays, RTT halves) are stored in the library's NTP
 * tick unit (RIST_CLOCK ticks per millisecond, see proto/rist_time.h)
 * so that they are directly comparable with timestampNTP_u64() and
 * with peer->last_rtt / config.recovery_rtt_min. The integer
 * microsecond math mandated for serialization and RTT conversion is
 * performed entirely inside rist_arrival_serialize_us() /
 * rist_arrival_half_rtt_us(), with saturated helpers, before being
 * converted back into ticks. No multiplication in this unit may wrap
 * around and invert an ordering: every product goes through
 * rist_arrival_sat_mul().
 */

/* Serialization time, in integer microseconds, of an L-byte datagram
 * on a link of R bit/s: ceil(8 * L * 1000000 / R). R is guaranteed
 * positive by the caller. Saturates at UINT64_MAX on overflow. */
RIST_PRIV uint64_t rist_arrival_serialize_us(size_t wire_len,
                                             uint64_t rate_bit_s);

/* One-way half of the peer's current RTT estimate, in integer
 * microseconds, rounded down. Uses the most recent valid RTT sample
 * (peer->last_rtt, in NTP ticks); a peer without a sample falls back
 * to config.recovery_rtt_min. */
RIST_PRIV uint64_t rist_arrival_half_rtt_us(const struct rist_peer *peer);

/* Convert a microsecond duration into library NTP ticks, saturating. */
RIST_PRIV uint64_t rist_arrival_us_to_ticks(uint64_t us);

/* Saturated a*b for uint64 (returns UINT64_MAX on overflow). */
RIST_PRIV uint64_t rist_arrival_sat_mul(uint64_t a, uint64_t b);

/* Saturated a+b for uint64. */
RIST_PRIV uint64_t rist_arrival_sat_add(uint64_t a, uint64_t b);

/* Reset the per-peer scheduling state. Used when state must be
 * discarded (never inherited): peer removal, loss of authentication,
 * and the peer becoming unusable. A peer that later becomes eligible
 * again starts with no debt at the current instant. Caller holds
 * peerlist_lock (or runs in single-threaded pre-start setup). */
RIST_PRIV void rist_arrival_peer_reset(struct rist_peer *peer);

/* Re-arm the virtual send tail when a peer becomes an eligible
 * scheduling candidate again: F starts at "now", never inheriting old
 * debt and never accumulating idle send credit. No-op when the
 * scheduler is disabled or the peer has no scheduler state. */
RIST_PRIV void rist_arrival_peer_arm(struct rist_peer *peer, uint64_t now);

/*
 * Narrow internal send entry accepting an explicit "now" instant.
 *
 * Both the production sender thread (through
 * rist_sender_send_data_balanced(), using timestampNTP_u64()) and
 * deterministic replay/tests use this function, so the accounting is
 * identical on and off the wire thread.
 *
 * Selects the eligible participating peer with the earliest estimated
 * arrival for a datagram of @a wire_len bytes, sends one copy through
 * rist_send_common_rtcp() using @a wire_seq and the supplied buffer
 * fields, and - only after the transport accepted the full datagram -
 * advances that peer's virtual send tail F to
 * max(now, F) + serialization time.
 *
 * On a primary send failure the failed peer is skipped for the rest of
 * this datagram (its F is untouched, no success statistics move) and
 * another eligible peer is tried with the same sequence number and
 * payload. If every candidate fails, the legacy send-failure handling
 * applies and the function returns without busy-waiting.
 *
 * Returns the peer that accepted the datagram, or NULL when no peer
 * could send it.
 */
RIST_PRIV struct rist_peer *
rist_arrival_send_at(struct rist_sender *ctx, struct rist_buffer *buffer,
                     uint32_t wire_seq, size_t wire_len, uint64_t now);

/*
 * Charge a successful media retransmission against the requesting
 * peer's physical link. The retransmission still goes to the requester
 * (the balancer never reroutes it); this only advances that peer's F by
 * the serialization time of the wire datagram, because retries occupy
 * the same physical link. Protocol control traffic never reaches here.
 * No-op outside arrival scheduling. @a now is an explicit instant so
 * the production retry path and replay share one implementation.
 */
RIST_PRIV void
rist_arrival_account_retx(struct rist_peer *peer, size_t wire_len,
                          uint64_t now);

/* True when arrival scheduling is enabled on this sender context. */
RIST_PRIV bool rist_arrival_enabled(const struct rist_sender *ctx);

/* Eligibility gate shared by selection and the validation paths:
 * Simple-profile, authenticated, non-listening unicast data peer with
 * no parent/child role and a positive configured rate. */
RIST_PRIV bool rist_arrival_peer_eligible(const struct rist_peer *peer);

/* Reject any context/peer configuration the mode does not support.
 * Called while enabling the mode and when a new peer is created on an
 * already-enabled context. Caller holds peerlist_lock. Returns 0 when
 * the configuration is acceptable, -1 otherwise (after logging). */
RIST_PRIV int rist_arrival_validate_context(struct rist_sender *sctx);
RIST_PRIV int rist_arrival_validate_peer(const struct rist_peer *peer);

/* On-wire datagram length the transport will be asked to send for the
 * given buffer, using the same formula as the Simple-profile output
 * path. The scheduler must size serialization estimates on this, not
 * on the application payload length. */
RIST_PRIV size_t rist_arrival_wire_len(const struct rist_buffer *buffer);

/* Public API implementations (arrival.c). */
int rist_sender_arrival_scheduling_enable(struct rist_ctx *ctx);
int rist_sender_arrival_scheduling_get(const struct rist_ctx *ctx,
                                       bool *enabled);
int rist_peer_arrival_rate_set(struct rist_ctx *ctx, struct rist_peer *peer,
                               uint64_t rate_bit_s);
int rist_peer_arrival_rate_get(const struct rist_ctx *ctx,
                               const struct rist_peer *peer,
                               uint64_t *rate_bit_s);

#endif /* RIST_ARRIVAL_SCHEDULER_H */
