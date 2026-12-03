/*
 * Packet-level regression tests for raw TCP SYN cookie support.
 *
 * Three groups are driven by task_support/driver.c:
 *   cookie_wire      - SipHash vectors, SYN|ACK wire format and options,
 *                      duplicate SYN, split pbuf options, IPv4/IPv6
 *   cookie_accept    - flood pool usage, authenticated accept/reject,
 *                      ACK carrying data/FIN, callback abort, bidirectional
 *                      traffic, legacy non-cookie listener
 *   cookie_lifetime  - current/previous time slice, 32 bit wraparound,
 *                      key rotation, listener rebuild, enable contract
 *
 * Every injected packet is a real IPv4/IPv6 datagram with real checksums,
 * fed through ip4_input()/ip6_input() on a memory-only netif.
 */

#include "task_support/check.h"

#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/ip_addr.h"
#include "lwip/ip4.h"
#include "lwip/ip4_addr.h"
#include "lwip/ip6.h"
#include "lwip/ip6_addr.h"
#include "lwip/tcp.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/priv/tcp_syn_cookie_priv.h"
#include "lwip/syn_cookie.h"
#include "lwip/pbuf.h"
#include "lwip/inet_chksum.h"
#include "lwip/stats.h"
#include "lwip/memp.h"
#include "lwip/prot/tcp.h"
#include "lwip/prot/ip4.h"
#include "lwip/prot/ip6.h"

#include "task_support/siphash24_vectors.h"

#include <string.h>

/* CK is for test-infrastructure helpers (allocation, netif, callbacks)
 * whose signature cannot return the case-level int error code. A failure
 * here aborts the run; product-behavior assertions use TASK_CHECK inside
 * the int case functions. */
#define CK(x) do { if (!task_check(!!(x), #x, __FILE__, __LINE__)) abort(); } while (0)

/* ------------------------------------------------------------------ */
/* Clock and key                                                       */
/* ------------------------------------------------------------------ */

#define TEST_PORT 8080u
#define TEST_WND  4096u

static u32_t g_clock;
static u8_t test_key[TCP_SYN_COOKIE_KEY_LEN];

static u32_t
test_clock(void *arg)
{
  (void)arg;
  return g_clock;
}

static void
install_test_key(void)
{
  /* The public SipHash reference key (bytes 0..15). */
  memcpy(test_key, task_siphash24_key, TCP_SYN_COOKIE_KEY_LEN);
  CK(tcp_syn_cookie_set_key(test_key) == ERR_OK);
  tcp_syn_cookie_set_clock(test_clock, NULL);
}

/* ------------------------------------------------------------------ */
/* Memory netif and egress capture                                     */
/* ------------------------------------------------------------------ */

#define CAP_MAX 40
#define CAP_SZ  600

struct cap_pkt {
  u8_t data[CAP_SZ];
  u16_t len;
  u8_t is_v6;
};

static struct netif g_netif;
static struct cap_pkt g_cap[CAP_MAX];
static int g_cap_count;     /* stored packets (capped) */
static int g_tx_count;      /* every egress call, uncapped */

static err_t
cap_output4(struct netif *n, struct pbuf *p, const ip4_addr_t *dst)
{
  (void)n;
  (void)dst;
  g_tx_count++;
  if (g_cap_count < CAP_MAX) {
    g_cap[g_cap_count].is_v6 = 0;
    g_cap[g_cap_count].len =
        pbuf_copy_partial(p, g_cap[g_cap_count].data, CAP_SZ, 0);
    g_cap_count++;
  }
  return ERR_OK;
}

static err_t
cap_output6(struct netif *n, struct pbuf *p, const ip6_addr_t *dst)
{
  (void)n;
  (void)dst;
  g_tx_count++;
  if (g_cap_count < CAP_MAX) {
    g_cap[g_cap_count].is_v6 = 1;
    g_cap[g_cap_count].len =
        pbuf_copy_partial(p, g_cap[g_cap_count].data, CAP_SZ, 0);
    g_cap_count++;
  }
  return ERR_OK;
}

static err_t
test_netif_init(struct netif *n)
{
  n->name[0] = 't';
  n->name[1] = '0';
  n->mtu = 1500;
  n->output = cap_output4;
  n->output_ip6 = cap_output6;
  return ERR_OK;
}

static int g_initialized;

static void
global_init(void)
{
  ip4_addr_t ip4, mask, gw;
  ip6_addr_t ip6;
  s8_t idx;
  if (g_initialized) {
    return;
  }
  g_initialized = 1;
  lwip_init();

  IP4_ADDR(&ip4, 192, 0, 2, 1);
  IP4_ADDR(&mask, 255, 255, 255, 0);
  IP4_ADDR(&gw, 0, 0, 0, 0);
  CK(netif_add(&g_netif, &ip4, &mask, &gw, NULL,
               test_netif_init, ip4_input) != NULL);
  netif_set_default(&g_netif);
  netif_set_up(&g_netif);
  netif_set_link_up(&g_netif);

  /* 2001:db8::1 as four 32 bit words. */
  IP6_ADDR(&ip6, 0x20010db8u, 0, 0, 1);
  CK(netif_add_ip6_address(&g_netif, &ip6, &idx) == ERR_OK);
  netif_ip6_addr_set_state(&g_netif, idx, IP6_ADDR_VALID);
}

static void
cap_reset(void)
{
  g_cap_count = 0;
  g_tx_count = 0;
}

/* ------------------------------------------------------------------ */
/* Addresses                                                           */
/* ------------------------------------------------------------------ */

static ip_addr_t
v4(u32_t a, u32_t b, u32_t c, u32_t d)
{
  ip_addr_t r;
  IP_ADDR4(&r, a, b, c, d);
  return r;
}

static ip_addr_t
v6(u32_t w0, u32_t w1, u32_t w2, u32_t w3)
{
  ip_addr_t r;
  IP_ADDR6(&r, w0, w1, w2, w3);
  return r;
}
/* ------------------------------------------------------------------ */
/* Packet construction with real checksums                             */
/* ------------------------------------------------------------------ */

