// Example: receive-side TMMBR bitrate control for a plaintext RTP sender.
//
// This program builds a minimal RTCPInstance with a video RTPSink, enables
// TMMBR handling, and feeds it two compound RTCP reports (as if they had come
// from two receiving endpoints).  It shows:
//
//   * the effective net-media-bitrate envelope formed by several receivers,
//     each with its own total-bitrate cap and per-packet header overhead;
//   * the immediate tightening, and the guarded (delayed) relaxation;
//   * a receiver leaving (BYE) and a request expiring, both driving the same
//     state progression and the same guarded relaxation;
//   * the shape of the TMMBN that is sent back.
//
// Callback ownership and scope:
//   * "onLimit" is called synchronously from inside RTCPInstance, from either
//     the normal RTCP scheduling context or an explicit tickTMMBR()/receive.
//     It must not re-enter or destroy the RTCPInstance.  The value passed is
//     the net media bitrate the application may use (UINT64_MAX = unlimited);
//     honoring it (encoder control) is the application's business, not this
//     library's.
//   * "clock" is ours and is used for all TMMBR timing; it must be monotonic.
//   * "send" replaces the real RTCP output in this example so the demo is
//     self-contained; when it is NULL the original RTPInterface path is used.
//     The packet buffer passed to "send" is borrowed for the call only.  A
//     False return means "not published" and is retried on a later
//     tick/receive/delivery.
//
// This is not an AVPF/SDP negotiation example: the mode is off by default and
// must be enabled explicitly, and it applies to a plaintext single-Stream
// sender only (no SRTCP, no encoder, no retransmission).

#include "BasicUsageEnvironment.hh"
#include "SimpleRTPSink.hh"
#include "RTCP.hh"
#include "RTCPBitrateController.hh"

#include <stdio.h>
#include <string.h>
#include <vector>

static uint64_t gNowUs = 1000000; // a manual monotonic clock, in microseconds
static uint64_t clockNow(void*) { return gNowUs; }

static void onLimit(void* /*clientData*/, uint64_t bitsPerSecond) {
  if (bitsPerSecond == UINT64_MAX) {
    printf("  [app] limit -> unlimited\n");
  } else {
    printf("  [app] limit -> %llu bps\n", (unsigned long long)bitsPerSecond);
  }
}

// Prints the TMMBN portion of a compound packet.
static Boolean onSend(void* /*clientData*/, unsigned char const* packet,
                      unsigned size) {
  unsigned pos = 0;
  while (pos + 4 <= size) {
    uint32_t w = ((uint32_t)packet[pos]<<24) | ((uint32_t)packet[pos+1]<<16) |
                 ((uint32_t)packet[pos+2]<<8) | packet[pos+3];
    unsigned pt = (w>>16)&0xFF, fmt = (w>>24)&0x1F, words = w & 0xFFFF;
    unsigned total = (words+1)*4;
    if (pt == RTCP_PT_RTPFB && fmt == 4) {
      printf("  [tx ] TMMBN %u bytes, %u boundaries:",
             total, (words - 2)/2);
      for (unsigned off = 12; off + 8 <= total; off += 8) {
        uint32_t owner = ((uint32_t)packet[pos+off]<<24) |
                         ((uint32_t)packet[pos+off+1]<<16) |
                         ((uint32_t)packet[pos+off+2]<<8) | packet[pos+off+3];
        printf(" ssrc=0x%08x", owner);
      }
      printf("\n");
    }
    pos += total;
  }
  return True; // publication succeeded
}

// ---- A tiny compound-packet builder (RR first, then TMMBR(s)) ----

static void word(std::vector<unsigned char>& v, uint32_t w) {
  v.push_back((unsigned char)(w>>24));
  v.push_back((unsigned char)(w>>16));
  v.push_back((unsigned char)(w>>8));
  v.push_back((unsigned char)w);
}

static uint32_t tmmbrValue(unsigned exp, uint32_t mantissa, unsigned overhead) {
  return ((uint32_t)(exp & 0x3F) << 26) | ((mantissa & 0x1FFFF) << 9) |
         (overhead & 0x1FF);
}

// Encodes a total bitrate (bps) into exp/mantissa, choosing the smallest
// exponent that fits the 17-bit mantissa.
static uint32_t tmmbrValueFromBps(uint64_t bitsPerSecond, unsigned overhead) {
  unsigned exp = 0;
  while (bitsPerSecond > 0x1FFFF && exp < 63) {
    bitsPerSecond = (bitsPerSecond + 1) / 2; // round up
    ++exp;
  }
  return tmmbrValue(exp, (uint32_t)bitsPerSecond, overhead);
}

static std::vector<unsigned char> tmmbrReport(uint32_t requester,
                                              uint32_t target,
                                              uint32_t value) {
  std::vector<unsigned char> v;
  // An (empty) RR so that the first subpacket is acceptable:
  word(v, 0x80000000u | (RTCP_PT_RR<<16) | 1);
  word(v, 0);
  // TMMBR: PT 205, FMT 3; sender = requester; common media SSRC = 0;
  // one FCI (target stream + exp/mantissa/overhead word).
  word(v, 0x80000000u | (3u<<24) | (RTCP_PT_RTPFB<<16) | 4);
  word(v, requester);
  word(v, 0);
  word(v, target);
  word(v, value);
  return v;
}

