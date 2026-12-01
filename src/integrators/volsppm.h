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

#ifndef PBRT_INTEGRATORS_VOLSPPM_H
#define PBRT_INTEGRATORS_VOLSPPM_H

// integrators/volsppm.h*
#include "pbrt.h"
#include "integrator.h"
#include "camera.h"
#include "film.h"
#include "spectrum.h"
#include "geometry.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace pbrt {

/// Volumetric Stochastic Progressive Photon Mapping.
///
/// VolSPPMIntegrator extends SPPM so that a camera path's first non-specular
/// event may be a volume scattering event rather than a diffuse surface.
/// Every pixel keeps two independent density estimators - one for surface
/// photons and one for volume photons - which never share a search radius,
/// a photon count, or a flux sum.  Surfaces and volumes use world-space
/// lengths throughout.  See task_support/volume_contract.md for the contract
/// and README.md for the bias discussion and the diagnostics.
class VolSPPMIntegrator : public Integrator {
  public:
    // A "visible point" is the camera-path vertex that was created for a
    // pixel.  Volume vertices record their Medium identity so photon gathers
    // can reject collisions from a different medium.
    struct VisiblePointRecord {
        enum class Kind { None = 0, Surface = 1, Volume = 2 };
        Kind kind = Kind::None;
        //! Camera-path throughput at this vertex (already includes the
        //! medium-sampling weight for a volume vertex).
        Spectrum beta;
        //! World position of the visible point.
        Point3f p;
        //! Outgoing direction (towards the camera), world space.
        Vector3f wo;
        //! Medium the vertex lives in (volume identity / surface medium).
        const Medium *medium = nullptr;
        //! Surface normal (zero for volume points).
        Normal3f n;
        //! BSDF for caller-supplied surface gather points.  Snapshots leave
        //! this null (arena memory would dangle); surface gather tests that
        //! need it construct their own BSDF.
        const BSDF *bsdf = nullptr;
        //! Phase function for caller-supplied volume gather points.
        const PhaseFunction *phase = nullptr;
        //! Snapshot-owned copy of the phase function.  When a diagnostic
        //! snapshot is taken this is the only reliable phase pointer
        //! (arena-allocated phase functions die at the end of an iteration).
        std::shared_ptr<const PhaseFunction> ownedPhase;
        //! True if at least one surface or volume scattering event preceded
        //! this vertex (i.e. the visible point is indirect light).
        bool indirect = false;
        bool IsValid() const { return kind != Kind::None; }
    };

    //! One photon gathered at a visible point.  Incident and scattered
    //! weights are kept separately.  `incidentWeight` is the light-carrying
    //! photon power at the collision; `scatteredWeight` is that power
    //! multiplied by the gather kernel (phase function for volume points,
    //! BSDF for surface points), i.e. exactly what was added to Phi.  The
    //! subsequent path continuation uses `incidentWeight` because the phase
    //! function is importance sampled with pdf equal to its own value.
    struct PhotonGatherRecord {
        //! Index of the pixel whose visible point received it (-1 if none).
        int pixelIndex = -1;
        //! Which estimator received it.
        VisiblePointRecord::Kind targetKind = VisiblePointRecord::Kind::None;
        //! Incident photon power at the collision point.
        Spectrum incidentWeight;
        //! Scattered weight (incident * phase/BSDF), added to Phi.
        Spectrum scatteredWeight;
        //! Photon arrival direction, world space (-photonRay.d).
        Vector3f wi;
        //! Collision position.
        Point3f p;
        //! Medium identity of the collision.
        const Medium *medium = nullptr;
        //! Number of surface/volume scattering events before this collision.
        int priorEvents = 0;
        //! True if the collision was accepted by the gather support test.
        bool accepted = false;
    };

    //! A single free-flight segment sample, used to verify event
    //! probabilities and weights independently of a full path.
    struct FreeFlightRecord {
        //! Medium sampled along the segment (nullptr for vacuum).
        const Medium *medium = nullptr;
        //! True if a volume collision was sampled strictly inside the segment.
        bool collided = false;
        //! World distance of the free flight (t * |d|, clamped to tMax).
        Float worldDistance = 0;
        //! Medium Sample() throughput for this segment.  For a collision it
        //! is Tr*sigma_s/pdf; for a pass-through it is Tr/pdf.
        Spectrum weight;
        //! Per-channel sigma_s/sigma_t (zero where sigma_t is zero).  This
        //! is the fraction of extinction that is scattering; it is NOT
        //! multiplied again into `weight`, which already carries sigma_s.
        Spectrum scatteringFraction;
        //! Per-channel probability of passing through without a collision.
        Spectrum transmittance;
        //! Spectral channel selected by the medium sampler (-1 for vacuum).
        int sampledChannel = -1;
        //! True if the medium exposes readable homogeneous coefficients.
        bool homogeneous = false;
        //! True if the segment ended at the nearest surface.
        bool boundedBySurface = false;
    };

