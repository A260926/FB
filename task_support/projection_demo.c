/*
 * Copyright © 2026 Mozilla Foundation
 *
 * Projection sampling visual demo.
 *
 * Builds a small colored longitude/latitude grid for each required case
 * (complete 360 degree sphere, spherical-only local field of view, all three
 * pose angles non-zero, and spherical crop stacked with container PixelCrop),
 * prepares sampling coordinates through the public nestegg projection C API
 * (the same call the CPU path uses; the shader path consumes the descriptor
 * fields with the formulas documented in nestegg.h), CPU-samples the painted
 * storage texture for a fixed set of named rays and for ray-cast viewports,
 * and writes PPM images plus a Markdown ray/color report.
 *
 * Build:
 *   cc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -Iinclude \
 *      src/nestegg.c task_support/projection_demo.c -lm \
 *      -o .task-build/projection_demo
 * Run:
 *   .task-build/projection_demo <output-directory>
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "nestegg/nestegg.h"

#define main demo_indexing_main
#include "../test/indexing.c"
#undef main

#define DEMO_PI 3.14159265358979323846
#define DEMO_TAU (2.0 * DEMO_PI)

typedef struct {
  unsigned int width;
  unsigned int height;
  unsigned char * rgb; /* width*height*3, top row first */
} image;

typedef struct {
  const char * id;
  const char * title;
  unsigned int width;
  unsigned int height;
  unsigned int pix_top;
  unsigned int pix_bottom;
  unsigned int pix_left;
  unsigned int pix_right;
  double crop_top;
  double crop_bottom;
  double crop_left;
  double crop_right;
  double yaw;
  double pitch;
  double roll;
  int from_track;
  double scrolls[4];
  double view_hfov[4];
  unsigned int scroll_count;
  nestegg_projection proj;
} scenario;

static void
die(char const * message)
{
  fprintf(stderr, "projection_demo: %s\n", message);
  exit(1);
}

static void *
xcalloc(size_t count, size_t size)
{
  void * p = calloc(count, size);
  if (!p)
    die("out of memory");
  return p;
}

static image *
image_new(unsigned int width, unsigned int height)
{
  image * img = xcalloc(1, sizeof(*img));
  img->width = width;
  img->height = height;
  img->rgb = xcalloc(width * height, 3);
  return img;
}

static void
image_free(image * img)
{
  free(img->rgb);
  free(img);
}

static void
image_set(image * img, unsigned int x, unsigned int y,
          unsigned char r, unsigned char g, unsigned char b)
{
  unsigned char * p;
  if (x >= img->width || y >= img->height)
    return;
  p = img->rgb + (y * img->width + x) * 3;
  p[0] = r;
  p[1] = g;
  p[2] = b;
}

static void
image_get(image const * img, unsigned int x, unsigned int y,
          unsigned char out[3])
{
  unsigned char const * p;
  if (x >= img->width)
    x = img->width - 1;
  if (y >= img->height)
    y = img->height - 1;
  p = img->rgb + (y * img->width + x) * 3;
  out[0] = p[0];
  out[1] = p[1];
  out[2] = p[2];
}

static void
write_ppm(char const * path, image const * img)
{
  FILE * fp = fopen(path, "wb");
  if (!fp) {
    fprintf(stderr, "cannot open %s\n", path);
    exit(1);
  }
  fprintf(fp, "P6\n%u %u\n255\n", img->width, img->height);
  if (fwrite(img->rgb, 3, (size_t) img->width * img->height, fp) !=
      (size_t) img->width * img->height)
    die("short PPM write");
  fclose(fp);
}

/* HSV (h in [0,1)) to RGB. */
static void
hsv_rgb(double h, double s, double v, unsigned char out[3])
{
  double r, g, b;
  double c = v * s;
  double hp = h * 6.0;
  double x = c * (1.0 - fabs(fmod(hp, 2.0) - 1.0));
  double m = v - c;
  if (hp < 1.0)      { r = c; g = x; b = 0.0; }
  else if (hp < 2.0) { r = x; g = c; b = 0.0; }
  else if (hp < 3.0) { r = 0.0; g = c; b = x; }
  else if (hp < 4.0) { r = 0.0; g = x; b = c; }
  else if (hp < 5.0) { r = x; g = 0.0; b = c; }
  else               { r = c; g = 0.0; b = x; }
  out[0] = (unsigned char) ((r + m) * 255.0 + 0.5);
  out[1] = (unsigned char) ((g + m) * 255.0 + 0.5);
  out[2] = (unsigned char) ((b + m) * 255.0 + 0.5);
}

