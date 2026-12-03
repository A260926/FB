/**
 * @file
 * SYN cookie implementation for raw TCP listeners.
 *
 * See lwip/syn_cookie.h for the key/clock/lifetime contract.
 *
 * On a SYN, only the pbuf(s) needed to build and send the SYN|ACK are
 * allocated: no connection PCB, TCP segment, retransmission timer,
 * half-open table entry or backlog slot is consumed. The completing ACK is
 * authenticated before any PCB is allocated.
 *
 * ISN / cookie layout
 * -------------------
 * The 32 bit server initial sequence number is:
 *   bits 31..24: negotiation byte (mss index 3, wscale code 4, sack 1)
 *   bits 23..0 : low 24 bits of the SipHash-2-4 tag (>= 24 bit MAC)
 * The full 32 bit time slice, the key epoch and the listener lifetime are
 * not encoded in the ISN; they are part of the authenticated message, so
 * validation recomputes the tag for both acceptable slices (current and
 * previous) and compares the whole ISN. A tampered negotiation byte fails
 * the tag check as well, because the same byte is hashed.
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

#include "lwip/opt.h"

#if LWIP_TCP_SYN_COOKIES

#include "lwip/priv/tcp_priv.h"
#include "lwip/priv/tcp_syn_cookie_priv.h"
#include "lwip/syn_cookie.h"
#include "lwip/def.h"
#include "lwip/ip_addr.h"
#include "lwip/ip.h"
#include "lwip/inet_chksum.h"
#include "lwip/netif.h"
#include "lwip/stats.h"
#include "lwip/prot/tcp.h"

#include <string.h>

/* ------------------------------------------------------------------ */
/* Configuration constants                                            */
/* ------------------------------------------------------------------ */

/** Low 24 bits of the SipHash tag are kept in the ISN. */
#define SYN_COOKIE_MAC_BITS     24u
#define SYN_COOKIE_MAC_MASK     0x00FFFFFFu

/** Negotiation byte layout (ISN bits 31..24, also hashed verbatim):
 *   bits 7..5: MSS table index (0..7)
 *   bits 4..1: window scale code (0 = absent, 1..15 = shift 0..14)
 *   bit 0    : SACK permitted
 */
#define SYN_NEG_MSS_SHIFT       5u
#define SYN_NEG_MSS_MASK        0xE0u
#define SYN_NEG_WS_SHIFT        1u
#define SYN_NEG_WS_MASK         0x1Eu
#define SYN_NEG_WS_ABSENT       0u
#define SYN_NEG_SACK            0x01u

/** MSS quantization table. An advertised MSS is rounded down to the
 * largest entry not exceeding it; a SYN without MSS is mapped to the
 * quantized stack default (see syn_cookie_default_mss_index()). */
static const u16_t syn_cookie_mss_table[] = {
  1, 64, 256, 536, 1024, 1280, 1440, 1460
};
#define SYN_COOKIE_MSS_COUNT    8u

/* ------------------------------------------------------------------ */
/* SipHash-2-4 (128 bit key, c=2, d=4, 64 bit output).                 */
/* Reference: veorq/SipHash commit 32d0676, CC0-1.0.                   */
/* ------------------------------------------------------------------ */

#define SIP_ROTL(x, b) (u64_t)(((x) << (b)) | ((x) >> (64u - (b))))

#define SIP_U8TO64_LE(p) \
  (((u64_t)((p)[0]))       | ((u64_t)((p)[1]) << 8)  | \
   ((u64_t)((p)[2]) << 16) | ((u64_t)((p)[3]) << 24) | \
   ((u64_t)((p)[4]) << 32) | ((u64_t)((p)[5]) << 40) | \
   ((u64_t)((p)[6]) << 48) | ((u64_t)((p)[7]) << 56))

#define SIPROUND(v0, v1, v2, v3) \
  do { \
    (v0) += (v1); (v1) = SIP_ROTL((v1), 13); (v1) ^= (v0); (v0) = SIP_ROTL((v0), 32); \
    (v2) += (v3); (v3) = SIP_ROTL((v3), 16); (v3) ^= (v2); \
    (v0) += (v3); (v3) = SIP_ROTL((v3), 21); (v3) ^= (v0); \
    (v2) += (v1); (v1) = SIP_ROTL((v1), 17); (v1) ^= (v2); (v2) = SIP_ROTL((v2), 32); \
  } while (0)

