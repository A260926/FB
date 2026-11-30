#if defined(_MSC_VER)
#define NOMINMAX
#pragma once
#endif

#ifndef PBRT_INTEGRATORS_REPLICA_EXCHANGE_H
#define PBRT_INTEGRATORS_REPLICA_EXCHANGE_H

// integrators/replica_exchange.h*
//
// Shared two-temperature replica-exchange transfer rules, implemented in
// integrators/replica_exchange.cpp. Slot 0 is the cold chain whose density
// is proportional to luminance Y; slot 1 is the hot chain whose density is
// proportional to sqrt(Y).

#include "pbrt.h"
#include <cstdint>

namespace pbrt {

struct ReplicaExchangeStats;  // task_support/replica_contract.h

// Target density of a slot for a path with luminance _luminance_.
Float ReplicaTargetDensity(Float luminance, int slot);

// Probability of accepting a local proposal within _slot_, given the cached
// accepted luminance and the proposed luminance. Zero densities follow a
// well-defined rule instead of producing a NaN.
Float ReplicaLocalAcceptance(Float currentLuminance, Float proposedLuminance,
                             int slot);

// Probability of exchanging the two slots' accepted states.
Float ReplicaExchangeAcceptance(Float coldLuminance, Float hotLuminance);

// Accumulate counters produced by the production Render loop.
void AccumulateReplicaExchangeStats(const ReplicaExchangeStats &delta);

}  // namespace pbrt

#endif  // PBRT_INTEGRATORS_REPLICA_EXCHANGE_H
