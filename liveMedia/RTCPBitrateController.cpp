/**********
This library is free software; you can redistribute it and/or modify it under
the terms of the GNU Lesser General Public License as published by the
Free Software Foundation; either version 3 of the License, or (at your
option) any later version. (See <http://www.gnu.org/copyleft/lesser.html>.)

This library is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
FOR  A PARTICULAR PURPOSE.  See the GNU Lesser General Public License for
more details.

You should have received a copy of the GNU Lesser General Public License
along with this library; if not, write to the Free Software Foundation, Inc.,
51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
**********/
// "liveMedia"
// Copyright (c) 1996-2026 Live Networks, Inc.  All rights reserved.
// Receive-side TMMBR bitrate control for a plaintext RTP sender.
// Implementation

#include "RTCP.hh"
#include "RTCPBitrateController.hh"
#include <string.h>
#include <time.h>
#include <algorithm>

#if defined(__WIN32__) || defined(_WIN32) || defined(_QNX4)
#include <sys/timeb.h>
#else
#include <sys/time.h>
#endif

////////// Default monotonic clock //////////

static uint64_t defaultMonotonicMicroseconds(void* /*clientData*/) {
#if defined(CLOCK_MONOTONIC)
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (uint64_t)ts.tv_sec*1000000ULL + (uint64_t)(ts.tv_nsec/1000);
  }
#endif
#if defined(__WIN32__) || defined(_WIN32)
  struct _timeb tb;
  _ftime(&tb);
  return (uint64_t)tb.time*1000000ULL + (uint64_t)tb.millitm*1000ULL;
#else
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (uint64_t)tv.tv_sec*1000000ULL + (uint64_t)tv.tv_usec;
#endif
}

////////// Small helpers //////////

static inline uint32_t readUInt32(unsigned char const* p) {
  return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|(uint32_t)p[3];
}

static inline uint64_t saturatingAdd(uint64_t a, uint64_t b) {
  uint64_t r = a + b;
  return r < a ? UINT64_MAX : r;
}

// Value of a line B - s*p at p = num/den (den > 0), as a fraction, > 0?
static inline Boolean linePositiveAt(uint64_t B, uint64_t s,
                                     __int128 num, __int128 den) {
  return (__int128)B*den - (__int128)s*num > 0;
}

////////// RTCPBitrateController //////////

RTCPBitrateController::RTCPBitrateController(RTCPInstance& instance)
  : fInstance(instance), fEnabled(False), fTtlUS(0), fGuardUS(0),
    fPacketsPerSecond(0), fLimitHandler(NULL), fLimitData(NULL),
    fClock(defaultMonotonicMicroseconds), fClockData(NULL),
    fSendHandler(NULL), fSendData(NULL),
    fLimit(UINT64_MAX), fNotifyPending(False),
    fWaiting(False), fWaitDeadlineUs(0), fWaitCandidate(0),
    fWaitRequestPending(False), fTask(NULL) {
}

RTCPBitrateController::~RTCPBitrateController() {
  cancelTask();
}

Boolean RTCPBitrateController::enable(unsigned ttlUS, unsigned guardUS,
                                      unsigned packetsPerSecond,
                                      TMMBRLimitHandler* limitHandler, void* limitData,
                                      TMMBRClock* clock, void* clockData,
                                      TMMBRSendHandler* sendHandler, void* sendData) {
  // Reject an invalid configuration without touching the current state:
  if (ttlUS == 0 || packetsPerSecond > 1000000 || limitHandler == NULL
      || fInstance.fSink == NULL || fInstance.fCrypto != NULL) {
    return False;
  }

  cancelTask();
  resetState();

  fEnabled = True;
  fTtlUS = ttlUS;
  fGuardUS = guardUS;
  fPacketsPerSecond = packetsPerSecond;
  fLimitHandler = limitHandler;
  fLimitData = limitData;
  fClock = clock != NULL ? clock : defaultMonotonicMicroseconds;
  fClockData = clockData;
  fSendHandler = sendHandler;
  fSendData = sendData;

  return True;
}