u64_t
tcp_syn_cookie_siphash24(const u8_t key[TCP_SYN_COOKIE_KEY_LEN],
                         const u8_t *data, size_t len)
{
  u64_t k0 = SIP_U8TO64_LE(key);
  u64_t k1 = SIP_U8TO64_LE(key + 8);
  u64_t v0 = UINT64_C(0x736f6d6570736575) ^ k0;
  u64_t v1 = UINT64_C(0x646f72616e646f6d) ^ k1;
  u64_t v2 = UINT64_C(0x6c7967656e657261) ^ k0;
  u64_t v3 = UINT64_C(0x7465646279746573) ^ k1;
  const u8_t *end = data + len - (len % 8);
  const u8_t *p;
  u64_t m;
  int i;

  for (p = data; p != end; p += 8) {
    m = SIP_U8TO64_LE(p);
    v3 ^= m;
    SIPROUND(v0, v1, v2, v3);
    SIPROUND(v0, v1, v2, v3);
    v0 ^= m;
  }

  m = 0;
  for (i = (int)(len & 7u); i > 0; i--) {
    m |= (u64_t)end[i - 1] << (8u * (i - 1));
  }
  m |= (u64_t)len << 56;

  v3 ^= m;
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);
  v0 ^= m;

  v2 ^= 0xff;
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);
  return v0 ^ v1 ^ v2 ^ v3;
}

/* ------------------------------------------------------------------ */
/* Global key/clock state and per-listener lifetime                    */
/* ------------------------------------------------------------------ */

static u8_t syn_cookie_key[TCP_SYN_COOKIE_KEY_LEN];
static u8_t syn_cookie_key_present;
static u32_t syn_cookie_key_epoch;
static tcp_syn_cookie_clock_fn syn_cookie_clock_fn;
static void *syn_cookie_clock_arg;

/* Every listen allocation gets a fresh lifetime, so a close/reopen can
 * never reuse an authentication domain. */
static u32_t syn_cookie_lifetime_ctr;

/* ------------------------------------------------------------------ */
/* Public key/clock/mode API                                           */
/* ------------------------------------------------------------------ */

err_t
tcp_syn_cookie_set_key(const u8_t key[TCP_SYN_COOKIE_KEY_LEN])
{
  if (key == NULL) {
    return ERR_ARG;
  }
  /* The key epoch is part of the authenticated domain and must never be
   * silently wrapped: once all 32 bit epoch values have been used, reusing
   * the domain would make an old cookie indistinguishable. Refuse instead
   * and leave the previous key/epoch in force. */
  if (syn_cookie_key_present && syn_cookie_key_epoch == UINT32_MAX) {
    return ERR_VAL;
  }
  MEMCPY(syn_cookie_key, key, TCP_SYN_COOKIE_KEY_LEN);
  syn_cookie_key_present = 1;
  /* A new epoch even if the key bytes are identical. */
  syn_cookie_key_epoch++;
  return ERR_OK;
}

void
tcp_syn_cookie_set_clock(tcp_syn_cookie_clock_fn fn, void *arg)
{
  syn_cookie_clock_fn = fn;
  syn_cookie_clock_arg = arg;
}

err_t
tcp_listen_syn_cookies(struct tcp_pcb *pcb, u8_t enable)
{
  struct tcp_pcb_listen *lpcb;
  if (pcb == NULL || pcb->state != LISTEN) {
    return ERR_VAL;
  }
  lpcb = (struct tcp_pcb_listen *)pcb;
  if (enable) {
    if (!syn_cookie_key_present || syn_cookie_clock_fn == NULL) {
      return ERR_ARG;
    }
    if (lpcb->syn_cookie_lifetime == UINT32_MAX) {
      /* Listener lifetimes are exhausted; enabling would reuse an
       * authentication domain. Refuse rather than wrap silently. */
      return ERR_VAL;
    }
    lpcb->syn_cookie_enabled = 1;
  } else {
    lpcb->syn_cookie_enabled = 0;
  }
  return ERR_OK;
}

u8_t
tcp_listen_syn_cookies_enabled(const struct tcp_pcb *pcb)
{
  if (pcb == NULL || pcb->state != LISTEN) {
    return 0;
  }
  return ((const struct tcp_pcb_listen *)pcb)->syn_cookie_enabled;
}

