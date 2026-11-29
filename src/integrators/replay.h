/*
    pbrt source code Copyright(c) 1998-2012 Matt Pharr and Greg Humphreys.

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

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef PBRT_INTEGRATORS_REPLAY_H
#define PBRT_INTEGRATORS_REPLAY_H

// integrators/replay.h*
//
// Deterministic mirror-path replay and its exact adjoint, for fitting mirror
// placement (and source-mesh vertex positions) to fixed world-space rays.
//
// Forward: fixed world rays are traced through the ordinary Scene::Intersect
// (same BVH, TriangleMesh refinement, TransformedPrimitive), with no new
// intersector.  At a mirror the ideal specular reflection continues with a
// constant Kr; at a matte surface direct illumination from the scene's
// PointLights is summed with a Lambertian lobe (sigma == 0); a matte hit, a
// miss, or exceeding the reflection budget ends the path.  No importance
// sampling, tone mapping or clamping is done.
//
// Reverse: given per-ray RGB adjoints g, the interface returns the gradient
// of sum(g . RGB) with respect to (i) the source vertex positions handed to
// each TriangleMesh constructor and (ii) each instance's local-to-parent
// 3x4 affine (row-major, i.e. the upper three rows of the transform).  The
// source shapes' own ObjectToWorld is fixed and is not differentiated.
// Gradients are evaluated by replaying the recorded path's stored geometry;
// no finite differences, no retracing, and no automatic-differentiation
// library are used.
//
// Supported scene subset (anything else is rejected with a descriptive error
// and the call returns false):
//   * TriangleMesh shapes (static, finite, invertible ObjectToWorld affine);
//   * any number of nested, finite, invertible affine TransformedPrimitive
//     instances, including negative determinant (mirrored) instances;
//   * MirrorMaterial with a constant, untextured Kr and no bump map;
//   * MatteMaterial with a constant, untextured Kd, sigma == 0 and no bump;
//   * PointLight sources; black background.
// Textured inputs, motion (animated) transforms, and every other shape or
// material type are refused explicitly.
//
// Ownership and lifetime: a ReplayRecord owns everything it needs (source
// positions, triangle indices, instance chains, normals, outgoing rays and
// the per-hit shading state).  It remains valid, and independently
// back-propagatable, after the source meshes, materials, instances, scene and
// parameter arrays have been destroyed or re-placed.  Each Reverse() call
// starts from zero and leaves the record untouched, so one record can be
// back-propagated with different g repeatedly and interleaved with others.

#include "pbrt.h"
#include "geometry.h"
#include "spectrum.h"
#include "transform.h"
#include <map>
#include <set>
#include <string>
#include <vector>

class Scene;
class Shape;
class Primitive;
class Material;

namespace replay {

// A stable identifier chosen by the caller.  The record addresses source
// vertex parameters and instance placement parameters by these IDs so that
// gradient aggregation survives mesh refinement, BVH reordering and instance
// nesting.
typedef int ParamId;

// Gradient container: paramId -> per-element gradient.
//   meshVertex[id] holds 3*vertexCount values in source P order (x,y,z per
//   vertex).  A vertex shared by several triangles accumulates all path
//   contributions.  instanceMatrix[id] holds 12 values in row-major order of
//   the local-to-parent 3x4 affine, matching InstanceParam::matrix.
struct Gradients {
    std::map<ParamId, std::vector<double> > meshVertex;
    std::map<ParamId, std::vector<double> > instanceMatrix;

    void Clear();
    void AddMeshVertex(ParamId id, int vertex, const double xyz[3]);
    void AddInstanceMatrix(ParamId id, const double m[12]);
    // Merge `other` additively into this.
    void Add(const Gradients &other);
    // Per-vertex accessor (zeros if absent).
    void GetMeshVertex(ParamId id, int vertex, double xyz[3]) const;
};

// A source TriangleMesh registered with the fit, for reference.  `sourcePositions`
// is the same P array that was handed to the TriangleMesh constructor (before
// the shape's own ObjectToWorld is applied); the record owns an internal copy.
struct MeshParam {
    ParamId id;
    int triangleCount;
    int vertexCount;
    MeshParam() : id(0), triangleCount(0), vertexCount(0) {}
};

// One recorded ray path: the forward color (linear RGB) plus everything the
// adjoint needs.  The representation is exposed only through the accessors
// below; its layout is an implementation detail.
struct ReplayRecordImpl;

class ReplayRecord {
public:
    ReplayRecord();
    ~ReplayRecord();

    // Number of recorded rays and their forward linear RGB.
    int NumRays() const;
    void GetColor(int ray, float rgb[3]) const;

    // Back-propagate per-ray RGB adjoints g.  `g` points at 3*NumRays floats
    // in the same ray order.  Returns the summed gradient of
    // sum_{rays} g[ray] . RGB[ray].  Does not modify the record.
    Gradients Reverse(const float *g) const;

    // For diagnostics: true if `ray` ended at a matte surface (rather than a
    // miss or exceeded budget), and if so its terminal world position.
    bool GetTerminalPoint(int ray, Point *p) const;

    // Expose the mesh registration for reference.
    const std::vector<MeshParam> &Meshes() const;

    // Records are value types: copying deep-copies the owned path data, so a
    // copy is fully independent of the original and of the scene.
    ReplayRecord(const ReplayRecord &other);
    ReplayRecord &operator=(const ReplayRecord &other);

private:
    ReplayRecordImpl *impl;
    friend class ReplayBuilder;
};

class ReplayBuilder {
public:
    ReplayBuilder(const Scene *scene, int maxMirrorBounces);
    ~ReplayBuilder();

    // Register a source TriangleMesh parameter block.  Must be called before
    // SetRays()/Build().  Returns false (and sets GetError()) if the mesh is
    // not a supported source.  `mesh` must stay alive until Build() returns;
    // the resulting record copies everything it needs.  Gradients for shared
    // vertices accumulate automatically.
    bool AddMesh(const Shape *mesh, ParamId id);

    // Register an instance (TransformedPrimitive) parameter.  matrix is the
    // instance's local-to-parent affine (row-major 3x4), obtained from the
    // primitive's WorldToPrimitive or supplied by the caller.
    bool AddInstance(const Primitive *instance, ParamId id);

    // Set the fixed world rays.  `origins` and `directions` each hold 3*count
    // finite floats.  Directions are normalized internally for tracing;
    // they must be non-zero.  Returns false on a non-finite or zero ray.
    bool SetRays(const Point *origins, const Vector *directions, int count);

    // Trace and build the record.  Returns false (with GetError()) if the
    // scene contains any unsupported material, shape, or motion transform, or
    // if a recorded path needed more state than the fixed limits allow.
    bool Build(ReplayRecord *record);

    const std::string &GetError() const { return error; }

private:
    ReplayBuilder(const ReplayBuilder &);
    ReplayBuilder &operator=(const ReplayBuilder &);
    void SetError(const std::string &msg);
    struct Impl;
    Impl *impl;
    std::string error;
};

} // namespace replay

#endif // PBRT_INTEGRATORS_REPLAY_H
