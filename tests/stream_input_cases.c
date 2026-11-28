/*
Copyright (c) 2015, Cisco Systems
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice, this
  list of conditions and the following disclaimer in the documentation and/or
  other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/*
 * Streaming input test cases.  Registered with task_support/check.h in three
 * groups: StreamInput (parsing/format), StreamReorder (look-ahead window and
 * B-frame reorder scheduling) and StreamProcess (end-to-end encoder runs,
 * truncation, handshake progress and bit-depth parity).
 */

#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1
#define _DARWIN_C_SOURCE 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/select.h>

#include "task_support/check.h"
#include "global.h"
#include "enc/mainenc.h"
#include "common_frame.h"
#include "enc/input_stream.h"

#define W 64
#define H 64
#define YSZ (W * H)
#define CSZ ((W / 2) * (H / 2))
#define FS8 (YSZ + 2 * CSZ)             /* 8-bit I420 frame size  */
#define FS10 (2 * FS8)                  /* 10-bit I420 frame size */

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static const char *encoder_bin(void)
{
  const char *p = getenv("THORENC_BIN");
  return (p && *p) ? p : ".task-build/Thorenc";
}

static void gen_frame8(uint8_t *buf, int n)
{
  int x, y, k;
  for (y = 0; y < H; ++y)
    for (x = 0; x < W; ++x)
      *buf++ = (uint8_t)(x * 3 + y * 2 + n * 17 +
                         (x > n * 3 && x < n * 3 + 12 ? 40 : 0));
  for (k = 0; k < 2 * CSZ; ++k)
    *buf++ = (uint8_t)(96 + (k / CSZ) * 40 + n * 2);
}

static void gen_frame10(uint8_t *buf, int n)
{
  uint16_t *p = (uint16_t *)buf;
  int x, y, k;
  for (y = 0; y < H; ++y)
    for (x = 0; x < W; ++x)
      *p++ = (uint16_t)((x * 11 + y * 7 + n * 53) & 1023);
  for (k = 0; k < 2 * CSZ; ++k)
    *p++ = (uint16_t)((200 + (k / CSZ) * 250 + n * 31 + (k % CSZ)) & 1023);
}

static void write_file(const char *path, const uint8_t *data, size_t len)
{
  FILE *f = fopen(path, "wb");
  if (!f) { perror("fopen"); exit(2); }
  if (len && fwrite(data, 1, len, f) != len) { perror("fwrite"); exit(2); }
  fclose(f);
}

static int read_file(const char *path, uint8_t *buf, size_t cap, size_t *len)
{
  FILE *f = fopen(path, "rb");
  size_t n;
  if (!f) return -1;
  n = fread(buf, 1, cap, f);
  fclose(f);
  if (len) *len = n;
  return 0;
}

static int files_equal(const char *a, const char *b)
{
  uint8_t ba[1 << 16], bb[1 << 16];
  size_t na, nb;
  if (read_file(a, ba, sizeof(ba), &na) || read_file(b, bb, sizeof(bb), &nb))
    return 0;
  return na == nb && memcmp(ba, bb, na) == 0;
}

static char tmpdir[256];

static void make_tmpdir(void)
{
  const char *base = getenv("TMPDIR");
  if (!base) base = "/tmp";
  snprintf(tmpdir, sizeof(tmpdir), "%s/thorstream_XXXXXX", base);
  if (!mkdtemp(tmpdir)) { perror("mkdtemp"); exit(2); }
}

static void tmp_path(char *out, size_t cap, const char *name)
{
  snprintf(out, cap, "%s/%s", tmpdir, name);
}

static enc_params *base_params(const char *infile, int bitdepth)
{
  enc_params *p = (enc_params *)calloc(1, sizeof(*p));
  p->infilestr = strdup(infile);
  p->width = W;
  p->height = H;
  p->subsample = 420;
  p->bitdepth = bitdepth;
  p->input_bitdepth = bitdepth;
  p->frame_bitdepth = bitdepth > 8 ? 16 : 8;
  p->frame_rate = 30.0f;
  p->num_reorder_pics = 3;
  p->skip = 0;
  p->num_frames = 600;
  p->stream_input = 1;
  return p;
}

