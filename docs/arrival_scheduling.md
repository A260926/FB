# Estimated-arrival send scheduling

## Problem

A sender bonded over several RIST links normally rotates primary media
across its data peers by `weight`. When the links differ a lot in
throughput and round-trip time, weight rotation does not minimize the
time at which each datagram actually reaches the receiver: a slow or
backed-up link can be picked while another path would deliver the same
datagram earlier.

Estimated-arrival scheduling is an **optional** sender mode that picks
the eligible peer with the earliest *estimated time of arrival* for
every primary media datagram. When the mode is not enabled the legacy
weight-balancing behavior is unchanged.

## Public configuration interface

All declarations are in `librist/arrival.h`, included by
`librist/librist.h`.

| Call | Purpose |
| --- | --- |
| `rist_sender_arrival_scheduling_enable(ctx)` | Enable the mode on a sender, before `rist_start()` |
| `rist_sender_arrival_scheduling_get(ctx, &enabled)` | Query whether the mode is active |
| `rist_peer_arrival_rate_set(ctx, peer, rate_bit_s)` | Set a peer's estimated send rate in **bit/s** (must be > 0); this is independent of `weight` |
| `rist_peer_arrival_rate_get(ctx, peer, &rate_bit_s)` | Read the configured rate |

Typical order of operations, all before `rist_start()`:

```c
struct rist_ctx *ctx;
rist_sender_create(&ctx, RIST_PROFILE_SIMPLE, 0, logging);
/* ... install a transport, add peers ... */
for (each participating peer)
    rist_peer_arrival_rate_set(ctx, peer, estimated_bit_s);
rist_sender_arrival_scheduling_enable(ctx);
rist_start(ctx);
```

The rate may also be changed while running: the already-formed virtual
send tail is preserved and only later serialization estimates use the
new rate.

## Selection rule

For each primary media datagram, every eligible peer is scored with:

```
serialization_us = ceil(8 * L * 1000000 / R)
arrival          = max(now, F) + serialization_us + half_rtt_us
```

* `L` — on-wire datagram length in bytes (including the Simple-profile
  reduced/RTP framing, not just the application payload).
* `R` — the peer's configured estimated rate, bit/s.
* `F` — the peer's virtual send tail: the time at which every datagram
  already accepted on that link will have finished serializing.
* `half_rtt_us` — half of the most recent valid RTT sample, rounded
  down. A peer without an RTT sample uses its configured
  `recovery_rtt_min`.

The earliest arrival wins; exact ties are broken by the stable,
monotonic peer id. All internal time accounting is integer
microseconds on the library monotonic clock, and every multiplication
and addition saturates at `UINT64_MAX` instead of wrapping, so an
overflow can never reverse an ordering.

The virtual tail `F` only advances **after the transport accepts the
full datagram**:

```
F = max(now, F) + serialization_us
```

## Send failures, retransmissions and mirrors

* If the chosen peer rejects the datagram, that peer is not retried for
  the datagram and its tail/statistics do not move; another eligible
  peer carries the **same sequence number and payload**. If every peer
  fails, the ordinary send-failure handling applies (no busy waiting).
* A short write is treated as a failure and never increments success
  statistics; negative transport results stay signed and cannot be
  mistaken for a large successful `size_t`.
* A media retransmission requested by a receiver still goes to the
  requesting peer — the scheduler never reroutes it — but because it
  occupies the same physical link it advances that peer's tail. Protocol
  control traffic carries no media debt.
* Peers whose `weight` is `RIST_PEER_WEIGHT_DUPLICATE` keep receiving
  their mirror copies, never join the primary competition, and never
  affect the primary peers' tails.

## Supported scope

The mode is deliberately narrow and unsupported combinations are
rejected explicitly (at enable time, peer creation and start):

* Simple profile senders only.
* Authenticated, non-listening, unicast data peers only. Listener
  parent/child trees and multicast keep their existing behavior.
* No encryption (PSK/SRP), no payload compression, no simulated loss.
* Every participating peer needs a positive rate before `rist_start()`.

When a peer loses authentication, is judged unusable, or is removed,
its scheduling state is discarded. If it later becomes eligible again
its tail starts at the current instant: it does not inherit the old
peer's debt and cannot accumulate idle send credit.

See `examples/arrival_scheduler.c` for a small runnable example and
`test/arrival_scheduler.c` for the deterministic, network-free
selection/accounting/wire tests.