u32_t
tcp_syn_cookie_new_lifetime(void)
{
  /* Saturate rather than wrap to 0: a wrapped lifetime could collide with
   * an earlier authentication domain. A saturated listener cannot enable
   * cookie mode (see tcp_listen_syn_cookies). */
  if (syn_cookie_lifetime_ctr != UINT32_MAX) {
    syn_cookie_lifetime_ctr++;
  }
  return syn_cookie_lifetime_ctr;
}

int
tcp_syn_cookie_listen_active(const struct tcp_pcb_listen *lpcb)
{
  return lpcb->syn_cookie_enabled && syn_cookie_key_present &&
         syn_cookie_clock_fn != NULL;
}

/* ------------------------------------------------------------------ */
/* Authenticated message                                               */
/* ------------------------------------------------------------------ */

/* Little-endian wire format, independent of host endianness:
 *
 *   off  size  field
 *   0    16    local  IP (v4: 4 bytes followed by 12 zero; v6: 16 bytes)
 *   16   16    remote IP (same encoding)
 *   32   2     local  port LE
 *   34   2     remote port LE
 *   36   4     client initial sequence number LE
 *   40   4     full 32 bit time slice LE
 *   44   4     key epoch LE
 *   48   4     listener lifetime LE
 *   52   1     IP version (4 or 6)
 *   53   1     negotiation byte (same byte as ISN bits 31..24)
 *   54   1     MSS option present in the SYN (0/1)
 *   55   1     reserved (zero)
 */
#define SYN_COOKIE_MSG_LEN      56u
#define SYN_COOKIE_MSG_OFF_LIP  0u
#define SYN_COOKIE_MSG_OFF_RIP  16u
#define SYN_COOKIE_MSG_OFF_LPORT 32u
#define SYN_COOKIE_MSG_OFF_RPORT 34u
#define SYN_COOKIE_MSG_OFF_CISN 36u
#define SYN_COOKIE_MSG_OFF_SLICE 40u
#define SYN_COOKIE_MSG_OFF_EPOCH 44u
#define SYN_COOKIE_MSG_OFF_LIFE  48u
#define SYN_COOKIE_MSG_OFF_VER   52u
#define SYN_COOKIE_MSG_OFF_NEG   53u
#define SYN_COOKIE_MSG_OFF_MSS_PRESENT 54u

static void
put_le16(u8_t *p, u16_t v)
{
  p[0] = (u8_t)v;
  p[1] = (u8_t)(v >> 8);
}

static void
put_le32(u8_t *p, u32_t v)
{
  p[0] = (u8_t)v;
  p[1] = (u8_t)(v >> 8);
  p[2] = (u8_t)(v >> 16);
  p[3] = (u8_t)(v >> 24);
}

static void
put_ip(u8_t *dst, const ip_addr_t *addr, u8_t *ver_out)
{
  memset(dst, 0, 16);
  if (IP_IS_V6(addr)) {
    /* The packed IPv6 address is 16 raw bytes in network byte order. */
    MEMCPY(dst, ip_2_ip6(addr)->addr, 16);
    *ver_out = 6;
  } else {
    u32_t a = ip_2_ip4(addr)->addr; /* network byte order */
    dst[0] = (u8_t)(a >> 24);
    dst[1] = (u8_t)(a >> 16);
    dst[2] = (u8_t)(a >> 8);
    dst[3] = (u8_t)a;
    *ver_out = 4;
  }
}

static void
build_cookie_msg(u8_t msg[SYN_COOKIE_MSG_LEN], const struct tcp_pcb_listen *lpcb,
                 const ip_addr_t *local_ip, const ip_addr_t *remote_ip,
                 u16_t remote_port, u32_t client_isn, u32_t slice, u8_t neg,
                 u8_t mss_present)
{
  u8_t ver = 0;
  memset(msg, 0, SYN_COOKIE_MSG_LEN);
  put_ip(&msg[SYN_COOKIE_MSG_OFF_LIP], local_ip, &ver);
  put_ip(&msg[SYN_COOKIE_MSG_OFF_RIP], remote_ip, &ver);
  put_le16(&msg[SYN_COOKIE_MSG_OFF_LPORT], lpcb->local_port);
  put_le16(&msg[SYN_COOKIE_MSG_OFF_RPORT], remote_port);
  put_le32(&msg[SYN_COOKIE_MSG_OFF_CISN], client_isn);
  put_le32(&msg[SYN_COOKIE_MSG_OFF_SLICE], slice);
  put_le32(&msg[SYN_COOKIE_MSG_OFF_EPOCH], syn_cookie_key_epoch);
  put_le32(&msg[SYN_COOKIE_MSG_OFF_LIFE], lpcb->syn_cookie_lifetime);
  msg[SYN_COOKIE_MSG_OFF_VER] = ver;
  msg[SYN_COOKIE_MSG_OFF_NEG] = neg;
  msg[SYN_COOKIE_MSG_OFF_MSS_PRESENT] = mss_present ? 1u : 0u;
}