/* Feed data through a pipe to a stream_input via a writer child process. */
struct feed {
  pid_t pid;
  int wr_fd;
};

static struct feed spawn_feed(const uint8_t *data, size_t len, int hold_after)
{
  struct feed f;
  int pd[2];
  pipe(pd);
  f.pid = fork();
  if (f.pid == 0) {
    size_t sent = hold_after >= 0 ? (size_t)hold_after : len;
    close(pd[0]);
    if (sent > len) sent = len;
    {
      size_t off = 0;
      while (off < sent) {
        ssize_t w = write(pd[1], data + off, sent - off);
        if (w <= 0) break;
        off += (size_t)w;
      }
    }
    if (hold_after < 0) close(pd[1]);
    /* When holding, leave wr_fd open and sleep until killed. */
    if (hold_after >= 0) { for (;;) sleep(60); }
    _exit(0);
  }
  close(pd[1]);
  f.wr_fd = pd[0];
  return f;
}

static void end_feed(struct feed *f)
{
  close(f->wr_fd);
  int st;
  kill(f->pid, SIGKILL);
  waitpid(f->pid, &st, 0);
}

/* Compare a held input frame's planes against a reference buffer. */
static int frame_matches(const yuv_frame_t *f, const uint8_t *ref, int bpp)
{
  int y;
  const uint8_t *yp = (const uint8_t *)f->y;
  const uint8_t *up = (const uint8_t *)f->u;
  const uint8_t *vp = (const uint8_t *)f->v;
  for (y = 0; y < H; ++y)
    if (memcmp(yp + (size_t)y * f->stride_y * bpp,
               ref + (size_t)y * W * bpp, (size_t)W * bpp))
      return 0;
  for (y = 0; y < H / 2; ++y) {
    if (memcmp(up + (size_t)y * f->stride_c * bpp,
               ref + (YSZ + y * (W / 2)) * bpp, (size_t)(W / 2) * bpp))
      return 0;
    if (memcmp(vp + (size_t)y * f->stride_c * bpp,
               ref + (YSZ + CSZ + y * (W / 2)) * bpp, (size_t)(W / 2) * bpp))
      return 0;
  }
  return 1;
}

/* ------------------------------------------------------------------ */
/* StreamInput: raw / Y4M parsing and format rejection                */
/* ------------------------------------------------------------------ */

static int case_raw_pipe_pixels(void)
{
  uint8_t raw[3 * FS8];
  int n;
  for (n = 0; n < 3; ++n) gen_frame8(raw + n * FS8, n);
  char path[256];
  tmp_path(path, sizeof(path), "raw_in");
  /* stdin-style pipe source: use /dev/fd via a feeding child */
  struct feed f = spawn_feed(raw, sizeof(raw), -1);
  char fdpath[64];
  snprintf(fdpath, sizeof(fdpath), "/dev/fd/%d", f.wr_fd);
  enc_params *p = base_params(fdpath, 8);
  stream_input_t *s = stream_input_open(p);
  TASK_CHECK(s != NULL);
  for (n = 0; n < 3; ++n) {
    TASK_CHECK(stream_input_prepare(s, n) == STREAM_OK);
    yuv_frame_t *fr = stream_input_frame(s, n);
    TASK_CHECK(fr != NULL);
    TASK_CHECK(frame_matches(fr, raw + n * FS8, 1));
    stream_input_release(s, n);
  }
  TASK_CHECK(stream_input_prepare(s, 3) == STREAM_EOF);
  stream_input_close(s);
  end_feed(&f);
  free(p->infilestr);
  free(p);
  return 0;
}

static int case_raw_first_byte_preserved(void)
{
  /* A raw stream whose first byte is 'Y' must not be mistaken for Y4M. */
  uint8_t raw[FS8];
  gen_frame8(raw, 0);
  raw[0] = 'Y';
  struct feed f = spawn_feed(raw, sizeof(raw), -1);
  char fdpath[64];
  snprintf(fdpath, sizeof(fdpath), "/dev/fd/%d", f.wr_fd);
  enc_params *p = base_params(fdpath, 8);
  stream_input_t *s = stream_input_open(p);
  TASK_CHECK(s != NULL);
  TASK_CHECK(stream_input_prepare(s, 0) == STREAM_OK);
  yuv_frame_t *fr = stream_input_frame(s, 0);
  TASK_CHECK(fr != NULL && ((uint8_t *)fr->y)[0] == 'Y');
  stream_input_close(s);
  end_feed(&f);
  free(p->infilestr);
  free(p);
  return 0;
}

