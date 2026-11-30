/* Estimated-arrival scheduler tests.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Registered through task_support/check.h in three groups:
 *   selection  - which peer is picked and why
 *   accounting - virtual send tails, stats, retries, lifecycle
 *   wire       - real datagrams captured through the transport vtable
 *
 * No network sockets and no sleeping: a capture transport vtable
 * records every datagram the production output path emits, and the
 * narrow internal entry rist_arrival_send_at() is replayed with
 * explicit monotonic instants. Expected routing is recomputed by an
 * independent integer ledger in this file (documented formulas only),
 * never derived from library return values beyond success/failure.
 */

#include "task_support/check.h"

#include "rist-private.h"
#include "udp-private.h"
#include "arrival-scheduler.h"
#include "proto/gre.h"
#include "proto/protocol_rtp.h"
#include "proto/rtp.h"
#include "proto/rist_time.h"
#include "librist/transport.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Independent integer ledger                                          */
/* ------------------------------------------------------------------ */

static uint64_t led_sat_mul(uint64_t a, uint64_t b)
{
	if (a != 0 && b > UINT64_MAX / a)
		return UINT64_MAX;
	return a * b;
}

static uint64_t led_sat_add(uint64_t a, uint64_t b)
{
	return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}

/* Full-precision saturated clock conversions, independently written
 * from the library but using the documented RIST_CLOCK unit. */
#define LED_TICKS_PER_MS ((uint64_t)RIST_CLOCK)

static uint64_t led_us_to_ticks(uint64_t us)
{
	uint64_t scaled = led_sat_mul(us, LED_TICKS_PER_MS);
	return scaled == UINT64_MAX ? UINT64_MAX : scaled / 1000ULL;
}

static uint64_t led_ticks_to_us(uint64_t ticks)
{
	uint64_t scaled = led_sat_mul(ticks, 1000ULL);
	return scaled == UINT64_MAX ? UINT64_MAX
	                            : scaled / LED_TICKS_PER_MS;
}

/* ceil(8 * L * 1000000 / R), saturated. Kept independent of the
 * library implementation (documented formula, own arithmetic). */
static uint64_t led_ser_us(uint64_t wire_len, uint64_t rate)
{
	uint64_t num = led_sat_mul(wire_len, 8000000ULL);
	if (num == UINT64_MAX)
		return UINT64_MAX;
	uint64_t bumped = led_sat_add(num, rate - 1);
	if (bumped == UINT64_MAX)
		return UINT64_MAX;
	return bumped / rate;
}

static uint64_t led_half_rtt_ticks(const struct rist_peer *p)
{
	uint64_t rtt = p->last_rtt ? p->last_rtt
	                           : p->config.recovery_rtt_min;
	return led_us_to_ticks(led_ticks_to_us(rtt) / 2);
}

static uint64_t led_arrival(const struct rist_peer *p, uint64_t wire_len,
                            uint64_t now)
{
	uint64_t start = p->arrival_tail > now ? p->arrival_tail : now;
	uint64_t ser = led_us_to_ticks(
		led_ser_us(wire_len, p->arrival_rate));
	return led_sat_add(led_sat_add(start, ser), led_half_rtt_ticks(p));
}

static uint64_t led_next_tail(const struct rist_peer *p, uint64_t wire_len,
                              uint64_t now)
{
	uint64_t start = p->arrival_tail > now ? p->arrival_tail : now;
	uint64_t ser = led_us_to_ticks(
		led_ser_us(wire_len, p->arrival_rate));
	return led_sat_add(start, ser);
}

/* Independent expected winner: earliest arrival, ties by peer id.
 * Peers without a configured rate do not participate. */
static struct rist_peer *led_pick(struct rist_peer *peers, size_t n,
                                  uint64_t wire_len, uint64_t now)
{
	struct rist_peer *best = NULL;
	uint64_t best_arr = UINT64_MAX;
	for (size_t i = 0; i < n; i++) {
		struct rist_peer *p = &peers[i];
		if (p->arrival_rate == 0)
			continue;
		uint64_t arr = led_arrival(p, wire_len, now);
		if (best == NULL || arr < best_arr ||
		    (arr == best_arr && p->adv_peer_id < best->adv_peer_id)) {
			best = p;
			best_arr = arr;
		}
	}
	return best;
}

/* ------------------------------------------------------------------ */
/* Capture transport                                                   */
/* ------------------------------------------------------------------ */

#define MAX_CAPTURED 64

struct captured {
	int fd;
	size_t len;
	uint16_t rtp_seq;
	uint8_t first;
	uint8_t ptype;
	uint8_t head_payload;
	uint8_t tail_payload;
};

struct capture_state {
	struct captured log[MAX_CAPTURED];
	size_t count;
	int fail_fd;         /* fd whose sendto fails, -1 = none */
	unsigned fail_left; /* datagrams still to fail on fail_fd */
	bool short_write;   /* emit a short (failing) write instead */
	bool fail_all;      /* every sendto fails regardless of fd */
};