/* ------------------------------------------------------------------ */
/* MSS / negotiation encoding                                          */
/* ------------------------------------------------------------------ */

static u8_t
mss_to_index(u16_t mss)
{
  u8_t i;
  u8_t idx = 0;
  for (i = 0; i < SYN_COOKIE_MSS_COUNT; i++) {
    if (mss >= syn_cookie_mss_table[i]) {
      idx = i; /* round down to the largest table entry <= mss */
    }
  }
  return idx;
}

/* The default send MSS used when the SYN carries no MSS option. Mirrors
 * tcp_alloc()'s INITIAL_MSS (TCP_MSS capped to 536) before the effective
 * MSS reduction. */
static u16_t
syn_cookie_initial_mss(void)
{
#if TCP_MSS > 536
  return 536;
#else
  return TCP_MSS;
#endif
}

/* The MSS advertised in the SYN|ACK. Exactly like the normal path
 * (tcp_output_segment), this is derived from the local TCP_MSS reduced by
 * the route, not from the peer advertised MSS. */
static u16_t
syn_cookie_advertised_mss(const ip_addr_t *local_ip, const ip_addr_t *remote_ip)
{
  u16_t mss = TCP_MSS;
#if TCP_CALCULATE_EFF_SEND_MSS
  mss = tcp_eff_send_mss(mss, local_ip, remote_ip);
#endif /* TCP_CALCULATE_EFF_SEND_MSS */
  return mss;
}

static u8_t
make_neg_byte(u8_t mss_idx, u8_t ws_present, u8_t ws_val, u8_t sack)
{
  u8_t ws_code = ws_present ? (u8_t)(ws_val + 1u) : SYN_NEG_WS_ABSENT;
  return (u8_t)(((mss_idx << SYN_NEG_MSS_SHIFT) & SYN_NEG_MSS_MASK) |
                ((ws_code << SYN_NEG_WS_SHIFT) & SYN_NEG_WS_MASK) |
                (sack ? SYN_NEG_SACK : 0));
}

/* ------------------------------------------------------------------ */
/* SYN option parsing (options may span two pbufs, like tcp_parseopt)  */
/* ------------------------------------------------------------------ */

struct syn_opts {
  u16_t mss;
  u8_t mss_present;
  u8_t wscale;
  u8_t wscale_present;
  u8_t sack_perm;
};

struct opt_reader {
  const struct tcp_hdr *tcphdr;
  u16_t optlen;
  u16_t opt1len;
  const u8_t *opt2;
  u16_t idx;
};

static u8_t
opt_next(struct opt_reader *r)
{
  u16_t i = r->idx++;
  if ((r->opt2 == NULL) || (i < r->opt1len)) {
    return ((const u8_t *)r->tcphdr + TCP_HLEN)[i];
  }
  return r->opt2[i - r->opt1len];
}

