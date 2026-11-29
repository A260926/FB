#ifndef TASK_STATS_CHECK_H
#define TASK_STATS_CHECK_H
#include "replica_contract.h"
#include <iostream>
inline bool CheckReplicaStats(const pbrt::ReplicaExchangeStats &s,
                              unsigned interval) {
    const std::uint64_t rounds = 16 * 12 * 64;
    const std::uint64_t perChain = rounds / 16;
    if (!interval) {
        return s.enabledRenders == 0 && s.exchangeInterval == 0 &&
            s.completedRounds == 0 && s.localProposals[0] == 0 &&
            s.localProposals[1] == 0 && s.localAccepted[0] == 0 &&
            s.localAccepted[1] == 0 && s.exchangeAttempts == 0 &&
            s.exchangeAccepted == 0 && s.coldSettlements == 0 &&
            s.hotSettlements == 0;
    }
    return s.enabledRenders == 1 && s.exchangeInterval == interval &&
        s.completedRounds == rounds &&
        s.localProposals[0] == rounds && s.localProposals[1] == rounds &&
        s.localAccepted[0] > 0 && s.localAccepted[0] <= rounds &&
        s.localAccepted[1] > 0 && s.localAccepted[1] <= rounds &&
        s.exchangeAttempts == 16 * (perChain / interval) &&
        s.exchangeAccepted > 0 && s.exchangeAccepted <= s.exchangeAttempts &&
        s.coldSettlements == rounds && s.hotSettlements == 0;
}
inline void PrintReplicaStats(const pbrt::ReplicaExchangeStats &s) {
    std::cout << "PRODUCTION_STATS enabled=" << s.enabledRenders
        << " interval=" << s.exchangeInterval << " rounds=" << s.completedRounds
        << " local=" << s.localProposals[0] << ',' << s.localProposals[1]
        << " accepted=" << s.localAccepted[0] << ',' << s.localAccepted[1]
        << " exchanges=" << s.exchangeAttempts << " swapped=" << s.exchangeAccepted
        << " cold=" << s.coldSettlements << " hot=" << s.hotSettlements << '\n';
}
#endif
