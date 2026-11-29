#include "../task_support/check.h"
#include "RtpQueue.h"
#include "ScreamTx.h"
#include "ScreamRx.h"
#include "PathEpoch.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#else
#include <arpa/inet.h>
#endif

namespace {

const uint32_t kSsrc = 42;
const int kPktSize = 100;

struct Alloc {
    std::vector<void*> blocks;
    void* make(int size) {
        void* p = std::malloc((size_t)size);
        std::memset(p, 0x5a, (size_t)size);
        blocks.push_back(p);
        return p;
    }
    ~Alloc() {
        for (void* p : blocks) std::free(p);
    }
};

void pushPacket(RtpQueue& q, Alloc& alloc, uint16_t seq, uint32_t now) {
    void* p = alloc.make(kPktSize);
    bool ok = q.push(p, kPktSize, kSsrc, seq, true, now / 65536.0f, 90000);
    if (!ok) {
        std::free(p);
        std::abort();
    }
}

/*
* Transmit every RTP packet the sender is currently allowed to send.
* When rx is non-null the packet is also handed to the production receiver.
*/
int pump(ScreamV2Tx& tx, RtpQueue& q, ScreamRx* rx, uint32_t now, int maxPackets) {
    int sent = 0;
    while (sent < maxPackets) {
        uint32_t s = 0;
        float wait = tx.isOkToTransmit(now, s);
        if (wait != 0.0f) break;
        void* p = nullptr;
        int size = 0;
        unsigned short seq = 0;
        bool mark = false;
        uint32_t ts = 0;
        if (!q.pop(&p, size, s, seq, mark, ts)) break;
        tx.addTransmitted(now, s, size, seq, mark, 0.0f, ts);
        if (rx) rx->receive(now, p, s, size, seq, 0, mark, ts);
        sent++;
    }
    return sent;
}

ScreamV2Tx* makeTx(int initialCwnd) {
    /*
    * Same construction parameters are used for every sender so that a switched
    * sender can be compared against a freshly constructed reference.
    */
    ScreamV2Tx* tx = new ScreamV2Tx(0.8f, 0.9f, 0.06f, initialCwnd);
    tx->enablePacketPacing(false);
    return tx;
}

/*
* Prime the production startup refresh interval on an empty queue (mirrors the
* baseline) and return the first safe working timestamp.
*/
uint32_t primeSenders(std::initializer_list<ScreamV2Tx*> senders) {
    uint32_t t0 = 10 * 65536;
    for (ScreamV2Tx* t : senders) {
        uint32_t s = 0;
        t->isOkToTransmit(t0, s);
    }
    return t0 + 65536;
}

} // namespace

/*
* ============================ accounting group ============================
*/

static int accounting_disabled_default() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    ScreamRx rx(999, 1, 8);
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});

    PathEpochStats s0 = tx.getPathEpochStats();
    TASK_CHECK(s0.epoch == 0);
    TASK_CHECK(s0.drainingBytesInFlight == 0 && s0.drainingAckedBytes == 0 && s0.drainingExpiredBytes == 0);

    for (uint16_t seq = 100; seq < 104; seq++) pushPacket(q, alloc, seq, now);
    tx.newMediaFrame(now, kSsrc, 4 * kPktSize, true);
    int sent = pump(tx, q, &rx, now, 16);
    TASK_CHECK(sent == 4);
    TASK_CHECK(tx.getPathEpochStats().activeBytesInFlight == (uint64_t)(4 * kPktSize));

    unsigned char fb[2048];
    int len = 0;
    TASK_CHECK(rx.createStandardizedFeedback(now + 2000, true, fb, len) && len > 0);
    tx.incomingStandardizedFeedback(now + 3000, fb, len);

    PathEpochStats s1 = tx.getPathEpochStats();
    TASK_CHECK(s1.epoch == 0);
    TASK_CHECK(s1.activeBytesInFlight == 0);
    TASK_CHECK(tx.getCwnd() > 0 && tx.getSRtt() > 0.0f);
    TASK_CHECK(tx.getTargetBitrate(now + 3000, kSsrc) > 0.0f);
    delete txp;
    return 0;
}

