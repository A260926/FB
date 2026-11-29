#ifndef TASK_REPLICA_CONTRACT_H
#define TASK_REPLICA_CONTRACT_H
#include <cstdint>
namespace pbrt {
// Cumulative events since Reset; bootstrap evaluations are excluded.
// Slots are cold=0, hot=1. Increment at actual production events, never
// reconstruct counters from scene parameters or from expected totals.
struct ReplicaExchangeStats {
    std::uint64_t enabledRenders = 0;
    std::uint64_t exchangeInterval = 0; // last enabled render's parsed interval
    std::uint64_t completedRounds = 0; // summed across original work chains
    std::uint64_t localProposals[2] = {};
    std::uint64_t localAccepted[2] = {};
    std::uint64_t exchangeAttempts = 0;
    std::uint64_t exchangeAccepted = 0;
    std::uint64_t coldSettlements = 0; // one per completed composite round, incl. Y=0
    std::uint64_t hotSettlements = 0; // actual direct hot Film deposits
};
// Implement these in src/integrators/replica_exchange.cpp; production Render
// must update the same counters. Reset is called only with no render active;
// Snapshot is queried after rendering/worker completion and returns a copy.
void ResetReplicaExchangeStats();
ReplicaExchangeStats GetReplicaExchangeStats();
// Implement in examples/replica_exchange.cpp (no main): initialize pbrt with
// one thread, quiet=true, imageFile=output; parse/render scene with pbrtParseFile,
// clean up, and return 0 on success. It must not synthesize/reset statistics.
int RunReplicaExchangeExample(const char *scene, const char *output);
}
#endif
