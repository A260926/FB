// Tests for receive-side TMMBR bitrate control (RTCPInstance::enableTMMBR).
//
// Everything is driven through the production entry points:
//   * packets are handed to RTCPInstance::injectReport() (the same path the
//     network receive loop uses);
//   * time is advanced with a replaceable monotonic clock and the explicit
//     RTCPInstance::tickTMMBR();
//   * outgoing TMMBN is captured with a replaceable send handler.
//
// Registered into the "envelope", "transitions" and "integration" groups,
// using TASK_CHECK to verify the actual results.

#include "RTCP.hh"
#include "BasicUsageEnvironment.hh"
#include "SimpleRTPSink.hh"
#include "../task_support/check.h"

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <vector>

////////// A scheduler we control completely //////////

class ManualTaskScheduler : public TaskScheduler {
public:
  ManualTaskScheduler() : fNextToken(1), fNowUs(0) {}

  virtual TaskToken scheduleDelayedTask(int64_t microseconds, TaskFunc* proc,
                                        void* clientData) {
    Delayed d;
    d.token = (void*)(intptr_t)(fNextToken++);
    d.fireAtUs = fNowUs + (uint64_t)(microseconds > 0 ? microseconds : 0);
    d.proc = proc;
    d.clientData = clientData;
    fDelayed.push_back(d);
    return d.token;
  }

  virtual void unscheduleDelayedTask(TaskToken& prevTask) {
    if (prevTask == NULL) return;
    for (size_t i = 0; i < fDelayed.size(); ++i) {
      if (fDelayed[i].token == prevTask) { fDelayed.erase(fDelayed.begin()+i); break; }
    }
    prevTask = NULL;
  }

  void setNow(uint64_t us) { fNowUs = us; }
  uint64_t now() const { return fNowUs; }
  size_t pending() const { return fDelayed.size(); }

  // Fire every task whose deadline has arrived, earliest first.
  void runDue() {
    for (;;) {
      size_t best = fDelayed.size();
      for (size_t i = 0; i < fDelayed.size(); ++i) {
        if (fDelayed[i].fireAtUs > fNowUs) continue;
        if (best == fDelayed.size() || fDelayed[i].fireAtUs < fDelayed[best].fireAtUs) best = i;
      }
      if (best == fDelayed.size()) break;
      Delayed d = fDelayed[best];
      fDelayed.erase(fDelayed.begin()+best);
      (*d.proc)(d.clientData);
    }
  }

  // The earliest pending deadline (absolute), or 0 if none.
  uint64_t earliestDeadline() const {
    uint64_t best = 0;
    for (size_t i = 0; i < fDelayed.size(); ++i) {
      if (best == 0 || fDelayed[i].fireAtUs < best) best = fDelayed[i].fireAtUs;
    }
    return best;
  }

  // Redefined pure virtuals that are not exercised here:
  virtual void setBackgroundHandling(int, int, BackgroundHandlerProc*, void*) {}
  virtual void moveSocketHandling(int, int) {}
  virtual void doEventLoop(EventLoopWatchVariable* = NULL) {}
  virtual EventTriggerId createEventTrigger(TaskFunc*) { return 0; }
  virtual void deleteEventTrigger(EventTriggerId) {}
  virtual void triggerEvent(EventTriggerId, void* = NULL) {}

private:
  struct Delayed {
    TaskToken token;
    uint64_t fireAtUs;
    TaskFunc* proc;
    void* clientData;
  };
  intptr_t fNextToken;
  uint64_t fNowUs;
  std::vector<Delayed> fDelayed;
};

////////// Test fixture //////////

static ManualTaskScheduler* gScheduler;
static UsageEnvironment* gEnv;
static RTCPInstance* gInstance;
static RTPSink* gSink;
static Groupsock* gRtpGs;
static Groupsock* gRtcpGs;
static uint32_t gOurSSRC;

static uint64_t gNowUs = 1000000;
static uint64_t gClockValue(void*) { return gNowUs; }

static std::vector<uint64_t> gLimitCalls;
static void gLimit(void*, uint64_t bps) { gLimitCalls.push_back(bps); }

static std::vector<std::vector<unsigned char> > gSent;
static int gSendAttempts = 0;
static int gFailSendsRemaining = 0;
static Boolean gSend(void*, unsigned char const* packet, unsigned size) {
  ++gSendAttempts;
  if (gFailSendsRemaining > 0) { --gFailSendsRemaining; return False; }
  gSent.push_back(std::vector<unsigned char>(packet, packet+size));
  return True;
}

static void makeFixture() {
  gScheduler = new ManualTaskScheduler;
  gEnv = BasicUsageEnvironment::createNew(*gScheduler);
  sockaddr_storage addr;
  memset(&addr, 0, sizeof addr);
  reinterpret_cast<sockaddr_in*>(&addr)->sin_family = AF_INET;
  gRtpGs = new Groupsock(*gEnv, addr, Port(0), 1);
  gRtcpGs = new Groupsock(*gEnv, addr, Port(0), 1);
  gSink = SimpleRTPSink::createNew(*gEnv, gRtpGs, 96, 90000, "video", "tmmbr-test");
  gInstance = RTCPInstance::createNew(*gEnv, gRtcpGs, 64,
                                      (unsigned char const*)"tmmbr-test", gSink, NULL);
  gOurSSRC = gSink->SSRC();

  gNowUs = 1000000;
  gLimitCalls.clear();
  gSent.clear();
  gSendAttempts = 0;
  gFailSendsRemaining = 0;
}