void RTCPBitrateController::resetState() {
  fRequests.clear();
  fLimit = UINT64_MAX;
  fNotifyPending = False;
  fWaiting = False;
  fWaitDeadlineUs = 0;
  fWaitCandidate = 0;
  fWaitRequestPending = False;
}

void RTCPBitrateController::disable(Boolean notifyApplication) {
  if (!fEnabled) return;

  cancelTask();
  Boolean hadFiniteLimit = fLimit != UINT64_MAX;
  TMMBRLimitHandler* handler = fLimitHandler;
  void* handlerData = fLimitData;

  fEnabled = False;
  resetState();
  fLimitHandler = NULL;
  fLimitData = NULL;
  fSendHandler = NULL;
  fSendData = NULL;

  // Disabling restores "unlimited"; tell the application once if the old
  // limit was finite (nothing is sent).
  if (notifyApplication && hadFiniteLimit && handler != NULL) {
    (*handler)(handlerData, UINT64_MAX);
  }
}

void RTCPBitrateController::tick() {
  if (!fEnabled) return;
  advance(now());
}

void RTCPBitrateController::notifyLimit(uint64_t value) const {
  if (fLimitHandler != NULL) (*fLimitHandler)(fLimitData, value);
}

uint64_t RTCPBitrateController::computeTarget() const {
  if (fRequests.empty()) return UINT64_MAX;

  __int128 best = 0;
  Boolean have = False;
  __int128 pn = (__int128)fPacketsPerSecond;
  for (size_t i = 0; i < fRequests.size(); ++i) {
    Request const& r = fRequests[i];
    __int128 value = (__int128)r.bitsPerSecond - (__int128)(8*r.overhead)*pn;
    if (!have || value < best) { best = value; have = True; }
  }
  if (!have || best <= 0) return 0;
  if (best > (__int128)UINT64_MAX) return UINT64_MAX;
  return (uint64_t)best;
}