static int case_y4m_geometry_and_labels(void)
{
  uint8_t payload[2 * FS8];
  gen_frame8(payload, 0);
  gen_frame8(payload + FS8, 1);
  uint8_t buf[512 + 2 * FS8];
  size_t len = 0;
  const char hdr[] = "YUV4MPEG2 W64 H64 F30:1 Ip A1:1 C420jpeg Xapp=ignore-me\n";
  memcpy(buf, hdr, sizeof(hdr) - 1);
  len += sizeof(hdr) - 1;
  const char m0[] = "FRAME\n";
  memcpy(buf + len, m0, sizeof(m0) - 1); len += sizeof(m0) - 1;
  memcpy(buf + len, payload, FS8); len += FS8;
  const char m1[] = "FRAME tag=variable-length-label-12345 more\n";
  memcpy(buf + len, m1, sizeof(m1) - 1); len += sizeof(m1) - 1;
  memcpy(buf + len, payload + FS8, FS8); len += FS8;

  char path[256];
  tmp_path(path, sizeof(path), "y4m_in");
  write_file(path, buf, len);
  enc_params *p = base_params(path, 8);
  stream_input_t *s = stream_input_open(p);
  TASK_CHECK(s != NULL);
  TASK_CHECK(p->width == 64 && p->height == 64);
  TASK_CHECK(p->subsample == 420 && p->input_bitdepth == 8);
  TASK_CHECK(p->frame_rate > 29.9f && p->frame_rate < 30.1f);
  TASK_CHECK(stream_input_prepare(s, 1) == STREAM_OK);
  TASK_CHECK(frame_matches(stream_input_frame(s, 1), payload + FS8, 1));
  TASK_CHECK(stream_input_prepare(s, 2) == STREAM_EOF);
  stream_input_close(s);
  free(p->infilestr);
  free(p);
  return 0;
}

static int case_y4m_rejections(void)
{
  static const struct { const char *name; const char *data; } bad[] = {
    { "interlaced", "YUV4MPEG2 W64 H64 F30:1 It C420\nFRAME\n" },
    { "pixfmt",     "YUV4MPEG2 W64 H64 F30:1 Ip C422\nFRAME\n" },
  };
  char path[256];
  size_t i;
  for (i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
    tmp_path(path, sizeof(path), bad[i].name);
    write_file(path, (const uint8_t *)bad[i].data, strlen(bad[i].data));
    enc_params *p = base_params(path, 8);
    TASK_CHECK(stream_input_open(p) == NULL);
    free(p->infilestr);
    free(p);
  }
  /* Overlong header line and overlong FRAME marker. */
  char big[STREAM_PARSE_LIMIT + 64];
  size_t n = (size_t)snprintf(big, sizeof(big), "YUV4MPEG2 W64 H64 F30:1 Ip C420 X");
  memset(big + n, 'a', sizeof(big) - n - 2);
  big[sizeof(big) - 2] = '\n'; big[sizeof(big) - 1] = 0;
  tmp_path(path, sizeof(path), "longhdr");
  write_file(path, (uint8_t *)big, strlen(big));
  enc_params *p1 = base_params(path, 8);
  TASK_CHECK(stream_input_open(p1) == NULL);
  free(p1->infilestr); free(p1);

  char fm[STREAM_PARSE_LIMIT + 64];
  n = (size_t)snprintf(fm, sizeof(fm), "YUV4MPEG2 W64 H64 F30:1 Ip C420\nFRAME ");
  memset(fm + n, 'z', sizeof(fm) - n - 2);
  fm[sizeof(fm) - 2] = '\n'; fm[sizeof(fm) - 1] = 0;
  tmp_path(path, sizeof(path), "longframe");
  write_file(path, (uint8_t *)fm, strlen(fm));
  enc_params *p2 = base_params(path, 8);
  stream_input_t *s2 = stream_input_open(p2);
  TASK_CHECK(s2 != NULL);                 /* the header itself is valid */
  TASK_CHECK(stream_input_prepare(s2, 0) == STREAM_ERROR);
  stream_input_close(s2);
  free(p2->infilestr); free(p2);
  return 0;
}

