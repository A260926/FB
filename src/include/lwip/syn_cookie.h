/**
 * @file
 * SYN cookie support for raw TCP listeners.
 *
 * A SYN cookie listener answers a SYN with a SYN|ACK whose initial server
 * sequence number carries a keyed authenticator. No connection PCB, TCP
 * segment, retransmission timer, half-open entry or backlog slot is held
 * between the SYN and the completing ACK. The ACK is authenticated before
 * any PCB is allocated, so a spoofed-source SYN flood cannot exhaust the
 * PCB/segment pools.
 *
 * Authentication domain
 * ----------------------
 * The authentication domain is the (key epoch, listener lifetime) pair.
 * Neither part is reused: setting a key (even to the same bytes again)
 * starts a new key epoch, and closing/reopening a listener starts a new
 * listener lifetime. Cookies minted for an earlier domain cannot validate
 * in the new one.
 *
 * Key and clock contract
 * ----------------------
 * The application supplies:
 *  - a high-entropy 128 bit key via tcp_syn_cookie_set_key(), and
 *  - a 32 bit time slice via tcp_syn_cookie_set_clock(); the slice advances
 *    by one every 64 seconds and is read through the registered callback.
 *
 * Within one key epoch the clock moves monotonically forward modulo 2^32
 * and advances by less than a full 2^32 slices. The application must start
 * a new key epoch before that limit is reached. The initial slice may be
 * any 32 bit value; UINT32_MAX -> 0 is a normal wraparound. Only the
 * current slice and the immediately previous slice authenticate; the full
 * 32 bit slice value, not just the few bits encoded in the cookie, is part
 * of the authenticated message. This interface cannot distinguish two
 * instants a full 2^32 slices apart that show the same 32 bit value.
 *
 * The MAC is SipHash-2-4/64. Each cookie keeps at least 24 bits of its
 * truncated tag. There is no keyless checksum, RNG seed or per-SYN stored
 * state involved.
 *
 * Mode defaults to off for every listener. Enabling the mode without a key
 * or clock installed is rejected.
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

#ifndef LWIP_HDR_SYN_COOKIE_H
#define LWIP_HDR_SYN_COOKIE_H

#include "lwip/opt.h"

#if LWIP_TCP_SYN_COOKIES

#include "lwip/ip_addr.h"
#include "lwip/err.h"

#ifdef __cplusplus
extern "C" {
#endif

struct tcp_pcb;

/** Number of bytes of the application supplied key (128 bit). */
#define TCP_SYN_COOKIE_KEY_LEN 16u

/** Clock source: returns the current 32 bit time slice.
 * The application increments it once every 64 seconds. */
typedef u32_t (*tcp_syn_cookie_clock_fn)(void *arg);

/**
 * Install the 128 bit SYN cookie key. Starting a new key epoch invalidates
 * every cookie minted under an earlier epoch, including when the new key
 * bytes equal the old ones.
 *
 * @param key pointer to exactly TCP_SYN_COOKIE_KEY_LEN bytes; must not be NULL
 * @return ERR_OK on success, ERR_ARG if key is NULL. Returns ERR_VAL when
 *         all 32 bit key epochs are exhausted: the previous key/epoch is
 *         kept in force and the authentication domain is never reused by
 *         silent wraparound.
 */
err_t tcp_syn_cookie_set_key(const u8_t key[TCP_SYN_COOKIE_KEY_LEN]);

/**
 * Install the 32 bit time slice source. The callback must return a value
 * that advances by one every 64 seconds, monotonically modulo 2^32.
 * Passing fn == NULL removes the clock; SYN cookie mode cannot be enabled
 * without one.
 *
 * @param fn clock callback, or NULL to clear
 * @param arg opaque argument passed to the callback
 */
void tcp_syn_cookie_set_clock(tcp_syn_cookie_clock_fn fn, void *arg);

/**
 * Enable or disable SYN cookie mode for a single raw TCP listener.
 * The mode is off by default. Enabling is rejected unless a key and a
 * clock have been installed and the PCB is in LISTEN state. Disabling a
 * listener that was never enabled succeeds.
 *
 * Cookies already issued stay valid for the current and previous time
 * slice of the listener's authentication domain until the listener is
 * closed or the key is replaced.
 *
 * @param pcb a listening PCB
 * @param enable 1 to enable, 0 to disable
 * @return ERR_OK on success; ERR_VAL when the PCB is not a listener or when
 *         listener lifetimes are exhausted; ERR_ARG when enabling without a
 *         configured key/clock.
 */
err_t tcp_listen_syn_cookies(struct tcp_pcb *pcb, u8_t enable);

/**
 * Return 1 if SYN cookie mode is enabled on this listening PCB.
 */
u8_t tcp_listen_syn_cookies_enabled(const struct tcp_pcb *pcb);

#ifdef __cplusplus
}
#endif

#endif /* LWIP_TCP_SYN_COOKIES */

#endif /* LWIP_HDR_SYN_COOKIE_H */