static struct capture_state cap;

static ssize_t capture_sendto(void *opaque, int fd, const void *buf,
                              size_t len, int flags,
                              const struct sockaddr *addr,
                              socklen_t addrlen)
{
	(void)opaque; (void)flags; (void)addr; (void)addrlen;
	const unsigned char *p = buf;
	if (cap.fail_all || (cap.fail_fd == fd && cap.fail_left > 0)) {
		if (cap.fail_fd == fd && cap.fail_left > 0)
			cap.fail_left--;
		if (cap.short_write)
			return (ssize_t)(len / 2); /* short write: must be a failure */
		return -1;
	}
	if (cap.count < MAX_CAPTURED) {
		struct captured *c = &cap.log[cap.count++];
		c->fd = fd;
		c->len = len;
		c->first = p[0];
		c->ptype = p[1];
		c->rtp_seq = (uint16_t)((p[2] << 8) | p[3]);
		/* RTP header is 12 bytes; payload starts at offset 12. */
		c->head_payload = len > 12 ? p[12] : 0;
		c->tail_payload = len ? p[len - 1] : 0;
	}
	return (ssize_t)len;
}

static ssize_t capture_recvfrom(void *opaque, int fd, void *buf, size_t len,
                                int flags, struct sockaddr *addr,
                                socklen_t *addrlen)
{
	(void)opaque; (void)fd; (void)buf; (void)len; (void)flags;
	(void)addr; (void)addrlen;
	return -1;
}

static int capture_poll(void *opaque, struct pollfd *fds, int nfds,
                        int timeout_ms)
{
	(void)opaque; (void)fds; (void)nfds; (void)timeout_ms;
	return 0;
}

static const struct rist_transport_ops capture_ops = {
	.sendto = capture_sendto,
	.recvfrom = capture_recvfrom,
	.poll = capture_poll,
};

/* ------------------------------------------------------------------ */
/* Harness                                                             */
/* ------------------------------------------------------------------ */

#define NPEERS 4
#define BASE_NOW ((uint64_t)1000000000ULL) /* synthetic monotonic instant */

struct harness {
	struct rist_sender sender;
	struct rist_peer peers[NPEERS];
	unsigned char **storage;
	size_t storage_n;
	size_t storage_cap;
};

static void harness_init(struct harness *h, size_t npeers)
{
	memset(h, 0, sizeof(*h));
	memset(&cap, 0, sizeof(cap));
	cap.fail_fd = -1;

	struct rist_sender *s = &h->sender;
	s->common.profile = RIST_PROFILE_SIMPLE;
	s->common.transport = capture_ops;
	s->common.transport_active = true;
	s->arrival_scheduling = true;

	struct rist_peer *prev = NULL;
	for (size_t i = 0; i < npeers; i++) {
		struct rist_peer *p = &h->peers[i];
		p->sender_ctx = s;
		p->is_data = true;
		p->authenticated = true;
		p->sd = (int)(i + 1);
		p->address_family = AF_INET;
		p->address_len = sizeof(struct sockaddr_in);
		p->adv_flow_id = 42;
		p->adv_peer_id = (uint32_t)(i + 1); /* stable, monotonic */
		p->config.weight = 1;
		p->config.virt_dst_port = 1968;
		p->config.recovery_rtt_min = 5 * RIST_CLOCK; /* 5 ms floor */
		p->config.recovery_rtt_max = 500 * RIST_CLOCK;
		p->config.recovery_length_max = 1000;
		p->config.max_retries = 20;
		p->config.congestion_control_mode =
			RIST_CONGESTION_CONTROL_MODE_OFF;
		p->next = NULL;
		p->prev = prev;
		if (prev)
			prev->next = p;
		prev = p;
	}
	s->common.PEERS = &h->peers[0];
}

static void harness_free(struct harness *h)
{
	for (size_t i = 0; i < h->storage_n; i++)
		free(h->storage[i]);
	free(h->storage);
}

static void set_rate(struct harness *h, size_t idx, uint64_t bit_s)
{
	h->peers[idx].arrival_rate = bit_s;
}

static void set_rtt_us(struct harness *h, size_t idx, uint64_t rtt_us)
{
	/* ticks = us * (2^32 / 10^6) = us * RIST_CLOCK / 1000. */
	h->peers[idx].last_rtt =
		(rtt_us * (uint64_t)RIST_CLOCK) / 1000ULL;
}