static int accounting_switch_moves_in_flight_to_draining() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});

    TASK_CHECK(tx.beginPathEpoch(now, 1, 1000));
    for (uint16_t seq = 100; seq < 104; seq++) pushPacket(q, alloc, seq, now);
    tx.newMediaFrame(now, kSsrc, 4 * kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 16) == 4);
    TASK_CHECK(tx.getPathEpochStats().activeBytesInFlight == (uint64_t)(4 * kPktSize));

    uint32_t switchNow = now + 65536;
    TASK_CHECK(tx.beginPathEpoch(switchNow, 2, 2000));
    PathEpochStats after = tx.getPathEpochStats();
    TASK_CHECK(after.epoch == 2);
    TASK_CHECK(after.activeBytesInFlight == 0);
    TASK_CHECK(after.drainingBytesInFlight == (uint64_t)(4 * kPktSize));
    TASK_CHECK(after.drainingAckedBytes == 0 && after.drainingExpiredBytes == 0);

    /*
    * A late positive ACK of an old-path packet settles the draining ledger once
    * and leaves the active path completely untouched.
    */
    tx.incomingStandardizedFeedback(switchNow + 100, 0, switchNow + 50, 100, 0, true);
    PathEpochStats ack1 = tx.getPathEpochStats();
    TASK_CHECK(ack1.drainingBytesInFlight == (uint64_t)(3 * kPktSize));
    TASK_CHECK(ack1.drainingAckedBytes == (uint64_t)kPktSize);
    TASK_CHECK(ack1.activeBytesInFlight == 0);

    /* Duplicate ACK of the same record changes nothing. */
    tx.incomingStandardizedFeedback(switchNow + 101, 0, switchNow + 50, 100, 0, true);
    PathEpochStats ack2 = tx.getPathEpochStats();
    TASK_CHECK(ack2.drainingAckedBytes == (uint64_t)kPktSize);
    TASK_CHECK(ack2.drainingBytesInFlight == (uint64_t)(3 * kPktSize));
    delete txp;
    return 0;
}

static int accounting_drain_expiry() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});

    TASK_CHECK(tx.beginPathEpoch(now, 7, 1000));
    for (uint16_t seq = 200; seq < 203; seq++) pushPacket(q, alloc, seq, now);
    tx.newMediaFrame(now, kSsrc, 3 * kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 16) == 3);
    TASK_CHECK(tx.beginPathEpoch(now + 100, 8, 1000));
    TASK_CHECK(tx.getPathEpochStats().drainingBytesInFlight == (uint64_t)(3 * kPktSize));

    /* One tick before the deadline: nothing retires yet. */
    uint32_t ssrc = 0;
    TASK_CHECK(tx.isOkToTransmit(now + 1099, ssrc) == -1.0f);
    TASK_CHECK(tx.getPathEpochStats().drainingBytesInFlight == (uint64_t)(3 * kPktSize));

    /* Deadline reached through a normal entry point: all draining records retire. */
    TASK_CHECK(tx.isOkToTransmit(now + 1100, ssrc) == -1.0f);
    PathEpochStats done = tx.getPathEpochStats();
    TASK_CHECK(done.drainingBytesInFlight == 0);
    TASK_CHECK(done.drainingExpiredBytes == (uint64_t)(3 * kPktSize));
    TASK_CHECK(done.drainingAckedBytes == 0);

    /* ACK after retirement cannot resurrect or change the cumulative ledger. */
    tx.incomingStandardizedFeedback(now + 1200, 0, now + 1150, 200, 0, true);
    PathEpochStats later = tx.getPathEpochStats();
    TASK_CHECK(later.drainingExpiredBytes == (uint64_t)(3 * kPktSize));
    TASK_CHECK(later.drainingAckedBytes == 0);
    delete txp;
    return 0;
}

