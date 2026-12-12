#include <math.h>
#include <stdio.h>
#define CGLM_FORCE_DEPTH_ZERO_TO_ONE
#include <cglm/cglm.h>

int main(void) {
  mat4 projection, inverse;
  vec4 planes[6], corners[8], split[4];
  glm_frustum(-1.0f, 3.0f, -0.25f, 1.5f, 2.0f, 12.0f, projection);
  glm_mat4_inv(projection, inverse);
  glm_frustum_planes(projection, planes);
  glm_frustum_corners(inverse, corners);
  printf("expected_near_depth=2 got_plane=%.6g got_corner=%.6g\n",
         fabsf(planes[GLM_NEAR][3]), fabsf(corners[GLM_LBN][2]));

  /* Nominal endpoints from this off-center camera, in camera space. */
  vec4 limits[8] = {
    {-1, -.25f, -2, 1}, {-1, 1.5f, -2, 1}, {3, 1.5f, -2, 1}, {3, -.25f, -2, 1},
    {-6, -1.5f, -12, 1}, {-6, 9, -12, 1}, {18, 9, -12, 1}, {18, -1.5f, -12, 1}
  };
  glm_frustum_corners_at(limits, 5.0f, 10.0f, split);
  float minDepth = -split[0][2], maxDepth = minDepth;
  for (int i = 1; i < 4; ++i) {
    minDepth = fminf(minDepth, -split[i][2]);
    maxDepth = fmaxf(maxDepth, -split[i][2]);
  }
  printf("slice_depth_spread=%.6g expected_depth=7 actual=%.6g..%.6g\n",
         maxDepth - minDepth, minDepth, maxDepth);
}
