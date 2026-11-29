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
 * DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE
 * OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * (The above is MIT License: http://en.wikipedia.org/wiki/MIT_License)
 */

#ifndef __VERTEXCM_HXX__
#define __VERTEXCM_HXX__

#include <vector>
#include <cmath>
#include <cstring>
#include <cassert>
#include "renderer.hxx"
#include "bsdf.hxx"
#include "rng.hxx"
#include "hashgrid.hxx"
#include "photon_budget.hxx"

////////////////////////////////////////////////////////////////////////////////
// A NOTE ON PATH MIS WEIGHT EVALUATION
////////////////////////////////////////////////////////////////////////////////
//
// We compute path MIS weights iteratively as we trace the light and eye
// sub-paths. We cache three floating points quantities at each sub-path vertex:
//
//   dVCM  dVC  dVM
//
// These quantities represent partial weights associated with the sub-path. When
// we connect or merge one vertex to another, we use these quantities to quickly
// evaluate the MIS weight for the full path we have constructed. This scheme is
// presented in the technical report
//
//   "Implementing Vertex Connection and Merging"
//   http://www.iliyan.com/publications/ImplementingVCM
//
// The MIS code in the VertexCM class references the corresponding equations in
// the report in the form
//
//   [tech. rep. (##)]
//
// where ## is the equation number. 
//

class VertexCM : public AbstractRenderer
{
    // The sole point of this structure is to make carrying around the ray baggage easier.
    struct SubPathState
    {
        Vec3f mOrigin;             // Path origin
        Vec3f mDirection;          // Where to go next
        Vec3f mThroughput;         // Path throughput
        uint  mPathLength    : 30; // Number of path segments, including this
        uint  mIsFiniteLight :  1; // Just generate by finite light
        uint  mSpecularPath  :  1; // All scattering events so far were specular

        float dVCM; // MIS quantity used for vertex connection and merging
        float dVC;  // MIS quantity used for vertex connection
        float dVM;  // MIS quantity used for vertex merging
    };

    // Path vertex, used for merging and connection
    template<bool tFromLight>
    struct PathVertex
    {
        Vec3f mHitpoint;   // Position of the vertex
        Vec3f mThroughput; // Path throughput (including emission)
        uint  mPathLength; // Number of segments between source and vertex

        // Original full light path and vertex identity.  In a budgeted run
        // these refer to the path/vertex of the first pass, not to the
        // reservoir slot order.
        uint  mPathId;
        uint  mVertexId;

        // Stores all required local information, including incoming direction.
        BSDF<tFromLight> mBsdf;

        float dVCM; // MIS quantity used for vertex connection and merging
        float dVC;  // MIS quantity used for vertex connection
        float dVM;  // MIS quantity used for vertex merging

        // Used by HashGrid
        const Vec3f& GetPosition() const
        {
            return mHitpoint;
        }
    };

    typedef PathVertex<false> CameraVertex;
    typedef PathVertex<true>  LightVertex;

    typedef BSDF<false>       CameraBSDF;
    typedef BSDF<true>        LightBSDF;

    // Range query used for PPM, BPT, and VCM. When HashGrid finds a vertex
    // within range -- Process() is called and vertex
    // merging is performed. BSDF of the camera vertex is used.
    class RangeQuery
    {
    public:

        RangeQuery(
            VertexCM           &aVertexCM,
            const Vec3f        &aCameraPosition,
            const CameraBSDF   &aCameraBsdf,
            const SubPathState &aCameraState,
            uint               aEyePathId,
            uint               aEyeVertexId,
            float              aMergeScale
        ) :
            mVertexCM(aVertexCM),
            mCameraPosition(aCameraPosition),
            mCameraBsdf(aCameraBsdf),
            mCameraState(aCameraState),
            mEyePathId(aEyePathId),
            mEyeVertexId(aEyeVertexId),
            mMergeScale(aMergeScale),
            mContrib(0)
        {}

        const Vec3f& GetPosition() const { return mCameraPosition; }

        const Vec3f& GetContrib() const { return mContrib; }

        void Process(const LightVertex& aLightVertex)
        {
            // Reject if full path length below/above min/max path length
            if((aLightVertex.mPathLength + mCameraState.mPathLength > mVertexCM.mMaxPathLength) ||
               (aLightVertex.mPathLength + mCameraState.mPathLength < mVertexCM.mMinPathLength))
                 return;

            // Retrieve light incoming direction in world coordinates
            const Vec3f lightDirection = aLightVertex.mBsdf.WorldDirFix();

            float cosCamera, cameraBsdfDirPdfW, cameraBsdfRevPdfW;
            const Vec3f cameraBsdfFactor = mCameraBsdf.Evaluate(
                mVertexCM.mScene, lightDirection, cosCamera, &cameraBsdfDirPdfW,
                &cameraBsdfRevPdfW);

            if(cameraBsdfFactor.IsZero())
                return;

            cameraBsdfDirPdfW *= mCameraBsdf.ContinuationProb();

            // Even though this is pdf from camera BSDF, the continuation probability
            // must come from light BSDF, because that would govern it if light path
            // actually continued
            cameraBsdfRevPdfW *= aLightVertex.mBsdf.ContinuationProb();

            // Partial light sub-path MIS weight [tech. rep. (38)]
            const float wLight = aLightVertex.dVCM * mVertexCM.mMisVcWeightFactor +
                aLightVertex.dVM * mVertexCM.Mis(cameraBsdfDirPdfW);

            // Partial eye sub-path MIS weight [tech. rep. (39)]
            const float wCamera = mCameraState.dVCM * mVertexCM.mMisVcWeightFactor +
                mCameraState.dVM * mVertexCM.Mis(cameraBsdfRevPdfW);

            // Full path MIS weight [tech. rep. (37)]. No MIS for PPM
            const float misWeight = mVertexCM.mPpm ?
                1.f :
                1.f / (wLight + 1.f + wCamera);

            // Contribution of this single photon, before the inclusion scale.
            const Vec3f photonContrib = misWeight * cameraBsdfFactor * aLightVertex.mThroughput;

            mVertexCM.NotifyMerge(mEyePathId, mEyeVertexId,
                aLightVertex, photonContrib, mMergeScale);

            mContrib += photonContrib * Vec3f(mMergeScale);
        }

    private:

        VertexCM           &mVertexCM;
        const Vec3f        &mCameraPosition;
        const CameraBSDF   &mCameraBsdf;
        const SubPathState &mCameraState;
        uint                mEyePathId;
        uint                mEyeVertexId;
        float               mMergeScale;
        Vec3f               mContrib;
    };

public:

    enum AlgorithmType
    {
        // light vertices contribute to camera,
        // No MIS weights (dVCM, dVM, dVC all ignored)
        kLightTrace = 0,

        // Camera and light vertices merged on first non-specular surface from camera.
        // Cannot handle mixed specular + non-specular materials.
        // No MIS weights (dVCM, dVM, dVC all ignored)
        kPpm,

        // Camera and light vertices merged on along full path.
        // dVCM and dVM used for MIS
        kBpm,

        // Standard bidirectional path tracing
        // dVCM and dVC used for MIS
        kBpt,

        // Vertex connection and mering
        // dVCM, dVM, and dVC used for MIS
        kVcm
    };

public:

    VertexCM(
        const Scene&  aScene,
        AlgorithmType aAlgorithm,
        const float   aRadiusFactor,
        const float   aRadiusAlpha,
        int           aSeed = 1234
    ) :
        AbstractRenderer(aScene),
        mUseVM(false),
        mUseVC(false),
        mLightTraceOnly(false),
        mPpm(false),
        mRng(aSeed),
        mAlgorithm(aAlgorithm),
        mPhotonBudgetEnabled(false),
        mPhotonCapacity(0),
        mPhotonReservoirSeed(0),
        mPhotonScale(1.f),
        mGeneratedPaths(0),
        mReplayedPaths(0),
        mPeakLiveVertices(0),
        mSeenVertices(0),
        mBudgetObserver(NULL)
    {
        switch(aAlgorithm)
        {
        case kLightTrace:
            mLightTraceOnly = true;
            break;
        case kPpm:
            mPpm   = true;
            mUseVM = true;
            break;
        case kBpm:
            mUseVM = true;
            break;
        case kBpt:
            mUseVC = true;
            break;
        case kVcm:
            mUseVC = true;
            mUseVM = true;
            break;
        default:
            printf("Unknown algorithm requested\n");
            break;
        }

        if(mPpm)
        {
            // We will check the scene to make sure it does not contain mixed
            // specular and non-specular materials
            for(int i = 0; i < mScene.GetMaterialCount(); ++i)
            {
                const Material &mat = mScene.GetMaterial(i);

                const bool hasNonSpecular =
                    (mat.mDiffuseReflectance.Max() > 0) ||
                    (mat.mPhongReflectance.Max() > 0);

                const bool hasSpecular =
                    (mat.mMirrorReflectance.Max() > 0) ||
                    (mat.mIOR > 0);

                if(hasNonSpecular && hasSpecular)
                {
                    printf(
                        "*WARNING* Our PPM implementation cannot handle materials mixing\n"
                        "Specular and NonSpecular BSDFs. The extension would be\n"
                        "fairly straightforward. In SampleScattering for camera sub-paths\n"
                        "limit the considered events to Specular only.\n"
                        "Merging will use non-specular components, scattering will be specular.\n"
                        "If there is no specular component, the ray will terminate.\n\n");

                    printf("We are now switching from *PPM* to *BPM*, which can handle the scene\n\n");

                    mPpm = false;
                    break;
                }
            }
        }

        mBaseRadius  = aRadiusFactor * mScene.mSceneSphere.mSceneRadius;
        mRadiusAlpha = aRadiusAlpha;
    }

    //////////////////////////////////////////////////////////////////////////
    // Fixed photon capacity
    //////////////////////////////////////////////////////////////////////////

    // Enables a fixed photon capacity K with a private reservoir seed.  Can
    // only be called before the first RunIteration(); afterwards the
    // configuration is frozen.  capacity == 0 disables the budget entirely.
    // Only kVcm supports a nonzero capacity in this version.
    void SetPhotonBudget(std::size_t aCapacity, uint64_t aReservoirSeed)
    {
        if(mIterations > 0)
            throw std::logic_error(
                "SetPhotonBudget must be called before the first RunIteration");

        if(aCapacity != 0 && mAlgorithm != kVcm)
            throw std::invalid_argument(
                "Photon budget is only supported for the VCM algorithm");

        mPhotonBudgetEnabled = (aCapacity != 0);
        mPhotonCapacity      = aCapacity;
        mPhotonReservoirSeed = aReservoirSeed;

        if(mPhotonBudgetEnabled)
            mPhotonReservoir.Reset(aCapacity, aReservoirSeed);
        else
            mPhotonReservoir.Reset(0, 0);
    }

    // Statistics of the most recent RunIteration().  The values are reset at
    // the start of every iteration and are taken from the actual allocations
    // and container capacities, not from the configuration.
    PhotonBudgetStats GetPhotonBudgetStats() const
    {
        PhotonBudgetStats stats;
        stats.capacity             = uint64_t(mPhotonCapacity);
        stats.seen                 = mSeenVertices;
        stats.kept                 = uint64_t(mPhotonReservoir.Kept());
        stats.generatedPaths       = mGeneratedPaths;
        stats.replayedPaths        = mReplayedPaths;
        stats.peakLiveVertices     = mPeakLiveVertices;
        stats.pathEndEntries       = mPhotonBudgetEnabled ? 0u : uint64_t(mPathEnds.size());
        stats.inclusionProbability = mPhotonBudgetEnabled
            ? mPhotonReservoir.InclusionProbability() : 0.0;
        return stats;
    }

    // Installs (or clears) the production path observer.  The renderer never
    // owns the observer.
    void SetPhotonBudgetObserver(PhotonBudgetObserver *aObserver)
    {
        mBudgetObserver = aObserver;
    }

    PhotonBudgetObserver* GetPhotonBudgetObserver() const
    {
        return mBudgetObserver;
    }

    virtual void RunIteration(int aIteration)
    {
        // While we have the same number of pixels (camera paths)
        // and light paths, we do keep them separate for clarity reasons
        const int resX = int(mScene.mCamera.mResolution.x);
        const int resY = int(mScene.mCamera.mResolution.y);
        const int pathCount = resX * resY;
        mScreenPixelCount = float(resX * resY);
        mLightSubPathCount   = float(resX * resY);

        // Setup our radius, 1st iteration has aIteration == 0, thus offset
        float radius = mBaseRadius;
        radius /= std::pow(float(aIteration + 1), 0.5f * (1 - mRadiusAlpha));
        // Purely for numeric stability
        radius = std::max(radius, 1e-7f);
        const float radiusSqr = Sqr(radius);

        // Factor used to normalise vertex merging contribution.
        // We divide the summed up energy by disk radius and number of light paths
        mVmNormalization = 1.f / (radiusSqr * PI_F * mLightSubPathCount);

        // MIS weight constant [tech. rep. (20)], with n_VC = 1 and n_VM = mLightPathCount
        const float etaVCM = (PI_F * radiusSqr) * mLightSubPathCount;
        mMisVmWeightFactor = mUseVM ? Mis(etaVCM)       : 0.f;
        mMisVcWeightFactor = mUseVC ? Mis(1.f / etaVCM) : 0.f;

        // Reset the per-iteration budget statistics.  Values reported by
        // GetPhotonBudgetStats() describe this iteration only.
        mGeneratedPaths   = 0;
        mReplayedPaths    = 0;
        mPeakLiveVertices = 0;
        mSeenVertices     = 0;
        mReplayVertices.clear();
        mReplayVertices.shrink_to_fit();
        if(mPhotonBudgetEnabled)
        {
            // New stream; the private reservoir RNG cursor is retained.
            mPhotonReservoir.ResetStream();
            NoteLiveVertices(0, 0);
        }
        else
        {
            // Clear path ends, nothing ends anywhere
            mPathEnds.resize(pathCount);
            memset(&mPathEnds[0], 0, mPathEnds.size() * sizeof(int));

            // Remove all light vertices and reserve space for some
            mLightVertices.reserve(pathCount);
            mLightVertices.clear();
            NoteLiveVertices(0, mLightVertices.capacity());
        }

        //////////////////////////////////////////////////////////////////////////
        // Generate light paths
        //
        // In budgeted mode the light paths are first generated exactly as in
        // the reference renderer, but the non-delta vertices are offered to a
        // uniform reservoir instead of being stored.  ConnectToCamera only
        // splats on this first pass.  A snapshot of the RNG taken before the
        // first path lets the connection pass replay every path in order.
        //////////////////////////////////////////////////////////////////////////
        // Snapshot of the round-start RNG and the private cursor used to
        // replay the first-pass light paths for the connection pass.  The
        // cursor is a plain local object; it never aliases mRng.
        Rng replayLightCursor;
        if(mPhotonBudgetEnabled)
            replayLightCursor = mRng;

        for(int pathIdx = 0; pathIdx < pathCount; pathIdx++)
        {
            SubPathState lightState;
            GenerateLightSample(lightState);

            if(mBudgetObserver)
                mBudgetObserver->OnLightPathBegin(uint64_t(pathIdx), false);

            uint storedVertices = 0;
            uint pathVertexId   = 0;

            //////////////////////////////////////////////////////////////////////////
            // Trace light path
            for(;; ++lightState.mPathLength)
            {
                // Offset ray origin instead of setting tmin due to numeric
                // issues in ray-sphere intersection. The isect.dist has to be
                // extended by this EPS_RAY after hit point is determined
                Ray ray(lightState.mOrigin + lightState.mDirection * EPS_RAY,
                    lightState.mDirection, 0);
                Isect isect(1e36f);

                if(!mScene.Intersect(ray, isect))
                    break;

                const Vec3f hitPoint = ray.org + ray.dir * isect.dist;
                isect.dist += EPS_RAY;

                LightBSDF bsdf(ray, isect, mScene);
                if(!bsdf.IsValid())
                    break;

                // Update the MIS quantities before storing them at the vertex.
                // These updates follow the initialization in GenerateLightSample() or
                // SampleScattering(), and together implement equations [tech. rep. (31)-(33)]
                // or [tech. rep. (34)-(36)], respectively.
                {
                    // Infinite lights use MIS handled via solid angle integration,
                    // so do not divide by the distance for such lights [tech. rep. Section 5.1]
                    if(lightState.mPathLength > 1 || lightState.mIsFiniteLight == 1)
                        lightState.dVCM *= Mis(Sqr(isect.dist));

                    lightState.dVCM /= Mis(std::abs(bsdf.CosThetaFix()));
                    lightState.dVC  /= Mis(std::abs(bsdf.CosThetaFix()));
                    lightState.dVM  /= Mis(std::abs(bsdf.CosThetaFix()));
                }

                // Store vertex, unless BSDF is purely specular, which prevents
                // vertex connections and merging
                if(!bsdf.IsDelta() && (mUseVC || mUseVM))
                {
                    LightVertex lightVertex;
                    lightVertex.mHitpoint   = hitPoint;
                    lightVertex.mThroughput = lightState.mThroughput;
                    lightVertex.mPathLength = lightState.mPathLength;
                    lightVertex.mPathId     = uint(pathIdx);
                    lightVertex.mVertexId   = pathVertexId++;
                    lightVertex.mBsdf       = bsdf;

                    lightVertex.dVCM = lightState.dVCM;
                    lightVertex.dVC  = lightState.dVC;
                    lightVertex.dVM  = lightState.dVM;

                    if(mPhotonBudgetEnabled)
                        mPhotonReservoir.Offer(lightVertex);
                    else
                        mLightVertices.push_back(lightVertex);

                    ++mSeenVertices;

                    if(mBudgetObserver)
                        mBudgetObserver->OnLightPathVertex(MakeRecord(
                            lightVertex, lightState, false));

                    ++storedVertices;
                }

                // Connect to camera, unless BSDF is purely specular
                if(!bsdf.IsDelta() && (mUseVC || mLightTraceOnly))
                {
                    if(lightState.mPathLength + 1 >= mMinPathLength)
                        ConnectToCamera(lightState, hitPoint, bsdf,
                            uint(pathIdx), true);
                }

                // Terminate if the path would become too long after scattering
                if(lightState.mPathLength + 2 > mMaxPathLength)
                    break;

                // Continue random walk
                if(!SampleScattering(bsdf, hitPoint, lightState))
                    break;
            }

            if(mBudgetObserver)
                mBudgetObserver->OnLightPathEnd(uint64_t(pathIdx), false,
                    uint64_t(storedVertices));

            if(!mPhotonBudgetEnabled)
                mPathEnds[pathIdx] = (int)mLightVertices.size();

            mGeneratedPaths++;
        }

        // Inverse inclusion probability for the reservoir estimate.  With an
        // empty stream (M == 0) there is nothing to merge and the scale is 0;
        // the grid is still built on the empty vector below.
        mPhotonScale = mPhotonBudgetEnabled
            ? float(PhotonInclusionScale(
                uint64_t(mPhotonReservoir.Seen()),
                uint64_t(mPhotonReservoir.Kept())))
            : 1.f;

        //////////////////////////////////////////////////////////////////////////
        // Build hash grid
        //////////////////////////////////////////////////////////////////////////

        // Only build grid when merging (VCM, BPM, and PPM).  In budgeted mode
        // the grid indexes the kept reservoir vertices only; the merge
        // contribution is scaled by PhotonInclusionScale(M, kept), so the
        // original N*pi*r^2 normalisation is not replaced by K.
        std::vector<LightVertex> &mergeVertices =
            mPhotonBudgetEnabled ? mPhotonReservoir.Items() : mLightVertices;

        if(mUseVM)
        {
            // The number of cells is somewhat arbitrary, but seems to work ok
            mHashGrid.Reserve(pathCount);
            mHashGrid.Build(mergeVertices, radius);
        }

        //////////////////////////////////////////////////////////////////////////
        // Generate camera paths
        //////////////////////////////////////////////////////////////////////////

        // Unless rendering with traditional light tracing
        for(int pathIdx = 0; (pathIdx < pathCount) && (!mLightTraceOnly); ++pathIdx)
        {
            // Budgeted VCM: regenerate the complete light path paired with
            // this eye path, from the round-start snapshot and in path order.
            // The replay cursor is independent of mRng, so the eye path keeps
            // consuming the same random stream as the reference renderer.
            if(mPhotonBudgetEnabled && mUseVC)
                ReplayLightPath(replayLightCursor, uint(pathIdx));

            SubPathState cameraState;
            const Vec2f screenSample = GenerateCameraSample(pathIdx, cameraState);
            Vec3f color(0);
            uint eyeVertexId = 0;

            //////////////////////////////////////////////////////////////////////
            // Trace camera path
            for(;; ++cameraState.mPathLength)
            {
                // Offset ray origin instead of setting tmin due to numeric
                // issues in ray-sphere intersection. The isect.dist has to be
                // extended by this EPS_RAY after hit point is determined
                Ray ray(cameraState.mOrigin + cameraState.mDirection * EPS_RAY,
                    cameraState.mDirection, 0);

                Isect isect(1e36f);

                // Get radiance from environment
                if(!mScene.Intersect(ray, isect))
                {
                    if(mScene.GetBackground() != NULL)
                    {
                        if(cameraState.mPathLength >= mMinPathLength)
                        {
                            color += cameraState.mThroughput *
                                GetLightRadiance(mScene.GetBackground(), cameraState,
                                Vec3f(0), ray.dir);
                        }
                    }

                    break;
                }

                const Vec3f hitPoint = ray.org + ray.dir * isect.dist;
                isect.dist += EPS_RAY;

                CameraBSDF bsdf(ray, isect, mScene);
                if(!bsdf.IsValid())
                    break;

                // Update the MIS quantities, following the initialization in
                // GenerateLightSample() or SampleScattering(). Implement equations
                // [tech. rep. (31)-(33)] or [tech. rep. (34)-(36)], respectively.
                {
                    cameraState.dVCM *= Mis(Sqr(isect.dist));
                    cameraState.dVCM /= Mis(std::abs(bsdf.CosThetaFix()));
                    cameraState.dVC  /= Mis(std::abs(bsdf.CosThetaFix()));
                    cameraState.dVM  /= Mis(std::abs(bsdf.CosThetaFix()));
                }

                // Light source has been hit; terminate afterwards, since
                // our light sources do not have reflective properties
                if(isect.lightID >= 0)
                {
                    const AbstractLight *light = mScene.GetLightPtr(isect.lightID);
                
                    if(cameraState.mPathLength >= mMinPathLength)
                    {
                        color += cameraState.mThroughput *
                            GetLightRadiance(light, cameraState, hitPoint, ray.dir);
                    }
                    
                    break;
                }

                // Terminate if eye sub-path is too long for connections or merging
                if(cameraState.mPathLength >= mMaxPathLength)
                    break;

                ////////////////////////////////////////////////////////////////
                // Vertex connection: Connect to a light source
                if(!bsdf.IsDelta() && mUseVC)
                {
                    if(cameraState.mPathLength + 1>= mMinPathLength)
                    {
                        color += cameraState.mThroughput *
                            DirectIllumination(cameraState, hitPoint, bsdf);
                    }
                }

                ////////////////////////////////////////////////////////////////
                // Vertex connection: Connect to light vertices
                if(!bsdf.IsDelta() && mUseVC)
                {
                    if(mPhotonBudgetEnabled)
                    {
                        // VC must use the complete light path paired with this
                        // eye path, unaffected by the reservoir.  The path was
                        // regenerated above; the first pass already splatted.
                        ReplayConnectVertices(uint(pathIdx), uint(eyeVertexId),
                            bsdf, hitPoint, cameraState, color);
                    }
                    else
                    {
                        // For VC, each light sub-path is assigned to a particular eye
                        // sub-path, as in traditional BPT. It is also possible to
                        // connect to vertices from any light path, but MIS should
                        // be revisited.
                        const Vec2i range(
                            (pathIdx == 0) ? 0 : mPathEnds[pathIdx-1],
                            mPathEnds[pathIdx]);

                        for(int i = range.x; i < range.y; i++)
                        {
                            const LightVertex &lightVertex = mLightVertices[i];

                            if(lightVertex.mPathLength + 1 +
                               cameraState.mPathLength < mMinPathLength)
                                continue;

                            // Light vertices are stored in increasing path length
                            // order; once we go above the max path length, we can
                            // skip the rest
                            if(lightVertex.mPathLength + 1 +
                               cameraState.mPathLength > mMaxPathLength)
                                break;

                            const Vec3f contrib = cameraState.mThroughput *
                                lightVertex.mThroughput *
                                ConnectVertices(lightVertex, bsdf, hitPoint, cameraState);

                            if(mBudgetObserver)
                                NotifyConnection(uint(pathIdx), uint(eyeVertexId),
                                    lightVertex, contrib);

                            color += contrib;
                        }
                    }
                }

                ////////////////////////////////////////////////////////////////
                // Vertex merging: Merge with light vertices
                if(!bsdf.IsDelta() && mUseVM)
                {
                    const float mergeScale = mPhotonBudgetEnabled ? mPhotonScale : 1.f;

                    RangeQuery query(*this, hitPoint, bsdf, cameraState,
                        uint(pathIdx), eyeVertexId, mergeScale);

                    if(mPhotonBudgetEnabled)
                    {
                        // Each photon must be visited exactly once, even when
                        // the neighbouring cells collide in the hash table.
                        mHashGrid.ProcessUnique(mergeVertices, query);
                    }
                    else
                    {
                        mHashGrid.Process(mergeVertices, query);
                    }

                    color += cameraState.mThroughput * mVmNormalization * query.GetContrib();

                    // PPM merges only at the first non-specular surface from camera
                    if(mPpm) break;
                }

                if(!SampleScattering(bsdf, hitPoint, cameraState))
                    break;

                ++eyeVertexId;
            }

            mFramebuffer.AddColor(screenSample, color);
        }

        mIterations++;
    }

private:

    //////////////////////////////////////////////////////////////////////////
    // Photon budget helpers
    //////////////////////////////////////////////////////////////////////////

    // Updates the peak number of live vertex slots.  Both values are real
    // allocation capacities of the containers holding LightVertex objects.
    void NoteLiveVertices(std::size_t aReservoirSlots, std::size_t aScratchSlots)
    {
        const uint64_t live = uint64_t(aReservoirSlots) + uint64_t(aScratchSlots);
        if(live > mPeakLiveVertices)
            mPeakLiveVertices = live;
    }

    // Fills the observer record for one stored light vertex.  The record is
    // fully zero-initialised first: a defaulted constructor would leave
    // flags uninitialised in C++17, and its garbage can collide with
    // kPhotonBudgetReplay.
    PhotonBudgetVertexRecord MakeRecord(
        const LightVertex  &aVertex,
        const SubPathState &aState,
        bool                aReplay) const
    {
        PhotonBudgetVertexRecord record;
        std::memset(&record, 0, sizeof(record));

        record.pathId     = aVertex.mPathId;
        record.vertexId   = aVertex.mVertexId;
        record.pathLength = aVertex.mPathLength;

        record.position[0]   = aVertex.mHitpoint.x;
        record.position[1]   = aVertex.mHitpoint.y;
        record.position[2]   = aVertex.mHitpoint.z;
        record.throughput[0] = aVertex.mThroughput.x;
        record.throughput[1] = aVertex.mThroughput.y;
        record.throughput[2] = aVertex.mThroughput.z;

        // Incoming direction, i.e. the direction towards the previous vertex.
        const Vec3f dir = aVertex.mBsdf.WorldDirFix();
        record.direction[0] = dir.x;
        record.direction[1] = dir.y;
        record.direction[2] = dir.z;

        record.dVCM = aVertex.dVCM;
        record.dVC  = aVertex.dVC;
        record.dVM  = aVertex.dVM;

        record.flags = aReplay ? kPhotonBudgetReplay : 0u;
        if(aState.mSpecularPath)
            record.flags |= kPhotonBudgetSpecularPath;

        return record;
    }

    // Regenerates the complete light path with index aPathId from the
    // round-start snapshot.
    //
    // aCursor is the private, independent replay cursor; it advances in path
    // order exactly like the first pass, so no per-path RNG state has to be
    // stored and the renderer's main RNG is untouched.  Only the vertices of
    // this single path are staged, in mReplayVertices, and no camera splat or
    // reservoir offer is performed.
    void ReplayLightPath(Rng &aCursor, uint aPathId)
    {
        mReplayVertices.clear();
        NoteLiveVertices(mPhotonReservoir.AllocatedSlots(),
            mReplayVertices.capacity());

        SubPathState lightState;
        GenerateLightSampleWith(aCursor, lightState);

        if(mBudgetObserver)
            mBudgetObserver->OnLightPathBegin(uint64_t(aPathId), true);

        uint storedVertices = 0;
        uint pathVertexId   = 0;

        for(;; ++lightState.mPathLength)
        {
            Ray ray(lightState.mOrigin + lightState.mDirection * EPS_RAY,
                lightState.mDirection, 0);
            Isect isect(1e36f);

            if(!mScene.Intersect(ray, isect))
                break;

            const Vec3f hitPoint = ray.org + ray.dir * isect.dist;
            isect.dist += EPS_RAY;

            LightBSDF bsdf(ray, isect, mScene);
            if(!bsdf.IsValid())
                break;

            {
                if(lightState.mPathLength > 1 || lightState.mIsFiniteLight == 1)
                    lightState.dVCM *= Mis(Sqr(isect.dist));

                lightState.dVCM /= Mis(std::abs(bsdf.CosThetaFix()));
                lightState.dVC  /= Mis(std::abs(bsdf.CosThetaFix()));
                lightState.dVM  /= Mis(std::abs(bsdf.CosThetaFix()));
            }

            if(!bsdf.IsDelta() && (mUseVC || mUseVM))
            {
                LightVertex lightVertex;
                lightVertex.mHitpoint   = hitPoint;
                lightVertex.mThroughput = lightState.mThroughput;
                lightVertex.mPathLength = lightState.mPathLength;
                lightVertex.mPathId     = aPathId;
                lightVertex.mVertexId   = pathVertexId++;
                lightVertex.mBsdf       = bsdf;

                lightVertex.dVCM = lightState.dVCM;
                lightVertex.dVC  = lightState.dVC;
                lightVertex.dVM  = lightState.dVM;

                mReplayVertices.push_back(lightVertex);
                NoteLiveVertices(mPhotonReservoir.AllocatedSlots(),
                    mReplayVertices.capacity());

                if(mBudgetObserver)
                    mBudgetObserver->OnLightPathVertex(
                        MakeRecord(lightVertex, lightState, true));

                ++storedVertices;
            }

            // The replay must not splat to the camera; the first pass already
            // did.  ConnectToCamera is intentionally not called here.

            if(lightState.mPathLength + 2 > mMaxPathLength)
                break;

            if(!SampleScatteringWith(aCursor, bsdf, hitPoint, lightState))
                break;
        }

        if(mBudgetObserver)
            mBudgetObserver->OnLightPathEnd(uint64_t(aPathId), true,
                uint64_t(storedVertices));

        mReplayedPaths++;
    }

    // Connects an eye vertex to the freshly replayed light vertices, exactly
    // like the reference VC loop does with the stored first-pass vertices.
    void ReplayConnectVertices(
        uint                aEyePathId,
        uint                aEyeVertexId,
        const CameraBSDF   &aCameraBsdf,
        const Vec3f        &aCameraHitpoint,
        const SubPathState &aCameraState,
        Vec3f              &aoColor)
    {
        for(std::size_t i = 0; i < mReplayVertices.size(); ++i)
        {
            const LightVertex &lightVertex = mReplayVertices[i];

            if(lightVertex.mPathLength + 1 + aCameraState.mPathLength < mMinPathLength)
                continue;

            if(lightVertex.mPathLength + 1 + aCameraState.mPathLength > mMaxPathLength)
                break;

            const Vec3f contrib = aCameraState.mThroughput * lightVertex.mThroughput *
                ConnectVertices(lightVertex, aCameraBsdf, aCameraHitpoint, aCameraState);

            if(mBudgetObserver)
                NotifyConnection(aEyePathId, aEyeVertexId, lightVertex, contrib);

            aoColor += contrib;
        }
    }

    void NotifyConnection(
        uint                aEyePathId,
        uint                aEyeVertexId,
        const LightVertex  &aLightVertex,
        const Vec3f        &aContribution) const
    {
        if(!mBudgetObserver)
            return;

        mBudgetObserver->OnVertexConnection(aEyePathId, aEyeVertexId,
            aLightVertex.mPathId, aLightVertex.mVertexId,
            aContribution.x, aContribution.y, aContribution.z);
    }

    void NotifyMerge(
        uint                aEyePathId,
        uint                aEyeVertexId,
        const LightVertex  &aLightVertex,
        const Vec3f        &aPhotonContribution,
        float               aScale) const
    {
        if(!mBudgetObserver)
            return;

        mBudgetObserver->OnVertexMerge(aEyePathId, aEyeVertexId,
            aLightVertex.mPathId, aLightVertex.mVertexId,
            aPhotonContribution.x, aPhotonContribution.y, aPhotonContribution.z,
            double(aScale));
    }

    // Mis power, we use balance heuristic
    float Mis(float aPdf) const
    {
        //return std::pow(aPdf, /*power*/);
        return aPdf;
    }

    //////////////////////////////////////////////////////////////////////////
    // Camera tracing methods
    //////////////////////////////////////////////////////////////////////////

    // Generates new camera sample given a pixel index
    Vec2f GenerateCameraSample(
        const int    aPixelIndex,
        SubPathState &oCameraState)
    {
        const Camera &camera = mScene.mCamera;
        const int resX = int(camera.mResolution.x);

        // Determine pixel (x, y)
        const int x = aPixelIndex % resX;
        const int y = aPixelIndex / resX;

        // Jitter pixel position
        const Vec2f sample = Vec2f(float(x), float(y)) + mRng.GetVec2f();

        // Generate ray
        const Ray primaryRay = camera.GenerateRay(sample);

        // Compute pdf conversion factor from area on image plane to solid angle on ray
        const float cosAtCamera = Dot(camera.mForward, primaryRay.dir);
        const float imagePointToCameraDist = camera.mImagePlaneDist / cosAtCamera;
        const float imageToSolidAngleFactor = Sqr(imagePointToCameraDist) / cosAtCamera;

        // We put the virtual image plane at such a distance from the camera origin
        // that the pixel area is one and thus the image plane sampling pdf is 1.
        // The solid angle ray pdf is then equal to the conversion factor from
        // image plane area density to ray solid angle density
        const float cameraPdfW = imageToSolidAngleFactor;

        oCameraState.mOrigin       = primaryRay.org;
        oCameraState.mDirection    = primaryRay.dir;
        oCameraState.mThroughput   = Vec3f(1);

        oCameraState.mPathLength   = 1;
        oCameraState.mSpecularPath = 1;

        // Eye sub-path MIS quantities. Implements [tech. rep. (31)-(33)] partially.
        // The evaluation is completed after tracing the camera ray in the eye sub-path loop.
        oCameraState.dVCM = Mis(mLightSubPathCount / cameraPdfW);
        oCameraState.dVC  = 0;
        oCameraState.dVM  = 0;

        return sample;
    }

    // Returns the radiance of a light source when hit by a random ray,
    // multiplied by MIS weight. Can be used for both Background and Area lights.
    //
    // For Background lights:
    //    Has to be called BEFORE updating the MIS quantities.
    //    Value of aHitpoint is irrelevant (passing Vec3f(0))
    //
    // For Area lights:
    //    Has to be called AFTER updating the MIS quantities.
    Vec3f GetLightRadiance(
        const AbstractLight *aLight,
        const SubPathState  &aCameraState,
        const Vec3f         &aHitpoint,
        const Vec3f         &aRayDirection) const
    {
        // We sample lights uniformly
        const int   lightCount    = mScene.GetLightCount();
        const float lightPickProb = 1.f / lightCount;

        float directPdfA, emissionPdfW;
        const Vec3f radiance = aLight->GetRadiance(mScene.mSceneSphere,
            aRayDirection, aHitpoint, &directPdfA, &emissionPdfW);

        if(radiance.IsZero())
            return Vec3f(0);

        // If we see light source directly from camera, no weighting is required
        if(aCameraState.mPathLength == 1)
            return radiance;

        // When using only vertex merging, we want purely specular paths
        // to give radiance (cannot get it otherwise). Rest is handled
        // by merging and we should return 0.
        if(mUseVM && !mUseVC)
            return aCameraState.mSpecularPath ? radiance : Vec3f(0);

        directPdfA   *= lightPickProb;
        emissionPdfW *= lightPickProb;

        // Partial eye sub-path MIS weight [tech. rep. (43)].
        // If the last hit was specular, then dVCM == 0.
        const float wCamera = Mis(directPdfA) * aCameraState.dVCM +
            Mis(emissionPdfW) * aCameraState.dVC;

        // Partial light sub-path weight is 0 [tech. rep. (42)].

        // Full path MIS weight [tech. rep. (37)].
        const float misWeight = 1.f / (1.f + wCamera);
        
        return misWeight * radiance;
    }

    // Connects camera vertex to randomly chosen light point.
    // Returns emitted radiance multiplied by path MIS weight.
    // Has to be called AFTER updating the MIS quantities.
    Vec3f DirectIllumination(
        const SubPathState &aCameraState,
        const Vec3f        &aHitpoint,
        const CameraBSDF   &aBsdf)
    {
        // We sample lights uniformly
        const int   lightCount    = mScene.GetLightCount();
        const float lightPickProb = 1.f / lightCount;

        const int   lightID       = int(mRng.GetFloat() * lightCount);
        const Vec2f rndPosSamples = mRng.GetVec2f();

        const AbstractLight *light = mScene.GetLightPtr(lightID);

        Vec3f directionToLight;
        float distance;
        float directPdfW, emissionPdfW, cosAtLight;
        const Vec3f radiance = light->Illuminate(mScene.mSceneSphere, aHitpoint,
            rndPosSamples, directionToLight, distance, directPdfW,
            &emissionPdfW, &cosAtLight);

        // If radiance == 0, other values are undefined, so have to early exit
        if(radiance.IsZero())
            return Vec3f(0);

        float bsdfDirPdfW, bsdfRevPdfW, cosToLight;
        const Vec3f bsdfFactor = aBsdf.Evaluate(mScene,
            directionToLight, cosToLight, &bsdfDirPdfW, &bsdfRevPdfW);

        if(bsdfFactor.IsZero())
            return Vec3f(0);

        const float continuationProbability = aBsdf.ContinuationProb();
        
        // If the light is delta light, we can never hit it
        // by BSDF sampling, so the probability of this path is 0
        bsdfDirPdfW *= light->IsDelta() ? 0.f : continuationProbability;

        bsdfRevPdfW *= continuationProbability;

        // Partial light sub-path MIS weight [tech. rep. (44)].
        // Note that wLight is a ratio of area pdfs. But since both are on the
        // light source, their distance^2 and cosine terms cancel out.
        // Therefore we can write wLight as a ratio of solid angle pdfs,
        // both expressed w.r.t. the same shading point.
        const float wLight = Mis(bsdfDirPdfW / (lightPickProb * directPdfW));

        // Partial eye sub-path MIS weight [tech. rep. (45)].
        //
        // In front of the sum in the parenthesis we have Mis(ratio), where
        //    ratio = emissionPdfA / directPdfA,
        // with emissionPdfA being the product of the pdfs for choosing the
        // point on the light source and sampling the outgoing direction.
        // What we are given by the light source instead are emissionPdfW
        // and directPdfW. Converting to area pdfs and plugging into ratio:
        //    emissionPdfA = emissionPdfW * cosToLight / dist^2
        //    directPdfA   = directPdfW * cosAtLight / dist^2
        //    ratio = (emissionPdfW * cosToLight / dist^2) / (directPdfW * cosAtLight / dist^2)
        //    ratio = (emissionPdfW * cosToLight) / (directPdfW * cosAtLight)
        //
        // Also note that both emissionPdfW and directPdfW should be
        // multiplied by lightPickProb, so it cancels out.
        const float wCamera = Mis(emissionPdfW * cosToLight / (directPdfW * cosAtLight)) * (
            mMisVmWeightFactor + aCameraState.dVCM + aCameraState.dVC * Mis(bsdfRevPdfW));

        // Full path MIS weight [tech. rep. (37)]
        const float misWeight = 1.f / (wLight + 1.f + wCamera);

        const Vec3f contrib =
            (misWeight * cosToLight / (lightPickProb * directPdfW)) * (radiance * bsdfFactor);

        if(contrib.IsZero() || mScene.Occluded(aHitpoint, directionToLight, distance))
            return Vec3f(0);

        return contrib;
    }

    // Connects an eye and a light vertex. Result multiplied by MIS weight, but
    // not multiplied by vertex throughputs. Has to be called AFTER updating MIS
    // constants. 'direction' is FROM eye TO light vertex.
    Vec3f ConnectVertices(
        const LightVertex  &aLightVertex,
        const CameraBSDF   &aCameraBsdf,
        const Vec3f        &aCameraHitpoint,
        const SubPathState &aCameraState) const
    {
        // Get the connection
        Vec3f direction   = aLightVertex.mHitpoint - aCameraHitpoint;
        const float dist2 = direction.LenSqr();
        float  distance   = std::sqrt(dist2);
        direction        /= distance;

        // Evaluate BSDF at camera vertex
        float cosCamera, cameraBsdfDirPdfW, cameraBsdfRevPdfW;
        const Vec3f cameraBsdfFactor = aCameraBsdf.Evaluate(
            mScene, direction, cosCamera, &cameraBsdfDirPdfW,
            &cameraBsdfRevPdfW);

        if(cameraBsdfFactor.IsZero())
            return Vec3f(0);

        // Camera continuation probability (for Russian roulette)
        const float cameraCont = aCameraBsdf.ContinuationProb();
        cameraBsdfDirPdfW *= cameraCont;
        cameraBsdfRevPdfW *= cameraCont;

        // Evaluate BSDF at light vertex
        float cosLight, lightBsdfDirPdfW, lightBsdfRevPdfW;
        const Vec3f lightBsdfFactor = aLightVertex.mBsdf.Evaluate(
            mScene, -direction, cosLight, &lightBsdfDirPdfW,
            &lightBsdfRevPdfW);

        if(lightBsdfFactor.IsZero())
            return Vec3f(0);

        // Light continuation probability (for Russian roulette)
        const float lightCont = aLightVertex.mBsdf.ContinuationProb();
        lightBsdfDirPdfW *= lightCont;
        lightBsdfRevPdfW *= lightCont;

        // Compute geometry term
        const float geometryTerm = cosLight * cosCamera / dist2;
        if(geometryTerm < 0)
            return Vec3f(0);

        // Convert pdfs to area pdf
        const float cameraBsdfDirPdfA = PdfWtoA(cameraBsdfDirPdfW, distance, cosLight);
        const float lightBsdfDirPdfA  = PdfWtoA(lightBsdfDirPdfW,  distance, cosCamera);

        // Partial light sub-path MIS weight [tech. rep. (40)]
        const float wLight = Mis(cameraBsdfDirPdfA) * (
            mMisVmWeightFactor + aLightVertex.dVCM + aLightVertex.dVC * Mis(lightBsdfRevPdfW));

        // Partial eye sub-path MIS weight [tech. rep. (41)]
        const float wCamera = Mis(lightBsdfDirPdfA) * (
            mMisVmWeightFactor + aCameraState.dVCM + aCameraState.dVC * Mis(cameraBsdfRevPdfW));

        // Full path MIS weight [tech. rep. (37)]
        const float misWeight = 1.f / (wLight + 1.f + wCamera);

        const Vec3f contrib = (misWeight * geometryTerm) * cameraBsdfFactor * lightBsdfFactor;

        if(contrib.IsZero() || mScene.Occluded(aCameraHitpoint, direction, distance))
            return Vec3f(0);

        return contrib;
    }

    //////////////////////////////////////////////////////////////////////////
    // Light tracing methods
    //////////////////////////////////////////////////////////////////////////

    // Samples light emission
    void GenerateLightSample(SubPathState &oLightState)
    {
        GenerateLightSampleWith(mRng, oLightState);
    }

    // Samples light emission using an explicit random cursor.  The main RNG
    // overload above is the production first-pass entry point.
    void GenerateLightSampleWith(Rng &aRng, SubPathState &oLightState)
    {
        // We sample lights uniformly
        const int   lightCount    = mScene.GetLightCount();
        const float lightPickProb = 1.f / lightCount;

        const int   lightID       = int(aRng.GetFloat() * lightCount);
        const Vec2f rndDirSamples = aRng.GetVec2f();
        const Vec2f rndPosSamples = aRng.GetVec2f();

        const AbstractLight *light = mScene.GetLightPtr(lightID);

        float emissionPdfW, directPdfA, cosLight;
        oLightState.mThroughput = light->Emit(mScene.mSceneSphere, rndDirSamples, rndPosSamples,
            oLightState.mOrigin, oLightState.mDirection,
            emissionPdfW, &directPdfA, &cosLight);

        emissionPdfW *= lightPickProb;
        directPdfA   *= lightPickProb;

        oLightState.mThroughput    /= emissionPdfW;
        oLightState.mPathLength    = 1;
        oLightState.mIsFiniteLight = light->IsFinite() ? 1 : 0;
        // The light sub-path has had no scattering event yet.  This mirrors
        // the camera sub-path initialisation; it also keeps the state fully
        // initialised for observers.
        oLightState.mSpecularPath  = 1;

        // Light sub-path MIS quantities. Implements [tech. rep. (31)-(33)] partially.
        // The evaluation is completed after tracing the emission ray in the light sub-path loop.
        // Delta lights are handled as well [tech. rep. (48)-(50)].
        {
            oLightState.dVCM = Mis(directPdfA / emissionPdfW);

            if(!light->IsDelta())
            {
                const float usedCosLight = light->IsFinite() ? cosLight : 1.f;
                oLightState.dVC = Mis(usedCosLight / emissionPdfW);
            }
            else
            {
                oLightState.dVC = 0.f;
            }

            oLightState.dVM = oLightState.dVC * mMisVcWeightFactor;
        }
    }

    // Computes contribution of light sample to camera by splatting is onto the
    // framebuffer. Multiplies by throughput (obviously, as nothing is returned).
    // Splatting happens only on the first light pass (aAllowSplat) and only
    // when no observer vetoes it.
    void ConnectToCamera(
        const SubPathState &aLightState,
        const Vec3f        &aHitpoint,
        const LightBSDF    &aBsdf,
        uint                aPathId,
        bool                aAllowSplat)
    {
        const Camera &camera    = mScene.mCamera;
        Vec3f directionToCamera = camera.mPosition - aHitpoint;

        // Check point is in front of camera
        if(Dot(camera.mForward, -directionToCamera) <= 0.f)
            return;

        // Check it projects to the screen (and where)
        const Vec2f imagePos = camera.WorldToRaster(aHitpoint);
        if(!camera.CheckRaster(imagePos))
            return;

        // Compute distance and normalize direction to camera
        const float distEye2 = directionToCamera.LenSqr();
        const float distance = std::sqrt(distEye2);
        directionToCamera   /= distance;

        // Get the BSDF
        float cosToCamera, bsdfDirPdfW, bsdfRevPdfW;
        const Vec3f bsdfFactor = aBsdf.Evaluate(mScene,
            directionToCamera, cosToCamera, &bsdfDirPdfW, &bsdfRevPdfW);

        if(bsdfFactor.IsZero())
            return;

        bsdfRevPdfW *= aBsdf.ContinuationProb();

        // Compute pdf conversion factor from image plane area to surface area
        const float cosAtCamera = Dot(camera.mForward, -directionToCamera);
        const float imagePointToCameraDist = camera.mImagePlaneDist / cosAtCamera;
        const float imageToSolidAngleFactor = Sqr(imagePointToCameraDist) / cosAtCamera;
        const float imageToSurfaceFactor = imageToSolidAngleFactor * std::abs(cosToCamera) / Sqr(distance);

        // We put the virtual image plane at such a distance from the camera origin
        // that the pixel area is one and thus the image plane sampling pdf is 1.
        // The area pdf of aHitpoint as sampled from the camera is then equal to
        // the conversion factor from image plane area density to surface area density
        const float cameraPdfA = imageToSurfaceFactor;

        // Partial light sub-path weight [tech. rep. (46)]. Note the division by
        // mLightPathCount, which is the number of samples this technique uses.
        // This division also appears a few lines below in the framebuffer accumulation.
        const float wLight = Mis(cameraPdfA / mLightSubPathCount) * (
            mMisVmWeightFactor + aLightState.dVCM + aLightState.dVC * Mis(bsdfRevPdfW));

        // Partial eye sub-path weight is 0 [tech. rep. (47)]

        // Full path MIS weight [tech. rep. (37)]. No MIS for traditional light tracing.
        const float misWeight = mLightTraceOnly ? 1.f : (1.f / (wLight + 1.f));

        const float surfaceToImageFactor = 1.f / imageToSurfaceFactor;

        // We divide the contribution by surfaceToImageFactor to convert the (already
        // divided) pdf from surface area to image plane area, w.r.t. which the
        // pixel integral is actually defined. We also divide by the number of samples
        // this technique makes, which is equal to the number of light sub-paths
        const Vec3f contrib = misWeight * aLightState.mThroughput * bsdfFactor /
            (mLightSubPathCount * surfaceToImageFactor);

        if(!contrib.IsZero())
        {
            if(!aAllowSplat)
                return;

            if(mScene.Occluded(aHitpoint, directionToCamera, distance))
                return;

            mFramebuffer.AddColor(imagePos, contrib);

            if(mBudgetObserver)
                mBudgetObserver->OnCameraSplat(uint64_t(aPathId),
                    double(imagePos.x), double(imagePos.y),
                    double(contrib.x), double(contrib.y), double(contrib.z));
        }
    }

    // Samples a scattering direction camera/light sample according to BSDF.
    // Returns false for termination
    template<bool tLightSample>
    bool SampleScattering(
        const BSDF<tLightSample> &aBsdf,
        const Vec3f              &aHitPoint,
        SubPathState             &aoState)
    {
        return SampleScatteringWith(mRng, aBsdf, aHitPoint, aoState);
    }

    // Scattering with an explicit random cursor.  Used by the replay pass so
    // that it consumes the same samples without touching the main RNG.
    template<bool tLightSample>
    bool SampleScatteringWith(
        Rng                      &aRng,
        const BSDF<tLightSample> &aBsdf,
        const Vec3f              &aHitPoint,
        SubPathState             &aoState)
    {
        // x,y for direction, z for component. No rescaling happens
        Vec3f rndTriplet  = aRng.GetVec3f();
        float bsdfDirPdfW, cosThetaOut;
        uint  sampledEvent;

        Vec3f bsdfFactor = aBsdf.Sample(mScene, rndTriplet, aoState.mDirection,
            bsdfDirPdfW, cosThetaOut, &sampledEvent);

        if(bsdfFactor.IsZero())
            return false;

        // If we sampled specular event, then the reverse probability
        // cannot be evaluated, but we know it is exactly the same as
        // forward probability, so just set it. If non-specular event happened,
        // we evaluate the pdf
        float bsdfRevPdfW = bsdfDirPdfW;
        if((sampledEvent & LightBSDF::kSpecular) == 0)
            bsdfRevPdfW = aBsdf.Pdf(mScene, aoState.mDirection, true);

        // Russian roulette
        const float contProb = aBsdf.ContinuationProb();
        if(aRng.GetFloat() > contProb)
            return false;

        bsdfDirPdfW *= contProb;
        bsdfRevPdfW *= contProb;

        // Sub-path MIS quantities for the next vertex. Only partial - the
        // evaluation is completed when the actual hit point is known,
        // i.e. after tracing the ray, in the sub-path loop.

        if(sampledEvent & LightBSDF::kSpecular)
        {
            // Specular scattering case [tech. rep. (53)-(55)] (partially, as noted above)
            aoState.dVCM = 0.f;
            //aoState.dVC *= Mis(cosThetaOut / bsdfDirPdfW) * Mis(bsdfRevPdfW);
            //aoState.dVM *= Mis(cosThetaOut / bsdfDirPdfW) * Mis(bsdfRevPdfW);
            assert(bsdfDirPdfW == bsdfRevPdfW);
            aoState.dVC *= Mis(cosThetaOut);
            aoState.dVM *= Mis(cosThetaOut);

            aoState.mSpecularPath &= 1;
        }
        else
        {
            // Implements [tech. rep. (34)-(36)] (partially, as noted above)
            aoState.dVC = Mis(cosThetaOut / bsdfDirPdfW) * (
                aoState.dVC * Mis(bsdfRevPdfW) +
                aoState.dVCM + mMisVmWeightFactor);

            aoState.dVM = Mis(cosThetaOut / bsdfDirPdfW) * (
                aoState.dVM * Mis(bsdfRevPdfW) +
                aoState.dVCM * mMisVcWeightFactor + 1.f);

            aoState.dVCM = Mis(1.f / bsdfDirPdfW);

            aoState.mSpecularPath &= 0;
        }

        aoState.mOrigin  = aHitPoint;
        aoState.mThroughput *= bsdfFactor * (cosThetaOut / bsdfDirPdfW);
        
        return true;
    }

private:

    bool  mUseVM;             // Vertex merging (of some form) is used
    bool  mUseVC;             // Vertex connection (BPT) is used
    bool  mLightTraceOnly;    // Do only light tracing
    bool  mPpm;               // Do PPM, same terminates camera after first merge

    float mRadiusAlpha;       // Radius reduction rate parameter
    float mBaseRadius;        // Initial merging radius
    float mMisVmWeightFactor; // Weight of vertex merging (used in VC)
    float mMisVcWeightFactor; // Weight of vertex connection (used in VM)
    float mScreenPixelCount;  // Number of pixels
    float mLightSubPathCount; // Number of light sub-paths
    float mVmNormalization;   // 1 / (Pi * radius^2 * light_path_count)

    std::vector<LightVertex> mLightVertices; //!< Stored light vertices

    // For light path belonging to pixel index [x] it stores
    // where it's light vertices end (begin is at [x-1])
    std::vector<int> mPathEnds;
    HashGrid         mHashGrid;

    Rng              mRng;

    //////////////////////////////////////////////////////////////////////////
    // Fixed photon capacity state
    //////////////////////////////////////////////////////////////////////////
    AlgorithmType    mAlgorithm;
    bool             mPhotonBudgetEnabled;
    std::size_t      mPhotonCapacity;
    uint64_t         mPhotonReservoirSeed;
    PhotonReservoir<LightVertex> mPhotonReservoir;
    std::vector<LightVertex>     mReplayVertices; // one path scratch
    float            mPhotonScale;                // PhotonInclusionScale(M, kept)

    uint64_t         mGeneratedPaths;
    uint64_t         mReplayedPaths;
    uint64_t         mPeakLiveVertices;
    uint64_t         mSeenVertices;

    PhotonBudgetObserver *mBudgetObserver;
};

#endif //__VERTEXCM_HXX__