int main() {
  TaskScheduler* scheduler = BasicTaskScheduler::createNew();
  UsageEnvironment* env = BasicUsageEnvironment::createNew(*scheduler);
  sockaddr_storage addr;
  memset(&addr, 0, sizeof addr);
  reinterpret_cast<sockaddr_in*>(&addr)->sin_family = AF_INET;
  Groupsock rtpGs(*env, addr, Port(0), 1);
  Groupsock rtcpGs(*env, addr, Port(0), 1);

  RTPSink* sink = SimpleRTPSink::createNew(*env, &rtpGs, 96, 90000,
                                           "video", "tmmbr-demo");
  RTCPInstance* rtcp = RTCPInstance::createNew(*env, &rtcpGs, 128,
                                               (unsigned char const*)"tmmbr-demo",
                                               sink, NULL);

  // TTL 5 s, guard 1 s, 10 packets/s; manual clock; captured output.
  Boolean ok = rtcp->enableTMMBR(5000000, 1000000, 10,
                                 onLimit, NULL, clockNow, NULL, onSend, NULL);
  if (!ok) {
    fprintf(stderr, "enableTMMBR() failed\n");
    return 1;
  }
  printf("TMMBR control enabled: ttl=5s guard=1s rate=10 pps\n");

  uint32_t const ourSSRC = sink->SSRC();
  uint32_t const receiverA = 0xA0000001;
  uint32_t const receiverB = 0xB0000001;
  sockaddr_storage from;
  memset(&from, 0, sizeof from);
  reinterpret_cast<sockaddr_in*>(&from)->sin_family = AF_INET;

  // Receiver A asks for 4 Mbps total with 40 bytes of header overhead.
  // Receiver B asks for 3 Mbps total with no overhead.
  // Their net-rate lines:  A(p) = 4e6 - 320*p   B(p) = 3e6.
  printf("\n1) Receiver A: 4 Mbps, 40 B overhead\n");
  std::vector<unsigned char> a = tmmbrReport(receiverA, ourSSRC,
                                             tmmbrValueFromBps(4000000, 40));
  rtcp->injectReport(&a[0], (unsigned)a.size(), from);

  printf("2) Receiver B: 3 Mbps, no overhead (tighter at 10 pps)\n");
  std::vector<unsigned char> b = tmmbrReport(receiverB, ourSSRC,
                                             tmmbrValueFromBps(3000000, 0));
  rtcp->injectReport(&b[0], (unsigned)b.size(), from);
  printf("   current limit = %llu bps\n",
         (unsigned long long)rtcp->currentTMMBRLimit());

  // Receiver B leaves (BYE).  Receiver A's line becomes the only constraint;
  // the limit is now A(10) = 4e6 - 3200 = 3996800, but relaxing requires the
  // guard period: the effective limit stays until the guard elapses.
  printf("\n3) Receiver B sends BYE\n");
  std::vector<unsigned char> bye;
  word(bye, 0x80000000u | (RTCP_PT_RR<<16) | 1); // first subpacket: an RR
  word(bye, 0);
  word(bye, 0x80000000u | (1u<<24) | (RTCP_PT_BYE<<16) | 1);
  word(bye, receiverB);
  rtcp->injectReport(&bye[0], (unsigned)bye.size(), from);
  printf("   limit after BYE (still guarded) = %llu bps\n",
         (unsigned long long)rtcp->currentTMMBRLimit());

  // Advance the manual clock past the guard period and tick explicitly.  This
  // is equivalent to what the scheduler would do on its own.
  printf("\n4) Advance clock by 1.1 s; explicit tick\n");
  gNowUs += 1100000;
  rtcp->tickTMMBR();
  printf("   limit after guard = %llu bps\n",
         (unsigned long long)rtcp->currentTMMBRLimit());

  // Receiver A goes silent; its request expires.  With nothing left, the
  // stream is unlimited again (announced with an empty boundary set), but
  // the expiry-driven relaxation still observes the guard first.
  printf("\n5) Receiver A expires after TTL; advance clock by 5.5 s\n");
  gNowUs += 5500000;
  rtcp->tickTMMBR();
  printf("   limit right after expiry (guarded) = %llu bps\n",
         (unsigned long long)rtcp->currentTMMBRLimit());
  gNowUs += 1100000;
  rtcp->tickTMMBR();
  printf("   limit after guard = %llu (UINT64_MAX = unlimited)\n",
         (unsigned long long)rtcp->currentTMMBRLimit());

  printf("\nDisabling TMMBR restores unlimited and clears all state.\n");
  rtcp->disableTMMBR();
  printf("   final limit = %llu\n",
         (unsigned long long)rtcp->currentTMMBRLimit());

  Medium::close(rtcp);
  Medium::close(sink);
  env->reclaim();
  delete scheduler;
  return 0;
}
