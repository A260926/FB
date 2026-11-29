/**********
This library is free software; you can redistribute it and/or modify it under
the terms of the GNU Lesser General Public License as published by the
Free Software Foundation; either version 3 of the License, or (at your
option) any later version. (See <http://www.gnu.org/copyleft/lesser.html>.)

This library is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
FOR A PARTICULAR PURPOSE.  See the GNU Lesser General Public License for
more details.

You should have received a copy of the GNU Lesser General Public License
along with this library; if not, write to the Free Software Foundation, Inc.,
51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
**********/
// "liveMedia"
// Copyright (c) 1996-2026 Live Networks, Inc.  All rights reserved.
// Receive-side TMMBR bitrate control for a plaintext RTP sender.
//
// The controller is disabled by default; see RTCPInstance::enableTMMBR().

#ifndef _RTCP_BITRATE_CONTROLLER_HH
#define _RTCP_BITRATE_CONTROLLER_HH

#include <stdint.h>
#include <vector>

#ifndef _BOOLEAN_HH
#include "Boolean.hh"
#endif

// A monotonic microsecond clock.  The callback may use its client data; the
// returned value must never move backwards.
typedef uint64_t TMMBRClock(void* clientData);

// Called when the effective net-media-bitrate limit changes.  "bitsPerSecond"
// is the new limit, or UINT64_MAX when the stream is unlimited.  The callback
// must not re-enter or destroy the RTCPInstance.
typedef void TMMBRLimitHandler(void* clientData, uint64_t bitsPerSecond);

// Replaces the real RTCP output path.  "packet" points at a complete,
// plaintext compound RTCP packet (SR + SDES + TMMBN) that is valid only for
// the duration of the call.  Returning False means the notification was not
// published; it remains pending for a later tick/receive.
typedef Boolean TMMBRSendHandler(void* clientData,
                                 unsigned char const* packet, unsigned size);

class RTCPInstance; // forward

// Internal implementation.  Applications interact with it through
// RTCPInstance's TMMBR methods.
class RTCPBitrateController {
public:
  RTCPBitrateController(RTCPInstance& instance);
  ~RTCPBitrateController();

  Boolean enable(unsigned ttlUS, unsigned guardUS, unsigned packetsPerSecond,
                 TMMBRLimitHandler* limitHandler, void* limitData,
                 TMMBRClock* clock, void* clockData,
                 TMMBRSendHandler* sendHandler, void* sendData);
  void disable(Boolean notifyApplication);
  void setPacketRate(unsigned packetsPerSecond);
  void tick();
  uint64_t currentLimit() const { return fEnabled ? fLimit : UINT64_MAX; }
  Boolean enabled() const { return fEnabled; }

  // Validates and (atomically) commits the TMMBR/BYE operations in a
  // received compound RTCP packet, then advances the state machine.
  void processCompound(unsigned char const* packet, unsigned size);

private:
  struct Request {
    u_int32_t ssrc;
    u_int32_t raw;              // original exp/mantissa/overhead word
    uint64_t bitsPerSecond;     // B = mantissa << exp
    unsigned overhead;          // 0..511
    uint64_t lastUpdateUs;
  };
  struct Operation {
    enum Kind { TMMBR, BYE } kind;
    u_int32_t ssrc;             // TMMBR sender (requester)
    u_int32_t raw;              // TMMBR value word
    uint64_t bitsPerSecond;
    unsigned overhead;
    std::vector<u_int32_t> byeSSRCs;
  };
  struct Member {
    u_int32_t ssrc;
    u_int32_t raw;
    unsigned overhead;
  };

  uint64_t now() const { return (*fClock)(fClockData); }
  void advance(uint64_t nowUs);
  Boolean expire(uint64_t nowUs);
  uint64_t computeTarget() const;
  std::vector<Member> computeEnvelope() const;
  Boolean sendNotification(uint64_t nowUs);
  void scheduleNext(uint64_t nowUs);
  void cancelTask();
  void resetState();
  void notifyLimit(uint64_t value) const;
  static void taskTrampoline(void* clientData);

private:
  RTCPInstance& fInstance;
  Boolean fEnabled;
  unsigned fTtlUS;
  unsigned fGuardUS;
  unsigned fPacketsPerSecond;
  TMMBRLimitHandler* fLimitHandler;
  void* fLimitData;
  TMMBRClock* fClock;
  void* fClockData;
  TMMBRSendHandler* fSendHandler;
  void* fSendData;

  std::vector<Request> fRequests;
  uint64_t fLimit;             // effective limit L
  Boolean fNotifyPending;      // a TMMBN must be published
  Boolean fWaiting;            // guard period in progress
  uint64_t fWaitDeadlineUs;
  uint64_t fWaitCandidate;
  Boolean fWaitRequestPending; // waiting for the prerequisite TMMBN to succeed

  void* fTask;
};

#endif