static void
parse_syn_options(struct opt_reader *r, struct syn_opts *out)
{
  memset(out, 0, sizeof(*out));
  while (r->idx < r->optlen) {
    u8_t kind = opt_next(r);
    if (kind == LWIP_TCP_OPT_EOL) {
      return;
    }
    if (kind == LWIP_TCP_OPT_NOP) {
      continue;
    }
    if (kind == LWIP_TCP_OPT_MSS) {
      u8_t len, hi, lo;
      len = opt_next(r);
      if (len != LWIP_TCP_OPT_LEN_MSS ||
          (r->idx - 2 + LWIP_TCP_OPT_LEN_MSS) > r->optlen) {
        return;
      }
      hi = opt_next(r);
      lo = opt_next(r);
      out->mss = (u16_t)((hi << 8) | lo);
      out->mss_present = 1;
      continue;
    }
#if LWIP_WND_SCALE
    if (kind == LWIP_TCP_OPT_WS) {
      u8_t len, val;
      len = opt_next(r);
      if (len != LWIP_TCP_OPT_LEN_WS ||
          (r->idx - 2 + LWIP_TCP_OPT_LEN_WS) > r->optlen) {
        return;
      }
      val = opt_next(r);
      out->wscale = (val > 14u) ? 14u : val;
      out->wscale_present = 1;
      continue;
    }
#endif /* LWIP_WND_SCALE */
#if LWIP_TCP_SACK_OUT
    if (kind == LWIP_TCP_OPT_SACK_PERM) {
      u8_t len = opt_next(r);
      if (len != LWIP_TCP_OPT_LEN_SACK_PERM ||
          (r->idx - 2 + LWIP_TCP_OPT_LEN_SACK_PERM) > r->optlen) {
        return;
      }
      out->sack_perm = 1;
      continue;
    }
#endif /* LWIP_TCP_SACK_OUT */
    {
      /* Unknown option: its length field says how many bytes to skip. */
      u8_t len = opt_next(r);
      u16_t end;
      if (len < 2) {
        return;
      }
      end = (u16_t)(r->idx - 2 + len);
      if (end > r->optlen) {
        return;
      }
      while (r->idx < end) {
        (void)opt_next(r);
      }
    }
  }
}

/* ------------------------------------------------------------------ */
/* ISN construction / validation                                       */
/* ------------------------------------------------------------------ */

static u32_t
make_isn(u8_t neg, u64_t tag)
{
  return ((u32_t)neg << SYN_COOKIE_MAC_BITS) |
         ((u32_t)tag & SYN_COOKIE_MAC_MASK);
}

/* ------------------------------------------------------------------ */
/* SYN|ACK transmission (only transient pbufs are allocated)           */
/* ------------------------------------------------------------------ */

static u16_t
synack_optlen(const struct syn_opts *o)
{
  u16_t len = LWIP_TCP_OPT_LEN_MSS;
#if LWIP_WND_SCALE
  if (o->wscale_present) {
    len += LWIP_TCP_OPT_LEN_WS_OUT;
  }
#endif
#if LWIP_TCP_SACK_OUT
  if (o->sack_perm) {
    len += LWIP_TCP_OPT_LEN_SACK_PERM_OUT;
  }
#endif
  return len;
}

static void
fill_synack_options(u8_t *opts, u16_t optlen, const struct syn_opts *o,
                    u16_t send_mss)
{
  u16_t pos = 0;
  /* MSS first, matching the lwIP option ordering. */
  opts[pos++] = LWIP_TCP_OPT_MSS;
  opts[pos++] = LWIP_TCP_OPT_LEN_MSS;
  opts[pos++] = (u8_t)(send_mss >> 8);
  opts[pos++] = (u8_t)send_mss;
#if LWIP_WND_SCALE
  if (o->wscale_present && pos + LWIP_TCP_OPT_LEN_WS_OUT <= optlen) {
    opts[pos++] = LWIP_TCP_OPT_NOP;
    opts[pos++] = LWIP_TCP_OPT_WS;
    opts[pos++] = LWIP_TCP_OPT_LEN_WS;
    opts[pos++] = TCP_RCV_SCALE;
  }
#endif /* LWIP_WND_SCALE */
#if LWIP_TCP_SACK_OUT
  if (o->sack_perm && pos + LWIP_TCP_OPT_LEN_SACK_PERM_OUT <= optlen) {
    opts[pos++] = LWIP_TCP_OPT_NOP;
    opts[pos++] = LWIP_TCP_OPT_NOP;
    opts[pos++] = LWIP_TCP_OPT_SACK_PERM;
    opts[pos++] = LWIP_TCP_OPT_LEN_SACK_PERM;
  }
#endif /* LWIP_TCP_SACK_OUT */
  while (pos < optlen) {
    opts[pos++] = LWIP_TCP_OPT_EOL;
  }
}

