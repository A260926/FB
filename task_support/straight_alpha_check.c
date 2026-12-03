/*
 * straight_alpha_check.c
 *
 * Standalone checker for the opt-in straight-alpha RGBA8 coverage sampling of
 * vid.stab (VSTransformConfig.straightAlpha).  It is deliberately independent
 * of the unit-test CMake build: it links the static library exactly the way
 * task_support/baseline.c does.
 *
 * The source picture is three vertical bands whose edges carry, in order,
 *   - transparent red   (255,   0,   0, A=0  )  -- RGB hidden under alpha 0
 *   - semi green        (  0, 255,   0, A=128)
 *   - opaque blue       (  0,   0, 255, A=255)
 * which is the case the ordinary per-channel interpolation gets wrong: at a
 * resampled edge the red stored under the transparent texel bleeds into the
 * output even though that texel has no coverage.
 *
 * For every warp the fixed-point library output is checked against a
 * double-precision reference that shares the library's own backward map
 * (vsLensMapBackward: affine, rotational fov and lens models) but accumulates
 * coverage and premultiplied colour in double.  The program prints the alpha
 * it obtained and the colour the pixel composites to over black and white,
 * and exits nonzero on any failed check.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libvidstab.h"
#include "lensmap.h"
#include "transformtype_operations.h"

#define EA_W 96
#define EA_H 72
#define EA_STRIDE_PAD 37              /* extra bytes per row, all set to a sentinel */
#define EA_PAD_SENTINEL 0xA5

/* ------------------------------------------------------------------ image */

static uint8_t* eaAllocBuffer(int stride){
  uint8_t* buf = (uint8_t*)malloc((size_t)stride * EA_H);
  if(!buf){ perror("malloc"); exit(2); }
  return buf;
}

static void eaMakeFrame(VSFrame* f, uint8_t* buf, int stride){
  vsFrameNull(f);
  f->data[0] = buf;
  f->linesize[0] = stride;
}

/* Bands: transparent red | half green | opaque blue.  Everything outside the
   width*4 picture bytes of a padded row gets the padding sentinel. */
static void eaFillEdgeImage(const VSFrameInfo* fi, const VSFrame* f, int opaqueAll){
  int x, y, c;
  for(y = 0; y < fi->height; y++){
    uint8_t* row = f->data[0] + (size_t)y * f->linesize[0];
    for(x = 0; x < fi->width; x++){
      uint8_t* p = row + x*4;
      if(opaqueAll){
        p[0] = x < fi->width/4 ? 255 : 0;
        p[1] = (x >= fi->width/4 && x < 3*fi->width/4) ? 255 : 0;
        p[2] = x >= 3*fi->width/4 ? 255 : 0;
        p[3] = 255;
      }else if(x < fi->width/4){
        p[0] = 255; p[1] = 0;   p[2] = 0;   p[3] = 0;     /* transparent red  */
      }else if(x < 3*fi->width/4){
        p[0] = 0;   p[1] = 255; p[2] = 0;   p[3] = 128;   /* semi green       */
      }else{
        p[0] = 0;   p[1] = 0;   p[2] = 255; p[3] = 255;   /* opaque blue      */
      }
    }
    for(c = fi->width*4; c < f->linesize[0]; c++) row[c] = EA_PAD_SENTINEL;
  }
}

static void eaFillSentinel(const VSFrameInfo* fi, const VSFrame* f, uint8_t v){
  int y, c;
  for(y = 0; y < fi->height; y++)
    for(c = 0; c < f->linesize[0]; c++)
      f->data[0][(size_t)y*f->linesize[0] + c] = v;
}

static const uint8_t* eaPix(const VSFrame* f, int x, int y){
  return f->data[0] + (size_t)y*f->linesize[0] + (size_t)x*4;
}

/* ------------------------------------------------------------- compositing */

static void eaComposite(const uint8_t rgba[4], uint8_t bg, uint8_t out[3]){
  int c;
  for(c = 0; c < 3; c++){
    int v = (rgba[c]*rgba[3] + bg*(255 - rgba[3]) + 127) / 255;
    out[c] = (uint8_t)(v > 255 ? 255 : v);
  }
}

/* ------------------------------------------------------- double reference */

/* Coverage-weighted bilinear sample in double, using the same backward map
   the warp loop used.  Out-of-frame neighbours and points the lens model
   places outside its domain contribute no coverage. */