static int case_truncated_plane_rejected(void)
{
  uint8_t raw[FS8];
  gen_frame8(raw, 0);
  struct feed f = spawn_feed(raw, 100, -1);   /* only 100 of 6144 bytes */
  char fdpath[64];
  snprintf(fdpath, sizeof(fdpath), "/dev/fd/%d", f.wr_fd);
  enc_params *p = base_params(fdpath, 8);
  stream_input_t *s = stream_input_open(p);
  TASK_CHECK(s != NULL);
  TASK_CHECK(stream_input_prepare(s, 0) == STREAM_ERROR);
  stream_input_close(s);
  end_feed(&f);
  free(p->infilestr);
  free(p);
  return 0;
}

/* ------------------------------------------------------------------ */
/* StreamReorder: look-ahead window and coding-order delivery          */
/* ------------------------------------------------------------------ */

static int case_window_bounded_and_ordered(void)
{
  /* Same code-to-display tables as the encoder's dyadic reorder. */
  static const int cd1[1] = {0};
  static const int cd2[2] = {1,0};
  static const int cd4[4] = {3,1,0,2};
  static const int cd8[8] = {7,3,1,5,0,2,4,6};
  static const int cd16[16] = {15,7,3,11,1,5,9,13,0,2,4,6,8,10,12,14};
  static const int *const cd[5] = {cd1,cd2,cd4,cd8,cd16};
  static const int nrps[] = {0, 1, 3, 7, 15};
  int idx;
  for (idx = 0; idx < (int)(sizeof(nrps) / sizeof(nrps[0])); ++idx) {
    int nrp = nrps[idx];
    int window = nrp + 2;
    int sub = nrp + 1;
    int log2sub = 0;
    int t = sub; while (t > 1) { t >>= 1; log2sub++; }
    int base = sub;                 /* steady-state anchor display number */
    int total = base + sub;         /* frames 0 .. base+sub-1 are enough */
    uint8_t *raw = (uint8_t *)malloc((size_t)total * FS8);
    int n;
    for (n = 0; n < total; ++n) gen_frame8(raw + n * FS8, n);

    char path[256];
    tmp_path(path, sizeof(path), "reorder");
    write_file(path, raw, (size_t)total * FS8);
    enc_params *p = base_params(path, 8);
    p->num_reorder_pics = nrp;
    stream_input_t *s = stream_input_open(p);
    TASK_CHECK(s != NULL);

    /* Coding order inside one steady sub-GOP, mirroring reorder_frame_offset. */
    int k;
    for (k = 0; k < sub; ++k) {
      int offset = nrp == 0 ? 0 : cd[log2sub][k] - sub + 1;
      int display = base + offset;
      TASK_CHECK(stream_input_prepare(s, display) == STREAM_OK);
      TASK_CHECK(frame_matches(stream_input_frame(s, display),
                               raw + display * FS8, 1));
      TASK_CHECK(stream_input_buffered_frames(s) <= window);
      stream_input_release(s, display);
    }
    stream_input_close(s);
    free(p->infilestr);
    free(p);
    free(raw);
  }
  return 0;
}

static int case_skip_drains_early_frames(void)
{
  uint8_t raw[6 * FS8];
  int n;
  for (n = 0; n < 6; ++n) gen_frame8(raw + n * FS8, n);
  char path[256];
  tmp_path(path, sizeof(path), "skip");
  write_file(path, raw, sizeof(raw));
  enc_params *p = base_params(path, 8);
  p->skip = 2;
  p->num_reorder_pics = 1;
  stream_input_t *s = stream_input_open(p);
  TASK_CHECK(s != NULL);
  /* Preparing the first wanted frame must transparently discard frames 0,1. */
  TASK_CHECK(stream_input_prepare(s, 2) == STREAM_OK);
  TASK_CHECK(frame_matches(stream_input_frame(s, 2), raw + 2 * FS8, 1));
  stream_input_release(s, 2);
  /* Consume the remaining wanted frames in display order, releasing each as
   * the encoder would once it has coded it. */
  int d;
  for (d = 3; d <= 5; ++d) {
    TASK_CHECK(stream_input_prepare(s, d) == STREAM_OK);
    TASK_CHECK(frame_matches(stream_input_frame(s, d), raw + d * FS8, 1));
    stream_input_release(s, d);
  }
  /* The source holds exactly six frames (display 0..5); frame 6 is past EOF. */
  TASK_CHECK(stream_input_prepare(s, 6) == STREAM_EOF);
  stream_input_close(s);
  free(p->infilestr);
  free(p);
  return 0;
}