static void
send_synack(const struct tcp_pcb_listen *lpcb, const struct tcp_hdr *th,
            const struct syn_opts *o, u32_t isn, u16_t send_mss)
{
  struct netif *netif = ip_data.current_input_netif;
  const ip_addr_t *local_ip = ip_current_dest_addr();
  const ip_addr_t *remote_ip = ip_current_src_addr();
  u16_t optlen = synack_optlen(o);
  u16_t tcp_len = (u16_t)(TCP_HLEN + optlen);
  struct pbuf *p;
  struct tcp_hdr *outh;
  err_t err;

  if (netif == NULL) {
    return;
  }
  /* PBUF_IP reserves room for the IP header added by ip_output_if_src. */
  p = pbuf_alloc(PBUF_IP, tcp_len, PBUF_RAM);
  if (p == NULL) {
    TCP_STATS_INC(tcp.memerr);
    return;
  }
  LWIP_ASSERT("synack pbuf must hold the whole TCP header", p->len >= tcp_len);
  outh = (struct tcp_hdr *)p->payload;
  outh->src = lwip_htons(lpcb->local_port);
  outh->dest = lwip_htons(th->src); /* th fields are already host order */
  outh->seqno = lwip_htonl(isn);
  outh->ackno = lwip_htonl(th->seqno + 1u);
  TCPH_HDRLEN_FLAGS_SET(outh, (u8_t)(5 + optlen / 4), TCP_SYN | TCP_ACK);
  /* The window in a SYN is never scaled. */
  outh->wnd = lwip_htons(TCPWND_MIN16(TCP_WND));
  outh->urgp = 0;
  outh->chksum = 0;
  fill_synack_options((u8_t *)(outh + 1), optlen, o, send_mss);

#if CHECKSUM_GEN_TCP
  IF__NETIF_CHECKSUM_ENABLED(netif, NETIF_CHECKSUM_GEN_TCP) {
    outh->chksum = ip_chksum_pseudo(p, IP_PROTO_TCP, p->tot_len,
                                    local_ip, remote_ip);
  }
#endif
  TCP_STATS_INC(tcp.xmit);
  err = ip_output_if_src(p, local_ip, remote_ip, TCP_TTL, 0,
                         IP_PROTO_TCP, netif);
  if (err != ERR_OK) {
    TCP_STATS_INC(tcp.memerr);
  }
  pbuf_free(p);
}

int
tcp_syn_cookie_handle_syn(struct tcp_pcb_listen *lpcb,
                          const struct tcp_hdr *th, u16_t optlen,
                          u16_t opt1len, const u8_t *opt2)
{
  struct opt_reader reader;
  struct syn_opts o;
  const ip_addr_t *local_ip = ip_current_dest_addr();
  const ip_addr_t *remote_ip = ip_current_src_addr();
  u32_t slice, client_isn;
  u8_t neg, mss_idx;
  u8_t msg[SYN_COOKIE_MSG_LEN];
  u64_t tag;
  u32_t isn;
  u16_t send_mss;

  if (!tcp_syn_cookie_listen_active(lpcb)) {
    return 0;
  }
  reader.tcphdr = th;
  reader.optlen = optlen;
  reader.opt1len = opt1len;
  reader.opt2 = opt2;
  reader.idx = 0;
  parse_syn_options(&reader, &o);

  slice = syn_cookie_clock_fn(syn_cookie_clock_arg);
  client_isn = th->seqno; /* host order */

  if (o.mss_present) {
    u16_t capped = ((o.mss > TCP_MSS) || (o.mss == 0)) ? (u16_t)TCP_MSS : o.mss;
    mss_idx = mss_to_index(capped);
  } else {
    /* Missing MSS option: encode the quantized stack default (INITIAL_MSS),
     * exactly what the normal path starts pcb->mss with. */
    mss_idx = mss_to_index(syn_cookie_initial_mss());
  }
  neg = make_neg_byte(mss_idx, o.wscale_present, o.wscale, o.sack_perm);

  build_cookie_msg(msg, lpcb, local_ip, remote_ip, th->src, client_isn,
                   slice, neg, o.mss_present);
  tag = tcp_syn_cookie_siphash24(syn_cookie_key, msg, SYN_COOKIE_MSG_LEN);
  isn = make_isn(neg, tag);

  send_mss = syn_cookie_advertised_mss(local_ip, remote_ip);
  send_synack(lpcb, th, &o, isn, send_mss);
  return 1;
}

/* ------------------------------------------------------------------ */
/* Completing ACK validation and PCB restoration                       */
/* ------------------------------------------------------------------ */

int
tcp_syn_cookie_validate_ack(const struct tcp_pcb_listen *lpcb,
                            const struct tcp_hdr *th,
                            struct tcp_syn_cookie_ack *out)
{
  u32_t now, prev, slices[2];
  u32_t client_isn;
  u32_t ackno = th->ackno;
  u8_t neg;
  u8_t s, mp;

