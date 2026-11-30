/*
    pbrt source code is Copyright(c) 1998-2016
                        Matt Pharr, Greg Humphreys, and Wenzel Jakob.

    This file is part of pbrt.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are
    met:

    - Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.

    - Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
    IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
    TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
    PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
    HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
    LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

 */

// integrators/replica_exchange.cpp*
//
// Production-side replica-exchange statistics. Counters are updated by the
// real MLT Render loop (see integrators/mlt.cpp) at the actual events, not
// reconstructed from scene parameters. Bootstrap evaluations never count.

#include "integrators/mlt.h"
#include "integrators/replica_exchange.h"
#include "../../task_support/replica_contract.h"

#include <mutex>

namespace pbrt {

namespace {
std::mutex gReplicaStatsMutex;
ReplicaExchangeStats gReplicaStats;
}  // namespace

void ResetReplicaExchangeStats() {
    std::lock_guard<std::mutex> lock(gReplicaStatsMutex);
    gReplicaStats = ReplicaExchangeStats();
}

ReplicaExchangeStats GetReplicaExchangeStats() {
    std::lock_guard<std::mutex> lock(gReplicaStatsMutex);
    return gReplicaStats;
}

Float ReplicaTargetDensity(Float luminance, int slot) {
    if (!(luminance > 0)) return 0;
    return slot == 0 ? luminance : std::sqrt(luminance);
}

Float ReplicaLocalAcceptance(Float currentLuminance, Float proposedLuminance,
                             int slot) {
    Float currentWeight = ReplicaTargetDensity(currentLuminance, slot);
    Float proposedWeight = ReplicaTargetDensity(proposedLuminance, slot);
    if (!(currentWeight > 0)) return proposedWeight > 0 ? (Float)1 : (Float)0;
    if (!(proposedWeight > 0)) return 0;
    return std::min((Float)1, proposedWeight / currentWeight);
}

Float ReplicaExchangeAcceptance(Float coldLuminance, Float hotLuminance) {
    // Detailed balance for the product target (cold ~ Y, hot ~ sqrt(Y))
    // gives min(1, sqrt(Y_hot) / sqrt(Y_cold)) = min(1, sqrt(Y_hot/Y_cold)).
    // Taking square roots separately keeps the ratio finite for very large
    // luminances.
    Float hotRoot = ReplicaTargetDensity(hotLuminance, 1);   // sqrt(Y_hot)
    Float coldRoot = ReplicaTargetDensity(coldLuminance, 1); // sqrt(Y_cold)
    if (!(hotRoot > 0)) return 0;
    if (!(coldRoot > 0)) return 1;
    return std::min((Float)1, hotRoot / coldRoot);
}

void AccumulateReplicaExchangeStats(const ReplicaExchangeStats &delta) {
    std::lock_guard<std::mutex> lock(gReplicaStatsMutex);
    gReplicaStats.enabledRenders += delta.enabledRenders;
    gReplicaStats.exchangeInterval = delta.exchangeInterval;
    gReplicaStats.completedRounds += delta.completedRounds;
    for (int slot = 0; slot < 2; ++slot) {
        gReplicaStats.localProposals[slot] += delta.localProposals[slot];
        gReplicaStats.localAccepted[slot] += delta.localAccepted[slot];
    }
    gReplicaStats.exchangeAttempts += delta.exchangeAttempts;
    gReplicaStats.exchangeAccepted += delta.exchangeAccepted;
    gReplicaStats.coldSettlements += delta.coldSettlements;
    gReplicaStats.hotSettlements += delta.hotSettlements;
}

}  // namespace pbrt