    //! Per-pixel estimator state for one iteration.  Both before/after
    //! values and this iteration's M/Phi are reported.  Surface and volume
    //! estimators are independent; a kind change never migrates history.
    struct PixelStats {
        VisiblePointRecord::Kind visibleKind = VisiblePointRecord::Kind::None;

        Float surfaceNBefore = 0, surfaceRadiusBefore = 0;
        Spectrum surfaceTauBefore;
        int surfaceM = 0;
        Spectrum surfacePhi;
        Float surfaceNAfter = 0, surfaceRadiusAfter = 0;
        Spectrum surfaceTauAfter;

        Float volumeNBefore = 0, volumeRadiusBefore = 0;
        Spectrum volumeTauBefore;
        int volumeM = 0;
        Spectrum volumePhi;
        Float volumeNAfter = 0, volumeRadiusAfter = 0;
        Spectrum volumeTauAfter;
    };

    //! One iteration of diagnostics.  Counts are exact even when record
    //! vectors are truncated by recording limits.
    struct IterationStats {
        int iteration = 0;
        //! Photons shot this iteration (all indices, including black paths).
        int64_t emittedPhotons = 0;
        //! Full planned emission through this iteration; the density
        //! estimator denominator.
        int64_t cumulativeEmittedPhotons = 0;
        //! Camera-path volume scattering vertices created.
        int64_t volumeEvents = 0;
        //! Camera-path collectable surface vertices created.
        int64_t surfaceEvents = 0;
        //! Real hash candidate node checks performed (surface and volume).
        int64_t hashCandidates = 0;
        //! Candidates that passed the support and medium-identity tests.
        int64_t hashAccepted = 0;
        //! Photons that produced no gather at all (black/escape/absorption).
        int64_t photonEscapes = 0;
        //! Retained photon records (bounded by diagnostic limits).
        std::vector<PhotonGatherRecord> photons;
        //! Retained free-flight records.
        std::vector<FreeFlightRecord> freeFlights;
        //! Camera visible point per pixel for this iteration.
        std::vector<VisiblePointRecord> visiblePoints;
        //! Estimator state per pixel after this iteration's update.
        std::vector<PixelStats> pixels;
    };

    // ---- Construction parameters --------------------------------------
    VolSPPMIntegrator(std::shared_ptr<const Camera> camera, int nIterations,
                      int photonsPerIteration, int maxDepth,
                      Float initialSearchRadius, Float initialVolumeRadius,
                      Float alpha, int writeFrequency, uint64_t seed = 0)
        : camera(camera),
          initialSearchRadius(initialSearchRadius),
          initialVolumeRadius(initialVolumeRadius),
          nIterations(nIterations),
          maxDepth(maxDepth),
          photonsPerIteration(photonsPerIteration > 0
                                  ? photonsPerIteration
                                  : camera->film->croppedPixelBounds.Area()),
          alpha(alpha),
          writeFrequency(writeFrequency),
          seed(seed) {}

    void Render(const Scene &scene);

    // ---- Public read-only diagnostics ---------------------------------
    // All accessors snapshot data recorded by the most recent Render()
    // call.  Returned records own their data (phase functions are copied);
    // later iterations never mutate earlier snapshots.
    VisiblePointRecord VisiblePoint(int pixelIndex) const;
    std::vector<VisiblePointRecord> VisiblePoints(int iteration) const;
    std::vector<PhotonGatherRecord> PhotonRecords(int iteration) const;
    std::vector<FreeFlightRecord> FreeFlightRecords(int iteration) const;
    std::vector<PixelStats> PixelStates(int iteration) const;
    std::vector<VisiblePointRecord::Kind> VisibleKinds(int iteration) const;
    int64_t CumulativeEmittedPhotons(int iteration) const;
    int64_t TotalPlannedPhotons() const;
    int IterationsRendered() const;
    Bounds2i PixelBounds() const;
    int64_t HashCandidates(int iteration) const;
    int64_t VolumeEvents(int iteration) const;
    int64_t SurfaceEvents(int iteration) const;
    int64_t PhotonEscapes(int iteration) const;
    int64_t EmittedPhotons(int iteration) const;
    int PixelCount() const;
    uint64_t Seed() const { return seed; }

    //! Retain per-photon and free-flight records.  Default off.  Enabling
    //! changes neither random-number consumption nor image values.
    void SetRecordPhotons(bool enabled);
    //! Maximum photon / free-flight records retained per iteration.  Counts
    //! are unaffected.
    void SetMaxRecordedPhotons(int n);

    // ---- Pure, testable helpers ---------------------------------------
    //! Sample one free-flight segment against the nearest surface.  This is
    //! the production helper used by camera and photon paths.  `ray.tMax`
    //! must already hold the nearest-surface distance (or Infinity) so the
    //! two events compete; a non-unit `ray.d` is supported (distances are
    //! converted to world units).  For HomogeneousMedium the read-only
    //! coefficient accessors also produce the scattering fraction and
    //! transmittance; unsupported media are rejected before rendering.
    static FreeFlightRecord SampleFreeFlight(const Ray &ray, Sampler &sampler,
                                             MemoryArena &arena,
                                             MediumInteraction *mi);