static int accounting_ring_slot_overwrite_retires_draining() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(20000000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});

    TASK_CHECK(tx.beginPathEpoch(now, 3, 60000));
    pushPacket(q, alloc, 100, now);
    tx.newMediaFrame(now, kSsrc, kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 1) == 1);
    TASK_CHECK(tx.beginPathEpoch(now + 10, 4, 60000));
    TASK_CHECK(tx.getPathEpochStats().drainingBytesInFlight == (uint64_t)kPktSize);

    /*
    * New-epoch sequence 4196 maps to ring slot 4196 % 4096 == 100, the slot still
    * held by the draining record. Its overwrite must retire the old record once.
    */
    bool overwritten = false;
    for (uint32_t seq = 101; seq <= 4196; seq++) {
        pushPacket(q, alloc, (uint16_t)seq, now);
        tx.newMediaFrame(now, kSsrc, kPktSize, true);
        int n = pump(tx, q, nullptr, now, 1);
        TASK_CHECK(n == 1);
        if (seq == 4196) {
            PathEpochStats st = tx.getPathEpochStats();
            TASK_CHECK(st.drainingExpiredBytes == (uint64_t)kPktSize);
            TASK_CHECK(st.drainingBytesInFlight == 0);
            overwritten = true;
        }
    }
    TASK_CHECK(overwritten);
    delete txp;
    return 0;
}

static int accounting_repeated_switch_keeps_original_deadline() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});

    TASK_CHECK(tx.beginPathEpoch(now, 1, 1000));
    pushPacket(q, alloc, 300, now);
    tx.newMediaFrame(now, kSsrc, kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 1) == 1);

    /* First switch: deadline = now + 1000. */
    TASK_CHECK(tx.beginPathEpoch(now + 100, 2, 1000));
    /* Second switch with a much larger grace must not extend the old deadline. */
    TASK_CHECK(tx.beginPathEpoch(now + 200, 3, 50000));
    TASK_CHECK(tx.getPathEpochStats().drainingBytesInFlight == (uint64_t)kPktSize);

    uint32_t ssrc = 0;
    TASK_CHECK(tx.isOkToTransmit(now + 1099, ssrc) == -1.0f);
    TASK_CHECK(tx.getPathEpochStats().drainingBytesInFlight == (uint64_t)kPktSize);
    TASK_CHECK(tx.isOkToTransmit(now + 1100, ssrc) == -1.0f);
    TASK_CHECK(tx.getPathEpochStats().drainingExpiredBytes == (uint64_t)kPktSize);
    delete txp;
    return 0;
}

/*
* ============================ feedback group ============================
*/