static void destroyFixture() {
  if (gInstance != NULL) Medium::close(gInstance);
  if (gSink != NULL) Medium::close(gSink);
  if (gRtpGs != NULL) delete gRtpGs;
  if (gRtcpGs != NULL) delete gRtcpGs;
  if (gEnv != NULL) gEnv->reclaim();
  delete gScheduler;
  gInstance = NULL; gSink = NULL; gRtpGs = NULL; gRtcpGs = NULL; gEnv = NULL; gScheduler = NULL;
}

static Boolean enable(unsigned ttlUS = 1000000, unsigned guardUS = 0,
                      unsigned pps = 0) {
  return gInstance->enableTMMBR(ttlUS, guardUS, pps, gLimit, NULL,
                                gClockValue, NULL, gSend, NULL);
}

static void inject(std::vector<unsigned char> const& packet) {
  sockaddr_storage from;
  memset(&from, 0, sizeof from);
  reinterpret_cast<sockaddr_in*>(&from)->sin_family = AF_INET;
  gInstance->injectReport(packet.empty() ? NULL : &packet[0],
                          (unsigned)packet.size(), from);
}

////////// Packet building //////////

static void appendWord(std::vector<unsigned char>& v, uint32_t w) {
  v.push_back((unsigned char)(w>>24));
  v.push_back((unsigned char)(w>>16));
  v.push_back((unsigned char)(w>>8));
  v.push_back((unsigned char)w);
}

static uint32_t tmmbrWord(unsigned exp, uint32_t mantissa, unsigned overhead) {
  return ((uint32_t)(exp & 0x3F) << 26) | ((mantissa & 0x1FFFF) << 9) | (overhead & 0x1FF);
}

// Append a complete first subpacket (an empty RR) to keep the compound valid.
static void appendEmptyRR(std::vector<unsigned char>& v) {
  appendWord(v, 0x80000000u | (RTCP_PT_RR<<16) | 1);
  appendWord(v, 0); // reporter SSRC
}

static void appendTMMBR(std::vector<unsigned char>& v, uint32_t requester,
                        std::vector<std::pair<uint32_t,uint32_t> > const& fcis,
                        uint32_t mediaSSRC = 0) {
  unsigned words = 2 + 2*(unsigned)fcis.size(); // header excluded
  appendWord(v, 0x80000000u | (3u<<24) | (RTCP_PT_RTPFB<<16) | words);
  appendWord(v, requester);
  appendWord(v, mediaSSRC);
  for (size_t i = 0; i < fcis.size(); ++i) {
    appendWord(v, fcis[i].first);
    appendWord(v, fcis[i].second);
  }
}

static void appendBYE(std::vector<unsigned char>& v, std::vector<uint32_t> const& ssrcs) {
  // Length field = total words - 1 = (header + N SSRCs) - 1 = N.
  appendWord(v, 0x80000000u | ((uint32_t)ssrcs.size()<<24) | (RTCP_PT_BYE<<16) | (uint32_t)ssrcs.size());
  for (size_t i = 0; i < ssrcs.size(); ++i) appendWord(v, ssrcs[i]);
}

static std::vector<unsigned char> packetWith(std::vector<uint32_t> const& requesters,
                                              std::vector<uint32_t> const& values) {
  std::vector<unsigned char> v;
  appendEmptyRR(v);
  for (size_t i = 0; i < requesters.size(); ++i) {
    std::vector<std::pair<uint32_t,uint32_t> > fcis;
    fcis.push_back(std::make_pair(gOurSSRC, values[i]));
    appendTMMBR(v, requesters[i], fcis);
  }
  return v;
}

static std::vector<unsigned char> single(uint32_t requester, uint32_t value) {
  std::vector<uint32_t> rq(1, requester), va(1, value);
  return packetWith(rq, va);
}

////////// Parsing the produced TMMBN //////////

struct ParsedFCI { uint32_t ssrc; uint32_t raw; };

struct ParsedCompound {
  bool sawSR, sawSDES, sawTMMBN;
  unsigned fmt;
  uint32_t senderSSRC;
  uint32_t mediaSSRC;
  std::vector<ParsedFCI> fcis;
  bool wellFormed;
};

static ParsedCompound parseCompound(std::vector<unsigned char> const& p) {
  ParsedCompound out;
  out.sawSR = out.sawSDES = out.sawTMMBN = false;
  out.fmt = 0; out.senderSSRC = 0; out.mediaSSRC = 0;
  out.wellFormed = true;
  unsigned pos = 0;
  while (pos < p.size()) {
    if (p.size() - pos < 4) { out.wellFormed = false; break; }
    uint32_t w = ((uint32_t)p[pos]<<24)|((uint32_t)p[pos+1]<<16)|((uint32_t)p[pos+2]<<8)|p[pos+3];
    unsigned version = (w>>30)&3;
    unsigned rc = (w>>24)&0x1F;
    unsigned pt = (w>>16)&0xFF;
    unsigned words = w & 0xFFFF;
    if (version != 2 || words == 0) { out.wellFormed = false; break; }
    unsigned total = (words+1)*4;
    if (pos + total > p.size()) { out.wellFormed = false; break; }
    if (pt == RTCP_PT_SR) out.sawSR = true;
    else if (pt == RTCP_PT_SDES) out.sawSDES = true;
    else if (pt == RTCP_PT_RTPFB && rc == 4) {
      out.sawTMMBN = true;
      out.fmt = rc;
      out.senderSSRC = ((uint32_t)p[pos+4]<<24)|((uint32_t)p[pos+5]<<16)|((uint32_t)p[pos+6]<<8)|p[pos+7];
      out.mediaSSRC = ((uint32_t)p[pos+8]<<24)|((uint32_t)p[pos+9]<<16)|((uint32_t)p[pos+10]<<8)|p[pos+11];
      unsigned fciBytes = total - 12;
      if (fciBytes % 8 != 0) { out.wellFormed = false; break; }
      for (unsigned off = 12; off < total; off += 8) {
        ParsedFCI f;
        f.ssrc = ((uint32_t)p[pos+off]<<24)|((uint32_t)p[pos+off+1]<<16)|((uint32_t)p[pos+off+2]<<8)|p[pos+off+3];
        f.raw = ((uint32_t)p[pos+off+4]<<24)|((uint32_t)p[pos+off+5]<<16)|((uint32_t)p[pos+off+6]<<8)|p[pos+off+7];
        out.fcis.push_back(f);
      }
    }
    pos += total;
  }
  if (pos != p.size()) out.wellFormed = false;
  return out;
}