struct seg_spec {
  int is_v6;
  ip_addr_t src;
  ip_addr_t dst;
  u16_t sport;
  u16_t dport;
  u32_t seq;
  u32_t ack;
  u8_t flags;
  u16_t wnd;
  const u8_t *opts;
  u16_t opts_len;       /* multiple of 4 */
  const u8_t *payload;
  u16_t payload_len;
};

static u16_t
build_pkt(u8_t *out, u16_t outsz, const struct seg_spec *s)
{
  u16_t ip_hlen = s->is_v6 ? IP6_HLEN : IP_HLEN;
  u16_t tcp_len = (u16_t)(TCP_HLEN + s->opts_len + s->payload_len);
  u16_t total = (u16_t)(ip_hlen + tcp_len);
  struct tcp_hdr *th;
  u16_t cks;
  CK(total <= outsz);
  memset(out, 0, total);

  if (s->is_v6) {
    struct ip6_hdr *ih = (struct ip6_hdr *)out;
    IP6H_VTCFL_SET(ih, 6, 0, 0);
    IP6H_PLEN_SET(ih, tcp_len);
    IP6H_NEXTH_SET(ih, IP_PROTO_TCP);
    IP6H_HOPLIM_SET(ih, 64);
    memcpy(&ih->src, ip_2_ip6(&s->src)->addr, 16);
    memcpy(&ih->dest, ip_2_ip6(&s->dst)->addr, 16);
  } else {
    struct ip_hdr *ih = (struct ip_hdr *)out;
    IPH_VHL_SET(ih, 4, 5);
    IPH_TTL_SET(ih, 64);
    IPH_PROTO_SET(ih, IP_PROTO_TCP);
    IPH_LEN_SET(ih, lwip_htons(total));
    ih->src.addr = ip_2_ip4(&s->src)->addr;
    ih->dest.addr = ip_2_ip4(&s->dst)->addr;
    IPH_CHKSUM_SET(ih, inet_chksum(ih, IP_HLEN));
  }

  th = (struct tcp_hdr *)(out + ip_hlen);
  th->src = lwip_htons(s->sport);
  th->dest = lwip_htons(s->dport);
  th->seqno = lwip_htonl(s->seq);
  th->ackno = lwip_htonl(s->ack);
  TCPH_HDRLEN_FLAGS_SET(th, (u8_t)(5 + s->opts_len / 4), s->flags);
  th->wnd = lwip_htons(s->wnd);
  th->urgp = 0;
  th->chksum = 0;
  if (s->opts_len) {
    memcpy((u8_t *)(th + 1), s->opts, s->opts_len);
  }
  if (s->payload_len) {
    memcpy((u8_t *)(th + 1) + s->opts_len, s->payload, s->payload_len);
  }

  {
    struct pbuf *ref = pbuf_alloc_reference(out + ip_hlen, tcp_len, PBUF_ROM);
    CK(ref != NULL);
    if (s->is_v6) {
      cks = ip6_chksum_pseudo(ref, IP_PROTO_TCP, tcp_len,
                              ip_2_ip6(&s->src), ip_2_ip6(&s->dst));
    } else {
      cks = inet_chksum_pseudo(ref, IP_PROTO_TCP, tcp_len,
                               ip_2_ip4(&s->src), ip_2_ip4(&s->dst));
    }
    pbuf_free(ref);
  }
  th->chksum = cks;
  return total;
}

static void
inject(const u8_t *pkt, u16_t len, int is_v6)
{
  struct pbuf *p = pbuf_alloc(PBUF_RAW, len, PBUF_RAM);
  CK(p != NULL);
  CK(pbuf_take(p, pkt, len) == ERR_OK);
  if (is_v6) {
    CK(ip6_input(p, &g_netif) == ERR_OK);
  } else {
    CK(ip4_input(p, &g_netif) == ERR_OK);
  }
  /* ip*_input() takes ownership and frees the pbuf in all paths. */
}

/* Inject with the datagram split across two chained pbufs at byte offset
 * 'split' (absolute offset in the IP datagram). */
static void
inject_split(const u8_t *pkt, u16_t len, int is_v6, u16_t split)
{
  struct pbuf *a = pbuf_alloc(PBUF_RAW, split, PBUF_RAM);
  struct pbuf *b = pbuf_alloc(PBUF_RAW, (u16_t)(len - split), PBUF_RAM);
  CK(a != NULL && b != NULL);
  CK(pbuf_take(a, pkt, split) == ERR_OK);
  CK(pbuf_take(b, pkt + split, len - split) == ERR_OK);
  pbuf_cat(a, b);
  if (is_v6) {
    CK(ip6_input(a, &g_netif) == ERR_OK);
  } else {
    CK(ip4_input(a, &g_netif) == ERR_OK);
  }
}

/* ------------------------------------------------------------------ */
/* Captured packet access                                              */
/* ------------------------------------------------------------------ */

static const struct ip_hdr *
cap_ip4(int idx)
{
  CK(idx < g_cap_count && !g_cap[idx].is_v6);
  return (const struct ip_hdr *)g_cap[idx].data;
}

static const struct tcp_hdr *
cap_tcp(int idx)
{
  u16_t ip_hlen = g_cap[idx].is_v6 ? IP6_HLEN
                                   : IPH_HL_BYTES(cap_ip4(idx));
  return (const struct tcp_hdr *)(g_cap[idx].data + ip_hlen);
}

static const u8_t *
cap_tcp_opts(int idx, u16_t *optlen)
{
  const struct tcp_hdr *th = cap_tcp(idx);
  *optlen = (u16_t)(TCPH_HDRLEN_BYTES(th) - TCP_HLEN);
  return (const u8_t *)(th + 1);
}

/* Index of the most recent captured packet. */
static int
cap_last(void)
{
  CK(g_cap_count > 0);
  return g_cap_count - 1;
}

/* ------------------------------------------------------------------ */
/* Listener/connection fixtures and callbacks                          */
/* ------------------------------------------------------------------ */

static struct tcp_pcb *g_listener;
static struct tcp_pcb *g_child;
static unsigned g_accepts, g_recv_bytes, g_fins, g_aborts, g_memerr_accepts;
static u8_t g_last_data[256];