static int feedback_direct_old_tail_still_closes_active_batch() {
    RtpQueue qA, qB;
    ScreamV2Tx* a = makeTx(24000);
    ScreamV2Tx* b = makeTx(24000);
    a->registerNewStream(&qA, kSsrc, 1.0f, 64000, 128000, 512000);
    b->registerNewStream(&qB, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc allocA, allocB;
    uint32_t now = primeSenders({a, b});

    for (ScreamV2Tx* tx : {a, b}) {
        TASK_CHECK(tx->beginPathEpoch(now, 1, 100000));
    }
    /* Old-path packet 100 on both. */
    pushPacket(qA, allocA, 100, now);
    pushPacket(qB, allocB, 100, now);
    a->newMediaFrame(now, kSsrc, kPktSize, true);
    b->newMediaFrame(now, kSsrc, kPktSize, true);
    TASK_CHECK(pump(*a, qA, nullptr, now, 1) == 1);
    TASK_CHECK(pump(*b, qB, nullptr, now, 1) == 1);

    uint32_t sw = now + 65536;
    TASK_CHECK(a->beginPathEpoch(sw, 2, 100000));
    TASK_CHECK(b->beginPathEpoch(sw, 2, 100000));

    /* New-path packet 101 on both. */
    pushPacket(qA, allocA, 101, sw);
    pushPacket(qB, allocB, 101, sw);
    a->newMediaFrame(sw, kSsrc, kPktSize, true);
    b->newMediaFrame(sw, kSsrc, kPktSize, true);
    TASK_CHECK(pump(*a, qA, nullptr, sw, 1) == 1);
    TASK_CHECK(pump(*b, qB, nullptr, sw, 1) == 1);

    uint32_t fb = sw + 3277;
    /*
    * Sender A: active record with isLast=false followed by an old record carrying
    * the call-level isLast=true. The active batch must still be closed.
    */
    a->incomingStandardizedFeedback(fb, 0, fb - 500, 101, 0, false);
    a->incomingStandardizedFeedback(fb, 0, fb - 500, 100, 0, true);
    /* Sender B reference: the same active record with a normal batch tail. */
    b->incomingStandardizedFeedback(fb, 0, fb - 500, 101, 0, true);

    TASK_CHECK(a->getCwnd() == b->getCwnd());
    TASK_CHECK(a->getSRtt() == b->getSRtt());
    TASK_CHECK(a->getTargetBitrate(fb, kSsrc) == b->getTargetBitrate(fb, kSsrc));

    /* The old record only settled A's draining ledger. */
    PathEpochStats sa = a->getPathEpochStats();
    PathEpochStats sb = b->getPathEpochStats();
    TASK_CHECK(sa.drainingAckedBytes == (uint64_t)kPktSize);
    TASK_CHECK(sb.drainingBytesInFlight == (uint64_t)kPktSize);
    TASK_CHECK(sa.activeBytesInFlight == sb.activeBytesInFlight);
    delete a;
    delete b;
    return 0;
}

static int feedback_byte_entry_mixed_matches_new_only() {
    RtpQueue qA, qB;
    ScreamV2Tx* mixed = makeTx(24000);
    ScreamV2Tx* clean = makeTx(24000);
    ScreamRx rxMixed(999, 1, 8);
    ScreamRx rxClean(998, 1, 8);
    mixed->registerNewStream(&qA, kSsrc, 1.0f, 64000, 128000, 512000);
    clean->registerNewStream(&qB, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc allocA, allocB;
    uint32_t now = primeSenders({mixed, clean});

    TASK_CHECK(mixed->beginPathEpoch(now, 1, 100000));
    TASK_CHECK(clean->beginPathEpoch(now, 1, 100000));

    /* Four old-path packets. */
    for (uint16_t seq = 100; seq < 104; seq++) {
        pushPacket(qA, allocA, seq, now);
        pushPacket(qB, allocB, seq, now);
    }
    mixed->newMediaFrame(now, kSsrc, 4 * kPktSize, true);
    clean->newMediaFrame(now, kSsrc, 4 * kPktSize, true);
    TASK_CHECK(pump(*mixed, qA, nullptr, now, 8) == 4);
    TASK_CHECK(pump(*clean, qB, nullptr, now, 8) == 4);

    uint32_t sw = now + 65536;
    TASK_CHECK(mixed->beginPathEpoch(sw, 2, 100000));
    TASK_CHECK(clean->beginPathEpoch(sw, 2, 100000));

    /* Four new-path packets, received immediately by both receivers. */
    for (uint16_t seq = 104; seq < 108; seq++) {
        pushPacket(qA, allocA, seq, sw);
        pushPacket(qB, allocB, seq, sw);
    }
    mixed->newMediaFrame(sw, kSsrc, 4 * kPktSize, true);
    clean->newMediaFrame(sw, kSsrc, 4 * kPktSize, true);
    TASK_CHECK(pump(*mixed, qA, &rxMixed, sw, 8) == 4);
    TASK_CHECK(pump(*clean, qB, &rxClean, sw, 8) == 4);

    /* Old packets arrive late only at the mixed receiver. */
    for (uint16_t seq = 100; seq < 104; seq++) {
        void* p = allocA.make(kPktSize);
        rxMixed.receive(sw + 500, p, kSsrc, kPktSize, seq, 0, true, 90000);
    }

    uint32_t fbTime = sw + 2000;
    unsigned char bufM[2048], bufC[2048];
    int lenM = 0, lenC = 0;
    TASK_CHECK(rxMixed.createStandardizedFeedback(fbTime, true, bufM, lenM) && lenM > 0);
    TASK_CHECK(rxClean.createStandardizedFeedback(fbTime, true, bufC, lenC) && lenC > 0);

    /* Both feedbacks go through the real RFC8888 byte entry. */
    mixed->incomingStandardizedFeedback(fbTime + 100, bufM, lenM);
    clean->incomingStandardizedFeedback(fbTime + 100, bufC, lenC);

    TASK_CHECK(mixed->getCwnd() == clean->getCwnd());
    TASK_CHECK(mixed->getSRtt() == clean->getSRtt());
    TASK_CHECK(mixed->getTargetBitrate(fbTime + 100, kSsrc) ==
               clean->getTargetBitrate(fbTime + 100, kSsrc));
    PathEpochStats sm = mixed->getPathEpochStats();
    PathEpochStats sc = clean->getPathEpochStats();
    TASK_CHECK(sm.activeBytesInFlight == sc.activeBytesInFlight);
    TASK_CHECK(sm.activeBytesInFlight == 0);
    TASK_CHECK(sm.drainingAckedBytes == (uint64_t)(4 * kPktSize));
    TASK_CHECK(sc.drainingBytesInFlight == (uint64_t)(4 * kPktSize));
    delete mixed;
    delete clean;
    return 0;
}

static int feedback_unknown_record_does_not_advance_boundary() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});
    TASK_CHECK(tx.beginPathEpoch(now, 5, 100000));

    pushPacket(q, alloc, 400, now);
    tx.newMediaFrame(now, kSsrc, kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 1) == 1);
    PathEpochStats before = tx.getPathEpochStats();

    /* Sequence number that was never transmitted and whose slot is not live. */
    tx.incomingStandardizedFeedback(now + 1000, 0, now + 900, 999, 0, true);
    PathEpochStats after = tx.getPathEpochStats();
    TASK_CHECK(after.activeBytesInFlight == before.activeBytesInFlight);
    TASK_CHECK(after.drainingAckedBytes == 0 && after.drainingExpiredBytes == 0);
    TASK_CHECK(after.epoch == before.epoch);

    /* The genuine packet can still be acknowledged normally afterwards. */
    tx.incomingStandardizedFeedback(now + 2000, 0, now + 1500, 400, 0, true);
    TASK_CHECK(tx.getPathEpochStats().activeBytesInFlight == 0);
    TASK_CHECK(tx.getCwnd() > 0);
    delete txp;
    return 0;
}