static std::vector<ParsedFCI> lastBoundaries() {
  if (gSent.empty()) return std::vector<ParsedFCI>();
  return parseCompound(gSent.back()).fcis;
}

////////// Convenience //////////

static bool sameBoundaries(std::vector<ParsedFCI> const& a,
                           std::vector<std::pair<uint32_t,uint32_t> > const& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].ssrc != b[i].first || a[i].raw != b[i].second) return false;
  }
  return true;
}

static uint64_t lastLimit() {
  return gLimitCalls.empty() ? UINT64_MAX : gLimitCalls.back();
}

static void tick() { gInstance->tickTMMBR(); }
static void tickAt(uint64_t us) { gNowUs = us; gInstance->tickTMMBR(); }

// Bitrate value in bps for a request word.
static uint64_t valueOf(uint32_t w) {
  unsigned exp = (w>>26)&0x3F;
  uint64_t mantissa = (w>>9)&0x1FFFF;
  return mantissa << exp;
}

static const uint32_t A = 0x10000001;
static const uint32_t B = 0x10000002;
static const uint32_t C = 0x10000003;

////////// envelope //////////

static int env_twoSlopesCross() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 100)); // TTL 1s, 100 packets/s

  // A: 200 kbps flat (overhead 0)         -> 200000
  // B: 300 kbps, 40 bytes/packet overhead -> 300000 - 320 p
  // They cross at p = 312.5.  Each owns one part of the lower envelope.
  inject(single(A, tmmbrWord(1, 100000, 0)));  // 100000<<1 = 200000
  inject(single(B, tmmbrWord(2, 75000, 40)));  // 75000<<2 = 300000
  TASK_CHECK(gInstance->currentTMMBRLimit() == 200000); // p=100 -> A tighter

  // Both are members, sorted by increasing overhead: A (0) then B (40).
  std::vector<ParsedFCI> fcis = lastBoundaries();
  TASK_CHECK(fcis.size() == 2);
  TASK_CHECK(fcis[0].ssrc == A);
  TASK_CHECK(fcis[0].raw == tmmbrWord(1, 100000, 0));
  TASK_CHECK(fcis[1].ssrc == B);
  TASK_CHECK(fcis[1].raw == tmmbrWord(2, 75000, 40));

  // Above the crossing rate, B is tighter (but A stays a retained member).
  gInstance->setTMMBRPacketRate(500);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 300000 - 320u*500);
  fcis = lastBoundaries();
  TASK_CHECK(fcis.size() == 2);

  // High enough that B's net line has gone negative: the limit clamps to 0,
  // and both requests are still retained until they expire.
  gInstance->setTMMBRPacketRate(2000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 0);
  TASK_CHECK(lastBoundaries().size() == 2);

  destroyFixture();
  return 0;
}

static int env_minTotalIsNotEnough() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // D has the smaller total bitrate but a flat line; E has a larger total but
  // a steep overhead term, so E is the tighter constraint at high rates.
  // D: 80000 flat (overhead 0)
  // E: 150000 - 800 p (overhead 100)
  uint32_t D = 0x20000001, E = 0x20000002;
  inject(single(D, tmmbrWord(1, 40000, 0)));    // 80000
  inject(single(E, tmmbrWord(2, 37500, 100)));  // 150000

  // At p=0 D's 80000 wins; the total-only minimum would drop E entirely.
  gInstance->setTMMBRPacketRate(0);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 80000);
  TASK_CHECK(lastBoundaries().size() == 2);

  // Above p=87.5, E is below D's flat line: E bounds, D is hidden but must
  // be retained (it may reappear if the rate drops again).
  gInstance->setTMMBRPacketRate(150);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 30000);
  std::vector<ParsedFCI> fcis = lastBoundaries();
  TASK_CHECK(fcis.size() == 2);

  // Lower the rate again: D is the boundary once more, without any new
  // request having arrived.
  gInstance->setTMMBRPacketRate(0);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 80000);
  TASK_CHECK(lastBoundaries().size() == 2);
  destroyFixture();
  return 0;
}

static int env_sameSlopeTie() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // Same slope (overhead), different totals: only the lower line can bound.
  inject(single(A, tmmbrWord(1, 100000, 10)));  // 200000
  inject(single(B, tmmbrWord(1, 50000, 10)));   // 100000
  std::vector<ParsedFCI> fcis = lastBoundaries();
  TASK_CHECK(sameBoundaries(fcis, { std::make_pair(B, tmmbrWord(1,50000,10)) }));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 100000);

  destroyFixture();
  return 0;
}

static int env_coincidentOnly() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // Two identical lines (same B and same overhead) from different senders:
  // only the numerically smallest requester SSRC is a member.
  inject(single(A, tmmbrWord(1, 50000, 10)));
  inject(single(B, tmmbrWord(1, 50000, 10)));
  std::vector<ParsedFCI> fcis = lastBoundaries();
  TASK_CHECK(fcis.size() == 1);
  TASK_CHECK(fcis[0].ssrc == A);

  destroyFixture();
  return 0;
}