static err_t
fixture_recv(void *arg, struct tcp_pcb *p, struct pbuf *b, err_t e)
{
  (void)arg;
  CK(e == ERR_OK);
  if (b == NULL) {
    g_fins++;
    return ERR_OK;
  }
  CK(b->tot_len <= sizeof(g_last_data));
  CK(pbuf_copy_partial(b, g_last_data, b->tot_len, 0) == b->tot_len);
  g_recv_bytes += b->tot_len;
  tcp_recved(p, b->tot_len);
  pbuf_free(b);
  return ERR_OK;
}

static err_t
fixture_accept(void *arg, struct tcp_pcb *p, err_t e)
{
  (void)arg;
  if (e != ERR_OK) {
    g_memerr_accepts++;
    return ERR_OK;
  }
  g_accepts++;
  g_child = p;
  tcp_recv(p, fixture_recv);
  return ERR_OK;
}

static err_t
abort_accept(void *arg, struct tcp_pcb *p, err_t e)
{
  (void)arg;
  CK(e == ERR_OK);
  g_accepts++;
  g_child = NULL;
  tcp_abort(p); /* application takes ownership and aborts */
  g_aborts++;
  return ERR_ABRT;
}

static struct tcp_pcb *
make_listener_typed(u8_t ip_type, int enable_cookie)
{
  struct tcp_pcb *p = tcp_new_ip_type(ip_type);
  CK(p != NULL);
  CK(tcp_bind(p, IP_ANY_TYPE, TEST_PORT) == ERR_OK);
  p = tcp_listen_with_backlog(p, 4);
  CK(p != NULL);
  tcp_accept(p, fixture_accept);
  if (enable_cookie) {
    CK(tcp_listen_syn_cookies(p, 1) == ERR_OK);
    CK(tcp_listen_syn_cookies_enabled(p) == 1);
  } else {
    CK(tcp_listen_syn_cookies_enabled(p) == 0);
  }
  return p;
}

static struct tcp_pcb *
make_listener(int enable_cookie)
{
  /* IPv4-only listener for the default tuple. */
  return make_listener_typed(IPADDR_TYPE_V4, enable_cookie);
}

static void
fixture_reset(void)
{
  g_child = NULL;
  g_listener = NULL;
  g_accepts = g_recv_bytes = g_fins = g_aborts = g_memerr_accepts = 0;
  cap_reset();
  g_clock = 1000;
}

static void
close_child(void)
{
  if (g_child != NULL) {
    tcp_abort(g_child);
    g_child = NULL;
  }
}

static void
close_listener(void)
{
  if (g_listener != NULL) {
    CK(tcp_close(g_listener) == ERR_OK);
    g_listener = NULL;
  }
}

/* Pool usage snapshot for flood assertions. */
static void
pool_snapshot(int *pcb, int *seg, int *listen, int *pool)
{
  *pcb = (int)lwip_stats.memp[MEMP_TCP_PCB]->used;
  *seg = (int)lwip_stats.memp[MEMP_TCP_SEG]->used;
  *listen = (int)lwip_stats.memp[MEMP_TCP_PCB_LISTEN]->used;
  *pool = (int)lwip_stats.memp[MEMP_PBUF_POOL]->used;
}

/* ------------------------------------------------------------------ */
/* Client-side handshake helpers                                       */
/* ------------------------------------------------------------------ */

/* Build a SYN from the given client tuple/options and inject it. */
static void
send_syn(int is_v6, u32_t client_isn, u16_t sport, const u8_t *opts,
         u16_t opts_len, const ip_addr_t *src, const ip_addr_t *dst)
{
  u8_t pkt[256];
  u16_t len;
  struct seg_spec s;
  memset(&s, 0, sizeof(s));
  s.is_v6 = is_v6;
  s.src = *src;
  s.dst = *dst;
  s.sport = sport;
  s.dport = TEST_PORT;
  s.seq = client_isn;
  s.ack = 0;
  s.flags = TCP_SYN;
  s.wnd = TEST_WND;
  s.opts = opts;
  s.opts_len = opts_len;
  len = build_pkt(pkt, sizeof(pkt), &s);
  inject(pkt, len, is_v6);
}

/* Return the server cookie ISN from the latest captured SYN|ACK. */
static u32_t
last_synack_isn(void)
{
  const struct tcp_hdr *th = cap_tcp(cap_last());
  CK((TCPH_FLAGS(th) & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK));
  return lwip_ntohl(th->seqno);
}

/* Send the completing ACK (optionally with payload and/or FIN). */
static void
send_ack(int is_v6, u32_t client_isn, u32_t server_isn, u16_t sport,
         const ip_addr_t *src, const ip_addr_t *dst, u8_t extra_flags,
         const u8_t *payload, u16_t payload_len)
{
  u8_t pkt[256];
  u16_t len;
  struct seg_spec s;
  memset(&s, 0, sizeof(s));
  s.is_v6 = is_v6;
  s.src = *src;
  s.dst = *dst;
  s.sport = sport;
  s.dport = TEST_PORT;
  s.seq = client_isn + 1u;
  s.ack = server_isn + 1u;
  s.flags = (u8_t)(TCP_ACK | extra_flags);
  s.wnd = TEST_WND;
  s.payload = payload;
  s.payload_len = payload_len;
  len = build_pkt(pkt, sizeof(pkt), &s);
  inject(pkt, len, is_v6);
}

/* Standard IPv4 client tuple. */
static ip_addr_t g_c4, g_s4, g_c6, g_s6;
static const u16_t CPORT = 40000u;

static void
init_tuples(void)
{
  g_c4 = v4(192, 0, 2, 2);
  g_s4 = v4(192, 0, 2, 1);
  g_c6 = v6(0x20010db8u, 0, 0, 2);
  g_s6 = v6(0x20010db8u, 0, 0, 1);
}

static int g_key_installed;

static void
ensure_world(void)
{
  global_init();
  init_tuples();
  if (!g_key_installed) {
    install_test_key();
    g_key_installed = 1;
  }
}