/* Allocate a media buffer with room for the in-header framing. */
static struct rist_buffer *make_buffer(struct harness *h, size_t payload,
                                       uint16_t rtp_seq, uint8_t mark)
{
	unsigned char *store = calloc(1, RIST_MAX_PAYLOAD_OFFSET + payload);
	if (!store)
		return NULL;
	store[RIST_MAX_PAYLOAD_OFFSET] = mark;
	store[RIST_MAX_PAYLOAD_OFFSET + payload - 1] = (uint8_t)(mark ^ 0x1d);

	struct rist_buffer *b = calloc(1, sizeof(*b));
	if (!b) {
		free(store);
		return NULL;
	}
	b->data = store;
	b->size = payload;
	b->type = RIST_PAYLOAD_TYPE_DATA_RAW;
	b->seq_rtp = rtp_seq;
	if (h->storage_n == h->storage_cap) {
		size_t ncap = h->storage_cap ? h->storage_cap * 2 : 16;
		unsigned char **grown = realloc(h->storage,
		                                 ncap * sizeof(*grown));
		if (!grown) {
			free(store);
			free(b);
			return NULL;
		}
		h->storage = grown;
		h->storage_cap = ncap;
	}
	h->storage[h->storage_n++] = store;
	return b;
}

static size_t wire_len_of(size_t payload)
{
	/* Same formula as rist_arrival_wire_len() for DATA_RAW. */
	return payload + sizeof(struct rist_protocol_hdr)
	       - RIST_GRE_PROTOCOL_REDUCED_SIZE;
}

/* ------------------------------------------------------------------ */
/* selection group                                                     */
/* ------------------------------------------------------------------ */

static int sel_fast_but_far_vs_slow_but_close(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 100000000ULL); /* 100 Mbit/s, high latency */
	set_rate(&h, 1, 1000000ULL);   /* 1 Mbit/s, low latency */
	set_rtt_us(&h, 0, 100000);     /* 100 ms */
	set_rtt_us(&h, 1, 1000);       /* 1 ms */

	struct rist_buffer *b = make_buffer(&h, 1316, 100, 0x47);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);

	/* Independent ledger: slow link's serialization (~10.6 ms) plus
	 * 0.5 ms one-way still beats 50 ms one-way on the fast link. */
	struct rist_peer *expect = led_pick(h.peers, 2, L, BASE_NOW);
	TASK_CHECK(expect == &h.peers[1]);
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 100, L,
	                                              BASE_NOW);
	TASK_CHECK(got == &h.peers[1]);
	TASK_CHECK(cap.count == 1 && cap.log[0].fd == h.peers[1].sd);
	harness_free(&h);
	free(b);
	return 0;
}

static int sel_short_and_long_packets(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL); /* 10 Mbit/s */
	set_rate(&h, 1, 2000000ULL);   /* 2 Mbit/s */
	set_rtt_us(&h, 0, 20000);
	set_rtt_us(&h, 1, 20000);      /* equal RTT, rate decides */

	uint64_t now = BASE_NOW;
	uint16_t seq = 200;
	const size_t sizes[] = { 20, 1316, 20, 1316, 1316, 1316 };
	for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
		struct rist_buffer *b = make_buffer(&h, sizes[k], seq++,
		                                    (uint8_t)(0x40 + k));
		TASK_CHECK(b != NULL);
		size_t L = wire_len_of(b->size);
		/* Snapshot the ledger's prediction for every tail first. */
		uint64_t expect_tail[2];
		for (size_t i = 0; i < 2; i++)
			expect_tail[i] = h.peers[i].arrival_tail;
		struct rist_peer *expect = led_pick(h.peers, 2, L, now);
		expect_tail[expect - h.peers] = led_next_tail(expect, L, now);

		struct rist_peer *got = rist_arrival_send_at(&h.sender, b,
		                                              b->seq_rtp, L, now);
		TASK_CHECK(got == expect);
		for (size_t i = 0; i < 2; i++)
			TASK_CHECK(h.peers[i].arrival_tail == expect_tail[i]);
		now += 500000ULL; /* replay time advances 500 ms between packets */
		free(b);
	}
	harness_free(&h);
	return 0;
}

static int sel_backlog_changes_path(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 1000000ULL);
	set_rtt_us(&h, 0, 4000);
	set_rtt_us(&h, 1, 4000);

	/* Replay tightly spaced big packets with no clock advance: the
	 * slow link's tail backs up until the fast link becomes earlier. */
	size_t L = wire_len_of(1316);
	bool saw_fast = false, saw_slow = false, flipped = false;
	struct rist_peer *prev = NULL;
	for (unsigned k = 0; k < 12; k++) {
		struct rist_buffer *b = make_buffer(&h, 1316,
		                                    (uint16_t)(300 + k), 0x55);
		TASK_CHECK(b != NULL);
		struct rist_peer *expect = led_pick(h.peers, 2, L, BASE_NOW);
		struct rist_peer *got = rist_arrival_send_at(&h.sender, b,
		                                              300 + k, L,
		                                              BASE_NOW);
		TASK_CHECK(got == expect);
		if (got == &h.peers[0]) saw_fast = true;
		if (got == &h.peers[1]) saw_slow = true;
		if (prev && got != prev) flipped = true;
		prev = got;
		free(b);
	}
	TASK_CHECK(saw_fast && saw_slow && flipped);
	harness_free(&h);
	return 0;
}

