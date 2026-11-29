#include "RtpQueue.h"
#include "ScreamTx.h"
#include "PathEpoch.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

/*
* Path epoch switching example.
*
* A single ScreamV2Tx and a single RtpQueue survive a handover from one network
* path to another. Time is advanced manually in NTP Q16 units; there are no
* sockets and no sleeping.
*
*   1. Enable path epochs before the first transmission.
*   2. Send packets on the first path.
*   3. Switch to a new path: in-flight packets move to a draining ledger while
*      the congestion controller restarts for the new path.
*   4. A late positive ACK settles one old-path packet.
*   5. The remaining old-path packets are retired when their drain deadline
*      expires.
*/
namespace {

const uint32_t kSsrc = 42;
const int kPktSize = 200;
const uint32_t kSec = 65536u;

void printStats(const char* label, const PathEpochStats& s) {
    std::printf("%-28s epoch=%llu active=%llu draining=%llu acked=%llu expired=%llu\n",
        label,
        (unsigned long long)s.epoch,
        (unsigned long long)s.activeBytesInFlight,
        (unsigned long long)s.drainingBytesInFlight,
        (unsigned long long)s.drainingAckedBytes,
        (unsigned long long)s.drainingExpiredBytes);
}

void push(RtpQueue& q, uint16_t seq, uint32_t now) {
    void* p = std::malloc(kPktSize);
    std::memset(p, 0x5a, kPktSize);
    if (!q.push(p, kPktSize, kSsrc, seq, true, now / 65536.0f, 90000)) {
        std::free(p);
        std::abort();
    }
}

int pump(ScreamV2Tx& tx, RtpQueue& q, uint32_t now, int maxPackets) {
    int sent = 0;
    while (sent < maxPackets) {
        uint32_t ssrc = 0;
        if (tx.isOkToTransmit(now, ssrc) != 0.0f) break;
        void* p = nullptr;
        int size = 0;
        unsigned short seq = 0;
        bool mark = false;
        uint32_t ts = 0;
        if (!q.pop(&p, size, ssrc, seq, mark, ts)) break;
        tx.addTransmitted(now, ssrc, size, seq, mark, 0.0f, ts);
        std::free(p);
        sent++;
    }
    return sent;
}

} // namespace

int main() {
    RtpQueue queue;
    ScreamV2Tx tx(0.8f, 0.9f, 0.06f, 24000);
    tx.enablePacketPacing(false);
    tx.registerNewStream(&queue, kSsrc, 1.0f, 64000, 128000, 512000);

    uint32_t t0 = 10 * kSec;
    /* Prime the startup refresh interval on the empty queue. */
    uint32_t ssrc = 0;
    tx.isOkToTransmit(t0, ssrc);
    uint32_t now = t0 + kSec;

    /* 1. Enable epochs before the first addTransmitted(). */
    const uint32_t grace = 2 * kSec;
    if (!tx.beginPathEpoch(now, /*epoch=*/1, grace)) {
        std::fprintf(stderr, "failed to enable path epochs\n");
        return 1;
    }

    /* 2. Send four packets on the first path. */
    for (uint16_t seq = 100; seq < 104; seq++) push(queue, seq, now);
    tx.newMediaFrame(now, kSsrc, 4 * kPktSize, true);
    int sent = pump(tx, queue, now, 8);
    std::printf("sent %d packets on path 1\n", sent);
    printStats("after path-1 transmit", tx.getPathEpochStats());

    /* Queued media waiting at handover is preserved. */
    for (uint16_t seq = 104; seq < 107; seq++) push(queue, seq, now);
    int queuedAtHandover = queue.sizeOfQueue();

    /* 3. Switch to a new path. */
    uint32_t handover = now + kSec;
    if (!tx.beginPathEpoch(handover, /*epoch=*/2, grace)) {
        std::fprintf(stderr, "failed to switch path epoch\n");
        return 1;
    }
    printStats("after handover", tx.getPathEpochStats());
    std::printf("cwnd reset to %d, sRtt reset to %.3f s, queued media kept=%d packets\n",
        tx.getCwnd(), tx.getSRtt(), queuedAtHandover);

    /* New-path packets use the same queue, SSRC and continuing sequence numbers. */
    tx.newMediaFrame(handover, kSsrc, queuedAtHandover * kPktSize, true);
    int sentNew = pump(tx, queue, handover, 8);
    std::printf("sent %d packets on path 2\n", sentNew);
    printStats("after path-2 transmit", tx.getPathEpochStats());

    /* 4. A late positive ACK settles one old-path packet only. */
    uint32_t late = handover + kSec / 2;
    tx.incomingStandardizedFeedback(late, 0, late - 500, /*old seq*/100, 0, true);
    printStats("after late old-path ACK", tx.getPathEpochStats());

    /* A new-path ACK drives the fresh controller and releases new-path quota. */
    tx.incomingStandardizedFeedback(late + 100, 0, late - 400, /*new seq*/104, 0, true);
    printStats("after new-path ACK", tx.getPathEpochStats());

    /* 5. Let the original drain deadline pass; remaining old packets retire. */
    uint32_t deadline = handover + grace;
    uint32_t s = 0;
    tx.isOkToTransmit(deadline, s);
    printStats("after drain deadline", tx.getPathEpochStats());

    const PathEpochStats finalStats = tx.getPathEpochStats();
    if (finalStats.epoch != 2 || finalStats.drainingBytesInFlight != 0 ||
        finalStats.drainingAckedBytes != (uint64_t)kPktSize ||
        finalStats.drainingExpiredBytes != (uint64_t)(3 * kPktSize)) {
        std::fprintf(stderr, "unexpected final ledger state\n");
        return 2;
    }
    std::puts("PATH_EPOCH_EXAMPLE_COMPLETE");
    return 0;
}