/* Locate a kind in a SYN|ACK option stream; returns option length or 0. */
static int
find_option(const u8_t *opts, u16_t optlen, u8_t kind, const u8_t **body)
{
  u16_t i = 0;
  while (i < optlen) {
    u8_t k = opts[i];
    if (k == LWIP_TCP_OPT_EOL) {
      return 0;
    }
    if (k == LWIP_TCP_OPT_NOP) {
      i++;
      continue;
    }
    if (i + 1 >= optlen) {
      return 0;
    }
    {
      u8_t len = opts[i + 1];
      if (len < 2 || (u16_t)(i + len) > optlen) {
        return 0;
      }
      if (k == kind) {
        if (body != NULL) {
          *body = &opts[i + 2];
        }
        return len;
      }
      i = (u16_t)(i + len);
    }
  }
  return 0;
}

/* Option templates (all padded to a multiple of 4). */
static const u8_t opt_mss_ws_sack[12] = {
  2, 4, 0x05, 0xB4,            /* MSS 1460 */
  1, 3, 3, 7,                  /* NOP, WND_SCALE shift 7 */
  1, 1, 4, 2                   /* NOP,NOP,SACK_PERMITTED */
};
static const u8_t opt_mss_only[4] = { 2, 4, 0x04, 0x4C }; /* MSS 1100 */
/* MSS 1460 + window scale shift 0 (must stay distinct from "no WS option"). */
static const u8_t opt_mss_ws0[8] = {
  2, 4, 0x05, 0xB4,
  1, 3, 3, 0
};
static const u8_t opt_mss_ws_ts[20] = {
  2, 4, 0x05, 0xB4,            /* MSS 1460 */
  1, 3, 3, 7,                  /* NOP, WND_SCALE 7 */
  8, 10, 0,0,0,0, 0,0,0,0,     /* TIMESTAMP (must be ignored) */
  1, 1                         /* padding */
};

/* ================================================================== */
/* cookie_wire group                                                   */
/* ================================================================== */

static int
case_siphash_vectors(void)
{
  size_t i;
  ensure_world();
  for (i = 0; i < TASK_SIPHASH24_VECTOR_COUNT; i++) {
    u8_t msg[64];
    u64_t tag;
    size_t n = task_siphash24_vectors[i].length;
    size_t j;
    for (j = 0; j < n; j++) {
      msg[j] = (u8_t)j;
    }
    tag = tcp_syn_cookie_siphash24(task_siphash24_key, msg, n);
    TASK_CHECK(tag == task_siphash24_vectors[i].tag);
  }
  return 0;
}

static int
case_v4_synack_wire_options(void)
{
  u32_t isn;
  const struct tcp_hdr *th;
  const u8_t *opts;
  u16_t optlen;
  const u8_t *body;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 1000, CPORT, opt_mss_ws_sack, sizeof(opt_mss_ws_sack),
           &g_c4, &g_s4);
  TASK_CHECK(g_tx_count == 1);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_SEG]->used == 0);

  th = cap_tcp(cap_last());
  TASK_CHECK((TCPH_FLAGS(th) & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK));
  TASK_CHECK(lwip_ntohs(th->src) == TEST_PORT);
  TASK_CHECK(lwip_ntohs(th->dest) == CPORT);
  TASK_CHECK(lwip_ntohl(th->ackno) == 1001u);
  /* The SYN window is never pre-scaled. */
  TASK_CHECK(lwip_ntohs(th->wnd) == TCPWND_MIN16(TCP_WND));

  opts = cap_tcp_opts(cap_last(), &optlen);
  TASK_CHECK(find_option(opts, optlen, LWIP_TCP_OPT_MSS, &body) == 4);
  TASK_CHECK((u16_t)((body[0] << 8) | body[1]) == TCP_MSS);
  TASK_CHECK(find_option(opts, optlen, LWIP_TCP_OPT_WS, &body) == 3);
  TASK_CHECK(body[0] == TCP_RCV_SCALE);
  TASK_CHECK(find_option(opts, optlen, LWIP_TCP_OPT_SACK_PERM, NULL) == 2);
  /* Cookie mode never negotiates timestamps. */
  TASK_CHECK(find_option(opts, optlen, LWIP_TCP_OPT_TS, NULL) == 0);

  isn = last_synack_isn();
  /* At least 24 bits of keyed MAC: the low 24 bits are not all zero across
   * repeated distinct SYNs, and high byte carries negotiation. */
  send_syn(0, 1001, CPORT + 1, opt_mss_ws_sack, sizeof(opt_mss_ws_sack),
           &g_c4, &g_s4);
  TASK_CHECK(last_synack_isn() != isn);

  close_listener();
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  return 0;
}

static int
case_duplicate_syn_same_isn(void)
{
  u32_t first;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 5000, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  first = last_synack_isn();
  /* Identical retransmitted SYN: a usable, identical SYN|ACK, still no PCB. */
  send_syn(0, 5000, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  TASK_CHECK(last_synack_isn() == first);
  TASK_CHECK(g_tx_count == 2);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_SEG]->used == 0);

  /* The retransmitted cookie completes the handshake normally. */
  send_ack(0, 5000, first, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL && g_child->state == ESTABLISHED);

  close_child();
  close_listener();
  return 0;
}

static int
case_split_pbuf_options(void)
{
  u8_t pkt[256];
  u16_t len;
  u32_t isn;
  struct seg_spec s;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  memset(&s, 0, sizeof(s));
  s.is_v6 = 0;
  s.src = g_c4;
  s.dst = g_s4;
  s.sport = CPORT + 5;
  s.dport = TEST_PORT;
  s.seq = 7000;
  s.flags = TCP_SYN;
  s.wnd = TEST_WND;
  s.opts = opt_mss_ws_sack;
  s.opts_len = sizeof(opt_mss_ws_sack);
  len = build_pkt(pkt, sizeof(pkt), &s);

  /* Split inside the TCP option stream (IP 20 + TCP 20 + 2 bytes). */
  inject_split(pkt, len, 0, 42);
  TASK_CHECK(g_tx_count == 1);
  isn = last_synack_isn();

  send_ack(0, 7000, isn, CPORT + 5, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);
  /* Options parsed across the pbuf boundary: WS and SACK restored. */
  TASK_CHECK((g_child->flags & TF_WND_SCALE) != 0);
  TASK_CHECK(g_child->snd_scale == 7);
  TASK_CHECK((g_child->flags & TF_SACK) != 0);

  close_child();
  close_listener();
  return 0;
}