/* Paint the stored texture: the PixelCrop padding stays dark and the
   visible rectangle receives the colored lat/lon grid of the spherically
   cropped angular domain (stage 1 -> stage 2 mapping).  Grid lines and
   markers are added later on copies. */
static void
paint_grid_base(image * img, scenario const * sc)
{
  unsigned int x, y;
  double vis_w = (double) (sc->width - sc->pix_left - sc->pix_right);
  double vis_h = (double) (sc->height - sc->pix_top - sc->pix_bottom);
  double crop_w = 1.0 - sc->crop_left - sc->crop_right;
  double crop_h = 1.0 - sc->crop_top - sc->crop_bottom;

  for (y = 0; y < sc->height; ++y) {
    for (x = 0; x < sc->width; ++x) {
      unsigned char color[3];
      if (x < sc->pix_left || x >= sc->width - sc->pix_right ||
          y < sc->pix_top || y >= sc->height - sc->pix_bottom) {
        /* PixelCrop padding: stored pixels outside the visible rectangle. */
        image_set(img, x, y, 26, 28, 38);
        continue;
      }
      /* Pixel-center crop-domain coordinates. */
      double q_u = ((double) x + 0.5 - (double) sc->pix_left) / vis_w;
      double q_v = ((double) y + 0.5 - (double) sc->pix_top) / vis_h;
      /* Back to full equirectangular normalized coordinates. */
      double u_full = sc->crop_left + q_u * crop_w;
      double v_full = sc->crop_top + q_v * crop_h;
      double lat = (0.5 - v_full) * DEMO_PI;
      /* Hue encodes longitude (u_full); latitude modulates brightness so
         the grid bands stay readable. */
      double hue = u_full;
      double shade = 0.72 + 0.28 * cos(lat);
      hsv_rgb(hue, 0.72, 0.95 * shade, color);
      image_set(img, x, y, color[0], color[1], color[2]);
    }
  }
}

static void
draw_pixel(image * img, int x, int y, unsigned char r, unsigned char g,
           unsigned char b)
{
  if (x < 0 || y < 0 || (unsigned int) x >= img->width ||
      (unsigned int) y >= img->height)
    return;
  image_set(img, (unsigned int) x, (unsigned int) y, r, g, b);
}

static void
draw_hline(image * img, int x0, int x1, int y,
           unsigned char r, unsigned char g, unsigned char b)
{
  int x;
  if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
  for (x = x0; x <= x1; ++x)
    draw_pixel(img, x, y, r, g, b);
}

static void
draw_vline(image * img, int x, int y0, int y1,
           unsigned char r, unsigned char g, unsigned char b)
{
  int y;
  if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
  for (y = y0; y <= y1; ++y)
    draw_pixel(img, x, y, r, g, b);
}

static void
draw_rect_frame(image * img, int x0, int y0, int x1, int y1,
                unsigned char r, unsigned char g, unsigned char b, int thickness)
{
  int t;
  for (t = 0; t < thickness; ++t) {
    draw_hline(img, x0 - t, x1 + t, y0 - t, r, g, b);
    draw_hline(img, x0 - t, x1 + t, y1 + t, r, g, b);
    draw_vline(img, x0 - t, y0 - t, y1 + t, r, g, b);
    draw_vline(img, x1 + t, y0 - t, y1 + t, r, g, b);
  }
}

/* Draw the 15 degree lat/lon grid (45 degree majors), the equator and
   prime meridian, and the PixelCrop visible-rectangle frame. */