static int env_shortBoundaryKept() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // A flat line A: 1000.  A steep line B: 1004 - 8*p (overhead 1).  They
  // cross at p = 0.5, so B owns only the very short interval (0.5, ...) but
  // that interval is non-empty and B must be kept (no floating-point rounding
  // may drop it).
  inject(single(A, tmmbrWord(0, 1000, 0)));
  inject(single(B, tmmbrWord(0, 1004, 1)));
  gInstance->setTMMBRPacketRate(1); // B: 1004 - 8 = 996
  TASK_CHECK(gInstance->currentTMMBRLimit() == 996);
  TASK_CHECK(lastBoundaries().size() == 2);
  // Sorted by increasing overhead: A (0) first, then B (1).
  TASK_CHECK(lastBoundaries()[0].ssrc == A);
  TASK_CHECK(lastBoundaries()[1].ssrc == B);

  // A line that is never lowest anywhere (same slope as A, higher B) is
  // excluded.
  uint32_t D = 0x30000001;
  inject(single(D, tmmbrWord(0, 1200, 0))); // same slope as A (overhead 0)
  std::vector<ParsedFCI> fcis = lastBoundaries();
  TASK_CHECK(fcis.size() == 2); // A and B only
  TASK_CHECK(fcis[0].ssrc == A);
  TASK_CHECK(fcis[1].ssrc == B);

  destroyFixture();
  return 0;
}

static int env_stopAndZero() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // B=0 is a valid stop request.  Only the largest-overhead stop is a member.
  inject(single(A, tmmbrWord(0, 0, 5)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 0);
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == A);

  inject(single(B, tmmbrWord(0, 0, 9)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 0);
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == B);

  // A equal-overhead stop from a smaller SSRC replaces the owner.
  uint32_t small = 0x00000010;
  inject(single(small, tmmbrWord(0, 0, 9)));
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == small);

  destroyFixture();
  return 0;
}

////////// transitions //////////

static int tr_tightenImmediateRelaxGuard() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0)); // TTL 1s, guard 0.5s

  inject(single(A, tmmbrWord(0, 5000, 0)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);
  TASK_CHECK(gLimitCalls.size() == 1);

  // A looser request: tightening is immediate, but relaxing waits.
  inject(single(A, tmmbrWord(0, 9000, 0)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000); // still limited

  // Advance without reaching the guard deadline.
  tickAt(gNowUs + 400000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  // Advance past the guard: relax once.
  tickAt(gNowUs + 200000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);
  TASK_CHECK(gLimitCalls.size() == 2);

  destroyFixture();
  return 0;
}

static int tr_repeatedUpdatesDuringWait() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));

  inject(single(A, tmmbrWord(0, 5000, 0)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  // Candidate 9000: guard begins.
  inject(single(A, tmmbrWord(0, 9000, 0)));
  uint64_t start = gNowUs;

  // A repeated identical update must not extend the wait.
  tickAt(start + 200000);
  inject(single(A, tmmbrWord(0, 9000, 0)));
  tickAt(start + 500000); // original deadline
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);

  // A lower-but-still-higher candidate cancels the old wait and restarts it.
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));
  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(A, tmmbrWord(0, 9000, 0)));
  start = gNowUs;
  tickAt(start + 300000);
  inject(single(A, tmmbrWord(0, 7000, 0))); // new candidate > L
  tickAt(start + 500000);                   // old deadline, but candidate changed
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);
  tickAt(start + 800000);                   // 0.5s after the new candidate (at 1.3s)
  TASK_CHECK(gInstance->currentTMMBRLimit() == 7000);

  // A repeated identical candidate after the wait started must NOT push the
  // deadline further out: the relax happens at the originally-observed time.
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));
  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(A, tmmbrWord(0, 9000, 0)));
  start = gNowUs;
  tickAt(start + 400000);
  inject(single(A, tmmbrWord(0, 9000, 0))); // identical; must not reset
  tickAt(start + 500000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);

  // C == L cancels any wait immediately.
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));
  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(A, tmmbrWord(0, 9000, 0))); // wait begins
  inject(single(A, tmmbrWord(0, 5000, 0))); // back to L: wait is cancelled
  tickAt(gNowUs + 600000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  destroyFixture();
  return 0;
}

static int tr_tightenDuringWait() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));

  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(A, tmmbrWord(0, 9000, 0))); // wait begins
  tickAt(gNowUs + 100000);
  inject(single(A, tmmbrWord(0, 3000, 0))); // tighten during wait
  TASK_CHECK(gInstance->currentTMMBRLimit() == 3000);
  TASK_CHECK(gLimitCalls.size() == 2);

  // The old wait is cancelled; no premature relax at its old deadline.
  tickAt(gNowUs + 600000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 3000);

  destroyFixture();
  return 0;
}