std::vector<RTCPBitrateController::Member> RTCPBitrateController::computeEnvelope() const {
  std::vector<Member> result;
  if (fRequests.empty()) return result;

  // A "B = 0" request asks us to stop sending.  It makes the target zero at
  // every packet rate, so only the strongest such constraint is a boundary
  // owner: largest overhead, then smallest SSRC.
  Request const* stop = NULL;
  for (size_t i = 0; i < fRequests.size(); ++i) {
    Request const& r = fRequests[i];
    if (r.bitsPerSecond != 0) continue;
    if (stop == NULL || r.overhead > stop->overhead
        || (r.overhead == stop->overhead && r.ssrc < stop->ssrc)) {
      stop = &r;
    }
  }
  if (stop != NULL) {
    Member m;
    m.ssrc = stop->ssrc; m.raw = stop->raw; m.overhead = stop->overhead;
    result.push_back(m);
    return result;
  }

  // All requests have B > 0.  For each slope (8*overhead), only the line with
  // the smallest B can ever be on the lower envelope; ties go to the smallest
  // requester SSRC.
  struct Line {
    uint64_t B;
    uint64_t s;
    uint32_t ssrc;
    uint32_t raw;
    unsigned overhead;
  };
  std::vector<Line> lines;
  for (size_t i = 0; i < fRequests.size(); ++i) {
    Request const& r = fRequests[i];
    Line l;
    l.B = r.bitsPerSecond;
    l.s = (uint64_t)8*r.overhead;
    l.ssrc = r.ssrc;
    l.raw = r.raw;
    l.overhead = r.overhead;

    Boolean replaced = False;
    for (size_t j = 0; j < lines.size(); ++j) {
      if (lines[j].s != l.s) continue;
      if (l.B < lines[j].B || (l.B == lines[j].B && l.ssrc < lines[j].ssrc)) {
        lines[j] = l;
      }
      replaced = True;
      break;
    }
    if (!replaced) lines.push_back(l);
  }
  std::sort(lines.begin(), lines.end(),
            [](Line const& a, Line const& b) {
              if (a.s != b.s) return a.s < b.s;
              return a.ssrc < b.ssrc;
            });
  // Build the lower envelope.  Lines are considered in increasing slope; a
  // line only keeps a stretch of the envelope if it lies below the previous
  // two at the first line's starting point -- tested exactly, as the sign of
  // (b-a)/(m_b-m_a) - (c-b)/(m_c-m_b), with 128-bit integer intermediates.
  std::vector<Line> hull;
  std::vector<__int128> startNum, startDen; // start of each segment, as a fraction
  for (size_t i = 0; i < lines.size(); ++i) {
    Line const& c = lines[i];
    for (;;) {
      size_t n = hull.size();
      if (n >= 2) {
        Line const& a = hull[n-2];
        Line const& b = hull[n-1];
        // a <= b <= c slopes, all distinct.
        __int128 left  = ((__int128)b.B - (__int128)a.B) * ((__int128)c.s - (__int128)b.s);
        __int128 right = ((__int128)c.B - (__int128)b.B) * ((__int128)b.s - (__int128)a.s);
        if (left <= right) {
          // b never has a non-empty stretch: drop it.
          hull.pop_back();
          startNum.pop_back();
          startDen.pop_back();
          continue;
        }
        __int128 num = (__int128)c.B - (__int128)b.B;
        __int128 den = (__int128)c.s - (__int128)b.s;
        hull.push_back(c);
        startNum.push_back(num);
        startDen.push_back(den);
        break;
      }
      if (n == 1) {
        Line const& a = hull[0];
        if (c.B <= a.B) {
          // c is no higher at p=0 and falls faster: a is never the minimum.
          hull.pop_back();
          continue; // reconsider with a shorter hull (possibly empty)
        }
        __int128 num = (__int128)c.B - (__int128)a.B;
        __int128 den = (__int128)c.s - (__int128)a.s;
        hull.push_back(c);
        startNum.push_back(num);
        startDen.push_back(den);
        break;
      }
      // Empty hull: this line starts the envelope.
      hull.push_back(c);
      break;
    }
  }

  // Keep only lines whose segment inside the region p >= 0, net rate >= 0 has
  // non-zero length.  The envelope is non-increasing in p, so once a segment
  // starts at (or below) zero, all later segments are irrelevant.
  for (size_t i = 0; i < hull.size(); ++i) {
    Boolean member = False;
    if (i == 0) {
      member = hull[i].B > 0; // value at p = 0
    } else {
      member = linePositiveAt(hull[i].B, hull[i].s, startNum[i-1], startDen[i-1]);
    }
    if (!member) break;
    Member m;
    m.ssrc = hull[i].ssrc; m.raw = hull[i].raw; m.overhead = hull[i].overhead;
    result.push_back(m);
  }

  std::sort(result.begin(), result.end(),
            [](Member const& a, Member const& b) {
              if (a.overhead != b.overhead) return a.overhead < b.overhead;
              return a.ssrc < b.ssrc;
            });
  return result;
}

Boolean RTCPBitrateController::expire(uint64_t nowUs) {
  Boolean changed = False;
  for (size_t i = 0; i < fRequests.size();) {
    uint64_t deadline = saturatingAdd(fRequests[i].lastUpdateUs, (uint64_t)fTtlUS);
    if (nowUs >= deadline) {
      fRequests.erase(fRequests.begin()+i);
      changed = True;
    } else {
      ++i;
    }
  }
  return changed;
}

Boolean RTCPBitrateController::sendNotification(uint64_t /*nowUs*/) {
  std::vector<Member> members = computeEnvelope();

  std::vector<unsigned char> fci;
  fci.resize(members.size()*8);
  for (size_t i = 0; i < members.size(); ++i) {
    unsigned char* p = &fci[i*8];
    uint32_t ssrc = members[i].ssrc, raw = members[i].raw;
    p[0] = (unsigned char)(ssrc>>24); p[1] = (unsigned char)(ssrc>>16);
    p[2] = (unsigned char)(ssrc>>8);  p[3] = (unsigned char)ssrc;
    p[4] = (unsigned char)(raw>>24);  p[5] = (unsigned char)(raw>>16);
    p[6] = (unsigned char)(raw>>8);   p[7] = (unsigned char)raw;
  }

  return fInstance.sendTMMBNNotification(members.empty() ? NULL : &fci[0],
                                         (unsigned)members.size(),
                                         fSendHandler, fSendData);
}