static void
draw_grid_lines(image * img, scenario const * sc)
{
  double vis_w = (double) (sc->width - sc->pix_left - sc->pix_right);
  double vis_h = (double) (sc->height - sc->pix_top - sc->pix_bottom);
  double crop_w = 1.0 - sc->crop_left - sc->crop_right;
  double crop_h = 1.0 - sc->crop_top - sc->crop_bottom;
  int deg;

  for (deg = -180; deg <= 180; deg += 15) {
    double u_full = (double) deg / 360.0 + 0.5;
    double q_u = (u_full - sc->crop_left) / crop_w;
    int x;
    unsigned char r, g, b;
    if (q_u < -1e-9 || q_u > 1.0 + 1e-9)
      continue;
    x = (int) lround((double) sc->pix_left + q_u * vis_w);
    if (deg == 0)      { r = 255; g = 255; b = 255; }
    else if (deg % 45 == 0) { r = 235; g = 235; b = 245; }
    else               { r = 8; g = 8; b = 14; }
    draw_vline(img, x, (int) sc->pix_top,
               (int) (sc->height - sc->pix_bottom) - 1, r, g, b);
  }
  for (deg = -90; deg <= 90; deg += 15) {
    double v_full = 0.5 - (double) deg / 180.0;
    double q_v = (v_full - sc->crop_top) / crop_h;
    int y;
    unsigned char r, g, b;
    if (q_v < -1e-9 || q_v > 1.0 + 1e-9)
      continue;
    y = (int) lround((double) sc->pix_top + q_v * vis_h);
    if (deg == 0)      { r = 255; g = 255; b = 255; }
    else if (deg % 45 == 0) { r = 235; g = 235; b = 245; }
    else               { r = 8; g = 8; b = 14; }
    draw_hline(img, (int) sc->pix_left,
               (int) (sc->width - sc->pix_right) - 1, y, r, g, b);
  }

  /* Yellow frame: the PixelCrop visible rectangle (stage two window). */
  draw_rect_frame(img,
                  (int) sc->pix_left, (int) sc->pix_top,
                  (int) (sc->width - sc->pix_right) - 1,
                  (int) (sc->height - sc->pix_bottom) - 1,
                  255, 214, 0, 1);
}

typedef struct {
  char const * name;
  double v[3];
} ray_named;

static ray_named const RAYS[] = {
  { "front",        { 0.0, 0.0, 1.0 } },
  { "right",        { 1.0, 0.0, 0.0 } },
  { "left",         { -1.0, 0.0, 0.0 } },
  { "up-pole",      { 0.0, 1.0, 0.0 } },
  { "down-pole",    { 0.0, -1.0, 0.0 } },
  { "back-seam",    { 0.0, 0.0, -1.0 } },
  { "lon+45",       { 0.7071067811865476, 0.0, 0.7071067811865476 } },
  { "lon-45",       { -0.7071067811865476, 0.0, 0.7071067811865476 } },
  { "lat+45",       { 0.0, 0.7071067811865476, 0.7071067811865476 } },
  { "lat-45",       { 0.0, -0.7071067811865476, 0.7071067811865476 } },
  { "lat+60",       { 0.0, 0.8660254037844386, 0.5 } },
  { "lon-120",      { -0.8660254037844386, 0.0, -0.5 } }
};
#define RAY_COUNT (sizeof(RAYS) / sizeof(RAYS[0]))

static unsigned char const MARKER_COLORS[][3] = {
  { 255, 64, 64 }, { 64, 255, 128 }, { 64, 160, 255 },
  { 255, 255, 64 }, { 255, 64, 255 }, { 64, 255, 255 },
  { 255, 160, 64 }, { 160, 255, 64 }, { 160, 64, 255 },
  { 255, 128, 192 }, { 128, 255, 192 }, { 192, 192, 255 }
};

static void
draw_marker(image * img, double u, double v, unsigned char const color[3])
{
  int cx = (int) floor(u * (double) img->width);
  int cy = (int) floor(v * (double) img->height);
  int dy;

  if (cx < 0) cx = 0;
  if (cy < 0) cy = 0;
  if ((unsigned int) cx >= img->width) cx = (int) img->width - 1;
  if ((unsigned int) cy >= img->height) cy = (int) img->height - 1;

  /* Black halo cross + colored core so markers read on any grid color. */
  for (dy = -4; dy <= 4; ++dy) {
    draw_pixel(img, cx, cy + dy, 0, 0, 0);
    draw_pixel(img, cx + dy, cy, 0, 0, 0);
  }
  for (dy = -2; dy <= 2; ++dy) {
    draw_pixel(img, cx, cy + dy, color[0], color[1], color[2]);
    draw_pixel(img, cx + dy, cy, color[0], color[1], color[2]);
  }
}

static void
sample_texture(image const * img, double u, double v,
               unsigned char out[3])
{
  int x = (int) floor(u * (double) img->width);
  int y = (int) floor(v * (double) img->height);
  image_get(img, (unsigned int) x, (unsigned int) y, out);
}

