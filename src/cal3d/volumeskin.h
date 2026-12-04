//****************************************************************************//
// volumeskin.h                                                               //
// Optional tetrahedral-cage volume-corrected skinning path for Cal3D.        //
//                                                                            //
// The legacy CalPhysique::calculateVerticesAndNormals path (LBS with morph   //
// accumulation) is left untouched.  This header adds an opt-in cage solver:  //
// a rest tetrahedral cage is LBS-ed with the current Skeleton palette, then a //
// joint double-precision optimization pulls the cage toward its LBS targets //
// while penalizing signed tetrahedron volume drift.  Surface vertices are    //
// deformed from the production (morphed, skinned) positions through their   //
// single-cell barycentric embedding, and normals are rebuilt from the output //
// triangles.                                                                 //
//****************************************************************************//

#ifndef CAL3D_VOLUMESKIN_H
#define CAL3D_VOLUMESKIN_H

#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "cal3d/coresubmesh.h"
#include "cal3d/vector.h"

class CalSkeleton;
class CalSubmesh;

// Static description of one volume cage and its surface embedding.
//
//  rest[k]            rest position of cage point k (float storage; the
//                     solver works in double)
//  weights[k]         complete bone influence list of cage point k; the last
//                     Influence of every list must carry lastInfluenceForThisVertex
//  cells[t]           four cage point indices (a,b,c,d); the directed rest
//                     volume is det(b-a, c-a, d-a)/6 and must be strictly
//                     positive for the stored ordering
//  surface_cells[v]   cage cell that contains core surface vertex v
//  barycentric[v]     non-negative barycentric coordinates of surface vertex v
//                     inside surface_cells[v], summing to 1 and reconstructing
//                     the core vertex rest position
//  pinned             cage point indices fixed exactly to their per-frame LBS y
struct CalVolumeCage {
    std::vector<CalVector> rest;
    std::vector<CalCoreSubmesh::InfluenceVector> weights;
    std::vector<std::array<size_t, 4>> cells;
    std::vector<size_t> surface_cells;
    std::vector<std::array<double, 4>> barycentric;
    std::vector<size_t> pinned;
};

// Solver parameters.  stiffness is the non-negative volume penalty coefficient
// lambda (the volume term is 0.5*lambda*L^2*sum((V/Vrest-1)^2)).  tolerance is
// the relative free-gradient stop threshold; the absolute stop is
// tolerance * max(L, sqrt(sum||y_i||^2)).
struct CalVolumeOptions {
    double stiffness = 10.0;
    double tolerance = 1e-7;
    size_t max_iterations = 200;
};

// Result of one successful calculateVolumeVerticesAndNormals call.
struct CalVolumeReport {
    double initial_energy = 0.0;       // E at the initial LBS cage y (double)
    double final_energy = 0.0;         // E recomputed from the published float cage
    double max_relative_volume_error = 0.0; // max_t |V(xf)/Vrest_t - 1| (float cage)
    size_t iterations = 0;             // accepted optimizer iterations
    std::vector<CalVector> cage_positions; // published cage x, in cage point order
    std::vector<double> accepted_energies; // energies incl. initial; size = iterations+1
};

// Immutable binding of a validated cage to one core submesh and a bone count.
// A default-constructed binding is unbound until bind() succeeds.  A failed
// bind() never replaces a previously successful binding.
class CalVolumeBinding {
public:
    CalVolumeBinding() = default;

    // Validates cage against mesh (vertex count, rest positions, influences,
    // tetra volumes, barycentric reconstruction, pinned indices) and copies the
    // cage on success.  On failure returns false and fills error; the binding
    // state is left unchanged.
    bool bind(const std::shared_ptr<CalCoreSubmesh>& mesh,
              size_t bone_count,
              const CalVolumeCage& cage,
              std::string& error);

    // ---- Bound state, read by CalPhysique::calculateVolumeVerticesAndNormals.
    // ---- Treated as immutable after a successful bind().
    std::shared_ptr<CalCoreSubmesh> mesh;
    size_t bone_count = 0;
    CalVolumeCage cage;
    double max_edge_length = 0.0;                 // L: longest edge of all cells
    std::vector<double> cell_rest_volume;        // directed rest volume per cell
    std::vector<size_t> free_points;              // cage indices not in pinned
    bool bound = false;
};

namespace CalPhysique {

// Production volume-corrected skin entry point.
//
// Runs the existing morph-aware LBS production skinning into a private
// staging buffer, LBS-es the cage with skeleton.boneTransforms, solves the
// joint volume energy in double, then writes the corrected positions and
// area-weighted rebuilt normals into output (8 floats per vertex:
// position xyzw then normal xyzw).  output_floats must be at least
// 8 * submesh.coreSubmesh->getVertexCount() and output must not alias any
// input.  On any failure the output buffer and report are left untouched and
// error describes the problem.  Workspace is fully per-call; bindings are
// shared safely across characters/threads-as-sequential-calls.
CAL3D_API bool calculateVolumeVerticesAndNormals(
    const CalSkeleton& skeleton,
    const CalSubmesh& submesh,
    const CalVolumeBinding& binding,
    const CalVolumeOptions& options,
    float* output,
    size_t output_floats,
    CalVolumeReport& report,
    std::string& error);

} // namespace CalPhysique

#endif // CAL3D_VOLUMESKIN_H