void RTCPBitrateController::advance(uint64_t nowUs) {
  if (!fEnabled) return;
  Boolean waitJustStarted = False;

  // Expiry is part of the same state progression as BYE and fresh requests.
  Boolean expired = expire(nowUs);
  if (expired) fNotifyPending = True;

  // Publish the new boundary set first (at most one attempt per advance).
  if (fNotifyPending) {
    if (sendNotification(nowUs)) {
      fNotifyPending = False;
      waitJustStarted = fWaitRequestPending;
      if (fWaitRequestPending) {
        fWaitRequestPending = False;
        fWaitDeadlineUs = saturatingAdd(nowUs, (uint64_t)fGuardUS);
      }
    }
  }

  // A guard period whose deadline has passed: re-evaluate, then relax once.
  // If requests expired in this same call, the resulting larger target still
  // has to observe a guard: start (or restart) it now rather than relaxing
  // "immediately" just because the expiry produced the change.
  Boolean relaxedThisCall = False;
  if (fWaiting && !fWaitRequestPending && !waitJustStarted
      && !expired && nowUs >= fWaitDeadlineUs) {
    fWaiting = False;
    uint64_t target = computeTarget();
    if (target > fLimit) {
      fLimit = target;
      relaxedThisCall = True;
      notifyLimit(fLimit);
    }
  }

  uint64_t target = computeTarget();
  if (target < fLimit) {
    // Tightening takes effect immediately, even if the notification failed.
    fLimit = target;
    fWaiting = False;
    fWaitRequestPending = False;
    notifyLimit(fLimit);
  } else if (target == fLimit) {
    fWaiting = False;
    fWaitRequestPending = False;
  } else { // target > fLimit: relax only after a successful TMMBN + guard
    // A boundary set published in this same call stands until the next state
    // progression: starting the guard now would relax without ever observing
    // it.  (Zero-length guards still relax in one call, as below.)
    if (!relaxedThisCall && (!fWaiting || target != fWaitCandidate)) {
      fWaiting = True;
      fWaitCandidate = target;
      if (fNotifyPending) {
        fWaitRequestPending = True;
        fWaitDeadlineUs = 0;
      } else {
        fWaitRequestPending = False;
        fWaitDeadlineUs = saturatingAdd(nowUs, (uint64_t)fGuardUS);
      }
    }
    // A repeated/identical candidate leaves the guard deadline untouched.

    // With a zero-length guard, a candidate that was already being observed
    // may relax in this same progression.
    if (fWaiting && !fWaitRequestPending && nowUs >= fWaitDeadlineUs) {
      fWaiting = False;
      fLimit = target;
      notifyLimit(fLimit);
    }
  }

  scheduleNext(nowUs);
}

void RTCPBitrateController::scheduleNext(uint64_t nowUs) {
  cancelTask();
  if (!fEnabled) return;

  Boolean haveDeadline = False;
  uint64_t deadline = UINT64_MAX;

  for (size_t i = 0; i < fRequests.size(); ++i) {
    uint64_t d = saturatingAdd(fRequests[i].lastUpdateUs, (uint64_t)fTtlUS);
    if (!haveDeadline || d < deadline) { deadline = d; haveDeadline = True; }
  }
  if (fWaiting && !fWaitRequestPending) {
    if (!haveDeadline || fWaitDeadlineUs < deadline) {
      deadline = fWaitDeadlineUs;
      haveDeadline = True;
    }
  }

  if (!haveDeadline) {
    // A failed notification is deliberately not retried with a zero-delay
    // task; the next explicit tick or received packet will retry it.
    return;
  }

  uint64_t delay = deadline > nowUs ? deadline - nowUs : 0;
  int64_t delayUs = delay > (uint64_t)INT64_MAX ? INT64_MAX : (int64_t)delay;
  fTask = fInstance.envir().taskScheduler().scheduleDelayedTask(
      delayUs, (TaskFunc*)RTCPBitrateController::taskTrampoline, this);
}