/* Ray-cast a small player viewport.  @scroll_deg rotates the virtual
   camera about the up axis with the same sign convention as PoseYaw
   (positive clockwise about up turns the view toward the image right).
   @hfov_deg is the horizontal field of view; rays outside the material
   coverage are painted with the dark background color. */
static image *
render_view(scenario const * sc, image const * texture, double scroll_deg,
            double hfov_deg, unsigned int vw, unsigned int vh)
{
  image * view = image_new(vw, vh);
  double psi = scroll_deg * DEMO_PI / 180.0;
  double cp = cos(psi), sp = sin(psi);
  /* Camera basis in the (right, up, forward) caller frame. */
  double fc[3] = { sp, 0.0, cp };             /* scrolled forward */
  double rc[3] = { cp, 0.0, -sp };            /* scrolled right */
  double uc[3] = { 0.0, 1.0, 0.0 };
  double tan_h = tan(hfov_deg * DEMO_PI / 360.0);
  double tan_v = tan_h * (double) vh / (double) vw;
  unsigned int y, x;

  for (y = 0; y < vh; ++y) {
    double ny = 1.0 - 2.0 * ((double) y + 0.5) / (double) vh;
    for (x = 0; x < vw; ++x) {
      double nx = 2.0 * ((double) x + 0.5) / (double) vw - 1.0;
      double ray[3];
      nestegg_projection_sample_result s;
      unsigned char color[3];
      int rc_sample;

      ray[0] = fc[0] + nx * tan_h * rc[0] + ny * tan_v * uc[0];
      ray[1] = fc[1] + nx * tan_h * rc[1] + ny * tan_v * uc[1];
      ray[2] = fc[2] + nx * tan_h * rc[2] + ny * tan_v * uc[2];

      rc_sample = nestegg_projection_sample(&sc->proj,
                                             ray[0], ray[1], ray[2], &s);
      if (rc_sample != NESTEGG_PROJECTION_OK || !s.covered) {
        image_set(view, x, y, 12, 16, 34); /* uncovered direction */
        continue;
      }
      sample_texture(texture, s.u, s.v, color);
      image_set(view, x, y, color[0], color[1], color[2]);
    }
  }
  return view;
}

static void
make_private(double top, double bottom, double left, double right,
             unsigned char out[20])
{
  uint32_t raw[4];
  double ratios[4] = { top, bottom, left, right };
  unsigned int i;

  memset(out, 0, 20);
  for (i = 0; i < 4; ++i) {
    raw[i] = (uint32_t) (ratios[i] * 4294967296.0 + 0.5);
    out[4 + 4 * i] = (unsigned char) (raw[i] >> 24);
    out[5 + 4 * i] = (unsigned char) (raw[i] >> 16);
    out[6 + 4 * i] = (unsigned char) (raw[i] >> 8);
    out[7 + 4 * i] = (unsigned char) raw[i];
  }
}

/* Build the stacked-crop scenario as a real WebM and obtain the descriptor
   through nestegg_track_projection, then release the reader to prove the
   descriptor stays usable. */
