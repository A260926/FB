#ifndef OPENNURBS_CURVEDCAGE_H
#define OPENNURBS_CURVEDCAGE_H

#include "opennurbs.h"

/*
Class ON_CurvedCageBinding

Description:
  A binding between a rest Bezier cage, a render mesh and the
  parameters of every render vertex, allowing the same mesh to be
  deformed by repeatedly applying new Bezier cages without ever
  restarting from a parallelepiped.

  Bind() solves, for every mesh vertex position p, the inverse problem
  F_rest(q) = p over the whole parameter cube [0,1]^3 and certifies that
  the preimage is unique and non singular.  The certified parameters and
  the rest differential are stored in the binding.

  Apply() evaluates a target cage at the stored parameters and updates
  the mesh positions and vertex normals.  Every Apply() starts again from
  the stored rest data; errors of previous applications are not
  accumulated and the parameters are never searched again.

Remarks:
  A binding owns copies of the rest cage and mesh data.  Modifying or
  destroying the caller's original objects does not affect later Apply()
  calls.
*/
class ON_CLASS ON_CurvedCageBinding
{
public:
  enum class Status
  {
    Success,
    NoPreimage,
    MultiplePreimages,
    Singular,
    Undetermined,
    InvalidInput
  };

  struct Options
  {
    unsigned long long max_boxes = 200000;
    double residual_tolerance = 1e-8;
    double parameter_tolerance = 1e-7;
  };

  ON_CurvedCageBinding();
  ~ON_CurvedCageBinding();

  ON_CurvedCageBinding(const ON_CurvedCageBinding& src);
  ON_CurvedCageBinding& operator=(const ON_CurvedCageBinding& src);

  /*
  Description:
    Binds the mesh to the rest cage.

  Parameters:
    rest_cage - [in] non rational Bezier volume of dimension 3 and
                     degree 1 to 3 in every direction.
    mesh      - [in] valid mesh made of non degenerate triangles.
    options   - [in] work budget and normalized tolerances.

  Returns:
    Success when every vertex has exactly one non singular interior
    preimage.  On failure the previous binding is preserved and one of
    NoPreimage, MultiplePreimages, Singular, Undetermined or InvalidInput
    is returned.
  */
  Status Bind(
    const ON_BezierCage& rest_cage,
    const ON_Mesh& mesh,
    const Options& options
  );

  /*
  Description:
    Returns the certified rest parameter of a render vertex.
  Returns:
    True when a successful binding exists and vertex_index is valid.
  */
  bool Parameter(int vertex_index, ON_3dPoint& q) const;

  /*
  Description:
    Applies a target cage to the stored rest parameters and writes an
    independent deformed mesh to output.

    The target cage must have the same orders and dimension as the rest
    cage.  Local linearization is J = DF_target(q) * DF_rest(q)^{-1};
    rest normals are updated with normalize(cofactor(J) * n_rest).

  Returns:
    True on success.  On failure output is left unchanged.
  */
  bool Apply(const ON_BezierCage& target_cage, ON_Mesh& output) const;

private:
  class Impl;
  Impl* m_impl;
};

#endif