  if (!tcp_syn_cookie_listen_active(lpcb)) {
    return 0;
  }
  if (!(TCPH_FLAGS(th) & TCP_ACK) || (TCPH_FLAGS(th) & (TCP_SYN | TCP_RST))) {
    /* A completing segment must be a pure ACK (data/FIN may ride along).
     * SYN and RST are handled/ignored elsewhere and never establish. */
    return 0;
  }
  /* A pure completing ACK starts at client ISN + 1; an ACK with data/FIN
   * uses the same sequence number for its first payload byte. The original
   * client ISN is one less, with natural 32 bit wraparound. */
  client_isn = th->seqno - 1u;
  neg = (u8_t)((ackno - 1u) >> SYN_COOKIE_MAC_BITS);

  now = syn_cookie_clock_fn(syn_cookie_clock_arg);
  prev = now - 1u; /* modulo 2^32: UINT32_MAX -> 0 is a normal wraparound */
  slices[0] = now;
  slices[1] = prev;

  /* Only the current and previous slice authenticate. The SYN's
   * mss-present flag is part of the authenticated message but not encoded
   * in the ISN, so try both values; at most 2 slices * 2 = 4 SipHash
   * evaluations, fully bounded and with no per-SYN stored state. */
  for (mp = 0; mp < 2u; mp++) {
    for (s = 0; s < 2u; s++) {
      u8_t msg[SYN_COOKIE_MSG_LEN];
      u64_t tag;
      u32_t expected_isn;
      build_cookie_msg(msg, lpcb, ip_current_dest_addr(), ip_current_src_addr(),
                       th->src, client_isn, slices[s], neg, mp);
      tag = tcp_syn_cookie_siphash24(syn_cookie_key, msg, SYN_COOKIE_MSG_LEN);
      expected_isn = make_isn(neg, tag);
      if ((ackno - 1u) == expected_isn) {
        out->client_isn = client_isn;
        out->neg = neg;
        out->mss_idx = (u8_t)((neg & SYN_NEG_MSS_MASK) >> SYN_NEG_MSS_SHIFT);
        out->mss_present = mp;
        return 1;
      }
    }
  }
  return 0;
}

void
tcp_syn_cookie_apply_negotiation(struct tcp_pcb *pcb,
                                 const struct tcp_syn_cookie_ack *ack_info,
                                 const ip_addr_t *local_ip,
                                 const ip_addr_t *remote_ip)
{
  u8_t neg = ack_info->neg;
  u8_t mss_idx = (u8_t)((neg & SYN_NEG_MSS_MASK) >> SYN_NEG_MSS_SHIFT);
  u8_t ws_code = (u8_t)((neg & SYN_NEG_WS_MASK) >> SYN_NEG_WS_SHIFT);

  if (ack_info->mss_present) {
    /* Peer advertised an MSS: restore the quantized value. */
    pcb->mss = syn_cookie_mss_table[mss_idx];
  } else {
    /* Missing MSS option: keep the stack default used by tcp_alloc(). */
    pcb->mss = syn_cookie_initial_mss();
  }
#if TCP_CALCULATE_EFF_SEND_MSS
  pcb->mss = tcp_eff_send_mss(pcb->mss, local_ip, remote_ip);
#endif /* TCP_CALCULATE_EFF_SEND_MSS */

#if LWIP_WND_SCALE
  if (ws_code != SYN_NEG_WS_ABSENT) {
    pcb->snd_scale = (u8_t)(ws_code - 1u); /* 0..14 */
    pcb->rcv_scale = TCP_RCV_SCALE;
    tcp_set_flags(pcb, TF_WND_SCALE);
    /* window scaling is enabled: allow the full receive window */
    LWIP_ASSERT("window not at default value", pcb->rcv_wnd == TCPWND_MIN16(TCP_WND));
    LWIP_ASSERT("window not at default value", pcb->rcv_ann_wnd == TCPWND_MIN16(TCP_WND));
    pcb->rcv_wnd = pcb->rcv_ann_wnd = TCP_WND;
  }
#endif /* LWIP_WND_SCALE */
#if LWIP_TCP_SACK_OUT
  if (neg & SYN_NEG_SACK) {
    tcp_set_flags(pcb, TF_SACK);
  }
#endif /* LWIP_TCP_SACK_OUT */
  /* Cookie mode never negotiates timestamps: TF_TIMESTAMP stays clear. */
}

