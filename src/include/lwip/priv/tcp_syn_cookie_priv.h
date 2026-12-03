/**
 * @file
 * Internal interface between the TCP input path and the SYN cookie
 * implementation. Application code only uses lwip/syn_cookie.h.
 */

/*
 * Copyright (c) 2001-2004 Swedish Institute of Computer Science.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote products
 *    derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
 * SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
 * OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
 * IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
 * OF SUCH DAMAGE.
 */

#ifndef LWIP_HDR_PRIV_TCP_SYN_COOKIE_PRIV_H
#define LWIP_HDR_PRIV_TCP_SYN_COOKIE_PRIV_H

#include "lwip/opt.h"

#if LWIP_TCP_SYN_COOKIES

#include "lwip/tcp.h"
#include "lwip/prot/tcp.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Handshake parameters recovered from an authenticated completing ACK. */
struct tcp_syn_cookie_ack {
  /* Client initial sequence number (from the original SYN). */
  u32_t client_isn;
  /* Negotiation byte in the authenticated message format (SYN_NEG_*). */
  u8_t neg;
  /* MSS quantization table index (0..7). */
  u8_t mss_idx;
  /* Non-zero when the SYN carried an MSS option; zero means the stack
   * default MSS must be restored. */
  u8_t mss_present;
};

/* Allocate a new listener lifetime value (used by tcp_listen_with_backlog). */
u32_t tcp_syn_cookie_new_lifetime(void);

/* Raw SipHash-2-4/64 evaluation (128 bit key, 2 compression and 4
 * finalization rounds). Exposed for verification against the public
 * reference vectors; not part of the application API. */
u64_t tcp_syn_cookie_siphash24(const u8_t key[TCP_SYN_COOKIE_KEY_LEN],
                               const u8_t *data, size_t len);

/* True when the listener has cookie mode enabled and a key/clock are
 * configured, i.e. cookie handling is actually active. */
int tcp_syn_cookie_listen_active(const struct tcp_pcb_listen *lpcb);

/* Handle a received SYN: build and send the SYN|ACK using only transient
 * pbufs. Returns 1 when handled, 0 when cookie mode is not active.
 * Header fields of th are in host byte order (as in tcp_listen_input). */
int tcp_syn_cookie_handle_syn(struct tcp_pcb_listen *lpcb,
                              const struct tcp_hdr *th, u16_t optlen,
                              u16_t opt1len, const u8_t *opt2);

/* Authenticate a completing ACK before any PCB is allocated.
 * Returns 1 and fills *out on success; 0 for any invalid, expired,
 * cross-domain or tampered segment. */
int tcp_syn_cookie_validate_ack(const struct tcp_pcb_listen *lpcb,
                                const struct tcp_hdr *th,
                                struct tcp_syn_cookie_ack *out);

/* Restore MSS / window scale / SACK negotiation on a freshly allocated
 * PCB. Timestamps are never enabled in cookie mode. */
void tcp_syn_cookie_apply_negotiation(struct tcp_pcb *pcb,
                                      const struct tcp_syn_cookie_ack *ack_info,
                                      const ip_addr_t *local_ip,
                                      const ip_addr_t *remote_ip);

/* Listener demultiplex entry point. A SYN is answered statelessly and NULL
 * is returned. An ACK is authenticated first; on success a fully set up
 * SYN_RCVD PCB is returned for the caller to establish (the ACK may carry
 * data or FIN). Anything invalid returns NULL without allocating state. */
struct tcp_pcb *tcp_syn_cookie_listen_input(struct tcp_pcb_listen *lpcb,
                                            const struct tcp_hdr *th,
                                            u16_t optlen, u16_t opt1len,
                                            const u8_t *opt2);

#ifdef __cplusplus
}
#endif

#endif /* LWIP_TCP_SYN_COOKIES */

#endif /* LWIP_HDR_PRIV_TCP_SYN_COOKIE_PRIV_H */