static int tr_expiryAndReplacement() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  uint64_t t0 = gNowUs;
  inject(single(A, tmmbrWord(0, 5000, 0)));   // at t0
  tickAt(t0 + 300000);
  inject(single(B, tmmbrWord(0, 8000, 0)));   // at t0+0.3s
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  // A expires first; B remains and becomes the limit.
  tickAt(t0 + 1000000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 8000);
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == B);

  // B expires at its own deadline.
  tickAt(t0 + 1300000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);

  // Repeat updates refresh only that request's TTL.
  t0 = gNowUs;
  inject(single(B, tmmbrWord(0, 8000, 0)));   // refresh B at t0
  tickAt(t0 + 300000);
  inject(single(A, tmmbrWord(0, 4000, 0)));   // A fresh at t0+0.3s
  tickAt(t0 + 1000000);                        // B reached its deadline
  TASK_CHECK(gInstance->currentTMMBRLimit() == 4000); // only A remains
  tickAt(t0 + 1300000);                        // A reaches its deadline
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(lastBoundaries().empty());

  // A replacement (new value for the same requester) updates in place and
  // refreshes only that request's TTL.
  t0 = gNowUs;
  inject(single(A, tmmbrWord(0, 5000, 0)));
  tickAt(t0 + 300000);
  inject(single(B, tmmbrWord(0, 7000, 0)));
  tickAt(t0 + 600000);
  inject(single(B, tmmbrWord(0, 6500, 0)));   // replace B's value/expiry
  tickAt(t0 + 1000000);                        // A expires (B was refreshed)
  TASK_CHECK(gInstance->currentTMMBRLimit() == 6500);
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == B);
  TASK_CHECK(lastBoundaries()[0].raw == tmmbrWord(0, 6500, 0));

  destroyFixture();
  return 0;
}

static int tr_byeRemoves() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(B, tmmbrWord(0, 8000, 0)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  std::vector<unsigned char> bye;
  appendEmptyRR(bye);
  appendBYE(bye, std::vector<uint32_t>(1, A));
  inject(bye);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 8000);
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == B);

  destroyFixture();
  return 0;
}

static int tr_byeAllListed() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(B, tmmbrWord(0, 8000, 0)));
  inject(single(C, tmmbrWord(0, 9000, 0)));

  std::vector<unsigned char> bye;
  appendEmptyRR(bye);
  std::vector<uint32_t> ssrcs;
  ssrcs.push_back(A);
  ssrcs.push_back(B);
  appendBYE(bye, ssrcs);
  inject(bye);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == C);

  destroyFixture();
  return 0;
}

static int tr_rateChangeRequiresRenotify() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));

  inject(single(A, tmmbrWord(0, 9000, 100)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000); // p = 0
  size_t sentBefore = gSent.size();

  // Raising the packet rate lowers C, which is a tightening: immediate, and
  // no new boundary set has to be announced.
  gInstance->setTMMBRPacketRate(10); // 9000 - 8000 = 1000
  TASK_CHECK(gInstance->currentTMMBRLimit() == 1000);
  TASK_CHECK(gSent.size() == sentBefore);

  // Lowering the rate raises C again: must re-notify, then wait.
  sentBefore = gSent.size();
  gInstance->setTMMBRPacketRate(0);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 1000); // not yet relaxed
  TASK_CHECK(gSent.size() > sentBefore);
  tickAt(gNowUs + 500000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);

  destroyFixture();
  return 0;
}

static int tr_waitNeedsNotifySuccess() {
  makeFixture();
  TASK_CHECK(enable(10000000, 500000, 0)); // long TTL so nothing expires here

  inject(single(A, tmmbrWord(0, 5000, 0)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  gFailSendsRemaining = 1000; // every notification fails
  inject(single(A, tmmbrWord(0, 9000, 0)));

  // The required TMMBN could not be published, so the guard never starts.
  tickAt(gNowUs + 500000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);
  tickAt(gNowUs + 5000000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  // Once sending succeeds, the notification goes out and the guard starts.
  gFailSendsRemaining = 0;
  uint64_t t1 = gNowUs;
  tickAt(t1 + 100000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000); // guard just started
  tickAt(t1 + 600000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);

  destroyFixture();
  return 0;
}

static int tr_tightenNotDelayedBySendFailure() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));

  gFailSendsRemaining = 1000;
  inject(single(A, tmmbrWord(0, 5000, 0)));
  // The limit must tighten even though the notification failed.
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);
  TASK_CHECK(gLimitCalls.size() == 1);

  // The notification failure is not turned into a zero-delay busy loop; the
  // pending notification is retried on the next progression.
  gFailSendsRemaining = 0;
  size_t attemptsBefore = (size_t)gSendAttempts;
  tickAt(gNowUs + 100000);
  TASK_CHECK((size_t)gSendAttempts == attemptsBefore + 1);
  TASK_CHECK(gSent.size() == 1);

  destroyFixture();
  return 0;
}

static int tr_disableResetsAndNotifies() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));

  inject(single(A, tmmbrWord(0, 5000, 0)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  gInstance->disableTMMBR();
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(lastLimit() == UINT64_MAX);

  // A new enable starts clean: no old limit, no inherited wait.
  TASK_CHECK(enable(1000000, 500000, 0));
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  size_t calls = gLimitCalls.size();
  tickAt(gNowUs + 100000000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(gLimitCalls.size() == calls);

  destroyFixture();
  return 0;
}

static int tr_reconfigureDropsOldTasks() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));
  size_t base = gScheduler->pending(); // the instance's own RTCP report task

  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(A, tmmbrWord(0, 9000, 0))); // wait begins, a task is scheduled
  TASK_CHECK(gScheduler->pending() > base);

  // Re-enabling must clear all old state and tasks.
  TASK_CHECK(enable(2000000, 100000, 0));
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(gScheduler->pending() == base);

  destroyFixture();
  return 0;
}

static int tr_invalidConfigs() {
  makeFixture();
  TASK_CHECK(!gInstance->enableTMMBR(0, 0, 0, gLimit, NULL, gClockValue, NULL, gSend, NULL));
  TASK_CHECK(!gInstance->enableTMMBR(1000, 0, 0, NULL, NULL, gClockValue, NULL, gSend, NULL));
  TASK_CHECK(!gInstance->enableTMMBR(1000, 0, 1000001, gLimit, NULL, gClockValue, NULL, gSend, NULL));
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(enable(1000, 0, 1000000)); // boundary values are legal
  destroyFixture();
  return 0;
}