static int feedback_sequence_wrap_65535_to_zero() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});
    TASK_CHECK(tx.beginPathEpoch(now, 1, 100000));

    pushPacket(q, alloc, 65534, now);
    pushPacket(q, alloc, 65535, now);
    tx.newMediaFrame(now, kSsrc, 2 * kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 4) == 2);

    uint32_t sw = now + 65536;
    TASK_CHECK(tx.beginPathEpoch(sw, 2, 100000));
    pushPacket(q, alloc, 0, sw);
    pushPacket(q, alloc, 1, sw);
    tx.newMediaFrame(sw, kSsrc, 2 * kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, sw, 4) == 2);
    TASK_CHECK(tx.getPathEpochStats().activeBytesInFlight == (uint64_t)(2 * kPktSize));

    /* New-path ACKs across the 16-bit zero wrap settle active bytes. */
    tx.incomingStandardizedFeedback(sw + 1000, 0, sw + 500, 0, 0, false);
    tx.incomingStandardizedFeedback(sw + 1000, 0, sw + 500, 1, 0, true);
    TASK_CHECK(tx.getPathEpochStats().activeBytesInFlight == 0);
    TASK_CHECK(tx.getPathEpochStats().drainingBytesInFlight == (uint64_t)(2 * kPktSize));

    /* Late old-path ACKs (also across the wrap) settle the draining ledger. */
    tx.incomingStandardizedFeedback(sw + 2000, 0, sw + 1500, 65534, 0, false);
    tx.incomingStandardizedFeedback(sw + 2000, 0, sw + 1500, 65535, 0, true);
    PathEpochStats st = tx.getPathEpochStats();
    TASK_CHECK(st.drainingBytesInFlight == 0);
    TASK_CHECK(st.drainingAckedBytes == (uint64_t)(2 * kPktSize));
    TASK_CHECK(st.drainingExpiredBytes == 0);
    delete txp;
    return 0;
}

/*
* Merge the report blocks of two single-stream RFC8888 messages into one valid
* message carrying both SSRC blocks.
*/
static int mergeTwoSsrcFeedback(const unsigned char* a, int la,
    const unsigned char* b, int lb, unsigned char* out) {
    int ptr = 0;
    out[ptr++] = 0x8B;
    out[ptr++] = 205;
    ptr += 2; // length patched later
    ptr += 4; // RTCP sender SSRC
    int blockStart = ptr;
    memcpy(out + ptr, a + 8, (size_t)(la - 12));
    ptr += la - 12;
    memcpy(out + ptr, b + 8, (size_t)(lb - 12));
    ptr += lb - 12;
    // report timestamp from the first message
    memcpy(out + ptr, a + la - 4, 4);
    ptr += 4;
    uint16_t length = htons((uint16_t)(ptr / 4 - 1));
    memcpy(out + 2, &length, 2);
    (void)blockStart;
    return ptr;
}

