#ifndef PATH_EPOCH_H
#define PATH_EPOCH_H

#include <cstdint>

/*
* Global path epoch statistics, see task_support/api-contract.txt
* epoch == 0 means that path epoch switching is not enabled.
*/
struct PathEpochStats {
    uint64_t epoch;                         // 0 = disabled
    uint64_t activeBytesInFlight;           // bytes of the current epoch still occupying send quota
    uint64_t drainingBytesInFlight;         // unsettled bytes from previous epochs
    uint64_t drainingAckedBytes;            // old bytes settled by real positive ACKs since enabled
    uint64_t drainingExpiredBytes;          // old bytes settled by drain timeout / ring slot overwrite
};

#ifdef __cplusplus

/*
* Ledger for explicit network path generation switching.
*
* The tracker only stores bookkeeping that is bounded by the existing per-stream
* kMaxTxPackets (4096) ring slots and the number of streams. No heap table that
* grows with the number of path switches is kept.
*
* The identity of a transmitted record is the epoch that was active when the
* packet was actually transmitted, together with SSRC and RTP sequence number.
* ScreamV2Tx owns the transmission ring and drives the state transitions; this
* class keeps the parallel epoch tags, drain deadlines and cumulative counters.
*/
class PathEpochTracker {
public:
    PathEpochTracker(int nStreams, int nSlots);
    ~PathEpochTracker();

    bool isEnabled() const {
        return epoch != 0;
    }

    uint64_t getEpoch() const {
        return epoch;
    }

    /*
    * Validation of a beginPathEpoch() request.
    * The first enable requires a non-zero epoch, a grace in 1..0x7fffffff and
    * must happen before the first packet is transmitted.
    * Later epochs must be strictly larger than the current one.
    * A failed validation never changes any state.
    */
    bool validateBegin(bool anyTransmitted, uint64_t newEpoch, uint32_t grace) const {
        return validateRequest(epoch, anyTransmitted, newEpoch, grace);
    }

    static bool validateRequest(uint64_t currentEpoch,
        bool anyTransmitted,
        uint64_t newEpoch,
        uint32_t grace);

    /*
    * First enable, only legal before any addTransmitted().
    */
    void enableFirst(uint64_t newEpoch);

    /*
    * Install a new epoch. Draining records keep their old deadline.
    */
    void advanceEpoch(uint64_t newEpoch);

    /*
    * Tag a transmission ring slot with the epoch active at transmit time.
    */
    void tagTransmit(int streamId, int ix, uint64_t txEpoch);

    /*
    * Move a quota-occupying old record to the draining ledger.
    * The deadline is switch time + the grace period given for this switch,
    * already reduced modulo 32-bit NTP wrap by the caller.
    */
    void markDraining(int streamId, int ix, int size, uint32_t deadline_ntp);

    /*
    * Settle a draining record through a real positive ACK.
    * Each byte is counted at most once.
    */
    void settleDrainingAck(int streamId, int ix, int size);

    /*
    * Retire a draining record through timeout or ring slot overwrite.
    * Each byte is counted at most once.
    */
    void retireDraining(int streamId, int ix, int size);

    /*
    * A non-draining old record (already past the receive edge when the switch
    * happened, or otherwise settled) leaves the ring without ledger changes.
    */
    void clearSlotTag(int streamId, int ix);

    uint64_t slotEpoch(int streamId, int ix) const;
    bool isDraining(int streamId, int ix) const;
    uint32_t drainDeadline(int streamId, int ix) const;

    /*
    * Modulo-32 NTP deadline comparison. Event time advances monotonically and
    * adjacent events are less than 2^31 apart, so a signed difference works
    * across Q16 wrap.
    */
    bool isDrainExpired(int streamId, int ix, uint32_t now_ntp) const;

    /*
    * Per-stream open/close state of a current-epoch feedback batch, used when a
    * sequence of direct entry calls ends on an old-epoch record.
    */
    bool batchOpen(int streamId) const;
    void setBatchOpen(int streamId, bool open);

    uint64_t drainingBytes() const {
        return drainingBytesInFlight;
    }
    uint64_t ackedBytes() const {
        return drainingAckedBytes;
    }
    uint64_t expiredBytes() const {
        return drainingExpiredBytes;
    }

private:
    int nStreams;
    int nSlots;
    uint64_t epoch;
    uint64_t drainingBytesInFlight;
    uint64_t drainingAckedBytes;
    uint64_t drainingExpiredBytes;

    uint64_t** slotEpochs;
    uint32_t** deadlines;
    bool** draining;
    bool* batchOpenFlags;
};

#endif /* __cplusplus */
#endif /* PATH_EPOCH_H */
