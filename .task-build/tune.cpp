// Scratch tuning harness (not part of deliverables).
#include "yocto/yocto_svgf.h"
#include "yocto/yocto_trace.h"
#include <cmath>
#include <cstdio>
#include <vector>
using namespace yocto;

static scene_data make_scene() {
  scene_data sc;
  auto add_quad = [&](vec3f p00, vec3f p10, vec3f p11, vec3f p01,
                      vec3f color) {
    shape_data sh;
    sh.positions = {p00, p10, p11, p01};
    sh.triangles = {{0, 1, 2}, {0, 2, 3}};
    sc.shapes.push_back(sh);
    material_data m;
    m.type = material_type::matte;
    m.color = color;
    sc.materials.push_back(m);
    instance_data ins;
    ins.shape = (int)sc.shapes.size() - 1;
    ins.material = (int)sc.materials.size() - 1;
    sc.instances.push_back(ins);
  };
  // Two adjacent backdrop regions with different albedos (instance boundary).
  add_quad({-7, -4, 0}, {0, -4, 0}, {0, 4, 0}, {-7, 4, 0},
      {0.35f, 0.55f, 0.85f});  // 0 blue left
  add_quad({0, -4, 0}, {7, -4, 0}, {7, 4, 0}, {0, 4, 0},
      {0.85f, 0.72f, 0.30f});  // 1 yellow right
  // Foreground occluder card, closer to camera.
  add_quad({-1.4f + 0.2f, -1.8f, 1.5f}, {1.4f + 0.2f, -1.8f, 1.5f},
      {1.4f + 0.2f, 1.8f, 1.5f}, {-1.4f + 0.2f, 1.8f, 1.5f},
      {0.20f, 0.62f, 0.38f});  // 2 green card
  environment_data env;
  env.emission = {1, 1, 1};
  sc.environments.push_back(env);
  camera_data cam;
  cam.aspect = 1;
  cam.film = 0.036f;
  cam.lens = 0.035f;
  cam.aperture = 0;
  cam.orthographic = false;
  cam.frame = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 6.5f}};
  sc.cameras.push_back(cam);
  return sc;
}

static camera_data camera_at(float cx) {
  camera_data c;
  c.aspect = 1; c.film = 0.036f; c.lens = 0.035f; c.aperture = 0;
  c.orthographic = false;
  c.frame = {{1,0,0},{0,1,0},{0,0,1},{cx, 0, 6.5f}};
  return c;
}

static double mse_rect(const image_data& ref, const vector<vec3f>& rgb,
                       int W, int H, int x0, int y0, int x1, int y1,
                       bool use_image) {
  double s = 0; long n = 0;
  for (int j = y0; j < y1; ++j) for (int i = x0; i < x1; ++i) {
    int p = j*W+i;
    vec3f d;
    if (use_image) { auto& px = ref.pixels[p]; (void)px; }
    // caller passes either raw or filtered via rgb
    (void)ref;
    ++n;
  }
  return s / (double)n;
}