static int sel_same_instant_tie_uses_peer_id(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 5000000ULL);
	set_rate(&h, 1, 5000000ULL); /* identical rates */
	set_rtt_us(&h, 0, 10000);
	set_rtt_us(&h, 1, 10000);    /* identical RTT */

	struct rist_buffer *b = make_buffer(&h, 1000, 400, 0x63);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	struct rist_peer *expect = led_pick(h.peers, 2, L, BASE_NOW);
	TASK_CHECK(expect == &h.peers[0]); /* lower stable id wins */
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 400, L,
	                                              BASE_NOW);
	TASK_CHECK(got == &h.peers[0]);

	/* Second packet: tails are still equal (same serialization on both
	 * paths, winner's tail moved only once), so the tie now breaks by
	 * arrival against the advanced tail - peer 1 must win. */
	struct rist_buffer *b2 = make_buffer(&h, 1000, 401, 0x64);
	TASK_CHECK(b2 != NULL);
	struct rist_peer *got2 = rist_arrival_send_at(&h.sender, b2, 401, L,
	                                               BASE_NOW);
	TASK_CHECK(got2 == &h.peers[1]);
	harness_free(&h);
	free(b); free(b2);
	return 0;
}

static int sel_failure_reroutes_same_seq(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 10000000ULL);
	set_rtt_us(&h, 0, 1000);
	set_rtt_us(&h, 1, 1000);

	cap.fail_fd = h.peers[0].sd;
	cap.fail_left = 1;

	struct rist_buffer *b = make_buffer(&h, 500, 500, 0x77);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	/* Peer 0 would win the tie (lower id) but fails; peer 1 carries
	 * the same sequence number and payload. */
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 500, L,
	                                              BASE_NOW);
	TASK_CHECK(got == &h.peers[1]);
	TASK_CHECK(cap.count == 1);
	TASK_CHECK(cap.log[0].fd == h.peers[1].sd);
	TASK_CHECK(cap.log[0].rtp_seq == 500);
	/* Failed peer forms no debt (lazy arming only happens on an
	 * accepted send); winner's tail advanced. */
	TASK_CHECK(h.peers[0].arrival_armed == false);
	TASK_CHECK(h.peers[0].arrival_tail == 0);
	TASK_CHECK(h.peers[1].arrival_armed == true);
	TASK_CHECK(h.peers[1].arrival_tail != BASE_NOW);
	/* No success stat on the failed peer. */
	TASK_CHECK(h.peers[0].stats_sender_instant.sent == 0);
	TASK_CHECK(h.peers[1].stats_sender_instant.sent == 1);
	harness_free(&h);
	free(b);
	return 0;
}

static int sel_all_fail_no_busy_wait(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 10000000ULL);
	set_rtt_us(&h, 0, 1000);
	set_rtt_us(&h, 1, 1000);

	cap.fail_all = true;
	struct rist_buffer *b = make_buffer(&h, 500, 600, 0x88);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 600, L,
	                                              BASE_NOW);
	TASK_CHECK(got == NULL);                 /* returns promptly */
	TASK_CHECK(cap.count == 0);              /* nothing captured */
	TASK_CHECK(h.peers[0].stats_sender_instant.sent == 0);
	TASK_CHECK(h.peers[1].stats_sender_instant.sent == 0);
	/* No datagram was accepted, so no peer ever formed debt: tails
	 * stay uninitialized instead of banking idle credit. */
	TASK_CHECK(h.peers[0].arrival_armed == false);
	TASK_CHECK(h.peers[1].arrival_armed == false);
	TASK_CHECK(h.peers[0].arrival_tail == 0);
	TASK_CHECK(h.peers[1].arrival_tail == 0);
	harness_free(&h);
	free(b);
	return 0;
}

static int sel_rtt_floor_when_no_sample(void)
{
	/* No last_rtt on either peer: the scheduler must use
	 * recovery_rtt_min, so a peer with a smaller floor wins a tie. */
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 10000000ULL);
	h.peers[0].last_rtt = 0;
	h.peers[1].last_rtt = 0;
	h.peers[0].config.recovery_rtt_min = 20 * RIST_CLOCK; /* 20 ms */
	h.peers[1].config.recovery_rtt_min = 5 * RIST_CLOCK;  /* 5 ms */

	struct rist_buffer *b = make_buffer(&h, 1000, 650, 0x5e);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	struct rist_peer *expect = led_pick(h.peers, 2, L, BASE_NOW);
	TASK_CHECK(expect == &h.peers[1]); /* lower RTT floor */
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 650, L,
	                                              BASE_NOW);
	TASK_CHECK(got == &h.peers[1]);
	harness_free(&h);
	free(b);
	return 0;
}

