#include "opennurbs_curvedcage.h"
#include "task_support/cage_fixture.h"

#include <cstdio>
#include <cstring>

// Independent demo: bind the fixed normal rest cage to the fixed mesh,
// apply the fixed normal target cage and write the deformed result mesh to
// the single output path given on the command line.  No analytic inverse
// or fixture-specific shortcut is used here; the whole result comes from
// ON_CurvedCageBinding.
int main(int argc, char** argv)
{
  if (argc != 2 || 0 == argv[1] || 0 == argv[1][0])
  {
    std::fprintf(stderr, "usage: curvedcage_demo <output.3dm>\n");
    return 2;
  }
  try
  {
    ON::Begin();
    int rc = 0;
    {
      cage_fixture::need(ON_CurvedCageBinding::Options{}.max_boxes > 0);

      ON_CurvedCageBinding binding;
      ON_CurvedCageBinding::Options options;

      const ON_BezierCage rest = cage_fixture::cage(0);
      const ON_Mesh mesh = cage_fixture::mesh();
      cage_fixture::need(binding.Bind(rest, mesh, options) ==
                         ON_CurvedCageBinding::Status::Success);

      const ON_BezierCage target = cage_fixture::cage(1);
      ON_Mesh deformed;
      cage_fixture::need(binding.Apply(target, deformed));

      cage_fixture::write(deformed, argv[1]);
    }
    ON::End();
    return rc;
  }
  catch (const std::exception& e)
  {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
}