void RTCPBitrateController::cancelTask() {
  if (fTask != NULL) {
    fInstance.envir().taskScheduler().unscheduleDelayedTask(fTask);
    fTask = NULL;
  }
}

void RTCPBitrateController::taskTrampoline(void* clientData) {
  RTCPBitrateController* controller = (RTCPBitrateController*)clientData;
  controller->fTask = NULL;
  controller->tick();
}

void RTCPBitrateController::setPacketRate(unsigned packetsPerSecond) {
  if (!fEnabled) return;

  uint64_t before = computeTarget();
  fPacketsPerSecond = packetsPerSecond;
  uint64_t after = computeTarget();
  if (after > before) fNotifyPending = True;

  advance(now());
}

////////// Parsing and committing a compound RTCP packet //////////

void RTCPBitrateController::processCompound(unsigned char const* packet, unsigned size) {
  if (!fEnabled) return;

  uint32_t ourSSRC = fInstance.fSink != NULL ? fInstance.fSink->SSRC() : 0;

  // Phase 1: validate the entire compound packet and collect the TMMBR/BYE
  // operations.  No state is touched until validation has fully succeeded.
  std::vector<Operation> ops;
  Boolean transactionOK = True;
  Boolean bitrateOK = True;
  unsigned pos = 0;
  Boolean first = True;

  while (pos < size) {
    if (size - pos < 4) { transactionOK = False; break; }
    uint32_t hdr = readUInt32(packet + pos);
    unsigned version = (hdr >> 30) & 0x3;
    Boolean padding = ((hdr >> 29) & 0x1) != 0;
    unsigned rc = (hdr >> 24) & 0x1F;
    unsigned pt = (hdr >> 16) & 0xFF;
    unsigned words = hdr & 0xFFFF;
    if (version != 2 || words == 0) { transactionOK = False; break; }

    uint64_t total = (uint64_t)(words + 1)*4;
    if (total < 8) { transactionOK = False; break; } // all subpackets carry an SSRC
    if ((uint64_t)pos + total > (uint64_t)size) { transactionOK = False; break; }

    if (first && pt != RTCP_PT_SR && pt != RTCP_PT_RR && pt != RTCP_PT_APP) {
      transactionOK = False; break;
    }

    unsigned subLen = (unsigned)total - 4;
    if (padding) {
      // Padding is legal only on the final subpacket, and its count must be
      // sane (1..total-8, so that a 4-byte SSRC always remains).
      if ((uint64_t)pos + total != (uint64_t)size) { transactionOK = False; break; }
      unsigned padCount = packet[pos + total - 1];
      if (padCount == 0 || (uint64_t)padCount > total - 8) {
        transactionOK = False; break;
      }
      subLen -= padCount;
    }

    unsigned char const* payload = packet + pos + 4;

    if (pt == RTCP_PT_RTPFB && rc == 3) { // TMMBR
      if (subLen < 8) { transactionOK = False; break; }
      uint32_t requester = readUInt32(payload);
      uint32_t mediaSSRC = readUInt32(payload + 4);
      if (mediaSSRC != 0) { transactionOK = False; break; }
      unsigned fciLen = subLen - 8;
      if (fciLen == 0 || (fciLen % 8) != 0) { transactionOK = False; break; }

      // Within one packet, only the last FCI targeting this stream and from
      // this requester applies.  (FCIs for other media SSRCs are ignored.)
      u_int32_t lastRaw = 0;
      Boolean relevant = False;
      for (unsigned off = 8; off + 8 <= subLen; off += 8) {
        uint32_t target = readUInt32(payload + off);
        if (target != ourSSRC) continue;
        lastRaw = readUInt32(payload + off + 4);
        relevant = True;
      }
      if (relevant) {
        unsigned exp = (lastRaw >> 26) & 0x3F;
        uint64_t mantissa = (lastRaw >> 9) & 0x1FFFF;
        unsigned overhead = lastRaw & 0x1FF;

        if (exp != 0 && mantissa > (UINT64_MAX >> exp)) {
          // The requested bitrate cannot be represented; the whole bitrate
          // transaction must not take effect.
          bitrateOK = False;
          break;
        }

        Operation op;
        op.kind = Operation::TMMBR;
        op.ssrc = requester;
        op.raw = lastRaw;
        op.bitsPerSecond = mantissa << exp;
        op.overhead = overhead;
        ops.push_back(op);
      }
    } else if (pt == RTCP_PT_BYE) {
      if (subLen < 4*rc) { transactionOK = False; break; }
      Operation op;
      op.kind = Operation::BYE;
      op.ssrc = 0;
      op.raw = 0;
      op.bitsPerSecond = 0;
      op.overhead = 0;
      for (unsigned i = 0; i < rc; ++i) op.byeSSRCs.push_back(readUInt32(payload + 4*i));
      ops.push_back(op);
    }

    pos = (unsigned)((uint64_t)pos + total);
    first = False;
  }

  if (!transactionOK || pos != size) {
    // The packet is malformed somewhere.  Do not adopt any earlier request,
    // and do not let this packet drive the state machine.
    return;
  }

  uint64_t nowUs = now();

  // Phase 2: apply to a copy.  Expired requests are dropped first, then the
  // packet's operations are applied in wire order.  (Expiry is a state
  // transition in its own right: it happens even if a bitrate request in this
  // same packet is rejected.)
  std::vector<Request> candidate = fRequests;
  Boolean expired = False;
  for (size_t i = 0; i < candidate.size();) {
    uint64_t deadline = saturatingAdd(candidate[i].lastUpdateUs, (uint64_t)fTtlUS);
    if (nowUs >= deadline) { candidate.erase(candidate.begin()+i); expired = True; }
    else ++i;
  }

  // A bitrate request that cannot be represented makes this whole packet's
  // bitrate transaction (TMMBR and BYE) ineffective.
  Boolean touchedTMMBR = False;
  Boolean removedByBYE = False;
  if (bitrateOK) {
    for (size_t oi = 0; oi < ops.size(); ++oi) {
      Operation const& op = ops[oi];
      if (op.kind == Operation::TMMBR) {
        touchedTMMBR = True;
        Boolean found = False;
        for (size_t i = 0; i < candidate.size(); ++i) {
          if (candidate[i].ssrc != op.ssrc) continue;
          candidate[i].raw = op.raw;
          candidate[i].bitsPerSecond = op.bitsPerSecond;
          candidate[i].overhead = op.overhead;
          candidate[i].lastUpdateUs = nowUs;
          found = True;
          break;
        }
        if (!found) {
          Request r;
          r.ssrc = op.ssrc;
          r.raw = op.raw;
          r.bitsPerSecond = op.bitsPerSecond;
          r.overhead = op.overhead;
          r.lastUpdateUs = nowUs;
          candidate.push_back(r);
        }
      } else { // BYE
        for (size_t k = 0; k < op.byeSSRCs.size(); ++k) {
          for (size_t i = 0; i < candidate.size(); ++i) {
            if (candidate[i].ssrc == op.byeSSRCs[k]) {
              candidate.erase(candidate.begin()+i);
              removedByBYE = True;
              break;
            }
          }
        }
      }
    }

    if (candidate.size() > 64) {
      // Too many requesters: this packet's bitrate transaction has no effect.
      candidate = fRequests;
      for (size_t i = 0; i < candidate.size();) {
        uint64_t deadline = saturatingAdd(candidate[i].lastUpdateUs, (uint64_t)fTtlUS);
        if (nowUs >= deadline) candidate.erase(candidate.begin()+i);
        else ++i;
      }
      touchedTMMBR = removedByBYE = False;
    }
  }

  // If an unrepresentable request prevented the bitrate transaction from
  // taking effect, only expiry has changed; a rejected BYE must not be
  // applied either.
  fRequests.swap(candidate);
  if (touchedTMMBR || removedByBYE || expired) fNotifyPending = True;

  advance(nowUs);
}
