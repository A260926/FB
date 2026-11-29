/*
 * Copyright (C) 2012, Tomas Davidovic (http://www.davidovic.cz)
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom
 * the Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
 * DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 * OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
 * USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * (The above is MIT License: http://en.wikipedia.org/wiki/MIT_License)
 */

#ifndef __PHOTON_BUDGET_HXX__
#define __PHOTON_BUDGET_HXX__

// Fixed-capacity photon storage for the VCM renderer.
//
// The header is self contained on purpose: it only depends on the C++17
// standard library.  The renderer-specific vertex type is a template
// parameter of PhotonReservoir, so this file never needs to know about
// BSDFs, scenes or the RNG used by the renderer itself.

#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

////////////////////////////////////////////////////////////////////////////////
// Per-iteration photon budget statistics.
//
// All values describe one RunIteration() call and are reset at its start.
//   capacity            configured photon capacity K (0 means disabled)
//   seen                non-delta light vertices that the unbudgeted renderer
//                       would have stored (M)
//   kept                vertices actually retained, min(K, M)
//   generatedPaths      full light paths generated on the first pass (N)
//   replayedPaths       full light paths regenerated from the RNG snapshot (N)
//   peakLiveVertices    peak number of allocated vertex slots.  This is the
//                       sum of the reservoir allocation and the scratch
//                       allocation used by the path currently being replayed.
//   pathEndEntries      entries of a persistent per-path vertex range table;
//                       always zero when the budget is enabled
//   inclusionProbability  q = min(1, K / M); zero when M == 0
////////////////////////////////////////////////////////////////////////////////
struct PhotonBudgetStats
{
    uint64_t capacity = 0;
    uint64_t seen = 0;
    uint64_t kept = 0;
    uint64_t generatedPaths = 0;
    uint64_t replayedPaths = 0;
    uint64_t peakLiveVertices = 0;
    uint64_t pathEndEntries = 0;
    double   inclusionProbability = 0.0;
};

// Returns total / kept, the inverse inclusion probability used to scale a
// reservoir estimate so that it is an unbiased estimate of the full M-item
// sum.  total == 0 && kept == 0 yields 0.  Any other out-of-range pair
// (kept == 0 while total > 0, or kept > total) throws std::invalid_argument.
//
// The definition is non-inline and lives in photon_budget.cxx.  Production
// vertex merging calls this function; it must never be replaced by K or by
// the number of stored vertices.
double PhotonInclusionScale(uint64_t total, uint64_t kept);

////////////////////////////////////////////////////////////////////////////////
// Light path observation interface.
//
// This is the production observer used by tests and tools to inspect the
// first pass and the replay pass vertex by vertex.  Records are emitted for
// every vertex the unbudgeted renderer would store (all non-delta vertices of
// a path), in path order and vertex order, so both passes can be compared
// state by state.  The Renderer never requires an observer.
////////////////////////////////////////////////////////////////////////////////
enum PhotonBudgetRecordFlags
{
    kPhotonBudgetReplay        = 1u << 0,
    kPhotonBudgetSpecularPath  = 1u << 1,
    kPhotonBudgetDeltaVertex   = 1u << 2
};

struct PhotonBudgetVertexRecord
{
    uint64_t pathId = 0;       // original full light path index
    uint64_t vertexId = 0;     // index among the stored vertices of that path
    uint64_t pathLength = 0;   // number of path segments, including this one
    double   position[3] = {0, 0, 0};
    double   direction[3] = {0, 0, 0};
    double   throughput[3] = {0, 0, 0};
    double   dVCM = 0.0;
    double   dVC = 0.0;
    double   dVM = 0.0;
    uint32_t flags = 0;        // always a PhotonBudgetRecordFlags value

    PhotonBudgetVertexRecord() {}
};

class PhotonBudgetObserver
{
public:
    virtual ~PhotonBudgetObserver() {}

    // Called once per full light path, before its first vertex is traced.
    virtual void OnLightPathBegin(uint64_t /*pathId*/, bool /*replay*/) {}

    // Called for every vertex the unbudgeted renderer would store.
    virtual void OnLightPathVertex(const PhotonBudgetVertexRecord &/*record*/) {}

    // Called once per full light path.  storedVertices is the number of
    // OnLightPathVertex calls made for this path.
    virtual void OnLightPathEnd(uint64_t /*pathId*/, bool /*replay*/,
                                uint64_t /*storedVertices*/) {}