int main() {
  const int W = 56, H = 56;
  auto scene = make_scene();
  vector<camera_data> cams = {camera_at(-0.5f), camera_at(0.0f), camera_at(0.5f)};
  trace_params params;
  params.resolution = W; params.samples = 4; params.bounces = 3;
  params.noparallel = true; params.sampler = trace_sampler_type::naive;
  svgf_filter filter;
  vector<svgf_frame> frames;
  vector<svgf_result> results;
  for (int f = 0; f < 3; ++f) {
    scene.cameras[0] = cams[f];
    params.seed = 1000ull + (uint64_t)f * 101ull;
    auto fr = make_svgf_frame(scene, params, cams[f == 0 ? 0 : f - 1], f, false);
    auto res = filter.resolve(fr);
    frames.push_back(std::move(fr));
    results.push_back(std::move(res));
    printf("frame %d: instances ", f);
    for (int k = 0; k < 8; ++k) printf("%d ", frames[f].instance[k*W + W/2]);
    printf(" hlen_center=%d\n", results[f].history_length[W*(H/2)+W/2]);
  }
  // ASCII instance map of comparison frame 2 (every 2 px)
  printf("instance map frame2 (rows j top->bottom printed reversed):\n");
  for (int j = H-1; j >= 0; j -= 2) {
    for (int i = 0; i < W; i += 2) {
      int id = frames[2].instance[j*W+i];
      putchar(id == -1 ? '.' : char('0' + id));
    }
    putchar('\n');
  }
  // High spp reference at frame 2 camera
  trace_params rp = params;
  rp.samples = 256; rp.seed = 424242ull;
  scene.cameras[0] = cams[2];
  auto ref = trace_image(scene, rp);
  printf("ref size %dx%d spp=256\n", ref.width, ref.height);

  auto mse = [&](const vector<vec3f>& raw, const vector<vec4f>& filt,
                 int x0,int y0,int x1,int y1, bool filtered) {
    double sr = 0, sf = 0; long n = 0;
    for (int j=y0;j<y1;++j) for (int i=x0;i<x1;++i) {
      int p=j*W+i;
      vec3f rv{ref.pixels[p].x,ref.pixels[p].y,ref.pixels[p].z};
      vec3f a = raw[p];
      vec3f b = filtered ? vec3f{filt[p].x,filt[p].y,filt[p].z}
                         : vec3f{filt[p].x,filt[p].y,filt[p].z};
      (void)b;
      double dr = (a.x-rv.x)*(a.x-rv.x)+(a.y-rv.y)*(a.y-rv.y)+(a.z-rv.z)*(a.z-rv.z);
      vec3f fo{results[2].image.pixels[p].x,results[2].image.pixels[p].y,results[2].image.pixels[p].z};
      double df = (fo.x-rv.x)*(fo.x-rv.x)+(fo.y-rv.y)*(fo.y-rv.y)+(fo.z-rv.z)*(fo.z-rv.z);
      sr += dr; sf += df; ++n;
    }
    printf("rect [%d,%d)-[%d,%d) n=%ld rawMSE=%.6e filtMSE=%.6e ratio=%.3f\n",
        x0,y0,x1,y1,n,sr/(3.0*n),sf/(3.0*n), sf/sr);
  };
  vector<vec3f> raw2 = frames[2].radiance;
  mse(raw2, results[2].image.pixels, 4, 10, 20, 46, false);
  mse(raw2, results[2].image.pixels, 6, 12, 18, 44, false);
  mse(raw2, results[2].image.pixels, 2, 2, 26, 54, false);
  mse(raw2, results[2].image.pixels, 30, 10, 52, 46, false);
  mse(raw2, results[2].image.pixels, 20, 20, 36, 40, false);
  // Pure backdrop stable strips (no card, away from instance boundary).
  mse(raw2, results[2].image.pixels, 1, 6, 9, 50, false);   // blue strip
  mse(raw2, results[2].image.pixels, 45, 6, 55, 50, false);  // yellow strip
  mse(raw2, results[2].image.pixels, 2, 2, 22, 7, false);     // blue top band
  mse(raw2, results[2].image.pixels, 25, 2, 54, 7, false);    // yellow top band
  // Reveal pixels at comparison frame (history length 1).
  {
    double sr=0,sf=0; long n=0;
    for (int p=0;p<W*H;++p) if (results[2].history_length[p]==1 &&
                                 frames[2].instance[p]>=0) {
      vec3f rv{ref.pixels[p].x,ref.pixels[p].y,ref.pixels[p].z};
      vec3f a=frames[2].radiance[p];
      vec3f fo{results[2].image.pixels[p].x,results[2].image.pixels[p].y,
               results[2].image.pixels[p].z};
      sr += dot(a-rv,a-rv); sf += dot(fo-rv,fo-rv); ++n;
    }
    printf("REVEAL hlen1 surface pixels n=%ld rawMSE=%.6e filtMSE=%.6e\n",
        n, sr/(3.0*std::max(1L,n)), sf/(3.0*std::max(1L,n)));
  }
  // Edge probes along card boundary: print colors at selected pixels
  auto px = [&](int i,int j){ int p=j*W+i;
    printf("px(%2d,%2d) inst=%d raw=(%.3f,%.3f,%.3f) filt=(%.3f,%.3f,%.3f) ref=(%.3f,%.3f,%.3f) h=%d pp=(%.2f,%.2f) pd=%.3f od=%.3f\n",
      i,j,frames[2].instance[p],
      frames[2].radiance[p].x,frames[2].radiance[p].y,frames[2].radiance[p].z,
      results[2].image.pixels[p].x,results[2].image.pixels[p].y,results[2].image.pixels[p].z,
      ref.pixels[p].x,ref.pixels[p].y,ref.pixels[p].z,results[2].history_length[p],
      frames[2].previous_pixel[p].x,frames[2].previous_pixel[p].y,
      frames[2].previous_depth[p], frames[1].depth[p]); };
  px(28,28); px(26,28); px(30,28); px(24,28); px(32,28);
  px(28,20); px(28,36); px(10,28); px(46,28);
  printf("--- blue/yellow boundary top band j=4 ---\n");
  for (int i=20;i<=27;++i) px(i,4);
  printf("--- card left edge j=28 i=8..13 ---\n");
  for (int i=8;i<=13;++i) px(i,28);
  return 0;
}