static int
case_v6_handshake_wire(void)
{
  u32_t isn;
  const struct tcp_hdr *th;
  fixture_reset();
  ensure_world();
  /* Dual-stack listener accepts the IPv6 tuple. */
  g_listener = make_listener_typed(IPADDR_TYPE_ANY, 1);

  send_syn(1, 9000, CPORT, opt_mss_ws_sack, sizeof(opt_mss_ws_sack),
           &g_c6, &g_s6);
  TASK_CHECK(g_tx_count == 1);
  TASK_CHECK(g_cap[cap_last()].is_v6 == 1);
  th = cap_tcp(cap_last());
  TASK_CHECK((TCPH_FLAGS(th) & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK));
  TASK_CHECK(lwip_ntohl(th->ackno) == 9001u);
  isn = last_synack_isn();

  send_ack(1, 9000, isn, CPORT, &g_c6, &g_s6, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL &&
             g_child->state == ESTABLISHED);
  TASK_CHECK(IP_IS_V6_VAL(g_child->remote_ip));

  close_child();
  close_listener();
  return 0;
}

static int
case_mss_quantization_and_default(void)
{
  u32_t isn;
  fixture_reset();
  ensure_world();

  /* SYN advertising MSS 1100: quantized down to 1024. */
  g_listener = make_listener(1);
  send_syn(0, 2000, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 2000, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);
  TASK_CHECK(g_child->mss == 1024);
  close_child();
  close_listener();

  /* SYN without MSS: the stack default (INITIAL_MSS=536 here) is restored.
   * This SYN also carries no window scale option, so WS must stay off. */
  fixture_reset();
  g_listener = make_listener(1);
  send_syn(0, 2100, CPORT, NULL, 0, &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 2100, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);
  TASK_CHECK(g_child->mss == 536);
  TASK_CHECK((g_child->flags & TF_WND_SCALE) == 0);
  close_child();
  close_listener();
  return 0;
}

static int
case_window_scale_zero_vs_absent(void)
{
  u32_t isn;
  fixture_reset();
  ensure_world();

  /* Window scale shift 0 is negotiated and retained, not treated as
   * "window scale absent". */
  g_listener = make_listener(1);
  send_syn(0, 2200, CPORT, opt_mss_ws0, sizeof(opt_mss_ws0), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 2200, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);
  TASK_CHECK((g_child->flags & TF_WND_SCALE) != 0);
  TASK_CHECK(g_child->snd_scale == 0);
  TASK_CHECK(g_child->rcv_scale == TCP_RCV_SCALE);
  close_child();
  close_listener();

  /* The SYN|ACK window field itself is never pre-scaled. */
  fixture_reset();
  g_listener = make_listener(1);
  send_syn(0, 2210, CPORT, opt_mss_ws0, sizeof(opt_mss_ws0), &g_c4, &g_s4);
  TASK_CHECK(lwip_ntohs(cap_tcp(cap_last())->wnd) == TCPWND_MIN16(TCP_WND));
  close_listener();
  return 0;
}

static int
case_timestamp_never_negotiated(void)
{
  u32_t isn;
  const u8_t *opts;
  u16_t optlen;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 3000, CPORT, opt_mss_ws_ts, sizeof(opt_mss_ws_ts),
           &g_c4, &g_s4);
  opts = cap_tcp_opts(cap_last(), &optlen);
  TASK_CHECK(find_option(opts, optlen, LWIP_TCP_OPT_TS, NULL) == 0);
  isn = last_synack_isn();

  send_ack(0, 3000, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);
  TASK_CHECK((g_child->flags & TF_TIMESTAMP) == 0);

  close_child();
  close_listener();
  return 0;
}

/* ================================================================== */
/* cookie_accept group                                                 */
/* ================================================================== */

static int
case_flood_uses_only_transient_pbufs(void)
{
  int pcb0, seg0, listen0, pool0;
  int pcb1, seg1, listen1, pool1;
  const int N = 300;
  int i;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);
  pool_snapshot(&pcb0, &seg0, &listen0, &pool0);

  for (i = 0; i < N; i++) {
    u8_t pkt[128];
    u16_t len;
    struct seg_spec s;
    memset(&s, 0, sizeof(s));
    s.src = g_c4;
    s.dst = g_s4;
    s.sport = (u16_t)(30000u + i);
    s.dport = TEST_PORT;
    s.seq = (u32_t)(1000u + i);
    s.flags = TCP_SYN;
    s.wnd = TEST_WND;
    s.opts = opt_mss_only;
    s.opts_len = sizeof(opt_mss_only);
    len = build_pkt(pkt, sizeof(pkt), &s);
    inject(pkt, len, 0);
  }

  TASK_CHECK(g_tx_count == N);
  pool_snapshot(&pcb1, &seg1, &listen1, &pool1);
  /* No connection PCBs, segments, retransmit state or backlog growth. */
  TASK_CHECK(pcb1 == pcb0);
  TASK_CHECK(seg1 == seg0 && seg1 == 0);
  TASK_CHECK(listen1 == listen0);
  TASK_CHECK(pool1 == pool0);
  /* Heap returns to the baseline once every SYN|ACK pbuf is released. */
  TASK_CHECK(lwip_stats.mem.used == 0);

  close_listener();
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_SEG]->used == 0);
  return 0;
}