    // Called only from the first pass when ConnectToCamera really splats.
    // (rasterX, rasterY) is the image position and (r, g, b) the color added
    // to the framebuffer.
    virtual void OnCameraSplat(uint64_t /*pathId*/,
                               double /*rasterX*/, double /*rasterY*/,
                               double /*r*/, double /*g*/, double /*b*/) {}

    // Called for every accepted light vertex connection contribution.
    // (r, g, b) is the contribution added to the eye path color, including
    // the eye path throughput.
    virtual void OnVertexConnection(uint64_t /*eyePathId*/,
                                    uint64_t /*eyeVertexId*/,
                                    uint64_t /*lightPathId*/,
                                    uint64_t /*lightVertexId*/,
                                    double /*r*/, double /*g*/, double /*b*/) {}

    // Called for every accepted vertex merging contribution, before the
    // inclusion scale is applied.  (r, g, b) is the per-photon contribution
    // (MIS weight * camera BSDF factor * light throughput).  scale is
    // PhotonInclusionScale(M, kept) for this iteration.
    virtual void OnVertexMerge(uint64_t /*eyePathId*/,
                               uint64_t /*eyeVertexId*/,
                               uint64_t /*lightPathId*/,
                               uint64_t /*lightVertexId*/,
                               double /*r*/, double /*g*/, double /*b*/,
                               double /*scale*/) {}
};

////////////////////////////////////////////////////////////////////////////////
// Uniform reservoir over a stream of items.
//
// The reservoir keeps min(capacity, seen) items.  Every item of the stream is
// equally likely to be part of the kept set: the inclusion probability of a
// stream item is q = min(1, capacity / seen), independently of the item's
// value.  Selection uses a private std::mt19937_64 stream and an unbiased
// rejection-sampled bounded integer; it never touches the renderer's RNG.
////////////////////////////////////////////////////////////////////////////////
template<typename T>
class PhotonReservoir
{
public:
    PhotonReservoir()
        : mCapacity(0), mSeen(0), mRng(0)
    {}

    PhotonReservoir(std::size_t aCapacity, uint64_t aSeed)
        : mCapacity(0), mSeen(0), mRng(aSeed)
    {
        Reset(aCapacity, aSeed);
    }

    // Starts a new stream.  The private RNG is (re)seeded here; call this
    // only when the reservoir is (re)configured, not between iterations.
    void Reset(std::size_t aCapacity, uint64_t aSeed)
    {
        mCapacity = aCapacity;
        mSeen = 0;
        mItems.clear();
        mItems.reserve(mCapacity);
        mRng.seed(aSeed);
    }

    // Starts a new stream while keeping the private RNG cursor.  The
    // allocation is retained, which is what the renderer does per iteration.
    void ResetStream()
    {
        mSeen = 0;
        mItems.clear();
    }

    // Offers the next item of the stream.  Returns true when the item is in
    // the reservoir after the call (either appended or replaced a slot).
    bool Offer(const T &aItem)
    {
        const uint64_t index = mSeen++;

        if(index < uint64_t(mCapacity))
        {
            mItems.push_back(aItem);
            return true;
        }

        if(mCapacity == 0)
            return false;

        // Vitter's Algorithm R: j uniform in [0, index].
        const uint64_t j = UniformBelow(mRng, index + 1);

        if(j < uint64_t(mCapacity))
        {
            mItems[std::size_t(j)] = aItem;
            return true;
        }

        return false;
    }

    std::size_t Capacity() const              { return mCapacity; }
    uint64_t    Seen() const                  { return mSeen; }
    std::size_t Kept() const                  { return mItems.size(); }

    // Real number of allocated vertex slots held by the reservoir.
    std::size_t AllocatedSlots() const        { return mItems.capacity(); }

    double InclusionProbability() const
    {
        if(mSeen == 0 || mCapacity == 0)
            return 0.0;

        const double q = double(mCapacity) / double(mSeen);
        return q > 1.0 ? 1.0 : q;
    }

    const std::vector<T> &Items() const       { return mItems; }
    std::vector<T>       &Items()             { return mItems; }

    // Unbiased uniform integer in [0, bound).  Rejection sampling removes the
    // modulo bias of a plain rng() % bound.
    static uint64_t UniformBelow(std::mt19937_64 &aRng, uint64_t aBound)
    {
        // 2^64 mod aBound
        const uint64_t threshold = (uint64_t(0) - aBound) % aBound;

        for(;;)
        {
            const uint64_t r = aRng();
            if(r >= threshold)
                return r % aBound;
        }
    }

private:
    std::size_t       mCapacity;
    uint64_t          mSeen;
    std::vector<T>    mItems;
    std::mt19937_64   mRng;
};

#endif //__PHOTON_BUDGET_HXX__
