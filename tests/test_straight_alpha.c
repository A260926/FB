/* Unit tests for the opt-in straight-alpha RGBA8 coverage sampling
   (VSTransformConfig.straightAlpha).

   The source is three vertical bands whose edges carry, in order, transparent
   red (RGB hidden under A=0), half-coverage green and opaque blue -- the exact
   case ordinary per-channel interpolation handles wrong.  Each warp is checked
   against a double-precision reference built from the library's own backward
   map (vsLensMapBackward: similarity, rotational fov and lens), which shares
   the geometry but accumulates coverage and premultiplied colour in double.

   A standalone, more verbose variant of the same checks lives in
   task_support/straight_alpha_check.c; this file is what "make test" runs. */

#include "lensmap.h"
#include "transform_internal.h"
#include "transformtype_operations.h"

#define SA_W 96
#define SA_H 72
#define SA_PAD 37
#define SA_SENTINEL 0xA5

static uint8_t* saPixPtr(const VSFrame* f, int x, int y){
  return f->data[0] + (size_t)y*f->linesize[0] + (size_t)x*4;
}

/* opaqueAll=0: transparent red | semi green | opaque blue; otherwise the same
   bands but fully opaque. */
static void saFill(const VSFrameInfo* fi, const VSFrame* f, int opaqueAll){
  int x, y, c;
  for(y = 0; y < fi->height; y++){
    uint8_t* row = f->data[0] + (size_t)y*f->linesize[0];
    for(x = 0; x < fi->width; x++){
      uint8_t* p = row + x*4;
      if(opaqueAll){
        p[0] = x < fi->width/4 ? 255 : 0;
        p[1] = (x >= fi->width/4 && x < 3*fi->width/4) ? 255 : 0;
        p[2] = x >= 3*fi->width/4 ? 255 : 0;
        p[3] = 255;
      }else if(x < fi->width/4){
        p[0] = 255; p[1] = 0;   p[2] = 0;   p[3] = 0;
      }else if(x < 3*fi->width/4){
        p[0] = 0;   p[1] = 255; p[2] = 0;   p[3] = 128;
      }else{
        p[0] = 0;   p[1] = 0;   p[2] = 255; p[3] = 255;
      }
    }
    for(c = fi->width*4; c < f->linesize[0]; c++) row[c] = SA_SENTINEL;
  }
}

static void saPoison(const VSFrame* f, uint8_t v){
  int y;
  for(y = 0; y < SA_H; y++)
    memset(f->data[0] + (size_t)y*f->linesize[0], v, (size_t)f->linesize[0]);
}

static VSTransform saTr(double x, double y, double alpha, double zoom){
  VSTransform t = null_transform();
  t.x = x; t.y = y; t.alpha = alpha; t.zoom = zoom;
  return t;
}

static void saRun(const VSFrameInfo* fi, const VSFrame* src, VSFrame* dst,
                  VSTransform t, double fov, VSLensCorrectMode mode, double k,
                  int straight){
  VSTransformConfig cfg = vsTransformGetDefaultConfig("test_straight_alpha");
  VSTransformData td;
  cfg.crop           = VSCropBorder;
  cfg.optZoom        = 0;
  cfg.interpolType   = VS_BiLinear;
  cfg.fov            = fov;
  cfg.lensCorrection = mode;
  cfg.straightAlpha  = straight;
  test_bool(vsTransformDataInit(&td, &cfg, fi, fi) == VS_OK);
  if(k != 0.0) vsTransformSetLensK(&td, k);
  test_bool(vsTransformPrepare(&td, src, dst) == VS_OK);
  test_bool(vsDoTransform(&td, t) == VS_OK);
  test_bool(vsTransformFinish(&td) == VS_OK);
  vsTransformDataCleanup(&td);
}