static int case_window_holds_while_producer_waits(void)
{
  /* Producer sends exactly the look-ahead window then keeps the fd open; the
   * already-sent frames must all be retrievable without blocking. */
  int nrp = 3, window = nrp + 2;
  uint8_t *raw = (uint8_t *)malloc((size_t)window * FS8);
  int n;
  for (n = 0; n < window; ++n) gen_frame8(raw + n * FS8, n);
  struct feed f = spawn_feed(raw, (size_t)window * FS8, (int)((size_t)window * FS8));
  char fdpath[64];
  snprintf(fdpath, sizeof(fdpath), "/dev/fd/%d", f.wr_fd);
  enc_params *p = base_params(fdpath, 8);
  p->num_reorder_pics = nrp;
  stream_input_t *s = stream_input_open(p);
  TASK_CHECK(s != NULL);
  TASK_CHECK(stream_input_prepare(s, window - 1) == STREAM_OK);
  TASK_CHECK(stream_input_buffered_frames(s) == window);
  TASK_CHECK(frame_matches(stream_input_frame(s, window - 1),
                           raw + (window - 1) * FS8, 1));
  stream_input_close(s);
  end_feed(&f);
  free(p->infilestr);
  free(p);
  free(raw);
  return 0;
}

/* ------------------------------------------------------------------ */
/* StreamProcess: end-to-end encoder runs                              */
/* ------------------------------------------------------------------ */

struct proc {
  pid_t pid;
  int in_wr;
  int out_rd;
};

static struct proc spawn_encoder(char *const argv[], int feed_stdin)
{
  struct proc pr;
  int inp[2], outp[2];
  pipe(inp);
  pipe(outp);
  pr.pid = fork();
  if (pr.pid == 0) {
    dup2(inp[0], STDIN_FILENO);
    dup2(outp[1], STDOUT_FILENO);
    close(inp[0]); close(inp[1]); close(outp[0]); close(outp[1]);
    int devnull = open("/dev/null", O_WRONLY);
    dup2(devnull, STDERR_FILENO);
    execv(argv[0], argv);
    _exit(127);
  }
  close(inp[0]);
  close(outp[1]);
  pr.in_wr = inp[1];
  pr.out_rd = outp[0];
  (void)feed_stdin;
  return pr;
}

static void feed_bytes(struct proc *pr, const uint8_t *d, size_t n)
{
  size_t off = 0;
  while (off < n) {
    ssize_t w = write(pr->in_wr, d + off, n - off);
    if (w <= 0) break;
    off += (size_t)w;
  }
}