static int
setup_track_scenario(scenario * sc, char const * dir)
{
  struct buffer file = { 0 };
  struct buffer_io io;
  struct buffer segment = { 0 };
  struct buffer tracks = { 0 };
  struct buffer entry = { 0 };
  struct buffer video = { 0 };
  struct buffer projection = { 0 };
  struct buffer cluster = { 0 };
  unsigned char private_bytes[20];
  nestegg * ctx = NULL;
  int rc;

  (void) dir;
  make_private(sc->crop_top, sc->crop_bottom, sc->crop_left, sc->crop_right,
              private_bytes);

  buffer_put_uint(&entry, ID_TRACK_NUMBER, 1);
  buffer_put_uint(&entry, ID_TRACK_UID, 10);
  buffer_put_uint(&entry, ID_TRACK_TYPE, 1);
  buffer_put_string(&entry, ID_CODEC_ID, "V_VP8");

  buffer_put_uint(&video, 0xb0, sc->width);
  buffer_put_uint(&video, 0xba, sc->height);
  buffer_put_uint(&video, 0x54aa, sc->pix_bottom);
  buffer_put_uint(&video, 0x54bb, sc->pix_top);
  buffer_put_uint(&video, 0x54cc, sc->pix_left);
  buffer_put_uint(&video, 0x54dd, sc->pix_right);

  buffer_put_uint(&projection, 0x7671,
                  NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR);
  buffer_put_id(&projection, 0x7672);
  buffer_put_size(&projection, 20);
  buffer_put(&projection, private_bytes, 20);
  {
    uint64_t bits;
    double angles[3] = { sc->yaw, sc->pitch, sc->roll };
    uint32_t ids[3] = { 0x7673, 0x7674, 0x7675 };
    unsigned int i;
    for (i = 0; i < 3; ++i) {
      memcpy(&bits, &angles[i], sizeof(bits));
      buffer_put_id(&projection, ids[i]);
      buffer_put_size(&projection, 8);
      buffer_put_be(&projection, bits, 8);
    }
  }
  buffer_put_master(&video, 0x7670, &projection);
  buffer_put_master(&entry, 0xe0, &video);
  buffer_put_master(&tracks, ID_TRACK_ENTRY, &entry);
  buffer_put_master(&segment, ID_TRACKS, &tracks);
  buffer_put_uint(&cluster, ID_TIMECODE, 0);
  put_simple_block(&cluster, 1, 0x80, 1);
  buffer_put_master(&segment, ID_CLUSTER, &cluster);
  put_ebml_header(&file);
  buffer_put_master(&file, ID_SEGMENT, &segment);

  if (init_from_buffer(&ctx, &file, &io) != 0)
    die("failed to init demo WebM");
  rc = nestegg_track_projection(ctx, 0, &sc->proj);
  nestegg_destroy(ctx);
  buffer_destroy(&cluster);
  buffer_destroy(&projection);
  buffer_destroy(&video);
  buffer_destroy(&entry);
  buffer_destroy(&tracks);
  buffer_destroy(&segment);
  buffer_destroy(&file);

  if (rc != NESTEGG_PROJECTION_OK) {
    fprintf(stderr, "nestegg_track_projection returned %d\n", rc);
    return 1;
  }
  return 0;
}

static void
write_scenarios_tsv(FILE * fp, scenario const * scenarios, unsigned int count)
{
  unsigned int i;
  fputs("id\ttitle\tW\tH\tpix_t\tpix_b\tpix_l\tpix_r\t"
        "crop_t\tcrop_b\tcrop_l\tcrop_r\tyaw\tpitch\troll\tfrom_track\n", fp);
  for (i = 0; i < count; ++i) {
    scenario const * s = &scenarios[i];
    fprintf(fp, "%s\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t"
            "%.12g\t%.12g\t%.12g\t%.12g\t%.12g\t%.12g\t%.12g\t%d\n",
            s->id, s->title, s->width, s->height,
            s->pix_top, s->pix_bottom, s->pix_left, s->pix_right,
            s->crop_top, s->crop_bottom, s->crop_left, s->crop_right,
            s->yaw, s->pitch, s->roll, s->from_track);
  }
}

