//
// Copyright (c) 1993-2026 Robert McNeel & Associates. All rights reserved.
// OpenNURBS, Rhinoceros, and Rhino3D are registered trademarks of Robert
// McNeel & Associates.
//
// THIS SOFTWARE IS PROVIDED "AS IS" WITHOUT EXPRESS OR IMPLIED WARRANTY.
// ALL IMPLIED WARRANTIES OF FITNESS FOR ANY PARTICULAR PURPOSE AND OF
// MERCHANTABILITY ARE HEREBY DISCLAIMED.
//
////////////////////////////////////////////////////////////////

#if !defined(OPENNURBS_CURVEDCAGE_INC_)
#define OPENNURBS_CURVEDCAGE_INC_

#include "opennurbs.h"

// ON_CurvedCageBinding binds a render mesh to a static (rest) curved
// Bezier cage.  For every render vertex p it certifies that the rest
// cage map F_rest has exactly one non-singular preimage q in the whole
// unit cube [0,1]^3 and stores q together with the rest differential.
// Apply() evaluates a new cage of identical orders at the stored
// parameters and produces an independent mesh.  Repeated Apply() calls
// always start from the stored rest data; errors never accumulate and
// parameters are never searched again.
class ON_CLASS ON_CurvedCageBinding
{
public:
  enum class Status : int
  {
    // Binding/Apply finished and the result is certified.
    Success = 0,
    // Certification finished: no point of the cube maps to p.
    NoPreimage = 1,
    // Certification finished: at least two distinct preimages exist.
    MultiplePreimages = 2,
    // Certification finished: every reachable preimage is singular
    // (a non-singular preimage coexisting with a singular one is
    //  reported as MultiplePreimages).
    Singular = 3,
    // The work budget or the supported numerical range was exhausted
    // before a certified answer was available.
    Undetermined = 4,
    // The arguments do not satisfy the narrow input contract.
    InvalidInput = 5
  };

  struct Options
  {
    // Maximum number of parameter-space sub-boxes the certifying
    // branch and bound search may visit.  Exhaustion yields
    // Status::Undetermined, never a fabricated answer.
    unsigned long long max_boxes = 200000;
    // Normalized-space residual tolerance for the back substitution
    // check |F_rest(q) - p| / S.
    double residual_tolerance = 1e-8;
    // Tolerance on the certified parameter q in [0,1]^3.
    double parameter_tolerance = 1e-7;
  };

  ON_CurvedCageBinding();
  ~ON_CurvedCageBinding();
  ON_CurvedCageBinding(const ON_CurvedCageBinding&);
  ON_CurvedCageBinding& operator=(const ON_CurvedCageBinding&);

  // Description:
  //   Certify and record the binding of mesh vertices to rest cage
  //   parameters.  On failure the previously stored binding is kept.
  // Parameters:
  //   rest_cage - [in] non-rational 3d tensor product Bezier volume,
  //                degree 1..3 on every axis
  //   mesh      - [in] mesh of valid non-degenerate triangle faces;
  //                double precision positions are used when present
  //   options   - [in] work budget and normalized tolerances
  Status Bind(const ON_BezierCage& rest_cage,
              const ON_Mesh& mesh,
              const Options& options);

  // Description:
  //   Read the certified parameter stored for vertex_index.
  // Returns:
  //   false when no successful binding exists or the index is out of
  //   range; q is then left untouched.
  bool Parameter(int vertex_index, ON_3dPoint& q) const;

  // Description:
  //   Apply a cage of the same orders as the rest cage to the stored
  //   rest parameters and write a brand new independent mesh into
  //   output.  On failure output is left untouched and the binding is
  //   kept.  Repeated calls always restart from the stored rest data.
  bool Apply(const ON_BezierCage& target_cage, ON_Mesh& output) const;

private:
  void* m_impl;
};

#endif