static int wait_proc(struct proc *pr)
{
  int st;
  close(pr->in_wr);
  waitpid(pr->pid, &st, 0);
  close(pr->out_rd);
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int count_frame_lines(int fd)
{
  char buf[4096];
  int count = 0;
  ssize_t n;
  while ((n = read(fd, buf, sizeof(buf))) > 0) {
    ssize_t i;
    for (i = 0; i < n; ++i)
      if (buf[i] == '\n') count++;
  }
  return count;
}

/* Shared argv builder; caller fills positional paths. */
static void build_argv(char *argv[32], const char *bit, const char *rec,
                       const char *extra_n, const char *extra_skip,
                       const char *nrp, const char *infile)
{
  int i = 0;
  argv[i++] = (char *)encoder_bin();
  argv[i++] = "-stream_input"; argv[i++] = "1";
  argv[i++] = "-if"; argv[i++] = (char *)infile;
  argv[i++] = "-of"; argv[i++] = (char *)bit;
  argv[i++] = "-rf"; argv[i++] = (char *)rec;
  argv[i++] = "-width"; argv[i++] = "64";
  argv[i++] = "-height"; argv[i++] = "64";
  argv[i++] = "-qp"; argv[i++] = "34";
  argv[i++] = "-log2_sb_size"; argv[i++] = "6";
  argv[i++] = "-num_reorder_pics"; argv[i++] = (char *)nrp;
  if (nrp[0] != '0') { argv[i++] = "-max_num_ref"; argv[i++] = "2";
                       argv[i++] = "-dyadic_coding"; argv[i++] = "1"; }
  if (extra_skip) { argv[i++] = "-skip"; argv[i++] = (char *)extra_skip; }
  if (extra_n) { argv[i++] = "-n"; argv[i++] = (char *)extra_n; }
  else { argv[i++] = "-n"; argv[i++] = "600"; }
  argv[i++] = "-snrcalc"; argv[i++] = "0";
  argv[i++] = "-cdef"; argv[i++] = "0";
  argv[i] = NULL;
}

static int case_tail_short_gop(void)
{
  uint8_t raw[5 * FS8];
  int n;
  for (n = 0; n < 5; ++n) gen_frame8(raw + n * FS8, n);
  char bit[256], rec[256];
  tmp_path(bit, sizeof(bit), "tail.bit");
  tmp_path(rec, sizeof(rec), "tail.yuv");
  char *argv[32];
  build_argv(argv, bit, rec, "5", NULL, "3", "-");
  struct proc pr = spawn_encoder(argv, 1);
  feed_bytes(&pr, raw, sizeof(raw));
  int rc = wait_proc(&pr);
  TASK_CHECK(rc == 0);
  size_t rlen;
  uint8_t tmp[1];
  TASK_CHECK(read_file(rec, tmp, 0, &rlen) == 0 || 1);
  FILE *f = fopen(rec, "rb");
  TASK_CHECK(f != NULL);
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fclose(f);
  TASK_CHECK(sz == 5 * FS8);     /* clean boundary EOF, all 5 frames, PPP tail */
  return 0;
}

static int case_skip_n_segment(void)
{
  uint8_t raw[12 * FS8];
  int n;
  for (n = 0; n < 12; ++n) gen_frame8(raw + n * FS8, n);
  char bit[256], rec[256];
  tmp_path(bit, sizeof(bit), "seg.bit");
  tmp_path(rec, sizeof(rec), "seg.yuv");
  char *argv[32];
  build_argv(argv, bit, rec, "4", "2", "3", "-");
  struct proc pr = spawn_encoder(argv, 1);
  feed_bytes(&pr, raw, sizeof(raw));
  int rc = wait_proc(&pr);
  TASK_CHECK(rc == 0);
  FILE *f = fopen(rec, "rb");
  TASK_CHECK(f != NULL);
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fclose(f);
  TASK_CHECK(sz == 4 * FS8);     /* -skip 2 then exactly -n 4 frames */
  return 0;
}

static int case_truncation_nonzero(void)
{
  uint8_t raw[FS8];
  gen_frame8(raw, 0);
  char bit[256], rec[256];
  tmp_path(bit, sizeof(bit), "trunc.bit");
  tmp_path(rec, sizeof(rec), "trunc.yuv");
  char *argv[32];
  build_argv(argv, bit, rec, "9", NULL, "3", "-");
  struct proc pr = spawn_encoder(argv, 1);
  feed_bytes(&pr, raw, 100);    /* half a pixel plane then EOF */
  int rc = wait_proc(&pr);
  TASK_CHECK(rc != 0);
  return 0;
}

static int case_stream_matches_seekable(void)
{
  uint8_t raw[9 * FS8];
  int n;
  for (n = 0; n < 9; ++n) gen_frame8(raw + n * FS8, n);
  char rawpath[256], sbit[256], srec[256], kbit[256], krec[256];
  tmp_path(rawpath, sizeof(rawpath), "eq.yuv");
  tmp_path(sbit, sizeof(sbit), "s.bit");
  tmp_path(srec, sizeof(srec), "s.yuv");
  tmp_path(kbit, sizeof(kbit), "k.bit");
  tmp_path(krec, sizeof(krec), "k.yuv");
  write_file(rawpath, raw, sizeof(raw));

  /* streaming via pipe */
  char *sargv[32];
  build_argv(sargv, sbit, srec, "9", NULL, "3", "-");
  struct proc pr = spawn_encoder(sargv, 1);
  feed_bytes(&pr, raw, sizeof(raw));
  TASK_CHECK(wait_proc(&pr) == 0);

  /* seekable entry point over the same file */
  char *kargv[32];
  build_argv(kargv, kbit, krec, "9", NULL, "3", rawpath);
  kargv[2] = "0";                          /* disable -stream_input */
  pid_t pid = fork();
  if (pid == 0) {
    int devnull = open("/dev/null", O_WRONLY);
    dup2(devnull, STDOUT_FILENO); dup2(devnull, STDERR_FILENO);
    execv(kargv[0], kargv);
    _exit(127);
  }
  int st; waitpid(pid, &st, 0);
  TASK_CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);

  TASK_CHECK(files_equal(sbit, kbit));
  TASK_CHECK(files_equal(srec, krec));
  return 0;
}