/* Double-precision coverage reference for one destination pixel. */
static void saReference(const VSLensPlaneMap* map, const VSTransform* t,
                        const VSFrameInfo* fi, const VSFrame* src,
                        int x, int y, uint8_t out[4]){
  double xs, ys;
  if(vsLensMapBackward(map, t, (double)x, (double)y, &xs, &ys) != VS_OK){
    out[0] = out[1] = out[2] = out[3] = 0;
    return;
  }
  int xf = (int)floor(xs), yf = (int)floor(ys);
  double fx = xs - xf, fy = ys - yf;
  const int cx[4] = {xf, xf+1, xf,   xf+1};
  const int cy[4] = {yf, yf,   yf+1, yf+1};
  const double w[4] = {(1-fx)*(1-fy), fx*(1-fy), (1-fx)*fy, fx*fy};
  double accA = 0.0, acc[3] = {0,0,0};
  int i, c;
  for(i = 0; i < 4; i++){
    if(cx[i] < 0 || cy[i] < 0 || cx[i] >= fi->width || cy[i] >= fi->height)
      continue;
    const uint8_t* p = saPixPtr(src, cx[i], cy[i]);
    double a = p[3] / 255.0;
    accA += w[i]*a;
    for(c = 0; c < 3; c++) acc[c] += w[i]*a*p[c];
  }
  if(accA <= 0.0){
    out[0] = out[1] = out[2] = out[3] = 0;
    return;
  }
  out[3] = (uint8_t)(accA*255.0 + 0.5 > 255.0 ? 255.0 : accA*255.0 + 0.5);
  for(c = 0; c < 3; c++){
    int v = (int)(acc[c]/accA + 0.5);
    out[c] = (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
  }
}

static VSLensPlaneMap saRefMap(const VSFrameInfo* fi, double fov,
                               VSLensCorrectMode mode, double k){
  VSLensPlaneMap map;
  test_bool(vsLensPlaneMapInit(&map, fi, fi, 0, k, mode) == VS_OK);
  map.f = focal_from_fov(fov, fi->width);
  return map;
}

/* Whole-frame comparison against the double reference. */
static void saCompare(const VSFrame* out, const VSFrameInfo* fi,
                      const VSLensPlaneMap* map, const VSTransform* t,
                      const VSFrame* src, int alphaTol){
  int x, y, aMax = 0, aBad = 0, cBad = 0, zeroMismatch = 0;
  for(y = 0; y < fi->height; y++){
    for(x = 0; x < fi->width; x++){
      uint8_t ref[4];
      const uint8_t* p = saPixPtr(out, x, y);
      int c, d;
      saReference(map, t, fi, src, x, y, ref);
      d = (int)p[3] - (int)ref[3]; if(d < 0) d = -d;
      if(d > aMax) aMax = d;
      if(d > alphaTol) aBad++;
      if(ref[3] == 0 && p[3] != 0) zeroMismatch++;
      if(ref[3] >= 16){
        int colorTol = ref[3] >= 128 ? 4 : 12;
        for(c = 0; c < 3; c++){
          d = (int)p[c] - (int)ref[c]; if(d < 0) d = -d;
          if(d > colorTol) cBad++;
        }
      }
    }
  }
  fprintf(stderr, "    alpha max|d|=%i (tol %i)\n", aMax, alphaTol);
  test_bool(aBad == 0);
  test_bool(cBad == 0);
  test_bool(zeroMismatch == 0);
}

static int saPaddingOk(const VSFrame* f){
  int x, y, bad = 0;
  for(y = 0; y < SA_H; y++){
    const uint8_t* row = f->data[0] + (size_t)y*f->linesize[0];
    for(x = SA_W*4; x < f->linesize[0]; x++) if(row[x] != SA_SENTINEL) bad++;
  }
  return bad == 0;
}

/* The option is defined for straight RGBA8 only. */
static void test_straight_alpha_gate(void){
  VSTransformConfig cfg = vsTransformGetDefaultConfig("test_straight_alpha");
  VSTransformData td;
  VSFrameInfo fiRgb, fiYuv, fiRgba;
  fprintf(stderr, "--- straight-alpha format gate ---\n");
  cfg.straightAlpha = 1;
  vsFrameInfoInit(&fiRgb,  32, 24, PF_RGB24);
  vsFrameInfoInit(&fiYuv,  32, 24, PF_YUV420P);
  vsFrameInfoInit(&fiRgba, 32, 24, PF_RGBA);
  test_bool(vsTransformDataInit(&td, &cfg, &fiRgb, &fiRgb) == VS_OK);
  test_bool(td.conf.straightAlpha == 0);
  vsTransformDataCleanup(&td);
  test_bool(vsTransformDataInit(&td, &cfg, &fiYuv, &fiYuv) == VS_OK);
  test_bool(td.conf.straightAlpha == 0);
  vsTransformDataCleanup(&td);
  test_bool(vsTransformDataInit(&td, &cfg, &fiRgba, &fiRgba) == VS_OK);
  test_bool(td.conf.straightAlpha == 1);
  vsTransformDataCleanup(&td);
}

/* Identity: the fast path copies the frame exactly, hidden RGB included, both
   with separate buffers and when src and dest are the same image object. */
static void test_straight_alpha_identity(void){
  VSFrameInfo fi;
  VSFrame src, dst;
  int stride = SA_W*4 + SA_PAD, x, y, bad;
  fprintf(stderr, "--- straight-alpha identity ---\n");
  test_bool(vsFrameInfoInit(&fi, SA_W, SA_H, PF_RGBA) == 1);
  vsFrameNull(&src); vsFrameNull(&dst);
  src.data[0] = vs_zalloc((size_t)stride*SA_H); src.linesize[0] = stride;
  dst.data[0] = vs_zalloc((size_t)stride*SA_H); dst.linesize[0] = stride;
  saFill(&fi, &src, 0);
  saPoison(&dst, SA_SENTINEL);

  saRun(&fi, &src, &dst, null_transform(), 0.0, VSLensCorrectOff, 0.0, 1);
  bad = 0;
  for(y = 0; y < SA_H; y++)
    for(x = 0; x < SA_W*4; x++)
      if(src.data[0][(size_t)y*stride+x] != dst.data[0][(size_t)y*stride+x]) bad++;
  test_bool(bad == 0);
  test_bool(saPixPtr(&dst, 2, 2)[0] == 255 && saPixPtr(&dst, 2, 2)[3] == 0);
  test_bool(saPaddingOk(&dst));

  /* in place */
  saFill(&fi, &src, 0);
  saRun(&fi, &src, &src, null_transform(), 0.0, VSLensCorrectOff, 0.0, 1);
  {
    VSFrame expect; uint8_t* buf = vs_zalloc((size_t)stride*SA_H);
    expect.data[0] = buf; expect.linesize[0] = stride;
    saFill(&fi, &expect, 0);
    bad = 0;
    for(y = 0; y < SA_H; y++)
      for(x = 0; x < SA_W*4; x++)
        if(expect.data[0][(size_t)y*stride+x] != src.data[0][(size_t)y*stride+x]) bad++;
    test_bool(bad == 0);
    vs_free(buf);
  }
  vs_free(src.data[0]); vs_free(dst.data[0]);
}

/* One warp through the straight path against the double reference, plus the
   specific "no hidden red" guarantee at the transparent-red edge. */
static void saWarpCase(const char* name, VSTransform t, double fov,
                       VSLensCorrectMode mode, double k, int alphaTol,
                       int checkRedEdge){
  VSFrameInfo fi;
  VSFrame src, dst;
  int stride = SA_W*4 + SA_PAD;
  fprintf(stderr, "--- straight-alpha warp: %s ---\n", name);
  test_bool(vsFrameInfoInit(&fi, SA_W, SA_H, PF_RGBA) == 1);
  vsFrameNull(&src); vsFrameNull(&dst);
  src.data[0] = vs_zalloc((size_t)stride*SA_H); src.linesize[0] = stride;
  dst.data[0] = vs_zalloc((size_t)stride*SA_H); dst.linesize[0] = stride;
  saFill(&fi, &src, 0);
  saPoison(&dst, SA_SENTINEL);
  saRun(&fi, &src, &dst, t, fov, mode, k, 1);
  {
    VSLensPlaneMap map = saRefMap(&fi, fov, mode, k);
    saCompare(&dst, &fi, &map, &t, &src, alphaTol);
    vsLensPlaneMapFree(&map);
  }
  test_bool(saPaddingOk(&dst));
  if(checkRedEdge){
    /* the first destination column sampling the red|green boundary must not
       carry the red that is stored under the transparent texel */
    test_bool(saPixPtr(&dst, SA_W/4, SA_H/2)[0] == 0);
  }
  vs_free(src.data[0]); vs_free(dst.data[0]);
}

/* The legacy per-channel path still leaks the hidden red; the straight path
   removes exactly that red. */
static void test_straight_alpha_legacy_contrast(void){
  VSFrameInfo fi;
  VSFrame src, straight, legacy;
  int stride = SA_W*4 + SA_PAD;
  VSTransform t = saTr(0.5, 0.5, 0.0, 0.0);
  fprintf(stderr, "--- straight vs legacy red leakage ---\n");
  test_bool(vsFrameInfoInit(&fi, SA_W, SA_H, PF_RGBA) == 1);
  vsFrameNull(&src); vsFrameNull(&straight); vsFrameNull(&legacy);
  src.data[0]      = vs_zalloc((size_t)stride*SA_H); src.linesize[0]      = stride;
  straight.data[0] = vs_zalloc((size_t)stride*SA_H); straight.linesize[0] = stride;
  legacy.data[0]   = vs_zalloc((size_t)stride*SA_H); legacy.linesize[0]   = stride;
  saFill(&fi, &src, 0);
  saPoison(&straight, SA_SENTINEL);
  saPoison(&legacy, SA_SENTINEL);
  saRun(&fi, &src, &straight, t, 0.0, VSLensCorrectOff, 0.0, 1);
  saRun(&fi, &src, &legacy,   t, 0.0, VSLensCorrectOff, 0.0, 0);
  test_bool(saPixPtr(&legacy,   SA_W/4, SA_H/2)[0] > 100); /* documented leak */
  test_bool(saPixPtr(&straight, SA_W/4, SA_H/2)[0] == 0);
  vs_free(src.data[0]); vs_free(straight.data[0]); vs_free(legacy.data[0]);
}

/* Opaque input: on full-coverage pixels the straight path is ordinary
   bilinear RGB, matching the legacy path to the rounding. */
static void test_straight_alpha_opaque(void){
  VSFrameInfo fi;
  VSFrame src, straight, legacy;
  int stride = SA_W*4 + SA_PAD, x, y, c, max = 0, bad = 0, full = 0;
  VSTransform t = saTr(1.25, -0.75, 0.05, 3.0);
  fprintf(stderr, "--- straight-alpha opaque equivalence ---\n");
  test_bool(vsFrameInfoInit(&fi, SA_W, SA_H, PF_RGBA) == 1);
  vsFrameNull(&src); vsFrameNull(&straight); vsFrameNull(&legacy);
  src.data[0]      = vs_zalloc((size_t)stride*SA_H); src.linesize[0]      = stride;
  straight.data[0] = vs_zalloc((size_t)stride*SA_H); straight.linesize[0] = stride;
  legacy.data[0]   = vs_zalloc((size_t)stride*SA_H); legacy.linesize[0]   = stride;
  saFill(&fi, &src, 1);
  saPoison(&straight, SA_SENTINEL);
  saPoison(&legacy, SA_SENTINEL);
  saRun(&fi, &src, &straight, t, 0.0, VSLensCorrectOff, 0.0, 1);
  saRun(&fi, &src, &legacy,   t, 0.0, VSLensCorrectOff, 0.0, 0);
  for(y = 0; y < SA_H; y++)
    for(x = 0; x < SA_W; x++){
      const uint8_t* a = saPixPtr(&straight, x, y);
      const uint8_t* b = saPixPtr(&legacy, x, y);
      if(a[3] != 255) continue;
      full++;
      for(c = 0; c < 3; c++){
        int d = (int)a[c] - (int)b[c]; if(d < 0) d = -d;
        if(d > max) max = d;
        if(d > 2) bad++;
      }
    }
  fprintf(stderr, "    full-coverage pixels %i, max RGB diff %i\n", full, max);
  test_bool(full > SA_W*SA_H/2);
  test_bool(bad == 0);
  test_bool(saPixPtr(&straight, SA_W/2, SA_H/2)[3] == 255);
  vs_free(src.data[0]); vs_free(straight.data[0]); vs_free(legacy.data[0]);
}

/* A poisoned destination must end up (0,0,0,0) wherever coverage is zero.
   This holds even with VSKeepBorder, whose ordinary meaning is to retain the
   previous frame at the border -- coverage sampling deliberately overrides
   that, since an overlay's outside is transparent, not a backdrop. */
static void test_straight_alpha_no_backdrop(void){
  VSFrameInfo fi;
  VSFrame src, dst;
  int stride = SA_W*4 + SA_PAD, x, y, transparent = 0, stale = 0;
  VSTransform t = saTr(1.25, -0.75, 0.05, 3.0);
  fprintf(stderr, "--- straight-alpha no stale backdrop ---\n");
  test_bool(vsFrameInfoInit(&fi, SA_W, SA_H, PF_RGBA) == 1);
  vsFrameNull(&src); vsFrameNull(&dst);
  src.data[0] = vs_zalloc((size_t)stride*SA_H); src.linesize[0] = stride;
  dst.data[0] = vs_zalloc((size_t)stride*SA_H); dst.linesize[0] = stride;
  saFill(&fi, &src, 0);
  saPoison(&dst, 255);
  /* explicit VSKeepBorder: the straight path must still clear, not retain */
  {
    VSTransformConfig cfg = vsTransformGetDefaultConfig("test_straight_alpha");
    VSTransformData td;
    cfg.crop = VSKeepBorder; cfg.optZoom = 0; cfg.straightAlpha = 1;
    test_bool(vsTransformDataInit(&td, &cfg, &fi, &fi) == VS_OK);
    test_bool(vsTransformPrepare(&td, &src, &dst) == VS_OK);
    test_bool(vsDoTransform(&td, t) == VS_OK);
    test_bool(vsTransformFinish(&td) == VS_OK);
    vsTransformDataCleanup(&td);
  }
  for(y = 0; y < SA_H; y++)
    for(x = 0; x < SA_W; x++){
      const uint8_t* p = saPixPtr(&dst, x, y);
      if(p[3] == 0){
        transparent++;
        if(p[0] != 0 || p[1] != 0 || p[2] != 0) stale++;
      }
    }
  fprintf(stderr, "    transparent %i, stale-colour %i\n", transparent, stale);
  test_bool(transparent > 0);
  test_bool(stale == 0);
  vs_free(src.data[0]); vs_free(dst.data[0]);
}

/* A padded in-place render must equal a tight-stride separate-buffer render. */
static void test_straight_alpha_stride_and_inplace(void){
  VSFrameInfo fi;
  VSFrame padded, tight;
  int stride = SA_W*4 + SA_PAD, x, y, c, bad = 0;
  VSTransform t = saTr(0.5, 0.5, 0.0, 0.0);
  fprintf(stderr, "--- straight-alpha stride / in-place equivalence ---\n");
  test_bool(vsFrameInfoInit(&fi, SA_W, SA_H, PF_RGBA) == 1);
  vsFrameNull(&padded); vsFrameNull(&tight);
  padded.data[0] = vs_zalloc((size_t)stride*SA_H); padded.linesize[0] = stride;
  tight.data[0]  = vs_zalloc((size_t)SA_W*4*SA_H); tight.linesize[0] = SA_W*4;
  /* saFill already writes SA_SENTINEL into the padded tail of every row; do
     not poison the whole frame here, it would also wipe the picture. */
  saFill(&fi, &padded, 0);
  saFill(&fi, &tight, 0);
  saRun(&fi, &padded, &padded, t, 0.0, VSLensCorrectOff, 0.0, 1); /* in place, padded */
  saRun(&fi, &tight,  &tight,  t, 0.0, VSLensCorrectOff, 0.0, 1); /* in place, tight  */
  for(y = 0; y < SA_H; y++)
    for(x = 0; x < SA_W; x++)
      for(c = 0; c < 4; c++)
        if(saPixPtr(&padded, x, y)[c] != saPixPtr(&tight, x, y)[c]) bad++;
  test_bool(bad == 0);
  test_bool(saPaddingOk(&padded));
  vs_free(padded.data[0]); vs_free(tight.data[0]);
}

void test_straight_alpha(void){
  test_straight_alpha_gate();
  test_straight_alpha_identity();
  saWarpCase("half-pixel shift", saTr(0.5, 0.5, 0.0, 0.0),
             0.0, VSLensCorrectOff, 0.0, 2, 1);
  saWarpCase("rotation + zoom", saTr(1.25, -0.75, 0.05, 3.0),
             0.0, VSLensCorrectOff, 0.0, 3, 0);
  saWarpCase("nonzero lens, full undistort", saTr(2.5, -1.5, 0.006, 0.0),
             0.0, VSLensCorrectFull, -0.22, 3, 0);
  saWarpCase("rotational fov model", saTr(4.0, -2.0, 0.01, 0.0),
             75.0, VSLensCorrectOff, 0.0, 3, 0);
  test_straight_alpha_legacy_contrast();
  test_straight_alpha_opaque();
  test_straight_alpha_no_backdrop();
  test_straight_alpha_stride_and_inplace();
}