/* ------------------------------------------------------------------ */
/* accounting group                                                    */
/* ------------------------------------------------------------------ */
static int acc_tails_follow_ledger(void)
{
	struct harness h;
	harness_init(&h, 3);
	set_rate(&h, 0, 20000000ULL);
	set_rate(&h, 1, 5000000ULL);
	set_rate(&h, 2, 1000000ULL);
	set_rtt_us(&h, 0, 3000);
	set_rtt_us(&h, 1, 9000);
	set_rtt_us(&h, 2, 15000);

	uint64_t now = BASE_NOW;
	uint64_t ledger_tail[3] = { 0, 0, 0 };
	for (unsigned k = 0; k < 10; k++) {
		size_t payload = (k % 2) ? 1316 : 100;
		struct rist_buffer *b = make_buffer(&h, payload,
		                                    (uint16_t)(700 + k), 0x31);
		TASK_CHECK(b != NULL);
		size_t L = wire_len_of(payload);
		struct rist_peer *expect = led_pick(h.peers, 3, L, now);
		struct rist_peer *got = rist_arrival_send_at(&h.sender, b,
		                                              700 + k, L, now);
		TASK_CHECK(got == expect);
		for (size_t i = 0; i < 3; i++) {
			if (&h.peers[i] == got) {
				uint64_t base = ledger_tail[i] > now ? ledger_tail[i] : now;
				ledger_tail[i] = led_sat_add(base,
					led_us_to_ticks(led_ser_us(L,
						h.peers[i].arrival_rate)));
			}
			TASK_CHECK(h.peers[i].arrival_tail == ledger_tail[i]);
		}
		now += led_us_to_ticks(1234);
		free(b);
	}
	/* Success stats only moved on peers that actually sent. */
	unsigned total_sent = 0;
	for (size_t i = 0; i < 3; i++)
		total_sent += h.peers[i].stats_sender_instant.sent;
	TASK_CHECK(total_sent == 10);
	harness_free(&h);
	return 0;
}

static int acc_rate_change_keeps_tail(void)
{
	struct harness h;
	harness_init(&h, 1);
	set_rate(&h, 0, 1000000ULL);
	set_rtt_us(&h, 0, 2000);

	struct rist_buffer *b = make_buffer(&h, 1316, 800, 0x44);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 800, L,
	                                              BASE_NOW);
	TASK_CHECK(got == &h.peers[0]);
	uint64_t tail_before = h.peers[0].arrival_tail;

	/* Runtime rate change: existing tail survives, later serialization
	 * uses the new rate. */
	h.peers[0].arrival_rate = 100000000ULL;
	TASK_CHECK(h.peers[0].arrival_tail == tail_before);

	struct rist_buffer *b2 = make_buffer(&h, 1316, 801, 0x45);
	TASK_CHECK(b2 != NULL);
	got = rist_arrival_send_at(&h.sender, b2, 801, L, BASE_NOW);
	TASK_CHECK(got == &h.peers[0]);
	/* New increment is the fast-rate serialization on the old tail. */
	uint64_t ser_fast = led_us_to_ticks(led_ser_us(L, 100000000ULL));
	TASK_CHECK(h.peers[0].arrival_tail ==
	           led_sat_add(tail_before, ser_fast));
	harness_free(&h);
	free(b); free(b2);
	return 0;
}

static int acc_overflow_saturates(void)
{
	struct harness h;
	harness_init(&h, 2);
	/* Pathologically small rate and huge datagram: serialization must
	 * saturate instead of wrapping and reversing the ordering. */
	set_rate(&h, 0, 1ULL);
	set_rate(&h, 1, 1ULL);
	set_rtt_us(&h, 0, 1000);
	set_rtt_us(&h, 1, 1000);

	size_t huge = SIZE_MAX;
	uint64_t ser = led_ser_us(huge, 1);
	TASK_CHECK(ser == UINT64_MAX);

	/* send_at with a maximum packet still completes and, on a tie,
	 * picks the stable lower peer id. */
	struct rist_buffer *b = make_buffer(&h, RIST_MAX_PACKET_SIZE - 32,
	                                    850, 0x46);
	TASK_CHECK(b != NULL);
	/* Override wire length to the saturated case directly through the
	 * narrow entry (its contract accepts any L). */
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 850, huge,
	                                              BASE_NOW);
	TASK_CHECK(got == &h.peers[0]);
	TASK_CHECK(h.peers[0].arrival_tail == UINT64_MAX);
	harness_free(&h);
	free(b);
	return 0;
}

