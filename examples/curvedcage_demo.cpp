// Standalone curved-cage binding demo.
//
// Usage: cage_demo <output.3dm>
//
// Builds the fixed normal rest/target Bezier cages and the seam mesh
// from task_support/cage_fixture.h, binds the mesh to the curved rest
// cage through the production ON_CurvedCageBinding, applies the target
// cage, and writes a version 80 .3dm containing exactly the resulting
// mesh.  The fixture only constructs data and performs the 3dm IO; all
// inverse certification and deformation live in the production module.

#include "opennurbs_curvedcage.h"
#include "../task_support/cage_fixture.h"

#include <cstdio>
#include <stdexcept>

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::fprintf(stderr, "usage: %s <output.3dm>\n",
                 argc > 0 ? argv[0] : "cage_demo");
    return 2;
  }

  try
  {
    ON::Begin();
    {
      const auto rest = cage_fixture::cage(0);
      const auto target = cage_fixture::cage(1);
      const ON_Mesh rest_mesh = cage_fixture::mesh();

      ON_CurvedCageBinding binding;
      ON_CurvedCageBinding::Options options;
      if (binding.Bind(rest, rest_mesh, options) !=
          ON_CurvedCageBinding::Status::Success)
        throw std::runtime_error("curved cage bind failed");

      for (int i = 0; i < 6; ++i)
      {
        ON_3dPoint q;
        if (!binding.Parameter(i, q))
          throw std::runtime_error("bound parameter unavailable");
        if (q.DistanceTo(cage_fixture::q(i)) > 1e-7)
          throw std::runtime_error("bound parameter mismatch");
      }

      ON_Mesh deformed;
      if (!binding.Apply(target, deformed))
        throw std::runtime_error("curved cage apply failed");
      cage_fixture::check(deformed);
      cage_fixture::write(deformed, argv[1]);
      cage_fixture::read_check(argv[1]);
    }
    ON::End();
  }
  catch (const std::exception& e)
  {
    std::fprintf(stderr, "cage_demo failure: %s\n", e.what());
    return 1;
  }
  return 0;
}