static int case_10bit_y4m_raw_parity(void)
{
  int frames = 6;
  uint8_t *raw = (uint8_t *)malloc((size_t)frames * FS10);
  int n;
  for (n = 0; n < frames; ++n) gen_frame10(raw + n * FS10, n);

  uint8_t *y4m = (uint8_t *)malloc(64 + (size_t)frames * (16 + FS10));
  size_t len = 0;
  const char hdr[] = "YUV4MPEG2 W64 H64 F30:1 Ip C420p10\n";
  memcpy(y4m, hdr, sizeof(hdr) - 1); len += sizeof(hdr) - 1;
  for (n = 0; n < frames; ++n) {
    const char m[] = "FRAME\n";
    memcpy(y4m + len, m, sizeof(m) - 1); len += sizeof(m) - 1;
    memcpy(y4m + len, raw + n * FS10, FS10); len += FS10;
  }
  char rawp[256], y4mp[256], rbit[256], rrec[256], ybit[256], yrec[256];
  tmp_path(rawp, sizeof(rawp), "r10.yuv");
  tmp_path(y4mp, sizeof(y4mp), "f10.y4m");
  tmp_path(rbit, sizeof(rbit), "r10.bit");
  tmp_path(rrec, sizeof(rrec), "r10.yuv");
  tmp_path(ybit, sizeof(ybit), "y10.bit");
  tmp_path(yrec, sizeof(yrec), "y10.yuv");
  write_file(rawp, raw, (size_t)frames * FS10);
  write_file(y4mp, y4m, len);

  const char *common[32];
  int c = 0;
  common[c++] = encoder_bin();
  /* raw 10-bit through the stream entry */
  pid_t p1 = fork();
  if (p1 == 0) {
    int inp[2]; pipe(inp);
    pid_t w = fork();
    if (w == 0) { close(inp[0]); { size_t o=0; while(o<(size_t)frames*FS10){ssize_t z=write(inp[1],raw+o,(size_t)frames*FS10-o); if(z<=0)break; o+=z;} } close(inp[1]); _exit(0); }
    dup2(inp[0], STDIN_FILENO); close(inp[0]); close(inp[1]);
    int dn = open("/dev/null", O_WRONLY); dup2(dn, STDOUT_FILENO); dup2(dn, STDERR_FILENO);
    execl(encoder_bin(), encoder_bin(), "-stream_input","1","-if","-","-of",rbit,"-rf",rrec,
          "-width","64","-height","64","-n","6","-qp","30","-log2_sb_size","6",
          "-num_reorder_pics","3","-max_num_ref","2","-dyadic_coding","1",
          "-snrcalc","0","-cdef","0","-input_bitdepth","10","-bitdepth","10",(char*)NULL);
    _exit(127);
  }
  int st1; waitpid(p1, &st1, 0);
  TASK_CHECK(WIFEXITED(st1) && WEXITSTATUS(st1) == 0);

  /* Y4M 10-bit through the stream entry (geometry from header) */
  pid_t p2 = fork();
  if (p2 == 0) {
    int inp[2]; pipe(inp);
    pid_t w = fork();
    if (w == 0) { close(inp[0]); { size_t o=0; while(o<len){ssize_t z=write(inp[1],y4m+o,len-o); if(z<=0)break; o+=z;} } close(inp[1]); _exit(0); }
    dup2(inp[0], STDIN_FILENO); close(inp[0]); close(inp[1]);
    int dn = open("/dev/null", O_WRONLY); dup2(dn, STDOUT_FILENO); dup2(dn, STDERR_FILENO);
    execl(encoder_bin(), encoder_bin(), "-stream_input","1","-if","-","-of",ybit,"-rf",yrec,
          "-n","6","-qp","30","-log2_sb_size","6",
          "-num_reorder_pics","3","-max_num_ref","2","-dyadic_coding","1",
          "-snrcalc","0","-cdef","0","-input_bitdepth","10","-bitdepth","10",(char*)NULL);
    _exit(127);
  }
  int st2; waitpid(p2, &st2, 0);
  TASK_CHECK(WIFEXITED(st2) && WEXITSTATUS(st2) == 0);

  TASK_CHECK(files_equal(rrec, yrec));
  free(raw); free(y4m);
  return 0;
}