static int acc_peer_down_and_recovery(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 10000000ULL);
	set_rtt_us(&h, 0, 1000);
	set_rtt_us(&h, 1, 1000);

	struct rist_buffer *b = make_buffer(&h, 1000, 900, 0x51);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	TASK_CHECK(rist_arrival_send_at(&h.sender, b, 900, L, BASE_NOW)
	           == &h.peers[0]);
	uint64_t backed_up = h.peers[0].arrival_tail;
	TASK_CHECK(backed_up != BASE_NOW);

	/* Peer 0 loses authentication: state is discarded and it leaves
	 * the candidate set. */
	h.peers[0].authenticated = false;
	struct rist_buffer *b2 = make_buffer(&h, 1000, 901, 0x52);
	TASK_CHECK(b2 != NULL);
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b2, 901, L,
	                                              BASE_NOW);
	TASK_CHECK(got == &h.peers[1]);
	TASK_CHECK(h.peers[0].arrival_armed == false);

	/* Re-authenticate much later: tail restarts at the current
	 * instant - no inherited debt, no banked idle credit. The hook
	 * uses the production monotonic clock, so bracket it. */
	uint64_t t_before = timestampNTP_u64();
	rist_peer_authenticate(&h.peers[0]);
	uint64_t t_after = timestampNTP_u64();
	TASK_CHECK(h.peers[0].arrival_tail >= t_before);
	TASK_CHECK(h.peers[0].arrival_tail <= t_after);
	TASK_CHECK(h.peers[0].arrival_armed == true);
	/* The fresh tail is based on the live clock and therefore
	 * unrelated to the small synthetic debt formed earlier. */
	TASK_CHECK(h.peers[0].arrival_tail > backed_up);

	/* Dead peer path: judged unusable drops state as well. */
	h.peers[0].dead = true;
	h.peers[0].dead_since = 0;
	h.peers[0].recovery_buffer_ticks = 1000000;
	uint64_t later = BASE_NOW + led_us_to_ticks(100000);
	struct rist_buffer *b3 = make_buffer(&h, 1000, 902, 0x53);
	TASK_CHECK(b3 != NULL);
	got = rist_arrival_send_at(&h.sender, b3, 902, L, later);
	TASK_CHECK(got == &h.peers[1]);
	TASK_CHECK(h.peers[0].arrival_armed == false);
	harness_free(&h);
	free(b); free(b2); free(b3);
	return 0;
}

static int acc_retransmission_charges_requester(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 100000000ULL);
	set_rate(&h, 1, 1000000ULL);
	set_rtt_us(&h, 0, 50000);
	set_rtt_us(&h, 1, 50000);

	/* Minimal sender retry ring so the production dequeue path runs.
	 * The Simple-profile seq index is 16-bit RTP domain; size the ring
	 * to UINT16_SIZE+1 so a real RTP sequence (950) indexes in range. */
	struct rist_sender *s = &h.sender;
	s->sender_queue_max = UINT16_SIZE;
	s->sender_queue = calloc(UINT16_SIZE, sizeof(*s->sender_queue));
	s->seq_index = calloc(UINT16_SIZE, sizeof(*s->seq_index));
	s->sender_retry_queue = calloc(64, sizeof(*s->sender_retry_queue));
	s->sender_retry_queue_size = 64;
	s->sender_retry_queue_write_index = 1;
	s->sender_retry_queue_read_index = 0;
	TASK_CHECK(s->sender_queue && s->seq_index && s->sender_retry_queue);

	struct rist_peer *requester = &h.peers[1]; /* slow link */
	requester->peer_data = requester;

	unsigned char *store = calloc(1, RIST_MAX_PAYLOAD_OFFSET + 1316);
	TASK_CHECK(store != NULL);
	store[RIST_MAX_PAYLOAD_OFFSET] = 0x66;
	store[RIST_MAX_PAYLOAD_OFFSET + 1315] = 0x69;
	struct rist_buffer *buf = calloc(1, sizeof(*buf));
	TASK_CHECK(buf != NULL);
	buf->data = store;
	buf->size = 1316;
	buf->type = RIST_PAYLOAD_TYPE_DATA_RAW;
	buf->seq_rtp = 950;
	s->sender_queue[7] = buf;
	s->seq_index[(uint16_t)950] = 7;

	s->sender_retry_queue[1].peer = requester;
	s->sender_retry_queue[1].seq = 950;
	s->sender_retry_queue[1].insert_time = timestampNTP_u64();
	s->sender_retry_queue[1].active = true;
	s->sender_retry_queue_write_index = 2;

	uint64_t t_before = timestampNTP_u64();
	ssize_t sent = rist_retry_dequeue(s);
	uint64_t t_after = timestampNTP_u64();
	TASK_CHECK(sent > 0);
	/* The retry stays addressed to the requester even though peer 0
	 * would be the balancer's primary pick. */
	TASK_CHECK(cap.count == 1 && cap.log[0].fd == requester->sd);
	TASK_CHECK(cap.log[0].rtp_seq == 950);
	TASK_CHECK(requester->stats_sender_instant.retrans == 1);
	/* Same physical link: the requester's virtual tail advanced by the
	 * serialization of the retransmitted datagram, starting at the
	 * current instant (it had no prior debt). */
	size_t L = wire_len_of(1316);
	uint64_t ser = led_us_to_ticks(
		led_ser_us(L, requester->arrival_rate));
	TASK_CHECK(requester->arrival_tail >= led_sat_add(t_before, ser));
	TASK_CHECK(requester->arrival_tail <= led_sat_add(t_after, ser));
	/* Primary peer's debt is untouched by the retry. */
	TASK_CHECK(h.peers[0].arrival_tail == 0);

	free(store);
	free(buf);
	free(s->sender_queue);
	free(s->seq_index);
	free(s->sender_retry_queue);
	harness_free(&h);
	return 0;
}