    //! Gather at a surface visible point.  Returns the scattered spectrum
    //! (incident * BSDF) and sets `accepted` when the SPPM support test
    //! passes (distance <= radius).  `vp.bsdf` must be valid.
    static Spectrum GatherSurface(const VisiblePointRecord &vp,
                                  const Vector3f &wi,
                                  const Spectrum &incident,
                                  Float distanceSquared, Float radius,
                                  bool *accepted);

    //! Gather at a volume visible point.  Requires a strictly interior
    //! point (distance < radius in world units) and an identical Medium
    //! pointer; returns incident * phase and sets `accepted`.
    static Spectrum GatherVolume(const VisiblePointRecord &vp,
                                 const Point3f &collision,
                                 const Medium *collisionMedium,
                                 const Vector3f &wi, const Spectrum &incident,
                                 Float radius, bool *accepted);

  private:
    std::shared_ptr<const Camera> camera;
    const Float initialSearchRadius;
    const Float initialVolumeRadius;
    const int nIterations;
    const int maxDepth;
    const int photonsPerIteration;
    const Float alpha;
    const int writeFrequency;
    const uint64_t seed;

    // Diagnostic state, owned by the integrator.
    mutable std::mutex diagMutex;
    bool recordPhotons = false;
    int maxRecordedPhotons = 0;
    std::vector<IterationStats> snapshots;
    int iterationsRendered = 0;
    Bounds2i recordedPixelBounds;
    int recordedPixelCount = 0;
};

/// Spatial hash for one kind of visible point (surface or volume).  This
/// mirrors SPPM's grid: a photon collision only inspects the single cell
/// containing it, and bucket entries are compared against that exact cell
/// before any distance test, so the same (visible point, photon) pair can
/// never be gathered twice and a full scan is never performed.  The number
/// of visited nodes is returned by Query() for honest candidate accounting.
class VolSPPMGrid {
  public:
    VolSPPMGrid() {}

    //! Build an empty grid covering `bounds`; `maxRadius` fixes the cell
    //! size, `hashSize` the number of buckets.  No-op if bounds are empty
    //! or maxRadius <= 0.
    void Init(const Bounds3f &bounds, Float maxRadius, int hashSize);

    //! Insert a visible point whose support box [p-radius, p+radius]
    //! overlaps one or more cells.
    void Insert(const Point3f &p, Float radius, int pixelIndex,
                const Medium *medium);

    //! Number of cells covered by the support box (diagnostic).
    int CellsFor(const Point3f &p, Float radius) const;

    //! Visit candidates in the cell containing `p`.  `func` is called with
    //! (pixelIndex, nodeRadius, nodePosition, nodeMedium) for every bucket
    //! entry whose stored cell equals `p`'s cell.  The caller applies the
    //! per-point distance and medium tests.  Returns the number of bucket
    //! nodes inspected (including rejected bucket collisions).
    template <typename Func>
    int Query(const Point3f &p, Func func) const {
        if (heads.empty() || nodes.empty() || !hasBounds) return 0;
        Point3i cell;
        if (!ToGrid(p, &cell)) return 0;
        int checked = 0;
        for (int n = heads[Hash(cell)]; n != -1; n = nodes[n].next) {
            const Node &node = nodes[n];
            ++checked;
            if (!(node.cell == cell)) continue;  // hash bucket collision
            func(node.pixelIndex, node.radius, node.p, node.medium);
        }
        return checked;
    }

    bool Empty() const { return heads.empty() || nodes.empty(); }
    size_t NodeCount() const { return nodes.size(); }
    const Bounds3f &Bounds() const { return bounds; }

    //! SPPM-compatible spatial hash.
    static unsigned int Hash(const Point3i &p, int hashSize) {
        return (unsigned int)((p.x * 73856093) ^ (p.y * 19349663) ^
                              (p.z * 83492791)) %
               hashSize;
    }

  private:
    struct Node {
        Point3f p;
        Float radius = 0;
        int pixelIndex = -1;
        const Medium *medium = nullptr;
        Point3i cell;
        int next = -1;
    };
    bool ToGrid(const Point3f &p, Point3i *pi) const;
    unsigned int Hash(const Point3i &p) const {
        return Hash(p, (int)heads.size());
    }

    Bounds3f bounds;
    bool hasBounds = false;
    int gridRes[3] = {1, 1, 1};
    std::vector<int> heads;
    std::vector<Node> nodes;
};

//! Factory for the "volsppm" integrator.  Returns nullptr and reports an
//! error when parameters are outside the supported range; no image is
//! produced in that case.
Integrator *CreateVolSPPMIntegrator(const ParamSet &params,
                                    std::shared_ptr<const Camera> camera);

}  // namespace pbrt

#endif  // PBRT_INTEGRATORS_VOLSPPM_H