static int case_handshake_progress_before_more_frames(void)
{
  int nrp = 3, window = nrp + 2, total = 12;
  uint8_t *raw = (uint8_t *)malloc((size_t)total * FS8);
  int n;
  for (n = 0; n < total; ++n) gen_frame8(raw + n * FS8, n);

  char bit[256], rec[256];
  tmp_path(bit, sizeof(bit), "hs.bit");
  tmp_path(rec, sizeof(rec), "hs.yuv");
  char *argv[32];
  build_argv(argv, bit, rec, "12", NULL, "3", "-");
  struct proc pr = spawn_encoder(argv, 1);

  /* Send only the first look-ahead window and keep the write end open. */
  feed_bytes(&pr, raw, (size_t)window * FS8);

  /* The encoder must emit a per-frame stdout record (real progress) before
   * any further frame is sent. */
  int progress = 0;
  fd_set rfds;
  struct timeval tv;
  FD_ZERO(&rfds);
  FD_SET(pr.out_rd, &rfds);
  tv.tv_sec = 10; tv.tv_usec = 0;
  if (select(pr.out_rd + 1, &rfds, NULL, NULL, &tv) > 0) {
    char b[256];
    ssize_t r = read(pr.out_rd, b, sizeof(b) - 1);
    if (r > 0) {
      b[r] = 0;
      if (strstr(b, " I ") || strstr(b, " P ") || strstr(b, " B "))
        progress = 1;
    }
  }
  TASK_CHECK(progress);

  /* Now deliver the rest and confirm a clean, complete encode. */
  feed_bytes(&pr, raw + (size_t)window * FS8, (size_t)(total - window) * FS8);
  int rc = wait_proc(&pr);
  TASK_CHECK(rc == 0);
  FILE *f = fopen(rec, "rb");
  TASK_CHECK(f != NULL);
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fclose(f);
  TASK_CHECK(sz == total * FS8);
  free(raw);
  return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
  { "StreamInput",   "raw_pipe_pixels",            case_raw_pipe_pixels },
  { "StreamInput",   "raw_first_byte_preserved",   case_raw_first_byte_preserved },
  { "StreamInput",   "y4m_geometry_and_labels",    case_y4m_geometry_and_labels },
  { "StreamInput",   "y4m_rejections",             case_y4m_rejections },
  { "StreamInput",   "truncated_plane_rejected",   case_truncated_plane_rejected },

  { "StreamReorder", "window_bounded_and_ordered", case_window_bounded_and_ordered },
  { "StreamReorder", "skip_drains_early_frames",   case_skip_drains_early_frames },
  { "StreamReorder", "window_holds_while_waiting", case_window_holds_while_producer_waits },

  { "StreamProcess", "tail_short_gop",             case_tail_short_gop },
  { "StreamProcess", "skip_n_segment",             case_skip_n_segment },
  { "StreamProcess", "truncation_nonzero",         case_truncation_nonzero },
  { "StreamProcess", "stream_matches_seekable",    case_stream_matches_seekable },
  { "StreamProcess", "bit_depth10_parity",         case_10bit_y4m_raw_parity },
  { "StreamProcess", "handshake_progress",         case_handshake_progress_before_more_frames },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

/* Create the scratch directory once before any case runs. */
static void __attribute__((constructor)) init_tmpdir(void)
{
  make_tmpdir();
}