/* ------------------------------------------------------------------ */
/* wire group                                                          */
/* ------------------------------------------------------------------ */

static int wire_real_datagram_fields(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 2000000ULL);
	set_rtt_us(&h, 0, 4000);
	set_rtt_us(&h, 1, 4000);

	struct rist_buffer *b = make_buffer(&h, 1316, 0xABCD, 0x47);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	struct rist_peer *expect = led_pick(h.peers, 2, L, BASE_NOW);
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 0xABCD, L,
	                                              BASE_NOW);
	TASK_CHECK(got == expect);
	TASK_CHECK(cap.count == 1);
	const struct captured *c = &cap.log[0];
	TASK_CHECK(c->fd == expect->sd);
	TASK_CHECK(c->len == L);
	TASK_CHECK(c->first == 0x80);            /* RTP version 2 */
	TASK_CHECK(c->ptype == RTP_PTYPE_MPEGTS);/* 33 */
	TASK_CHECK(c->rtp_seq == 0xABCD);
	TASK_CHECK(c->head_payload == 0x47);
	TASK_CHECK(c->tail_payload == (0x47 ^ 0x1d));
	TASK_CHECK(expect->stats_sender_instant.sent == 1);
	TASK_CHECK(expect->stats_sender_instant.sent_bytes == L);
	harness_free(&h);
	free(b);
	return 0;
}

static int wire_short_write_is_failure(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 10000000ULL);
	set_rtt_us(&h, 0, 1000);
	set_rtt_us(&h, 1, 1000);

	cap.fail_fd = h.peers[0].sd;
	cap.fail_left = 1;
	cap.short_write = true;

	struct rist_buffer *b = make_buffer(&h, 800, 1100, 0x48);
	TASK_CHECK(b != NULL);
	size_t L = wire_len_of(b->size);
	struct rist_peer *got = rist_arrival_send_at(&h.sender, b, 1100, L,
	                                              BASE_NOW);
	/* Short write on peer 0 counts as failure: rerouted to peer 1. */
	TASK_CHECK(got == &h.peers[1]);
	TASK_CHECK(h.peers[0].stats_sender_instant.sent == 0);
	TASK_CHECK(h.peers[1].stats_sender_instant.sent == 1);
	TASK_CHECK(cap.log[0].rtp_seq == 1100);
	harness_free(&h);
	free(b);
	return 0;
}

static int wire_production_entry_uses_scheduler(void)
{
	/* The production sender-thread entry (no explicit now) must route
	 * through the same narrow function and produce a real datagram. */
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 1000000ULL);
	set_rtt_us(&h, 0, 10000);
	set_rtt_us(&h, 1, 10000);
	h.sender.common.seq = 0;

	struct rist_buffer *b = make_buffer(&h, 1316, 1200, 0x49);
	TASK_CHECK(b != NULL);
	rist_sender_send_data_balanced(&h.sender, b);
	TASK_CHECK(cap.count == 1);
	TASK_CHECK(cap.log[0].rtp_seq == 1200);
	TASK_CHECK(cap.log[0].head_payload == 0x49);
	/* A tail was formed on whichever peer sent. */
	bool moved = false;
	for (size_t i = 0; i < 2; i++)
		moved = moved || h.peers[i].arrival_tail != 0;
	TASK_CHECK(moved);
	harness_free(&h);
	free(b);
	return 0;
}