int
main(int argc, char ** argv)
{
  char const * dir = argc > 1 ? argv[1] : "task_support/demo_output";
  char path[1024];
  FILE * rays_fp;
  FILE * report_fp;
  FILE * scen_fp;
  scenario scenarios[4];
  unsigned int si, ri, vi;

  memset(scenarios, 0, sizeof(scenarios));

  scenarios[0].id = "01_full360";
  scenarios[0].title = "Complete 360 degree equirectangular coverage";
  scenarios[0].width = 240; scenarios[0].height = 120;
  scenarios[0].scrolls[0] = 0.0; scenarios[0].scrolls[1] = 90.0;
  scenarios[0].scrolls[2] = 180.0; scenarios[0].scroll_count = 3;
  scenarios[0].view_hfov[0] = 90.0; scenarios[0].view_hfov[1] = 90.0;
  scenarios[0].view_hfov[2] = 90.0;

  scenarios[1].id = "02_partial";
  scenarios[1].title = "Spherical crop only: 180deg x 90deg window";
  scenarios[1].width = 240; scenarios[1].height = 120;
  scenarios[1].crop_top = 0.25; scenarios[1].crop_bottom = 0.25;
  scenarios[1].crop_left = 0.25; scenarios[1].crop_right = 0.25;
  scenarios[1].scrolls[0] = 0.0; scenarios[1].scrolls[1] = 45.0;
  scenarios[1].scrolls[2] = 0.0; scenarios[1].scroll_count = 3;
  scenarios[1].view_hfov[0] = 90.0; scenarios[1].view_hfov[1] = 90.0;
  scenarios[1].view_hfov[2] = 140.0;

  scenarios[2].id = "03_pose3";
  scenarios[2].title = "Yaw 33, pitch -12, roll 18 with full sphere";
  scenarios[2].width = 320; scenarios[2].height = 192;
  scenarios[2].yaw = 33.0; scenarios[2].pitch = -12.0; scenarios[2].roll = 18.0;
  scenarios[2].scrolls[0] = 0.0; scenarios[2].scroll_count = 1;
  scenarios[2].view_hfov[0] = 90.0;

  scenarios[3].id = "04_stacked";
  scenarios[3].title = "Spherical crop + PixelCrop + all three poses";
  scenarios[3].width = 320; scenarios[3].height = 192;
  scenarios[3].pix_left = 4; scenarios[3].pix_right = 6;
  scenarios[3].crop_top = 0.125; scenarios[3].crop_bottom = 0.0625;
  scenarios[3].crop_left = 0.25; scenarios[3].crop_right = 0.0625;
  scenarios[3].yaw = 33.0; scenarios[3].pitch = -12.0; scenarios[3].roll = 18.0;
  scenarios[3].from_track = 1;
  scenarios[3].scrolls[0] = 0.0; scenarios[3].scrolls[1] = 0.0;
  scenarios[3].scroll_count = 2;
  scenarios[3].view_hfov[0] = 90.0; scenarios[3].view_hfov[1] = 140.0;

  if (mkdir(dir, 0755) != 0) {
    /* EEXIST is expected when the runner pre-created the directory. */
  }

  snprintf(path, sizeof(path), "%s/rays.tsv", dir);
  rays_fp = fopen(path, "w");
  if (!rays_fp)
    die("cannot open rays.tsv for writing");
  fputs("scenario\tray\twx\twy\twz\tu\tv\tcovered\tboundary\tr\tg\tb\n", rays_fp);

  snprintf(path, sizeof(path), "%s/scenarios.tsv", dir);
  scen_fp = fopen(path, "w");
  if (!scen_fp)
    die("cannot open scenarios.tsv for writing");

  snprintf(path, sizeof(path), "%s/demo_report.md", dir);
  report_fp = fopen(path, "w");
  if (!report_fp)
    die("cannot open demo_report.md for writing");

  fprintf(report_fp,
          "# Projection sampling demo\n\n"
          "All coordinates are produced by `nestegg_projection_sample()` "
          "from a `nestegg_projection` descriptor built from track metadata "
          "(scenario 04 through `nestegg_track_projection` on a synthetic "
          "WebM, then the reader is destroyed).  The CPU sampler below "
          "samples the painted colored lat/lon storage grid; the shader "
          "path evaluates the same two-stage mapping from the descriptor "
          "fields with the formulas documented in `nestegg.h`.\n\n"
          "Conventions: `u` grows left-to-right across the stored raster, "
          "`v` top-to-bottom (raster origin); the full-sphere seam is "
          "half-open (`back-seam` maps to u=0 and wraps); crop edges are "
          "closed and set `boundary=1`; exact poles use u=0.5 with v=0/1.\n\n");

  for (si = 0; si < 4; ++si) {
    scenario * sc = &scenarios[si];
    image * base;
    image * marked;
    char ppm_path[1024];

    if (sc->from_track) {
      if (setup_track_scenario(sc, dir) != 0)
        die("track scenario setup failed");
    } else {
      unsigned char private_bytes[20];
      int rc;
      make_private(sc->crop_top, sc->crop_bottom, sc->crop_left, sc->crop_right,
                  private_bytes);
      rc = nestegg_projection_init(&sc->proj, sc->width, sc->height,
                                   sc->pix_top, sc->pix_bottom,
                                   sc->pix_left, sc->pix_right,
                                   sc->yaw, sc->pitch, sc->roll,
                                   private_bytes, sizeof(private_bytes));
      if (rc != NESTEGG_PROJECTION_OK) {
        fprintf(stderr, "init scenario %s failed: %d\n", sc->id, rc);
        return 1;
      }
    }

    base = image_new(sc->width, sc->height);
    paint_grid_base(base, sc);

    /* Ray table + markers. */
    marked = image_new(sc->width, sc->height);
    memcpy(marked->rgb, base->rgb, (size_t) sc->width * sc->height * 3);
    draw_grid_lines(marked, sc);

    fprintf(report_fp, "## %s — %s\n\n", sc->id, sc->title);
    fprintf(report_fp,
            "raster %ux%u; PixelCrop top=%u bottom=%u left=%u right=%u "
            "(visible rect %u,%u %ux%u); spherical crops "
            "top=%.4f bottom=%.4f left=%.4f right=%.4f; "
            "pose yaw=%.1f pitch=%.1f roll=%.1f; descriptor source: %s.\n\n",
            sc->width, sc->height,
            sc->pix_top, sc->pix_bottom, sc->pix_left, sc->pix_right,
            sc->proj.visible_x, sc->proj.visible_y,
            sc->proj.visible_width, sc->proj.visible_height,
            sc->crop_top, sc->crop_bottom, sc->crop_left, sc->crop_right,
            sc->yaw, sc->pitch, sc->roll,
            sc->from_track ? "track (reader released)" : "direct init");

    fprintf(report_fp,
            "| ray | direction (right,up,forward) | u | v | coverage | boundary | sampled RGB |\n"
            "|---|---|---|---|---|---|---|\n");

    for (ri = 0; ri < RAY_COUNT; ++ri) {
      nestegg_projection_sample_result s;
      unsigned char color[3] = { 0, 0, 0 };
      char rgb_cell[32];
      int rc;

      rc = nestegg_projection_sample(&sc->proj,
                                     RAYS[ri].v[0], RAYS[ri].v[1], RAYS[ri].v[2],
                                     &s);
      if (rc != NESTEGG_PROJECTION_OK) {
        fprintf(stderr, "sample failed for %s/%s: %d\n", sc->id, RAYS[ri].name, rc);
        return 1;
      }
      if (s.covered) {
        sample_texture(base, s.u, s.v, color);
        snprintf(rgb_cell, sizeof(rgb_cell), "`rgb(%d,%d,%d)`",
                 color[0], color[1], color[2]);
      } else {
        snprintf(rgb_cell, sizeof(rgb_cell), "—");
      }

      fprintf(rays_fp, "%s\t%s\t%.12g\t%.12g\t%.12g\t%.12f\t%.12f\t%d\t%d\t"
              "%d\t%d\t%d\n",
              sc->id, RAYS[ri].name,
              RAYS[ri].v[0], RAYS[ri].v[1], RAYS[ri].v[2],
              s.u, s.v, s.covered, s.boundary,
              s.covered ? color[0] : -1,
              s.covered ? color[1] : -1,
              s.covered ? color[2] : -1);

      fprintf(report_fp,
              "| %s | (%.3f, %.3f, %.3f) | %.6f | %.6f | %s | %d | %s |\n",
              RAYS[ri].name,
              RAYS[ri].v[0], RAYS[ri].v[1], RAYS[ri].v[2],
              s.u, s.v,
              s.covered ? "covered" : "OUTSIDE",
              s.boundary, rgb_cell);

      if (s.covered)
        draw_marker(marked, s.u, s.v, MARKER_COLORS[ri]);
    }
    fputs("\n", report_fp);

    snprintf(ppm_path, sizeof(ppm_path), "%s/grid_%s.ppm", dir, sc->id);
    write_ppm(ppm_path, marked);

    /* Viewports at the configured scroll offsets / fields of view. */
    for (vi = 0; vi < sc->scroll_count; ++vi) {
      image * view = render_view(sc, base, sc->scrolls[vi],
                                 sc->view_hfov[vi], 192, 144);
      if (sc->view_hfov[vi] > 90.5)
        snprintf(ppm_path, sizeof(ppm_path),
                 "%s/view_%s_scroll%.0f_fov%.0f.ppm",
                 dir, sc->id, sc->scrolls[vi], sc->view_hfov[vi]);
      else
        snprintf(ppm_path, sizeof(ppm_path),
                 "%s/view_%s_scroll%.0f.ppm",
                 dir, sc->id, sc->scrolls[vi]);
      write_ppm(ppm_path, view);
      image_free(view);
    }

    printf("scenario %s: grid + %u view(s) written\n", sc->id, sc->scroll_count);
    image_free(marked);
    image_free(base);
  }

  write_scenarios_tsv(scen_fp, scenarios, 4);
  fclose(rays_fp);
  fclose(report_fp);
  fclose(scen_fp);

  printf("PROJECTION_DEMO_OK output=%s\n", dir);
  return 0;
}