////////// integration //////////

static int in_compoundCommitAtomic() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // A valid TMMBR followed by a truncated subpacket.  The whole packet must
  // be rejected: no request adopted, no notification, no limit change.
  std::vector<unsigned char> v;
  appendEmptyRR(v);
  std::vector<std::pair<uint32_t,uint32_t> > fcis;
  fcis.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 5000, 0)));
  appendTMMBR(v, A, fcis);
  appendWord(v, 0x80000000u | (RTCP_PT_SDES<<16) | 5); // claims 24 bytes, none follow
  inject(v);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(gSent.empty());

  // Same, but with a TMMBR that is only *partially* present.
  std::vector<unsigned char> w;
  appendEmptyRR(w);
  appendWord(w, 0x80000000u | (3u<<24) | (RTCP_PT_RTPFB<<16) | 4);
  appendWord(w, A);
  appendWord(w, 0);
  appendWord(w, gOurSSRC);
  // Missing the value word.
  inject(w);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(gSent.empty());

  destroyFixture();
  return 0;
}

static int in_compoundCommitGood() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // A well-formed compound with two TMMBRs and a BYE for an unrelated SSRC.
  // Delivery is one atomic commit: both limits take effect together.
  std::vector<unsigned char> v;
  appendEmptyRR(v);
  std::vector<std::pair<uint32_t,uint32_t> > f1;
  f1.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 5000, 0)));
  appendTMMBR(v, A, f1);
  std::vector<std::pair<uint32_t,uint32_t> > f2;
  f2.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 7000, 0)));
  appendTMMBR(v, B, f2);
  appendBYE(v, std::vector<uint32_t>(1, 0xDEADBEEF));
  inject(v);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);
  // The first notification is produced while processing the packet itself.
  // Both requests have overhead 0 (the same slope), so the lower one (A, at
  // 5000) is the sole boundary owner.  A repeated state progression does not
  // send again (the notification was not left pending).
  size_t before = gSent.size();
  TASK_CHECK(before == 1);
  ParsedCompound first = parseCompound(gSent.front());
  TASK_CHECK(first.wellFormed);
  TASK_CHECK(first.fcis.size() == 1);
  TASK_CHECK(first.fcis[0].ssrc == A);
  gInstance->tickTMMBR();
  TASK_CHECK(gSent.size() == before);

  ParsedCompound pc = parseCompound(gSent.back());
  TASK_CHECK(pc.wellFormed);
  TASK_CHECK(pc.sawSR && pc.sawSDES && pc.sawTMMBN);
  TASK_CHECK(pc.fmt == 4);
  TASK_CHECK(pc.senderSSRC == gOurSSRC);
  TASK_CHECK(pc.mediaSSRC == 0);
  TASK_CHECK(pc.fcis.size() == 1); // only A's request in this final notification

  destroyFixture();
  return 0;
}

static int in_otherMediaSSRC() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // FCI targeted at a different media SSRC does not change this stream.
  std::vector<unsigned char> v;
  appendEmptyRR(v);
  std::vector<std::pair<uint32_t,uint32_t> > fcis;
  fcis.push_back(std::make_pair(0xABCDEF01, tmmbrWord(0, 1000, 0)));
  appendTMMBR(v, A, fcis);
  inject(v);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(gSent.empty());

  // A TMMBR whose common media SSRC is non-zero is malformed.
  std::vector<unsigned char> w;
  appendEmptyRR(w);
  std::vector<std::pair<uint32_t,uint32_t> > f2;
  f2.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 1000, 0)));
  appendTMMBR(w, A, f2, 0x12345678);
  inject(w);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);

  destroyFixture();
  return 0;
}

static int in_lastFCIPerPacketWins() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // One requester, two relevant FCIs in one packet: the last wins.  An
  // unrelated FCI in between is ignored.
  std::vector<unsigned char> v;
  appendEmptyRR(v);
  std::vector<std::pair<uint32_t,uint32_t> > fcis;
  fcis.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 5000, 0)));
  fcis.push_back(std::make_pair(0x0BADF00D, tmmbrWord(0, 1, 0)));
  fcis.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 7000, 0)));
  appendTMMBR(v, A, fcis);
  inject(v);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 7000);

  // The boundary keeps the raw word of the winning FCI.
  std::vector<ParsedFCI> f = lastBoundaries();
  TASK_CHECK(f.size() == 1);
  TASK_CHECK(f[0].ssrc == A);
  TASK_CHECK(f[0].raw == tmmbrWord(0, 7000, 0));

  destroyFixture();
  return 0;
}

static int in_duplicateRequestIdempotentSend() {
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));

  inject(single(A, tmmbrWord(0, 5000, 0)));
  size_t after1 = gSent.size();
  TASK_CHECK(after1 == 1);

  // A duplicate still answers with a current TMMBN, but does not restart a
  // relaxation wait that had already begun.
  inject(single(A, tmmbrWord(0, 9000, 0)));
  uint64_t start = gNowUs;
  inject(single(A, tmmbrWord(0, 9000, 0))); // duplicate; still reports current
  TASK_CHECK(gSent.size() >= after1);
  tickAt(start + 500000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);

  destroyFixture();
  return 0;
}