static int feedback_two_ssrc_bundled_in_one_message() {
    RtpQueue q0, q1;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    ScreamRx rx0(999, 1, 8);
    ScreamRx rx1(998, 1, 8);
    const uint32_t ssrc0 = 42;
    const uint32_t ssrc1 = 77;
    tx.registerNewStream(&q0, ssrc0, 1.0f, 64000, 128000, 512000);
    tx.registerNewStream(&q1, ssrc1, 0.8f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});

    auto pushFor = [&](RtpQueue& q, uint32_t ssrc, uint16_t seq, uint32_t t) {
        void* p = alloc.make(kPktSize);
        bool ok = q.push(p, kPktSize, ssrc, seq, true, t / 65536.0f, 90000);
        if (!ok) {
            std::free(p);
            std::abort();
        }
    };

    TASK_CHECK(tx.beginPathEpoch(now, 1, 100000));
    /* One old-path packet per stream. */
    pushFor(q0, ssrc0, 100, now);
    pushFor(q1, ssrc1, 200, now);
    tx.newMediaFrame(now, ssrc0, kPktSize, true);
    tx.newMediaFrame(now, ssrc1, kPktSize, true);
    TASK_CHECK(pump(tx, q0, nullptr, now, 1) == 1);
    TASK_CHECK(pump(tx, q1, nullptr, now, 1) == 1);

    uint32_t sw = now + 65536;
    TASK_CHECK(tx.beginPathEpoch(sw, 2, 100000));
    /* New-path packets, delivered immediately to the per-stream receivers. */
    pushFor(q0, ssrc0, 101, sw);
    pushFor(q1, ssrc1, 201, sw);
    tx.newMediaFrame(sw, ssrc0, kPktSize, true);
    tx.newMediaFrame(sw, ssrc1, kPktSize, true);
    TASK_CHECK(pump(tx, q0, &rx0, sw, 1) == 1);
    TASK_CHECK(pump(tx, q1, &rx1, sw, 1) == 1);

    /* Old packets of both streams arrive late at their receivers. */
    void* old0 = alloc.make(kPktSize);
    void* old1 = alloc.make(kPktSize);
    rx0.receive(sw + 500, old0, ssrc0, kPktSize, 100, 0, true, 90000);
    rx1.receive(sw + 500, old1, ssrc1, kPktSize, 200, 0, true, 90000);

    unsigned char m0[2048], m1[2048], merged[4096];
    int l0 = 0, l1 = 0;
    uint32_t fbTime = sw + 2000;
    TASK_CHECK(rx0.createStandardizedFeedback(fbTime, true, m0, l0) && l0 > 0);
    TASK_CHECK(rx1.createStandardizedFeedback(fbTime, true, m1, l1) && l1 > 0);
    int mergedLen = mergeTwoSsrcFeedback(m0, l0, m1, l1, merged);
    TASK_CHECK(mergedLen > l0 && mergedLen > l1);

    /* One RFC8888 message with two SSRC blocks goes through the byte entry. */
    tx.incomingStandardizedFeedback(fbTime + 100, merged, mergedLen);

    PathEpochStats st = tx.getPathEpochStats();
    /* Both old-path packets settled via real positive ACKs, neither touched active. */
    TASK_CHECK(st.drainingAckedBytes == (uint64_t)(2 * kPktSize));
    TASK_CHECK(st.drainingBytesInFlight == 0);
    TASK_CHECK(st.activeBytesInFlight == 0);
    TASK_CHECK(tx.getCwnd() > 0 && tx.getSRtt() > 0.0f);
    delete txp;
    return 0;
}

