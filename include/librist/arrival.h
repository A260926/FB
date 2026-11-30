/*
 * Copyright © 2026 VideoLAN and librist authors
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#ifndef LIBRIST_ARRIVAL_H
#define LIBRIST_ARRIVAL_H

#include "common.h"
#include "headers.h"

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

struct rist_ctx;
struct rist_peer;

/**
 * @file arrival.h
 *
 * Estimated-arrival send scheduling (EAT scheduling).
 *
 * By default a RIST sender load-balances primary media across its
 * eligible data peers strictly by the configured @c weight. When the
 * bonded links differ substantially in throughput and round-trip time,
 * weight rotation alone does not minimize the time at which each
 * datagram actually reaches the receiver.
 *
 * Enabling arrival scheduling makes the sender pick, for every primary
 * media datagram, the eligible peer with the earliest estimated time
 * of arrival:
 *
 *   serialize_us = ceil(8 * L * 1000000 / R)
 *   arrival      = max(now, F) + serialize_us + half_rtt_us
 *
 * where L is the on-wire datagram length in bytes, R the peer's
 * configured estimated send rate in bit/s, F that peer's virtual send
 * tail (the time at which every datagram already accepted on that link
 * will have finished serializing), and half_rtt_us is half of the
 * peer's most recent valid RTT sample (recovery_rtt_min is used until a
 * sample exists). Ties are broken by the stable, monotonically
 * increasing peer id.
 *
 * The rate is an estimate used only for scheduling: it does not change
 * @c weight, does not pace the sender, and never blocks.
 *
 * Scope and limitations (unsupported combinations are rejected
 * explicitly):
 *  - Simple profile senders only.
 *  - Authenticated, non-listening, unicast data peers only. Listener
 *    parent/child trees and multicast senders keep their existing
 *    behavior.
 *  - Encryption (PSK/SRP), payload compression and simulated loss must
 *    be disabled.
 *  - Peers whose @c weight is RIST_PEER_WEIGHT_DUPLICATE keep
 *    receiving their mirror copies but never compete for primary
 *    traffic and never influence the primary peers' send tails.
 *  - The mode must be enabled, and every participating peer must have a
 *    positive rate configured, before rist_start().
 *
 * All time accounting is internal integer microseconds on the same
 * monotonic clock the rest of the library uses; arithmetic saturates
 * rather than wrapping. When the mode is not enabled the legacy
 * weighted balancing behavior is unchanged.
 */

/**
 * @brief Enable estimated-arrival send scheduling on a sender.
 *
 * Must be called after rist_sender_create() but before rist_start()
 * and before any peer has been added to the context.
 *
 * @param ctx RIST sender context
 * @return 0 on success, -1 on error (null/wrong-role context, already
 *         started, peers already present, or unsupported profile).
 */
RIST_API int rist_sender_arrival_scheduling_enable(struct rist_ctx *ctx);

/**
 * @brief Query whether estimated-arrival scheduling is enabled.
 *
 * @param ctx RIST sender context
 * @param[out] enabled set to true when the mode is active
 * @return 0 on success, -1 on error.
 */
RIST_API int rist_sender_arrival_scheduling_get(const struct rist_ctx *ctx,
                                                bool *enabled);

/**
 * @brief Set the estimated send rate of a peer for arrival scheduling.
 *
 * @a rate_bit_s is the estimated egress rate of the physical link in
 * bit/s and must be strictly positive. This is independent of
 * @c weight, which is left untouched. The rate only affects
 * serialization estimates for datagrams sent after the call; the
 * peer's already-accumulated virtual send tail is preserved, so
 * changing the rate at runtime never re-orders in-flight debt.
 *
 * Call while holding no library lock. The call takes the context
 * peerlist lock itself, matching the other peer setters. Allowed
 * before and after rist_start(). A zero rate on a participating peer
 * at enable time makes rist_sender_arrival_scheduling_enable() fail.
 *
 * @param ctx RIST sender context
 * @param peer the data peer to configure
 * @param rate_bit_s estimated send rate, bit/s, must be > 0
 * @return 0 on success, -1 on error.
 */
RIST_API int rist_peer_arrival_rate_set(struct rist_ctx *ctx,
                                        struct rist_peer *peer,
                                        uint64_t rate_bit_s);

/**
 * @brief Read back the configured estimated send rate of a peer.
 *
 * @param ctx RIST sender context
 * @param peer the data peer to query
 * @param[out] rate_bit_s configured rate in bit/s (0 when never set)
 * @return 0 on success, -1 on error.
 */
RIST_API int rist_peer_arrival_rate_get(const struct rist_ctx *ctx,
                                        const struct rist_peer *peer,
                                        uint64_t *rate_bit_s);

#ifdef __cplusplus
}
#endif

#endif /* LIBRIST_ARRIVAL_H */