static int in_paddingAccepted() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  std::vector<unsigned char> v;
  appendEmptyRR(v);
  std::vector<std::pair<uint32_t,uint32_t> > fcis;
  fcis.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 6000, 0)));
  appendTMMBR(v, A, fcis);
  // Append a 4-byte-padded SDES-like trailer?  Instead do a valid final
  // padding on the TMMBR itself: rebuild it with the P bit and pad bytes.
  v.clear();
  appendEmptyRR(v);
  unsigned words = 2 + 2; // sender, media SSRC, 1 FCI
  appendWord(v, 0x80000000u | (1u<<29) | (3u<<24) | (RTCP_PT_RTPFB<<16) | (words + 1));
  appendWord(v, A);
  appendWord(v, 0);
  appendWord(v, gOurSSRC);
  appendWord(v, tmmbrWord(0, 6000, 0));
  appendWord(v, 0xFFFF0004); // 4 padding bytes, last byte = count
  inject(v);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 6000);

  // Bad padding count (larger than the packet) rejects the packet.
  std::vector<unsigned char> bad;
  appendEmptyRR(bad);
  appendWord(bad, 0x80000000u | (1u<<29) | (3u<<24) | (RTCP_PT_RTPFB<<16) | (words + 1));
  appendWord(bad, A);
  appendWord(bad, 0);
  appendWord(bad, gOurSSRC);
  appendWord(bad, tmmbrWord(0, 3000, 0));
  appendWord(bad, 0x00FF00FF); // count 255 > available
  inject(bad);
  TASK_CHECK(gInstance->currentTMMBRLimit() == 6000); // unchanged

  destroyFixture();
  return 0;
}

static int in_plainReportCompat() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  int rrCalls = 0;
  static int appCalls = 0;
  appCalls = 0;
  gInstance->setRRHandler([](void* p){ ++*static_cast<int*>(p); }, &rrCalls);
  gInstance->setAppHandler([](void* p, u_int8_t, u_int32_t, u_int8_t*, unsigned){
      ++*static_cast<int*>(p); }, &appCalls);

  // A plain RR.
  std::vector<unsigned char> rr;
  appendWord(rr, 0x80000000u | (RTCP_PT_RR<<16) | 1);
  appendWord(rr, 0x55667788);
  inject(rr);
  TASK_CHECK(rrCalls == 1);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(gSent.empty()); // nothing to notify

  // A plain APP packet.
  std::vector<unsigned char> app;
  appendWord(app, 0x80000000u | (RTCP_PT_APP<<16) | 3);
  appendWord(app, 0x55667788);
  appendWord(app, 0x54455354); // "TEST"
  appendWord(app, 0x07000000);
  inject(app);
  TASK_CHECK(appCalls == 1);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);

  // RR + a non-relevant TMMBR (other media SSRC): the RR still fires, the
  // limit does not change.
  std::vector<unsigned char> mixed;
  appendEmptyRR(mixed);
  std::vector<std::pair<uint32_t,uint32_t> > fcis;
  fcis.push_back(std::make_pair(0x11111111, tmmbrWord(0, 100, 0)));
  appendTMMBR(mixed, A, fcis);
  inject(mixed);
  TASK_CHECK(rrCalls == 2);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);

  destroyFixture();
  return 0;
}

static int in_networkPathSameProductionEntry() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // The public injectReport() entry point and the real network read path both
  // end in RTCPInstance::processIncomingReport.  Here we use injectReport and
  // verify the full production output (SR+SDES+TMMBN) is emitted to the RTCP
  // interface when no replacement send handler is installed.
  int fds[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) return 1;
  gInstance->setStreamSocket(fds[0], 1, NULL);

  // Re-enable without a send replacement so the real RTCP path is used.
  gInstance->disableTMMBR();
  TASK_CHECK(gInstance->enableTMMBR(1000000, 0, 0, gLimit, NULL,
                                    gClockValue, NULL, NULL, NULL));
  inject(single(A, tmmbrWord(0, 5000, 0)));
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);

  unsigned char buf[2048];
  int got = recv(fds[1], buf, sizeof buf, MSG_DONTWAIT);
  TASK_CHECK(got > 4);
  // RTCP-over-TCP is preceded by a 2-byte '$' interleave marker, a channel
  // id and a 16-bit length:
  unsigned framedLen = (buf[2]<<8) | buf[3];
  TASK_CHECK((unsigned)(got - 4) == framedLen);
  std::vector<unsigned char> out(buf + 4, buf + 4 + framedLen);
  ParsedCompound pc = parseCompound(out);
  TASK_CHECK(pc.wellFormed);
  TASK_CHECK(pc.sawSR && pc.sawSDES && pc.sawTMMBN);
  TASK_CHECK(pc.fmt == 4);
  TASK_CHECK(pc.senderSSRC == gOurSSRC);

  close(fds[0]); close(fds[1]);
  destroyFixture();
  return 0;
}

static int in_explicitTickMatchesScheduled() {
  // The guard begins when the looser request arrives (at t = 1.0s) and ends
  // at t + 0.5s.
  uint64_t const guardEnd = 1500000;

  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));
  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(A, tmmbrWord(0, 9000, 0)));
  TASK_CHECK(gScheduler->earliestDeadline() != 0);
  gScheduler->setNow(guardEnd);
  gNowUs = guardEnd;
  gScheduler->runDue(); // run the controller's own scheduled task(s)
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);

  // The same situation with an explicit tick at the same time gives the same
  // result.
  makeFixture();
  TASK_CHECK(enable(1000000, 500000, 0));
  inject(single(A, tmmbrWord(0, 5000, 0)));
  inject(single(A, tmmbrWord(0, 9000, 0)));
  gNowUs = guardEnd;
  gScheduler->setNow(guardEnd);
  gInstance->tickTMMBR(); // do not run the scheduler; drive the clock manually
  TASK_CHECK(gInstance->currentTMMBRLimit() == 9000);

  destroyFixture();
  return 0;
}