static void eaReference(const VSLensPlaneMap* map, const VSTransform* t,
                        const VSFrameInfo* fi, const VSFrame* src,
                        int x, int y, uint8_t out[4]){
  double xs, ys;
  if(vsLensMapBackward(map, t, (double)x, (double)y, &xs, &ys) != VS_OK){
    out[0] = out[1] = out[2] = out[3] = 0;
    return;
  }
  int xf = (int)floor(xs), yf = (int)floor(ys);
  double fx = xs - xf, fy = ys - yf;
  /* corner order: (xf,yf), (xc,yf), (xf,yc), (xc,yc) */
  const int cx[4] = {xf, xf+1, xf,   xf+1};
  const int cy[4] = {yf, yf,   yf+1, yf+1};
  const double w[4] = {(1-fx)*(1-fy), fx*(1-fy), (1-fx)*fy, fx*fy};
  double accA = 0.0, acc[3] = {0,0,0};
  int i, c;
  for(i = 0; i < 4; i++){
    if(cx[i] < 0 || cy[i] < 0 || cx[i] >= fi->width || cy[i] >= fi->height)
      continue;                                       /* transparent neighbour */
    const uint8_t* p = eaPix(src, cx[i], cy[i]);
    double a = p[3] / 255.0;
    accA += w[i] * a;
    for(c = 0; c < 3; c++) acc[c] += w[i] * a * p[c];
  }
  if(accA <= 0.0){
    out[0] = out[1] = out[2] = out[3] = 0;
    return;
  }
  out[3] = (uint8_t)(int)(accA*255.0 + 0.5 > 255 ? 255 : accA*255.0 + 0.5);
  for(c = 0; c < 3; c++){
    int v = (int)(acc[c]/accA + 0.5);
    out[c] = (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
  }
}

/* ------------------------------------------------------------- pipeline */

typedef struct {
  const char* name;
  VSTransform t;
  double      fov;
  VSLensCorrectMode lensMode;
  double      lensK;
} EaScenario;

static VSTransform eaTr(double x, double y, double alpha, double zoom){
  VSTransform t = null_transform();
  t.x = x; t.y = y; t.alpha = alpha; t.zoom = zoom;
  return t;
}

/* Runs one scenario through the real public pipeline.  straight selects the
   coverage-weighted RGBA path, otherwise the historic per-channel one. */
static void eaRun(const VSFrameInfo* fi, const VSFrame* src, VSFrame* dst,
                  const EaScenario* sc, int straight){
  VSTransformConfig cfg = vsTransformGetDefaultConfig("straight-alpha-check");
  VSTransformData td;
  cfg.crop          = VSCropBorder;
  cfg.optZoom       = 0;
  cfg.interpolType  = VS_BiLinear;
  cfg.fov           = sc->fov;
  cfg.lensCorrection = sc->lensMode;
  cfg.straightAlpha = straight;
  if(vsTransformDataInit(&td, &cfg, fi, fi) != VS_OK){
    fprintf(stderr, "vsTransformDataInit failed\n"); exit(2);
  }
  if(sc->lensK != 0.0) vsTransformSetLensK(&td, sc->lensK);
  if(vsTransformPrepare(&td, src, dst) != VS_OK){
    fprintf(stderr, "vsTransformPrepare failed\n"); exit(2);
  }
  if(vsDoTransform(&td, sc->t) != VS_OK){
    fprintf(stderr, "vsDoTransform failed\n"); exit(2);
  }
  if(vsTransformFinish(&td) != VS_OK){
    fprintf(stderr, "vsTransformFinish failed\n"); exit(2);
  }
  vsTransformDataCleanup(&td);
}

/* ------------------------------------------------------------------ report */

static int g_failures = 0;

static void eaCheck(int cond, const char* what){
  if(cond){
    printf("    [ok] %s\n", what);
  }else{
    printf("    [FAIL] %s\n", what);
    g_failures++;
  }
}

static void eaPrintProbe(const VSFrame* out, const VSFrameInfo* fi,
                         const uint8_t ref[4], int x, int y){
  const uint8_t* p = eaPix(out, x, y);
  uint8_t blk[3], wht[3], rblk[3], rwht[3];
  eaComposite(p, 0, blk);
  eaComposite(p, 255, wht);
  eaComposite(ref, 0, rblk);
  eaComposite(ref, 255, rwht);
  printf("    (%2i,%2i) out RGBA=(%3u,%3u,%3u,%3u) ref=(%3u,%3u,%3u,%3u)"
         " | over black=%3u,%3u,%3u (ref %3u,%3u,%3u)"
         " | over white=%3u,%3u,%3u (ref %3u,%3u,%3u)\n",
         x, y, p[0], p[1], p[2], p[3], ref[0], ref[1], ref[2], ref[3],
         blk[0], blk[1], blk[2], rblk[0], rblk[1], rblk[2],
         wht[0], wht[1], wht[2], rwht[0], rwht[1], rwht[2]);
}

/* Whole-frame comparison against the double reference.  Colour is only judged
   where the reference has visible coverage, since with vanishing alpha the
   un-premultiplied colour is genuinely undefined.  Un-premultiplying amplifies
   rounding in inverse proportion to coverage, so the colour allowance widens
   in the low-alpha band; the alpha channel itself is held to a tight LSB
   tolerance everywhere. */
static void eaCompareRef(const VSFrame* out, const VSFrameInfo* fi,
                         const VSLensPlaneMap* map, const VSTransform* t,
                         const VSFrame* src,
                         int alphaTol, const char* tag){
  int x, y, aMax = 0, cMax = 0, aBad = 0, cBad = 0, zeroMismatch = 0;
  long aSum = 0, cSum = 0, cN = 0;
  for(y = 0; y < fi->height; y++){
    for(x = 0; x < fi->width; x++){
      uint8_t ref[4];
      const uint8_t* p = eaPix(out, x, y);
      int c, d;
      eaReference(map, t, fi, src, x, y, ref);
      d = (int)p[3] - (int)ref[3]; if(d < 0) d = -d;
      if(d > aMax) aMax = d;
      aSum += d;
      if(d > alphaTol) aBad++;
      if(ref[3] == 0 && p[3] != 0) zeroMismatch++;
      if(ref[3] >= 16){
        /* 4 LSB where coverage is at least half, 12 in the thin band below */
        int colorTol = ref[3] >= 128 ? 4 : 12;
        for(c = 0; c < 3; c++){
          d = (int)p[c] - (int)ref[c]; if(d < 0) d = -d;
          if(d > cMax) cMax = d;
          cSum += d; cN++;
          if(d > colorTol) cBad++;
        }
      }
    }
  }
  printf("  %s: alpha max|d|=%i mean=%.3f (tol %i), colour max|d|=%i mean=%.4f\n",
         tag, aMax, (double)aSum/(fi->width*fi->height), alphaTol,
         cMax, cN ? (double)cSum/cN : 0.0);
  eaCheck(aBad == 0, "alpha within tolerance of the double reference");
  eaCheck(cBad == 0, "colour within tolerance (4 LSB >= A128, 12 LSB >= A16)");
  eaCheck(zeroMismatch == 0, "no alpha where the reference has zero coverage");
}

/* The padding bytes of every row must survive the transform untouched. */
static void eaCheckPadding(const VSFrame* f, const VSFrameInfo* fi){
  int y, c, bad = 0;
  for(y = 0; y < fi->height; y++){
    const uint8_t* row = f->data[0] + (size_t)y*f->linesize[0];
    for(c = fi->width*4; c < f->linesize[0]; c++)
      if(row[c] != EA_PAD_SENTINEL) bad++;
  }
  eaCheck(bad == 0, "end-of-row padding bytes untouched");
}

static VSLensPlaneMap eaBuildRefMap(const VSFrameInfo* fi, const EaScenario* sc){
  VSLensPlaneMap map;
  if(vsLensPlaneMapInit(&map, fi, fi, 0, sc->lensK, sc->lensMode) != VS_OK){
    fprintf(stderr, "vsLensPlaneMapInit failed\n"); exit(2);
  }
  map.f = focal_from_fov(sc->fov, fi->width);
  return map;
}

static void eaProbeEdges(const VSFrame* out, const VSFrameInfo* fi,
                         const VSLensPlaneMap* map, const VSTransform* t,
                         const VSFrame* src, int y){
  int edges[2] = {fi->width/4, 3*fi->width/4};
  int e, x;
  for(e = 0; e < 2; e++){
    printf("   edge at x=%i:\n", edges[e]);
    for(x = edges[e]-2; x <= edges[e]+2; x++){
      uint8_t ref[4];
      eaReference(map, t, fi, src, x, y, ref);
      eaPrintProbe(out, fi, ref, x, y);
    }
  }
}

/* ------------------------------------------------------------------ cases */

int main(void){
  VSFrameInfo fi;
  VSFrame src, dst, dst2, refFrame;
  uint8_t *bufSrc, *bufDst, *bufDst2, *bufRef, *bufTight;
  int stride = EA_W*4 + EA_STRIDE_PAD;
  const int midY = EA_H/2;

  if(!vsFrameInfoInit(&fi, EA_W, EA_H, PF_RGBA)){
    fprintf(stderr, "vsFrameInfoInit failed\n"); return 2;
  }
  vs_log_level = 1;                 /* keep errors/warnings, drop the Info lines */

  bufSrc  = eaAllocBuffer(stride);
  bufDst  = eaAllocBuffer(stride);
  bufDst2 = eaAllocBuffer(stride);
  bufRef  = eaAllocBuffer(stride);
  bufTight = eaAllocBuffer(EA_W*4);
  eaMakeFrame(&src, bufSrc, stride);
  eaMakeFrame(&dst, bufDst, stride);
  eaMakeFrame(&dst2, bufDst2, stride);
  eaMakeFrame(&refFrame, bufRef, stride);
  VSFrame tight;
  eaMakeFrame(&tight, bufTight, EA_W*4);

  EaScenario scHalf = {"half-pixel shift", eaTr(0.5, 0.5, 0.0, 0.0),
                       0.0, VSLensCorrectOff, 0.0};
  EaScenario scRot  = {"rotation + zoom", eaTr(1.25, -0.75, 0.05, 3.0),
                       0.0, VSLensCorrectOff, 0.0};
  EaScenario scLens = {"nonzero lens (full undistort)", eaTr(2.5, -1.5, 0.006, 0.0),
                       0.0, VSLensCorrectFull, -0.22};
  EaScenario scFov  = {"rotational fov model", eaTr(4.0, -2.0, 0.01, 0.0),
                       75.0, VSLensCorrectOff, 0.0};

  /* 1) zero transform: the identity fast path must reproduce the input byte
        for byte, including the RGB under transparent pixels. ---------------- */
  printf("== identity transform, straight mode, separate buffers ==\n");
  eaFillEdgeImage(&fi, &src, 0);
  eaFillSentinel(&fi, &dst, EA_PAD_SENTINEL);
  EaScenario scId = {"identity", null_transform(), 0.0, VSLensCorrectOff, 0.0};
  eaRun(&fi, &src, &dst, &scId, 1);
  {
    int bad = 0, x, y;
    for(y = 0; y < fi.height; y++)
      for(x = 0; x < fi.width*4; x++)
        if(src.data[0][(size_t)y*stride + x] != dst.data[0][(size_t)y*stride + x]) bad++;
    eaCheck(bad == 0, "all picture bytes copied exactly");
    const uint8_t* hidden = eaPix(&dst, 2, 2);
    eaCheck(hidden[0] == 255 && hidden[1] == 0 && hidden[2] == 0 && hidden[3] == 0,
            "RGB under a transparent pixel retained (255,0,0,0)");
  }
  eaCheckPadding(&dst, &fi);

  /* 2) zero transform in place: src and dst are the same image object. ------- */
  printf("== identity transform, same image object for input and output ==\n");
  eaFillEdgeImage(&fi, &src, 0);
  eaRun(&fi, &src, &src, &scId, 1);
  {
    /* rebuild the expectation in a fresh buffer and compare */
    VSFrame expect; uint8_t* bufExp = eaAllocBuffer(stride);
    eaMakeFrame(&expect, bufExp, stride);
    eaFillEdgeImage(&fi, &expect, 0);
    int bad = 0, x, y;
    for(y = 0; y < fi.height; y++)
      for(x = 0; x < fi.width*4; x++)
        if(expect.data[0][(size_t)y*stride+x] != src.data[0][(size_t)y*stride+x]) bad++;
    eaCheck(bad == 0, "in-place identity preserves every pixel");
    free(bufExp);
  }

  /* 3) half-pixel shift, straight mode vs the double reference. -------------- */
  printf("== %s, straight mode ==\n", scHalf.name);
  eaFillEdgeImage(&fi, &src, 0);
  eaFillSentinel(&fi, &dst, EA_PAD_SENTINEL);
  eaRun(&fi, &src, &dst, &scHalf, 1);
  {
    VSLensPlaneMap map = eaBuildRefMap(&fi, &scHalf);
    eaProbeEdges(&dst, &fi, &map, &scHalf.t, &src, midY);
    eaCompareRef(&dst, &fi, &map, &scHalf.t, &src, 2, "straight");
    vsLensPlaneMapFree(&map);
  }
  eaCheckPadding(&dst, &fi);
  /* the half-shifted red|green edge must carry no red: the transparent red
     texel has zero coverage there. */
  {
    const uint8_t* p = eaPix(&dst, fi.width/4, midY);
    eaCheck(p[0] == 0, "no red leakage from the transparent texel");
  }

  /* 4) same warp, old per-channel mode: the leak must be visible there. ------ */
  printf("== %s, legacy per-channel mode ==\n", scHalf.name);
  eaFillSentinel(&fi, &dst2, EA_PAD_SENTINEL);
  eaRun(&fi, &src, &dst2, &scHalf, 0);
  {
    const uint8_t* p = eaPix(&dst2, fi.width/4, midY);
    uint8_t blk[3], wht[3];
    eaComposite(p, 0, blk); eaComposite(p, 255, wht);
    printf("    red|green edge pixel legacy RGBA=(%u,%u,%u,%u),"
           " black=(%u,%u,%u) white=(%u,%u,%u)\n",
           p[0], p[1], p[2], p[3], blk[0], blk[1], blk[2], wht[0], wht[1], wht[2]);
    eaCheck(p[0] > 100, "legacy mode shows the hidden red (documented behaviour)");
    eaCheck(eaPix(&dst, fi.width/4, midY)[0] == 0,
            "straight mode removes exactly that red");
  }
  eaCheckPadding(&dst2, &fi);

  /* 5) rotation + zoom. ------------------------------------------------------ */
  printf("== %s, straight mode ==\n", scRot.name);
  eaFillEdgeImage(&fi, &src, 0);
  eaFillSentinel(&fi, &dst, EA_PAD_SENTINEL);
  eaRun(&fi, &src, &dst, &scRot, 1);
  {
    VSLensPlaneMap map = eaBuildRefMap(&fi, &scRot);
    eaProbeEdges(&dst, &fi, &map, &scRot.t, &src, midY);
    eaCompareRef(&dst, &fi, &map, &scRot.t, &src, 3, "straight");
    vsLensPlaneMapFree(&map);
  }
  eaCheckPadding(&dst, &fi);

  /* 6) nonzero lens parameters. ---------------------------------------------- */
  printf("== %s (k=%.2f), straight mode ==\n", scLens.name, scLens.lensK);
  eaFillEdgeImage(&fi, &src, 0);
  eaFillSentinel(&fi, &dst, EA_PAD_SENTINEL);
  eaRun(&fi, &src, &dst, &scLens, 1);
  {
    VSLensPlaneMap map = eaBuildRefMap(&fi, &scLens);
    eaProbeEdges(&dst, &fi, &map, &scLens.t, &src, midY);
    eaCompareRef(&dst, &fi, &map, &scLens.t, &src, 3, "straight");
    vsLensPlaneMapFree(&map);
  }
  eaCheckPadding(&dst, &fi);

  /* 7) rotational (fov) model. ----------------------------------------------- */
  printf("== %s (fov=%.0f deg), straight mode ==\n", scFov.name, scFov.fov);
  eaFillEdgeImage(&fi, &src, 0);
  eaFillSentinel(&fi, &dst, EA_PAD_SENTINEL);
  eaRun(&fi, &src, &dst, &scFov, 1);
  {
    VSLensPlaneMap map = eaBuildRefMap(&fi, &scFov);
    eaProbeEdges(&dst, &fi, &map, &scFov.t, &src, midY);
    eaCompareRef(&dst, &fi, &map, &scFov.t, &src, 3, "straight");
    vsLensPlaneMapFree(&map);
  }
  eaCheckPadding(&dst, &fi);

  /* 8) fully opaque input: coverage-weighted sampling must reduce to ordinary
        bilinear interpolation.  The comparison set is defined by the STRAIGHT
        output's full-coverage pixels (all four neighbours in-frame and
        opaque): there the legacy per-channel blend computes the same RGB from
        the same samples, differing only by its two-stage fp8 truncation (which
        also leaves legacy alpha at 254 even on a uniform field -- straight
        mode's single 16.16 product keeps 255).  The rotated border is excluded
        by construction: straight mode fades it out by coverage while legacy
        fills the outside with the crop value 16. --------------------------- */
  printf("== fully opaque input: straight vs legacy ==\n");
  eaFillEdgeImage(&fi, &src, 1);
  eaFillSentinel(&fi, &dst, EA_PAD_SENTINEL);
  eaFillSentinel(&fi, &dst2, EA_PAD_SENTINEL);
  eaRun(&fi, &src, &dst, &scRot, 1);
  eaRun(&fi, &src, &dst2, &scRot, 0);
  {
    int x, y, c, max = 0, bad = 0, straightFull = 0, interiorOpaque = 1;
    for(y = 0; y < fi.height; y++)
      for(x = 0; x < fi.width; x++){
        const uint8_t* a = eaPix(&dst, x, y);
        const uint8_t* b = eaPix(&dst2, x, y);
        if(a[3] != 255) continue;              /* partial coverage: semantics differ */
        straightFull++;
        for(c = 0; c < 3; c++){
          int d = (int)a[c] - (int)b[c]; if(d < 0) d = -d;
          if(d > max) max = d;
          if(d > 2) bad++;
        }
      }
    /* the frame centre is certainly fully covered and must stay opaque */
    if(eaPix(&dst, fi.width/2, fi.height/2)[3] != 255) interiorOpaque = 0;
    printf("    straight full-coverage pixels: %i/%i, max RGB difference vs legacy: %i\n",
           straightFull, fi.width*fi.height, max);
    eaCheck(straightFull > fi.width*fi.height/2, "most of the frame stays fully covered");
    eaCheck(bad == 0, "full-coverage RGB matches legacy bilinear within 2 LSB");
    eaCheck(interiorOpaque, "opaque coverage stays opaque in the frame interior");
  }

  /* 9) destination pre-filled with garbage: zero-coverage pixels must be
        fully transparent, never retain the old backdrop. -------------------- */
  printf("== stale destination backdrop must not survive ==\n");
  eaFillEdgeImage(&fi, &src, 0);
  eaFillSentinel(&fi, &dst, 255);                 /* poison every byte, alpha too */
  eaRun(&fi, &src, &dst, &scRot, 1);
  {
    int x, y, stale = 0, transparent = 0;
    for(y = 0; y < fi.height; y++)
      for(x = 0; x < fi.width; x++){
        const uint8_t* p = eaPix(&dst, x, y);
        if(p[3] == 0){
          transparent++;
          if(p[0] != 0 || p[1] != 0 || p[2] != 0) stale++;
        }
      }
    printf("    fully transparent output pixels: %i, with stale colour: %i\n",
           transparent, stale);
    eaCheck(transparent > 0, "rotation produced zero-coverage pixels");
    eaCheck(stale == 0, "zero-coverage pixels are (0,0,0,0), no backdrop");
  }

  /* 10) padded stride vs tight stride give the same picture, and the in-place
         run matches the separate-buffer run. -------------------------------- */
  printf("== padded linesize and in-place equivalence ==\n");
  eaFillEdgeImage(&fi, &src, 0);
  eaFillSentinel(&fi, &dst, EA_PAD_SENTINEL);
  eaRun(&fi, &src, &dst, &scHalf, 1);                 /* padded, separate buffers */
  eaFillEdgeImage(&fi, &tight, 0);                   /* tight layout, same pixels */
  eaRun(&fi, &tight, &tight, &scHalf, 1);            /* in place, tight stride */
  {
    int x, y, c, bad = 0;
    for(y = 0; y < fi.height; y++)
      for(x = 0; x < fi.width; x++){
        const uint8_t* a = eaPix(&dst, x, y);
        const uint8_t* b = eaPix(&tight, x, y);
        for(c = 0; c < 4; c++) if(a[c] != b[c]) bad++;
      }
    eaCheck(bad == 0, "padded-stride and tight-stride in-place output identical");
  }
  eaCheckPadding(&dst, &fi);

  free(bufSrc); free(bufDst); free(bufDst2); free(bufRef); free(bufTight);

  printf("\n%s\n", g_failures == 0 ? "ALL STRAIGHT-ALPHA CHECKS PASSED"
                                   : "STRAIGHT-ALPHA CHECKS FAILED");
  return g_failures == 0 ? 0 : 1;
}
