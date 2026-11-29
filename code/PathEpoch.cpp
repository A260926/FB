#include "PathEpoch.h"

PathEpochTracker::PathEpochTracker(int nStreams_, int nSlots_) :
    nStreams(nStreams_),
    nSlots(nSlots_),
    epoch(0),
    drainingBytesInFlight(0),
    drainingAckedBytes(0),
    drainingExpiredBytes(0) {

    slotEpochs = new uint64_t*[nStreams];
    deadlines = new uint32_t*[nStreams];
    draining = new bool*[nStreams];
    batchOpenFlags = new bool[nStreams];
    for (int s = 0; s < nStreams; s++) {
        slotEpochs[s] = new uint64_t[nSlots];
        deadlines[s] = new uint32_t[nSlots];
        draining[s] = new bool[nSlots];
        for (int n = 0; n < nSlots; n++) {
            slotEpochs[s][n] = 0;
            deadlines[s][n] = 0;
            draining[s][n] = false;
        }
        batchOpenFlags[s] = false;
    }
}

PathEpochTracker::~PathEpochTracker() {
    for (int s = 0; s < nStreams; s++) {
        delete[] slotEpochs[s];
        delete[] deadlines[s];
        delete[] draining[s];
    }
    delete[] slotEpochs;
    delete[] deadlines;
    delete[] draining;
    delete[] batchOpenFlags;
}

bool PathEpochTracker::validateRequest(uint64_t currentEpoch,
    bool anyTransmitted,
    uint64_t newEpoch,
    uint32_t grace) {
    if (newEpoch == 0) {
        return false;
    }
    if (grace == 0 || grace > 0x7fffffff) {
        return false;
    }
    if (currentEpoch == 0) {
        /*
        * First enable must happen before the first addTransmitted().
        */
        if (anyTransmitted) {
            return false;
        }
        return true;
    }
    /*
    * Later epochs must be strictly larger; UINT64_MAX is the last valid one.
    */
    return newEpoch > currentEpoch;
}

void PathEpochTracker::enableFirst(uint64_t newEpoch) {
    epoch = newEpoch;
}

void PathEpochTracker::advanceEpoch(uint64_t newEpoch) {
    epoch = newEpoch;
    for (int s = 0; s < nStreams; s++) {
        batchOpenFlags[s] = false;
    }
}

void PathEpochTracker::tagTransmit(int streamId, int ix, uint64_t txEpoch) {
    slotEpochs[streamId][ix] = txEpoch;
    draining[streamId][ix] = false;
    deadlines[streamId][ix] = 0;
}

void PathEpochTracker::markDraining(int streamId, int ix, int size, uint32_t deadline_ntp) {
    if (draining[streamId][ix]) {
        /*
        * Already draining (e.g. a second switch); its deadline is preserved.
        */
        return;
    }
    draining[streamId][ix] = true;
    deadlines[streamId][ix] = deadline_ntp;
    drainingBytesInFlight += (uint64_t)size;
}

void PathEpochTracker::settleDrainingAck(int streamId, int ix, int size) {
    if (!draining[streamId][ix]) {
        return;
    }
    draining[streamId][ix] = false;
    drainingBytesInFlight -= (uint64_t)size;
    drainingAckedBytes += (uint64_t)size;
}

void PathEpochTracker::retireDraining(int streamId, int ix, int size) {
    if (!draining[streamId][ix]) {
        return;
    }
    draining[streamId][ix] = false;
    drainingBytesInFlight -= (uint64_t)size;
    drainingExpiredBytes += (uint64_t)size;
}

void PathEpochTracker::clearSlotTag(int streamId, int ix) {
    slotEpochs[streamId][ix] = 0;
    draining[streamId][ix] = false;
    deadlines[streamId][ix] = 0;
}

uint64_t PathEpochTracker::slotEpoch(int streamId, int ix) const {
    return slotEpochs[streamId][ix];
}

bool PathEpochTracker::isDraining(int streamId, int ix) const {
    return draining[streamId][ix];
}

uint32_t PathEpochTracker::drainDeadline(int streamId, int ix) const {
    return deadlines[streamId][ix];
}

bool PathEpochTracker::isDrainExpired(int streamId, int ix, uint32_t now_ntp) const {
    if (!draining[streamId][ix]) {
        return false;
    }
    int32_t diff = (int32_t)(now_ntp - deadlines[streamId][ix]);
    return diff >= 0;
}

bool PathEpochTracker::batchOpen(int streamId) const {
    return batchOpenFlags[streamId];
}

void PathEpochTracker::setBatchOpen(int streamId, bool open) {
    batchOpenFlags[streamId] = open;
}