static int in_maxRequests() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // Fill 64 distinct requesters.  The 65th in one packet overflows: that
  // packet's bitrate transaction has no effect.
  for (unsigned i = 0; i < 64; ++i) {
    uint32_t rq = 0x40000000 + i;
    inject(single(rq, tmmbrWord(0, 100000 + i, 0)));
  }
  TASK_CHECK(gInstance->currentTMMBRLimit() == 100000);

  std::vector<unsigned char> v;
  appendEmptyRR(v);
  std::vector<std::pair<uint32_t,uint32_t> > fcis;
  fcis.push_back(std::make_pair(gOurSSRC, tmmbrWord(0, 1, 0)));
  appendTMMBR(v, 0x50000000, fcis);
  size_t sentBefore = gSent.size();
  inject(v);
  // Now 65 -> rejected, unchanged limit.
  TASK_CHECK(gInstance->currentTMMBRLimit() == 100000);
  TASK_CHECK(gSent.size() == sentBefore);

  destroyFixture();
  return 0;
}

static int in_unrepresentableRejected() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // exp = 63, mantissa = 0x1FFFF: B overflows 64 bits.  The whole bitrate
  // transaction is ineffective (but a valid TTL/state progression still runs).
  std::vector<unsigned char> v;
  appendEmptyRR(v);
  std::vector<std::pair<uint32_t,uint32_t> > fcis;
  fcis.push_back(std::make_pair(gOurSSRC, tmmbrWord(63, 0x1FFFF, 0)));
  appendTMMBR(v, A, fcis);
  inject(v);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);
  TASK_CHECK(gSent.empty());

  destroyFixture();
  return 0;
}

static int in_expirableWhileMasked() {
  makeFixture();
  TASK_CHECK(enable(1000000, 0, 0));

  // A is fully masked by B's lower, parallel line.  A must still be retained
  // until it expires; if B leaves first, A becomes the boundary even though
  // it was never announced as an owner.  (A masked request is not silently
  // dropped just because it is not currently on the boundary.)
  inject(single(A, tmmbrWord(0, 20000, 0))); // flat 20000, always above B
  inject(single(B, tmmbrWord(0, 5000, 0)));  // flat 5000, bounds
  TASK_CHECK(gInstance->currentTMMBRLimit() == 5000);
  TASK_CHECK(lastBoundaries().size() == 1);
  TASK_CHECK(lastBoundaries()[0].ssrc == B);

  // Both were injected at the same time, so both expire together.
  tickAt(gNowUs + 1000000);
  TASK_CHECK(gInstance->currentTMMBRLimit() == UINT64_MAX);

  // Re-inject both, refresh only A, and verify B is still the one that
  // expires first.
  inject(single(A, tmmbrWord(0, 20000, 0)));
  inject(single(B, tmmbrWord(0, 5000, 0)));
  uint64_t t0 = gNowUs;
  tickAt(t0 + 500000);
  inject(single(A, tmmbrWord(0, 20000, 0))); // refresh A, masked
  tickAt(t0 + 1000000);                       // B expires
  TASK_CHECK(gInstance->currentTMMBRLimit() == 20000);
      // A alone: its flat 20000 is now the only constraint

  destroyFixture();
  return 0;
}

////////// registration //////////

const struct task_case task_cases[] = {
  {"envelope", "two_slopes_cross", env_twoSlopesCross},
  {"envelope", "min_total_not_enough", env_minTotalIsNotEnough},
  {"envelope", "same_slope_tie", env_sameSlopeTie},
  {"envelope", "coincident_only", env_coincidentOnly},
  {"envelope", "short_boundary_kept", env_shortBoundaryKept},
  {"envelope", "stop_and_zero", env_stopAndZero},

  {"transitions", "tighten_immediate_relax_guard", tr_tightenImmediateRelaxGuard},
  {"transitions", "repeated_updates_during_wait", tr_repeatedUpdatesDuringWait},
  {"transitions", "tighten_during_wait", tr_tightenDuringWait},
  {"transitions", "expiry_and_replacement", tr_expiryAndReplacement},
  {"transitions", "bye_removes", tr_byeRemoves},
  {"transitions", "bye_all_listed", tr_byeAllListed},
  {"transitions", "rate_change_requires_renotify", tr_rateChangeRequiresRenotify},
  {"transitions", "wait_needs_notify_success", tr_waitNeedsNotifySuccess},
  {"transitions", "tighten_not_delayed_by_send_failure", tr_tightenNotDelayedBySendFailure},
  {"transitions", "disable_resets_and_notifies", tr_disableResetsAndNotifies},
  {"transitions", "reconfigure_drops_old_tasks", tr_reconfigureDropsOldTasks},
  {"transitions", "invalid_configs", tr_invalidConfigs},

  {"integration", "compound_commit_atomic", in_compoundCommitAtomic},
  {"integration", "compound_commit_good", in_compoundCommitGood},
  {"integration", "other_media_ssrc", in_otherMediaSSRC},
  {"integration", "last_fci_per_packet_wins", in_lastFCIPerPacketWins},
  {"integration", "duplicate_request_idempotent_send", in_duplicateRequestIdempotentSend},
  {"integration", "padding_accepted", in_paddingAccepted},
  {"integration", "plain_report_compat", in_plainReportCompat},
  {"integration", "network_path_same_production_entry", in_networkPathSameProductionEntry},
  {"integration", "explicit_tick_matches_scheduled", in_explicitTickMatchesScheduled},
  {"integration", "max_requests", in_maxRequests},
  {"integration", "unrepresentable_rejected", in_unrepresentableRejected},
  {"integration", "expirable_while_masked", in_expirableWhileMasked},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
