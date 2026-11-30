/* Minimal example: estimated-arrival send scheduling.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Shows the public configuration surface and its scope:
 *   - enable the mode on a Simple-profile sender before rist_start();
 *   - give every participating non-listening data peer a positive
 *     estimated send rate in bit/s (weight is left untouched);
 *   - reject an unsupported combination explicitly (here: enabling on
 *     a Main-profile sender fails).
 *
 * A capture transport vtable is installed so the example opens no
 * network socket traffic and needs no peer process. */
#include "librist/librist.h"

#include <stdio.h>
#include <inttypes.h>
#include <string.h>

/* Accept every datagram handed to the transport; the example only
 * exercises configuration, but the vtable keeps everything on-wire-free. */
static ssize_t capture_sendto(void *opaque, int fd, const void *buf,
                              size_t len, int flags,
                              const struct sockaddr *addr,
                              socklen_t addrlen)
{
	(void)opaque; (void)fd; (void)buf; (void)flags; (void)addr; (void)addrlen;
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

static struct rist_peer *add_caller_peer(struct rist_ctx *ctx,
                                         const char *url,
                                         uint64_t rate_bit_s)
{
	struct rist_peer_config *cfg = NULL;
	struct rist_peer *peer = NULL;
	/* Parse the rist:// URL as the tools do: a non-"@" URL yields a
	 * connecting (non-listening) caller peer. */
	if (rist_parse_address2(url, &cfg) != 0 || !cfg)
		return NULL;
	cfg->weight = 1; /* independent of the arrival rate */
	if (rist_peer_create(ctx, &peer, cfg) != 0) {
		rist_peer_config_free2(&cfg);
		return NULL;
	}
	rist_peer_config_free2(&cfg);
	if (rist_peer_arrival_rate_set(ctx, peer, rate_bit_s) != 0)
		return NULL;
	return peer;
}

int main(void)
{
	struct rist_ctx *ctx = NULL;
	if (rist_sender_create(&ctx, RIST_PROFILE_SIMPLE, 0, NULL) != 0) {
		fprintf(stderr, "sender create failed\n");
		return 1;
	}

	/* Keep all I/O inside the process. */
	struct rist_transport_ops ops = {
		.opaque = NULL,
		.sendto = capture_sendto,
		.recvfrom = capture_recvfrom,
		.poll = capture_poll,
	};
	if (rist_transport_set(ctx, &ops) != 0) {
		fprintf(stderr, "transport set failed\n");
		return 1;
	}

	/* Two bonded links: a fast one and a slower, low-RTT one. */
	struct rist_peer *fast = add_caller_peer(ctx, "rist://127.0.0.1:1968",
	                                         50000000ULL);
	struct rist_peer *slow = add_caller_peer(ctx, "rist://127.0.0.1:2968",
	                                         5000000ULL);
	if (!fast || !slow) {
		fprintf(stderr, "peer setup failed\n");
		return 1;
	}

	if (rist_sender_arrival_scheduling_enable(ctx) != 0) {
		fprintf(stderr, "enabling arrival scheduling failed\n");
		return 1;
	}
	bool enabled = false;
	uint64_t rate_fast = 0, rate_slow = 0;
	rist_sender_arrival_scheduling_get(ctx, &enabled);
	rist_peer_arrival_rate_get(ctx, fast, &rate_fast);
	rist_peer_arrival_rate_get(ctx, slow, &rate_slow);
	printf("arrival scheduling enabled=%d rates=%"PRIu64",%"PRIu64" bit/s\n",
	       (int)enabled, rate_fast, rate_slow);
	if (!enabled || rate_fast != 50000000ULL || rate_slow != 5000000ULL)
		return 1;

	/* Changing the rate at runtime preserves the accumulated virtual
	 * send tail; only later sends use the new rate. */
	if (rist_peer_arrival_rate_set(ctx, slow, 8000000ULL) != 0)
		return 1;

	/* Scope check: the mode is rejected on a non-Simple sender. */
	struct rist_ctx *main_ctx = NULL;
	if (rist_sender_create(&main_ctx, RIST_PROFILE_MAIN, 0, NULL) != 0)
		return 1;
	if (rist_sender_arrival_scheduling_enable(main_ctx) == 0) {
		fprintf(stderr, "main-profile enable should have been rejected\n");
		return 1;
	}
	rist_destroy(main_ctx);

	/* A zero rate is rejected rather than silently disabling a peer. */
	if (rist_peer_arrival_rate_set(ctx, fast, 0) == 0) {
		fprintf(stderr, "zero rate should have been rejected\n");
		return 1;
	}

	rist_destroy(ctx);
	printf("arrival example OK\n");
	return 0;
}