/*
* ============================ restart group ============================
*/
static int restart_control_state_resets_but_media_kept() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});
    TASK_CHECK(tx.beginPathEpoch(now, 1, 100000));

    for (uint16_t seq = 100; seq < 104; seq++) pushPacket(q, alloc, seq, now);
    tx.newMediaFrame(now, kSsrc, 4 * kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 8) == 4);

    /* Queued media that has not been transmitted must survive the switch. */
    for (uint16_t seq = 104; seq < 107; seq++) pushPacket(q, alloc, seq, now);
    int queuedBefore = q.sizeOfQueue();
    int queueBytesBefore = q.bytesInQueue();
    TASK_CHECK(queuedBefore == 3);

    uint32_t sw = now + 65536;
    TASK_CHECK(tx.beginPathEpoch(sw, 2, 100000));

    TASK_CHECK(tx.getCwnd() == 24000);
    TASK_CHECK(tx.getSRtt() == 0.05f);
    TASK_CHECK(q.sizeOfQueue() == queuedBefore);
    TASK_CHECK(q.bytesInQueue() == queueBytesBefore);
    TASK_CHECK(q.seqNrOfNextRtp() == 104);

    /* The same queue and SSRC continue on the new path with fresh sequence numbers. */
    tx.newMediaFrame(sw, kSsrc, 3 * kPktSize, true);
    uint32_t ssrc = 0;
    TASK_CHECK(tx.isOkToTransmit(sw, ssrc) == 0.0f && ssrc == kSsrc);
    void* p = nullptr;
    int size = 0;
    unsigned short seq = 0;
    bool mark = false;
    uint32_t ts = 0;
    TASK_CHECK(q.pop(&p, size, ssrc, seq, mark, ts) && seq == 104);
    tx.addTransmitted(sw, ssrc, size, seq, mark, 0.0f, ts);
    TASK_CHECK(tx.getPathEpochStats().activeBytesInFlight == (uint64_t)kPktSize);
    delete txp;
    return 0;
}

static int restart_matches_fresh_sender_control_output() {
    RtpQueue qOld, qNew;
    ScreamV2Tx* switched = makeTx(24000);
    ScreamV2Tx* fresh = makeTx(24000);
    switched->registerNewStream(&qOld, kSsrc, 1.0f, 64000, 128000, 512000);
    fresh->registerNewStream(&qNew, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc allocOld, allocNew;
    uint32_t now = primeSenders({switched, fresh});
    TASK_CHECK(switched->beginPathEpoch(now, 1, 100000));

    for (uint16_t seq = 100; seq < 104; seq++) pushPacket(qOld, allocOld, seq, now);
    switched->newMediaFrame(now, kSsrc, 4 * kPktSize, true);
    TASK_CHECK(pump(*switched, qOld, nullptr, now, 8) == 4);

    uint32_t sw = now + 65536;
    TASK_CHECK(switched->beginPathEpoch(sw, 2, 100000));

    /* Bring the fresh sender to life at the same instant with the same config. */
    for (uint16_t seq = 200; seq < 203; seq++) pushPacket(qNew, allocNew, seq, sw);
    fresh->newMediaFrame(sw, kSsrc, 3 * kPktSize, true);
    for (uint16_t seq = 200; seq < 203; seq++) pushPacket(qOld, allocOld, seq, sw);
    switched->newMediaFrame(sw, kSsrc, 3 * kPktSize, true);

    TASK_CHECK(switched->getCwnd() == fresh->getCwnd());
    TASK_CHECK(switched->getSRtt() == fresh->getSRtt());
    TASK_CHECK(switched->getTargetBitrate(sw, kSsrc) == fresh->getTargetBitrate(sw, kSsrc));

    /* Scheduling decisions for identical-sized head packets agree. */
    uint32_t sA = 0, sB = 0;
    TASK_CHECK(switched->isOkToTransmit(sw, sA) == fresh->isOkToTransmit(sw, sB));
    TASK_CHECK(sA == sB && sA == kSsrc);
    delete switched;
    delete fresh;
    return 0;
}

static int restart_old_loss_does_not_request_repair() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});
    TASK_CHECK(tx.beginPathEpoch(now, 1, 100000));
    for (uint16_t seq = 100; seq < 105; seq++) pushPacket(q, alloc, seq, now);
    tx.newMediaFrame(now, kSsrc, 5 * kPktSize, true);
    TASK_CHECK(pump(tx, q, nullptr, now, 8) == 5);

    uint32_t sw = now + 65536;
    TASK_CHECK(tx.beginPathEpoch(sw, 2, 100000));

    /* Let the drain grace expire so the old records retire without ACKs. */
    uint32_t ssrc = 0;
    TASK_CHECK(tx.isOkToTransmit(sw + 100001, ssrc) == -1.0f);
    PathEpochStats st = tx.getPathEpochStats();
    TASK_CHECK(st.drainingExpiredBytes == (uint64_t)(5 * kPktSize));

    /* No repair request (-1) may be raised against the new path. */
    float rate = tx.getTargetBitrate(sw + 100001, kSsrc);
    TASK_CHECK(rate > 0.0f);
    delete txp;
    return 0;
}

