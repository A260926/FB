#include "replica_contract.h"
#include "stats_check.h"
#include "api.h"
#include <glog/logging.h>
#include <cstring>
#include <cstdlib>
#include <cstdio>
int main(int argc, char **argv) {
    if (argc != 5) return 2;
    const bool example = !std::strcmp(argv[1], "example");
    if (!example && std::strcmp(argv[1], "direct")) return 2;
    char *end = nullptr;
    const unsigned long interval = std::strtoul(argv[4], &end, 10);
    if (!*argv[4] || *end || interval > 1000) return 2;
    google::InitGoogleLogging(argv[0]);
    FLAGS_logtostderr = true;
    pbrt::ResetReplicaExchangeStats();
    if (!CheckReplicaStats(pbrt::GetReplicaExchangeStats(), 0)) return 3;
    std::remove(argv[3]);
    if (example) {
        if (pbrt::RunReplicaExchangeExample(argv[2], argv[3])) return 4;
    } else {
        pbrt::Options options;
        options.nThreads = 1;
        options.quiet = true;
        options.imageFile = argv[3];
        pbrt::pbrtInit(options);
        pbrt::pbrtParseFile(argv[2]);
        pbrt::pbrtCleanup();
    }
    const auto stats = pbrt::GetReplicaExchangeStats();
    PrintReplicaStats(stats);
    if (!CheckReplicaStats(stats, static_cast<unsigned>(interval))) {
        std::cerr << "REPLICA_STATS_REJECT interval=" << interval << '\n';
        return 5;
    }
    std::cout << "REPLICA_CONSUMER_COMPLETE mode=" << argv[1]
              << " interval=" << interval << '\n';
    return 0;
}
