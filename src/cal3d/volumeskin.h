//****************************************************************************//
// volumeskin.h                                                               //
// Optional tetrahedral-cage volume correction for linear blend skinning.      //
//****************************************************************************//

#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "cal3d/BoostToStd.h"
#include "cal3d/coresubmesh.h"
#include "cal3d/global.h"
#include "cal3d/vector.h"

class CalSkeleton;
class CalSubmesh;

// Static description of a tetrahedral cage and its embedding into a surface.
//
// The cage vertices are given in bind pose.  Every cage vertex carries a
// complete list of bone influences (the final influence of each list must be
// marked with lastInfluenceForThisVertex).  Each cell is an oriented
// tetrahedron whose signed volume is det(b-a,c-a,d-a)/6 and must be strictly
// positive in the rest configuration.
//
// The surface embedding is expressed per core-surface vertex: surface_cells[s]
// selects a cell and barycentric[s] gives the four barycentric weights in the
// corner order of that cell.  These weights must reconstruct the core vertex
// position in the rest pose.
struct CalVolumeCage {
    std::vector<CalVector> rest;
    std::vector<CalCoreSubmesh::InfluenceVector> weights;
    std::vector<std::array<size_t, 4> > cells;
    std::vector<size_t> surface_cells;
    std::vector<std::array<double, 4> > barycentric;
    std::vector<size_t> pinned;
};

struct CalVolumeOptions {
    CalVolumeOptions()
        : stiffness(10.0)
        , tolerance(1e-7)
        , max_iterations(200)
    {}

    // Non-negative and finite.
    double stiffness;
    // Strictly positive and finite.
    double tolerance;
    // At least one.
    size_t max_iterations;
};

struct CalVolumeReport {
    CalVolumeReport()
        : initial_energy(0.0)
        , final_energy(0.0)
        , max_relative_volume_error(0.0)
        , iterations(0)
    {}

    double initial_energy;
    double final_energy;
    double max_relative_volume_error;
    size_t iterations;
    std::vector<CalVector> cage_positions;
    // Length is iterations + 1 and includes the initial energy.
    std::vector<double> accepted_energies;
};

class CalVolumeBinding;

namespace CalPhysique {
    // Applies the existing production skinning (including morph targets) to the
    // surface, then adds the cage volume correction.  The caller must already
    // have updated the skeleton with a mixer.  On failure neither output nor
    // report is modified; the error string may be updated.
    CAL3D_API bool calculateVolumeVerticesAndNormals(
        const CalSkeleton& skeleton,
        const CalSubmesh& submesh,
        const CalVolumeBinding& binding,
        const CalVolumeOptions& options,
        float* output,
        size_t output_floats,
        CalVolumeReport& report,
        std::string& error);
}

// Immutable after a successful bind().  Holds shared ownership of the core
// submesh but keeps its own copy of the cage description.  Runtime scratch
// space is allocated per call, so one binding can be shared by several
// characters without cross-talk.
class CAL3D_API CalVolumeBinding {
public:
    CalVolumeBinding();

    // Validates the cage and the embedding.  The binding is only replaced on
    // success; on failure the previous binding (if any) is left intact.
    bool bind(
        const ISTD::shared_ptr<CalCoreSubmesh>& mesh,
        size_t bone_count,
        const CalVolumeCage& cage,
        std::string& error);

    bool isBound() const {
        return bound_;
    }

private:
    friend bool CalPhysique::calculateVolumeVerticesAndNormals(
        const CalSkeleton& skeleton,
        const CalSubmesh& submesh,
        const CalVolumeBinding& binding,
        const CalVolumeOptions& options,
        float* output,
        size_t output_floats,
        CalVolumeReport& report,
        std::string& error);

    bool bound_;
    ISTD::shared_ptr<CalCoreSubmesh> coreMesh_;
    size_t boneCount_;
    CalVolumeCage cage_;
    double lengthScale_;
    std::vector<double> restVolume_;
};