static int
case_backlog_not_consumed(void)
{
  struct tcp_pcb *p;
  struct tcp_pcb_listen *l;
  int i;
  fixture_reset();
  ensure_world();

  /* Backlog of 1: the normal path would refuse a second outstanding SYN,
   * but cookie handshakes never occupy a backlog slot. */
  p = tcp_new();
  CK(p != NULL);
  CK(tcp_bind(p, IP_ADDR_ANY, TEST_PORT) == ERR_OK);
  p = tcp_listen_with_backlog(p, 1);
  CK(p != NULL);
  tcp_accept(p, fixture_accept);
  CK(tcp_listen_syn_cookies(p, 1) == ERR_OK);
  g_listener = p;
  l = (struct tcp_pcb_listen *)p;

  for (i = 0; i < 3; i++) {
    u16_t sport = (u16_t)(41000u + i);
    u32_t client_isn = (u32_t)(6000u + i);
    u32_t isn;
    send_syn(0, client_isn, sport, opt_mss_only, sizeof(opt_mss_only),
             &g_c4, &g_s4);
    isn = last_synack_isn();
    send_ack(0, client_isn, isn, sport, &g_c4, &g_s4, 0, NULL, 0);
    /* The backlog counter never grows for a cookie handshake. */
    TASK_CHECK(l->accepts_pending == 0);
  }
  TASK_CHECK(g_accepts == 3);

  /* Tear the three accepted connections down directly. */
  while (tcp_active_pcbs != NULL) {
    tcp_abort(tcp_active_pcbs);
  }
  g_child = NULL;
  close_listener();
  return 0;
}

static int
case_valid_accept_restores_connection(void)
{
  u32_t isn;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 4000, CPORT, opt_mss_ws_sack, sizeof(opt_mss_ws_sack),
           &g_c4, &g_s4);
  isn = last_synack_isn();
  TASK_CHECK(g_accepts == 0);
  send_ack(0, 4000, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1);
  TASK_CHECK(g_child != NULL && g_child->state == ESTABLISHED);
  TASK_CHECK(g_child->rcv_nxt == 4001u);
  TASK_CHECK(g_child->snd_nxt == isn + 1u);
  TASK_CHECK(g_child->local_port == TEST_PORT && g_child->remote_port == CPORT);

  close_child();
  close_listener();
  return 0;
}

static int
case_bad_authentication_rejected(void)
{
  u32_t isn;
  u8_t pkt[128];
  u16_t len;
  struct seg_spec s;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 4100, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();

  /* Flip one MAC bit; the packet still carries a valid TCP checksum. */
  memset(&s, 0, sizeof(s));
  s.src = g_c4;
  s.dst = g_s4;
  s.sport = CPORT;
  s.dport = TEST_PORT;
  s.seq = 4101;
  s.ack = (isn ^ 0x1u) + 1u;
  s.flags = TCP_ACK;
  s.wnd = TEST_WND;
  len = build_pkt(pkt, sizeof(pkt), &s);
  inject(pkt, len, 0);

  TASK_CHECK(g_accepts == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(g_tx_count == 1); /* no RST, no retry, silent drop */

  close_listener();
  return 0;
}

static int
case_rst_never_establishes(void)
{
  u32_t isn;
  u8_t pkt[128];
  u16_t len;
  struct seg_spec s;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 4150, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();

  /* A well-formed cookie carried on an ACK+RST must be ignored entirely. */
  memset(&s, 0, sizeof(s));
  s.src = g_c4;
  s.dst = g_s4;
  s.sport = CPORT;
  s.dport = TEST_PORT;
  s.seq = 4151;
  s.ack = isn + 1u; /* valid cookie acknowledgement */
  s.flags = (u8_t)(TCP_ACK | TCP_RST);
  s.wnd = TEST_WND;
  len = build_pkt(pkt, sizeof(pkt), &s);
  inject(pkt, len, 0);

  TASK_CHECK(g_accepts == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(g_tx_count == 1); /* only the SYN|ACK; RST produces no reply */

  close_listener();
  return 0;
}

static int
case_ack_with_data_delivered_once(void)
{
  u32_t isn;
  static const u8_t ping[4] = { 'P', 'I', 'N', 'G' };
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 4200, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 4200, isn, CPORT, &g_c4, &g_s4, TCP_PSH, ping, sizeof(ping));

  TASK_CHECK(g_accepts == 1);
  TASK_CHECK(g_recv_bytes == 4);
  TASK_CHECK(memcmp(g_last_data, ping, 4) == 0);
  TASK_CHECK(g_child != NULL && g_child->rcv_nxt == 4205u);

  close_child();
  close_listener();
  return 0;
}

static int
case_ack_with_fin(void)
{
  u32_t isn;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 4300, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 4300, isn, CPORT, &g_c4, &g_s4, TCP_FIN, NULL, 0);

  TASK_CHECK(g_accepts == 1);
  TASK_CHECK(g_fins == 1);
  TASK_CHECK(g_child != NULL && g_child->state == CLOSE_WAIT);

  close_child();
  close_listener();
  return 0;
}

static int
case_accept_callback_abort(void)
{
  u32_t isn;
  struct tcp_pcb *p;
  fixture_reset();
  ensure_world();
  p = tcp_new();
  TASK_CHECK(p != NULL);
  TASK_CHECK(tcp_bind(p, IP_ADDR_ANY, TEST_PORT) == ERR_OK);
  p = tcp_listen_with_backlog(p, 4);
  TASK_CHECK(p != NULL);
  tcp_accept(p, abort_accept);
  TASK_CHECK(tcp_listen_syn_cookies(p, 1) == ERR_OK);
  g_listener = p;

  send_syn(0, 4400, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 4400, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);

  TASK_CHECK(g_accepts == 1 && g_aborts == 1);
  TASK_CHECK(g_child == NULL);
  /* The aborted PCB leaves no resource behind. */
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_SEG]->used == 0);

  close_listener();
  return 0;
}

static int
case_alloc_failure_keeps_ownership(void)
{
  u32_t isn;
  struct tcp_pcb *fillers[MEMP_NUM_TCP_PCB];
  int i;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  for (i = 0; i < MEMP_NUM_TCP_PCB; i++) {
    fillers[i] = tcp_new();
    TASK_CHECK(fillers[i] != NULL);
  }

  send_syn(0, 4500, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 4500, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);

  /* Authenticated, but no PCB available: ERR_MEM accept event, no leak. */
  TASK_CHECK(g_accepts == 0);
  TASK_CHECK(g_memerr_accepts == 1);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_SEG]->used == 0);

  for (i = 0; i < MEMP_NUM_TCP_PCB; i++) {
    tcp_abort(fillers[i]);
  }
  close_listener();
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  return 0;
}