/* ------------------------------------------------------------------ */
/* Listener input dispatch (called from tcp_input)                     */
/* ------------------------------------------------------------------ */

struct tcp_pcb *
tcp_syn_cookie_listen_input(struct tcp_pcb_listen *lpcb,
                            const struct tcp_hdr *th, u16_t optlen,
                            u16_t opt1len, const u8_t *opt2)
{
  u8_t seg_flags = TCPH_FLAGS(th);

  if (seg_flags & TCP_RST) {
    /* RST in LISTEN is ignored, exactly like tcp_listen_input(). */
    return NULL;
  }

  if ((seg_flags & TCP_SYN) && !(seg_flags & TCP_ACK)) {
    /* Stateless SYN|ACK for a pure SYN; no PCB or segment survives. A
     * SYN|ACK to a listener is not answered (validation below rejects it
     * as it carries the SYN flag). */
    (void)tcp_syn_cookie_handle_syn(lpcb, th, optlen, opt1len, opt2);
    return NULL;
  }

  if (seg_flags & TCP_ACK) {
    struct tcp_syn_cookie_ack info;
    struct tcp_pcb *npcb;
    u32_t cookie_isn;

    /* Authenticate BEFORE allocating the connection PCB. */
    if (!tcp_syn_cookie_validate_ack(lpcb, th, &info)) {
      /* Invalid, expired, cross-domain or tampered: drop without state. */
      return NULL;
    }

    npcb = tcp_alloc(lpcb->prio);
    if (npcb == NULL) {
      err_t err;
      /* Keep the existing raw API ownership convention for alloc failure. */
      TCP_STATS_INC(tcp.memerr);
      TCP_EVENT_ACCEPT(lpcb, NULL, lpcb->callback_arg, ERR_MEM, err);
      LWIP_UNUSED_ARG(err);
      return NULL;
    }

    cookie_isn = th->ackno - 1u;

    /* Mirror the PCB setup performed by tcp_listen_input(). */
    ip_addr_copy(npcb->local_ip, *ip_current_dest_addr());
    ip_addr_copy(npcb->remote_ip, *ip_current_src_addr());
    npcb->local_port = lpcb->local_port;
    npcb->remote_port = th->src;
    npcb->state = SYN_RCVD;
    npcb->rcv_nxt = th->seqno;
    npcb->rcv_ann_right_edge = npcb->rcv_nxt;
    npcb->snd_wl2 = cookie_isn;
    npcb->snd_nxt = cookie_isn + 1u;
    npcb->lastack = cookie_isn;
    npcb->snd_lbb = cookie_isn + 1u;
    npcb->snd_wl1 = info.client_isn - 1u;
    npcb->callback_arg = lpcb->callback_arg;
#if LWIP_CALLBACK_API || TCP_LISTEN_BACKLOG
    npcb->listener = lpcb;
#endif /* LWIP_CALLBACK_API || TCP_LISTEN_BACKLOG */
#if LWIP_VLAN_PCP
    npcb->netif_hints.tci = lpcb->netif_hints.tci;
#endif /* LWIP_VLAN_PCP */
    npcb->so_options = lpcb->so_options & SOF_INHERITED;
    npcb->netif_idx = lpcb->netif_idx;

    /* Restore SYN negotiation before the segment is processed. */
    tcp_syn_cookie_apply_negotiation(npcb, &info,
                                     &npcb->local_ip, &npcb->remote_ip);
    npcb->snd_wnd = th->wnd;
    npcb->snd_wnd_max = npcb->snd_wnd;

    MIB2_STATS_INC(mib2.tcppassiveopens);

    /* Register before the ext-arg callback, mirroring tcp_listen_input():
     * on callback failure tcp_abandon() can remove the PCB cleanly. */
    TCP_REG_ACTIVE(npcb);

#if LWIP_TCP_PCB_NUM_EXT_ARGS
    if (tcp_ext_arg_invoke_callbacks_passive_open(lpcb, npcb) != ERR_OK) {
      tcp_abandon(npcb, 0);
      return NULL;
    }
#endif

    /* No TF_BACKLOGPEND / accepts_pending change: the backlog is not
     * occupied by a cookie handshake. */
    return npcb;
  }

  return NULL;
}

#endif /* LWIP_TCP_SYN_COOKIES */