static int restart_invalid_calls_change_nothing() {
    RtpQueue q;
    ScreamV2Tx* txp = makeTx(24000);
    ScreamV2Tx& tx = *txp;
    tx.registerNewStream(&q, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc;
    uint32_t now = primeSenders({txp});

    TASK_CHECK(!tx.beginPathEpoch(now, 0, 1000));       /* zero epoch */
    TASK_CHECK(!tx.beginPathEpoch(now, 1, 0));          /* zero grace */
    TASK_CHECK(!tx.beginPathEpoch(now, 1, 0x80000000)); /* grace too large */
    TASK_CHECK(tx.getPathEpochStats().epoch == 0);

    TASK_CHECK(tx.beginPathEpoch(now, 1, 1000));
    TASK_CHECK(!tx.beginPathEpoch(now + 1, 1, 1000));  /* not strictly larger */
    TASK_CHECK(!tx.beginPathEpoch(now + 1, 0, 1000));  /* zero again */
    TASK_CHECK(tx.getPathEpochStats().epoch == 1);

    /* First enable after a transmission is illegal on a fresh sender. */
    ScreamV2Tx* late = makeTx(24000);
    RtpQueue q2;
    late->registerNewStream(&q2, kSsrc, 1.0f, 64000, 128000, 512000);
    Alloc alloc2;
    {
        uint32_t s = 0;
        late->isOkToTransmit(now - 65536, s);
    }
    pushPacket(q2, alloc2, 500, now);
    late->newMediaFrame(now, kSsrc, kPktSize, true);
    TASK_CHECK(pump(*late, q2, nullptr, now, 1) == 1);
    TASK_CHECK(!late->beginPathEpoch(now + 10, 1, 1000));
    TASK_CHECK(late->getPathEpochStats().epoch == 0);
    delete late;

    /* UINT64_MAX is the last valid epoch and cannot be followed. */
    TASK_CHECK(tx.beginPathEpoch(now + 20, UINT64_MAX, 1000));
    TASK_CHECK(!tx.beginPathEpoch(now + 30, UINT64_MAX, 1000));
    TASK_CHECK(tx.getPathEpochStats().epoch == UINT64_MAX);
    delete txp;
    return 0;
}

extern "C" const struct task_case task_cases[] = {
    {"accounting", "disabled_default", accounting_disabled_default},
    {"accounting", "switch_to_draining", accounting_switch_moves_in_flight_to_draining},
    {"accounting", "drain_expiry", accounting_drain_expiry},
    {"accounting", "ring_slot_overwrite", accounting_ring_slot_overwrite_retires_draining},
    {"accounting", "repeated_switch_deadline", accounting_repeated_switch_keeps_original_deadline},

    {"feedback", "direct_old_tail_closes_batch", feedback_direct_old_tail_still_closes_active_batch},
    {"feedback", "byte_mixed_matches_new_only", feedback_byte_entry_mixed_matches_new_only},
    {"feedback", "unknown_no_boundary_advance", feedback_unknown_record_does_not_advance_boundary},
    {"feedback", "seq_wrap_65535_zero", feedback_sequence_wrap_65535_to_zero},
    {"feedback", "two_ssrc_bundled", feedback_two_ssrc_bundled_in_one_message},

    {"restart", "control_reset_media_kept", restart_control_state_resets_but_media_kept},
    {"restart", "matches_fresh_sender", restart_matches_fresh_sender_control_output},
    {"restart", "no_repair_from_old_loss", restart_old_loss_does_not_request_repair},
    {"restart", "invalid_calls", restart_invalid_calls_change_nothing},
};

extern "C" const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