static int
case_bidirectional_traffic(void)
{
  u32_t isn;
  const struct tcp_hdr *th;
  u16_t ip_hlen, tcp_hlen, payload_off;
  static const u8_t pong[4] = { 'P', 'O', 'N', 'G' };
  static const u8_t ping[4] = { 'P', 'I', 'N', 'G' };
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 4600, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 4600, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);

  /* Client -> server data. send_ack() emits seq = client SYN ISN + 1, which
   * is rcv_nxt (4601): the first payload byte after the SYN. */
  send_ack(0, 4600, isn, CPORT, &g_c4, &g_s4, TCP_PSH, ping, sizeof(ping));
  TASK_CHECK(g_recv_bytes == 4);

  /* Server -> client data through the regular tcp_write/tcp_output path. */
  TASK_CHECK(tcp_write(g_child, pong, 4, TCP_WRITE_FLAG_COPY) == ERR_OK);
  TASK_CHECK(tcp_output(g_child) == ERR_OK);
  th = cap_tcp(cap_last());
  ip_hlen = IPH_HL_BYTES(cap_ip4(cap_last()));
  tcp_hlen = TCPH_HDRLEN_BYTES(th);
  payload_off = (u16_t)(ip_hlen + tcp_hlen);
  TASK_CHECK(g_cap[cap_last()].len == payload_off + 4);
  TASK_CHECK(memcmp(g_cap[cap_last()].data + payload_off, pong, 4) == 0);

  close_child();
  close_listener();
  return 0;
}

static int
case_legacy_listener_uses_normal_path(void)
{
  u32_t isn;
  int pcb_before, seg_before, listen_before, pool_before;
  int pcb_after, seg_after, listen_after, pool_after;
  fixture_reset();
  ensure_world();
  pool_snapshot(&pcb_before, &seg_before, &listen_before, &pool_before);
  g_listener = make_listener(0); /* cookie mode off */

  send_syn(0, 4700, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  /* Normal half-open path: a SYN_RCVD PCB and a queued SYN segment. */
  TASK_CHECK(tcp_active_pcbs != NULL && tcp_active_pcbs->state == SYN_RCVD);
  pool_snapshot(&pcb_after, &seg_after, &listen_after, &pool_after);
  TASK_CHECK(pcb_after == pcb_before + 1);
  TASK_CHECK(seg_after == seg_before + 1);
  isn = last_synack_isn();

  send_ack(0, 4700, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL &&
             g_child->state == ESTABLISHED);

  close_child();
  close_listener();
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_SEG]->used == 0);
  return 0;
}

/* ================================================================== */
/* cookie_lifetime group                                               */
/* ================================================================== */

static int
case_current_and_previous_slice(void)
{
  u32_t isn;
  fixture_reset();
  ensure_world();
  g_clock = 1000;
  g_listener = make_listener(1);

  /* Flow A: cookie minted at slice 1000, completed one slice later. */
  send_syn(0, 5000, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  g_clock = 1001;
  send_ack(0, 5000, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1);
  close_child();

  /* Flow B: cookie minted at 1001 is two slices stale by completion. */
  send_syn(0, 5100, CPORT + 1, opt_mss_only, sizeof(opt_mss_only),
           &g_c4, &g_s4);
  isn = last_synack_isn();
  g_clock = 1003; /* only 1003 (current) and 1002 (previous) valid */
  send_ack(0, 5100, isn, CPORT + 1, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1); /* still just flow A */
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);

  close_listener();
  return 0;
}