static int wire_duplicate_mirror_is_excluded(void)
{
	/* Through the production balancer entry: a DUPLICATE-weight peer
	 * still receives its mirror copy but never joins primary
	 * competition and never accumulates virtual-tail debt. */
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 10000000ULL);
	set_rtt_us(&h, 0, 1000);
	set_rtt_us(&h, 1, 1000);
	h.peers[1].config.weight = RIST_PEER_WEIGHT_DUPLICATE;
	h.peers[1].arrival_rate = 0;
	h.sender.common.seq = 0;

	struct rist_buffer *b = make_buffer(&h, 600, 1300, 0x4a);
	TASK_CHECK(b != NULL);
	rist_sender_send_data_balanced(&h.sender, b);

	/* Exactly two datagrams: one primary (peer 0) and one mirror
	 * copy (peer 1), both carrying the same RTP sequence. */
	TASK_CHECK(cap.count == 2);
	TASK_CHECK(cap.log[0].rtp_seq == 1300);
	TASK_CHECK(cap.log[1].rtp_seq == 1300);
	int sd0 = h.peers[0].sd, sd1 = h.peers[1].sd;
	TASK_CHECK((cap.log[0].fd == sd0 && cap.log[1].fd == sd1) ||
	           (cap.log[1].fd == sd0 && cap.log[0].fd == sd1));
	/* Mirror carries no scheduler debt; primary tail advanced. */
	TASK_CHECK(h.peers[1].arrival_armed == false);
	TASK_CHECK(h.peers[1].arrival_tail == 0);
	TASK_CHECK(h.peers[0].arrival_tail != 0);
	TASK_CHECK(h.peers[0].stats_sender_instant.sent == 1);
	harness_free(&h);
	free(b);
	return 0;
}

static int sel_rejects_unsupported_combinations(void)
{
	struct harness h;
	harness_init(&h, 2);
	set_rate(&h, 0, 10000000ULL);
	set_rate(&h, 1, 10000000ULL);

	/* Baseline validates. */
	TASK_CHECK(rist_arrival_validate_context(&h.sender) == 0);

	/* Listening peers are explicitly out of scope. */
	h.peers[0].listening = true;
	TASK_CHECK(rist_arrival_validate_peer(&h.peers[0]) < 0);
	h.peers[0].listening = false;

	/* Encryption must be disabled. */
	h.peers[0].config.key_size = 128;
	TASK_CHECK(rist_arrival_validate_peer(&h.peers[0]) < 0);
	h.peers[0].config.key_size = 0;
	h.peers[0].config.secret[0] = 'x';
	TASK_CHECK(rist_arrival_validate_peer(&h.peers[0]) < 0);
	h.peers[0].config.secret[0] = '\0';

	/* Compression must be disabled. */
	h.peers[0].compression = true;
	TASK_CHECK(rist_arrival_validate_peer(&h.peers[0]) < 0);
	h.peers[0].compression = false;

	/* Simulated loss must be disabled. */
	h.sender.simulate_loss = true;
	TASK_CHECK(rist_arrival_validate_context(&h.sender) < 0);
	h.sender.simulate_loss = false;

	/* A participating peer without a positive rate blocks enabling. */
	h.peers[1].arrival_rate = 0;
	TASK_CHECK(rist_arrival_validate_context(&h.sender) < 0);
	h.peers[1].arrival_rate = 10000000ULL;

	/* Non-Simple profiles are rejected. */
	h.sender.common.profile = RIST_PROFILE_MAIN;
	TASK_CHECK(rist_arrival_validate_context(&h.sender) < 0);
	h.sender.common.profile = RIST_PROFILE_SIMPLE;
	TASK_CHECK(rist_arrival_validate_context(&h.sender) == 0);
	harness_free(&h);
	return 0;
}

/* ------------------------------------------------------------------ */
/* Registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
	{ "selection", "fast_but_far_vs_slow_but_close",
	  sel_fast_but_far_vs_slow_but_close },
	{ "selection", "short_and_long_packets", sel_short_and_long_packets },
	{ "selection", "backlog_changes_path", sel_backlog_changes_path },
	{ "selection", "same_instant_tie_uses_peer_id",
	  sel_same_instant_tie_uses_peer_id },
	{ "selection", "failure_reroutes_same_seq",
	  sel_failure_reroutes_same_seq },
	{ "selection", "all_fail_no_busy_wait", sel_all_fail_no_busy_wait },
	{ "selection", "rtt_floor_when_no_sample",
	  sel_rtt_floor_when_no_sample },
	{ "selection", "rejects_unsupported_combinations",
	  sel_rejects_unsupported_combinations },

	{ "accounting", "tails_follow_ledger", acc_tails_follow_ledger },
	{ "accounting", "rate_change_keeps_tail", acc_rate_change_keeps_tail },
	{ "accounting", "overflow_saturates", acc_overflow_saturates },
	{ "accounting", "peer_down_and_recovery", acc_peer_down_and_recovery },
	{ "accounting", "retransmission_charges_requester",
	  acc_retransmission_charges_requester },

	{ "wire", "real_datagram_fields", wire_real_datagram_fields },
	{ "wire", "short_write_is_failure", wire_short_write_is_failure },
	{ "wire", "production_entry_uses_scheduler",
	  wire_production_entry_uses_scheduler },
	{ "wire", "duplicate_mirror_is_excluded",
	  wire_duplicate_mirror_is_excluded },
};

const size_t task_case_count =
	sizeof(task_cases) / sizeof(task_cases[0]);