static int
case_slice_wraparound(void)
{
  u32_t isn;
  fixture_reset();
  ensure_world();
  g_clock = 0xFFFFFFFFu;
  g_listener = make_listener(1);

  send_syn(0, 5200, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  g_clock = 0; /* UINT32_MAX -> 0 is a normal adjacent wraparound */
  send_ack(0, 5200, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL &&
             g_child->state == ESTABLISHED);

  close_child();
  close_listener();
  return 0;
}

static int
case_key_rotation_invalidates_old_cookies(void)
{
  u32_t isn;
  u8_t other_key[TCP_SYN_COOKIE_KEY_LEN];
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 5300, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();

  /* Rotate to a different key: old cookie must fail. */
  memset(other_key, 0xA5, sizeof(other_key));
  TASK_CHECK(tcp_syn_cookie_set_key(other_key) == ERR_OK);
  send_ack(0, 5300, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);

  /* A fresh handshake under the new epoch succeeds. */
  send_syn(0, 5310, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 5310, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);
  close_child();

  /* Reinstalling the byte-identical original key still starts a new epoch
   * and invalidates outstanding cookies. */
  {
    unsigned before;
    send_syn(0, 5320, CPORT + 2, opt_mss_only, sizeof(opt_mss_only),
             &g_c4, &g_s4);
    isn = last_synack_isn();
    before = g_accepts;
    TASK_CHECK(tcp_syn_cookie_set_key(other_key) == ERR_OK); /* same bytes */
    send_ack(0, 5320, isn, CPORT + 2, &g_c4, &g_s4, 0, NULL, 0);
    TASK_CHECK(g_accepts == before); /* new epoch rejects the old cookie */
    TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  }

  close_listener();
  return 0;
}

static int
case_listener_rebuild_new_domain(void)
{
  u32_t isn;
  u32_t first_lifetime;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);
  first_lifetime = ((struct tcp_pcb_listen *)g_listener)->syn_cookie_lifetime;

  send_syn(0, 5400, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();

  close_listener();
  g_listener = make_listener(1);
  TASK_CHECK(((struct tcp_pcb_listen *)g_listener)->syn_cookie_lifetime !=
             first_lifetime);

  /* Cookie from the previous listener lifetime is rejected. */
  send_ack(0, 5400, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);

  /* New handshake on the rebuilt listener works. */
  send_syn(0, 5410, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();
  send_ack(0, 5410, isn, CPORT, &g_c4, &g_s4, 0, NULL, 0);
  TASK_CHECK(g_accepts == 1 && g_child != NULL);

  close_child();
  close_listener();
  return 0;
}

static int
case_tampered_tuple_rejected(void)
{
  u32_t isn;
  u8_t pkt[128];
  u16_t len;
  struct seg_spec s;
  fixture_reset();
  ensure_world();
  g_listener = make_listener(1);

  send_syn(0, 5500, CPORT, opt_mss_only, sizeof(opt_mss_only), &g_c4, &g_s4);
  isn = last_synack_isn();

  /* Reuse the cookie from a different source port. The checksum is real,
   * so this exercises MAC coverage of the four-tuple, not checksum drop. */
  memset(&s, 0, sizeof(s));
  s.src = g_c4;
  s.dst = g_s4;
  s.sport = CPORT + 9;
  s.dport = TEST_PORT;
  s.seq = 5501;
  s.ack = isn + 1u;
  s.flags = TCP_ACK;
  s.wnd = TEST_WND;
  len = build_pkt(pkt, sizeof(pkt), &s);
  inject(pkt, len, 0);

  TASK_CHECK(g_accepts == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);

  close_listener();
  return 0;
}

static int
case_tampered_v6_tuple_rejected(void)
{
  u32_t isn;
  u8_t pkt[128];
  u16_t len;
  struct seg_spec s;
  ip_addr_t wrong_src;
  fixture_reset();
  ensure_world();
  /* Dual-stack listener so the IPv6 tuple reaches the cookie path. */
  g_listener = make_listener_typed(IPADDR_TYPE_ANY, 1);

  send_syn(1, 5600, CPORT, opt_mss_only, sizeof(opt_mss_only),
           &g_c6, &g_s6);
  isn = last_synack_isn();

  /* Replay the valid cookie acknowledgement from a different IPv6 source
   * address. The real checksum passes, so the MAC on the six-tuple is what
   * must reject it. */
  wrong_src = v6(0x20010db8u, 0, 0, 3);
  memset(&s, 0, sizeof(s));
  s.is_v6 = 1;
  s.src = wrong_src;
  s.dst = g_s6;
  s.sport = CPORT;
  s.dport = TEST_PORT;
  s.seq = 5601;
  s.ack = isn + 1u;
  s.flags = TCP_ACK;
  s.wnd = TEST_WND;
  len = build_pkt(pkt, sizeof(pkt), &s);
  inject(pkt, len, 1);

  TASK_CHECK(g_accepts == 0);
  TASK_CHECK(lwip_stats.memp[MEMP_TCP_PCB]->used == 0);
  TASK_CHECK(g_tx_count == 1); /* only the SYN|ACK; silent drop, no RST */

  close_listener();
  return 0;
}

static int
case_enable_contract(void)
{
  struct tcp_pcb *closed;
  struct tcp_pcb *listener;
  fixture_reset();
  ensure_world();

  /* Mode defaults to off and cannot be enabled on a non-listening PCB. */
  closed = tcp_new();
  TASK_CHECK(closed != NULL);
  TASK_CHECK(tcp_listen_syn_cookies(NULL, 1) == ERR_VAL);
  TASK_CHECK(tcp_listen_syn_cookies(closed, 1) == ERR_VAL);
  tcp_abort(closed);

  listener = make_listener(0);
  TASK_CHECK(tcp_listen_syn_cookies_enabled(listener) == 0);

  /* Missing clock: enable must be refused. */
  tcp_syn_cookie_set_clock(NULL, NULL);
  TASK_CHECK(tcp_listen_syn_cookies(listener, 1) == ERR_ARG);
  TASK_CHECK(tcp_listen_syn_cookies_enabled(listener) == 0);

  /* Restore the clock (key was installed by ensure_world): now accepted. */
  tcp_syn_cookie_set_clock(test_clock, NULL);
  TASK_CHECK(tcp_listen_syn_cookies(listener, 1) == ERR_OK);
  TASK_CHECK(tcp_listen_syn_cookies_enabled(listener) == 1);

  /* Disabling works and leaves the listener usable on the legacy path. */
  TASK_CHECK(tcp_listen_syn_cookies(listener, 0) == ERR_OK);
  TASK_CHECK(tcp_listen_syn_cookies_enabled(listener) == 0);

  g_listener = listener;
  close_listener();
  return 0;
}

/* ------------------------------------------------------------------ */
/* Case table                                                          */
/* ------------------------------------------------------------------ */

#define CASE(grp, nm) { grp, #nm, nm }

const struct task_case task_cases[] = {
  CASE("cookie_wire", case_siphash_vectors),
  CASE("cookie_wire", case_v4_synack_wire_options),
  CASE("cookie_wire", case_duplicate_syn_same_isn),
  CASE("cookie_wire", case_split_pbuf_options),
  CASE("cookie_wire", case_v6_handshake_wire),
  CASE("cookie_wire", case_mss_quantization_and_default),
  CASE("cookie_wire", case_window_scale_zero_vs_absent),
  CASE("cookie_wire", case_timestamp_never_negotiated),

  CASE("cookie_accept", case_flood_uses_only_transient_pbufs),
  CASE("cookie_accept", case_backlog_not_consumed),
  CASE("cookie_accept", case_valid_accept_restores_connection),
  CASE("cookie_accept", case_bad_authentication_rejected),
  CASE("cookie_accept", case_rst_never_establishes),
  CASE("cookie_accept", case_ack_with_data_delivered_once),
  CASE("cookie_accept", case_ack_with_fin),
  CASE("cookie_accept", case_accept_callback_abort),
  CASE("cookie_accept", case_alloc_failure_keeps_ownership),
  CASE("cookie_accept", case_bidirectional_traffic),
  CASE("cookie_accept", case_legacy_listener_uses_normal_path),

  CASE("cookie_lifetime", case_current_and_previous_slice),
  CASE("cookie_lifetime", case_slice_wraparound),
  CASE("cookie_lifetime", case_key_rotation_invalidates_old_cookies),
  CASE("cookie_lifetime", case_listener_rebuild_new_domain),
  CASE("cookie_lifetime", case_tampered_tuple_rejected),
  CASE("cookie_lifetime", case_tampered_v6_tuple_rejected),
  CASE("cookie_lifetime", case_enable_contract),
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

