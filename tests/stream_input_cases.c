/*
Tests for the -stream_input mode of Thorenc.

  StreamInput   - unit tests of the streaming reader (enc/input_stream.c)
  StreamReorder - display-order lookahead and B-frame reordering,
                 bit-exact against the seekable file entry
  StreamProcess - end-to-end process behaviour: producer/encoder
                 handshake, GOP tail, -skip/-n segments, truncation,
                 FIFO input and 10 bit Y4M consistency

Pipe-based tests use POSIX (fork/exec/pipe/wait); everything is plain C
plus the in-repo code.
*/

#include "task_support/check.h"
#include "enc/input_stream.h"
#include "common/types.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Small utilities                                                     */
/* ------------------------------------------------------------------ */

static const char *encoder_path(void)
{
  if (access(".task-build/Thorenc", X_OK) == 0) return ".task-build/Thorenc";
  return "build/Thorenc";
}

static const char *decoder_path(void)
{
  if (access(".task-build/Thordec", X_OK) == 0) return ".task-build/Thordec";
  return "build/Thordec";
}

static char g_dir[512];
static char g_files[64][600];
static int g_nfiles;

static int make_test_dir(const char *name)
{
  const char *base = ".task-build";
  int attempt;
  if (access(base, W_OK) != 0)
    base = "/tmp";
  for (attempt = 0; attempt < 100; attempt++)
  {
    snprintf(g_dir, sizeof(g_dir), "%s/stream-test-%s-%ld-%d", base, name, (long)getpid(), attempt);
    if (mkdir(g_dir, 0755) == 0)
    {
      g_nfiles = 0;
      return 0;
    }
    if (errno != EEXIST)
      return -1;
  }
  return -1;
}

/* Register and return a path inside the test dir. */
static char *test_path(const char *name)
{
  char *p;
  if (g_nfiles >= 64)
    return NULL;
  p = g_files[g_nfiles++];
  snprintf(p, sizeof(g_files[0]), "%s/%s", g_dir, name);
  return p;
}

static void cleanup_test_dir(void)
{
  int i;
  for (i = 0; i < g_nfiles; i++)
    unlink(g_files[i]);
  rmdir(g_dir);
}

static int write_file(const char *path, const void *data, size_t len)
{
  FILE *f = fopen(path, "wb");
  if (!f)
    return -1;
  if (len && fwrite(data, 1, len, f) != len)
  {
    fclose(f);
    return -1;
  }
  return fclose(f) != 0 ? -1 : 0;
}

static int files_equal(const char *a, const char *b)
{
  FILE *fa = fopen(a, "rb");
  FILE *fb = fopen(b, "rb");
  int eq = 1;
  if (!fa || !fb)
  {
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return 0;
  }
  for (;;)
  {
    int ca = fgetc(fa);
    int cb = fgetc(fb);
    if (ca != cb)
    {
      eq = 0;
      break;
    }
    if (ca == EOF)
      break;
  }
  fclose(fa);
  fclose(fb);
  return eq;
}

static int write_all(int fd, const unsigned char *buf, size_t len)
{
  size_t off = 0;
  while (off < len)
  {
    ssize_t w = write(fd, buf + off, len - off);
    if (w < 0)
    {
      if (errno == EINTR)
        continue;
      return -1;
    }
    off += (size_t)w;
  }
  return 0;
}

/* ------------------------------------------------------------------ */
/* Frame generators (same pattern as task_support/fixture.c)           */
/* ------------------------------------------------------------------ */

static void gen_frame_8(uint8_t *dst, int w, int h, int n)
{
  int x, y, p;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++)
      *dst++ = (uint8_t)(x * 3 + y * 2 + n * 17 + (x > n * 3 && x < n * 3 + 12 ? 40 : 0));
  for (p = 0; p < 2; p++)
    for (y = 0; y < h / 2; y++)
      for (x = 0; x < w / 2; x++)
        *dst++ = (uint8_t)(96 + p * 40 + n * 2);
}

static void gen_frame_10le(uint8_t *dst, int w, int h, int n)
{
  int x, y, p;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++)
    {
      int v = (x * 5 + y * 3 + n * 29) & 1023;
      *dst++ = (uint8_t)(v & 255);
      *dst++ = (uint8_t)(v >> 8);
    }
  for (p = 0; p < 2; p++)
    for (y = 0; y < h / 2; y++)
      for (x = 0; x < w / 2; x++)
      {
        int v = (512 - p * 112 + n * 3) & 1023;
        *dst++ = (uint8_t)(v & 255);
        *dst++ = (uint8_t)(v >> 8);
      }
}

static int check_slot_8(yuv_frame_t *f, int w, int h, int n)
{
  int x, y, p, ok = 1;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++)
    {
      uint8_t e = (uint8_t)(x * 3 + y * 2 + n * 17 + (x > n * 3 && x < n * 3 + 12 ? 40 : 0));
      if (f->y[y * f->stride_y + x] != e)
        ok = 0;
    }
  for (p = 0; p < 2; p++)
  {
    uint8_t *pl = p ? f->v : f->u;
    for (y = 0; y < h / 2; y++)
      for (x = 0; x < w / 2; x++)
        if (pl[y * f->stride_c + x] != (uint8_t)(96 + p * 40 + n * 2))
          ok = 0;
  }
  return ok;
}

static input_stream_info_t mk_info(int w, int h, int sub, int ibd, int fbd)
{
  input_stream_info_t info;
  memset(&info, 0, sizeof(info));
  info.width = w;
  info.height = h;
  info.frame_rate = 30.0f;
  info.subsample = sub;
  info.input_bitdepth = ibd;
  info.frame_bitdepth = fbd;
  info.aspectnum = 1;
  info.aspectden = 1;
  return info;
}

/* Feed the reader from a real pipe; len must stay below the pipe
   capacity so the writer cannot block. */
static input_stream_t *stream_from_bytes(const uint8_t *data, size_t len)
{
  int fds[2];
  FILE *f;
  if (pipe(fds) != 0)
    return NULL;
  if (len && write_all(fds[1], data, len) != 0)
  {
    close(fds[0]);
    close(fds[1]);
    return NULL;
  }
  close(fds[1]);
  f = fdopen(fds[0], "rb");
  if (!f)
  {
    close(fds[0]);
    return NULL;
  }
  return input_stream_wrap(f);
}

/* ------------------------------------------------------------------ */
/* Process helpers                                                     */
/* ------------------------------------------------------------------ */

typedef struct
{
  char *argv[48];
  int argc;
  char nums[16][24];
  int nnums;
} cmd_t;

static void cmd_init(cmd_t *c, const char *bin)
{
  c->argc = 0;
  c->nnums = 0;
  c->argv[c->argc++] = (char *)bin;
}

static void cmd_arg(cmd_t *c, const char *a)
{
  c->argv[c->argc++] = (char *)a;
}

static void cmd_argi(cmd_t *c, int v)
{
  snprintf(c->nums[c->nnums], sizeof(c->nums[0]), "%d", v);
  c->argv[c->argc++] = c->nums[c->nnums++];
}

static pid_t cmd_spawn(cmd_t *c, int *stdin_wr, int stdout_fd, int stderr_fd)
{
  int fds[2] = { -1, -1 };
  pid_t pid;
  if (stdin_wr && pipe(fds) != 0)
    return -1;
  pid = fork();
  if (pid == 0)
  {
    if (stdin_wr)
    {
      dup2(fds[0], STDIN_FILENO);
      close(fds[0]);
      close(fds[1]);
    }
    if (stdout_fd >= 0)
      dup2(stdout_fd, STDOUT_FILENO);
    if (stderr_fd >= 0)
      dup2(stderr_fd, STDERR_FILENO);
    c->argv[c->argc] = NULL;
    execv(c->argv[0], c->argv);
    _exit(127);
  }
  if (stdin_wr)
  {
    close(fds[0]);
    *stdin_wr = fds[1];
  }
  return pid;
}

/* Wait for a child with a timeout; returns the exit status or -1 on
   timeout (child is killed then). */
static int wait_pid(pid_t pid, int timeout_ms)
{
  int status = 0;
  int waited = 0;
  for (;;)
  {
    pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid)
      return status;
    if (r < 0)
      return -1;
    if (waited >= timeout_ms)
    {
      kill(pid, SIGKILL);
      waitpid(pid, &status, 0);
      return -1;
    }
    usleep(5000);
    waited += 5;
  }
}

static int exit_ok(int status)
{
  return status >= 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

/* Run the encoder.  input_path NULL means "-if -" with pipe_data fed
   through a pipe.  Returns the child exit status. */
static int run_encode(const char *bit_out, const char *log_out, const char *recon_out,
                      int stream_mode, const char *input_path,
                      const uint8_t *pipe_data, size_t pipe_len,
                      int w, int h, int n, int skip, int nrp, int dyadic,
                      int input_bitdepth, int bitdepth)
{
  cmd_t c;
  int logfd, wr = -1;
  pid_t pid;
  int status;

  cmd_init(&c, encoder_path());
  if (stream_mode)
  {
    cmd_arg(&c, "-stream_input");
    cmd_arg(&c, "1");
  }
  cmd_arg(&c, "-if");
  cmd_arg(&c, input_path ? input_path : "-");
  cmd_arg(&c, "-of");
  cmd_arg(&c, bit_out);
  if (recon_out)
  {
    cmd_arg(&c, "-rf");
    cmd_arg(&c, recon_out);
  }
  cmd_arg(&c, "-width");
  cmd_argi(&c, w);
  cmd_arg(&c, "-height");
  cmd_argi(&c, h);
  cmd_arg(&c, "-n");
  cmd_argi(&c, n);
  cmd_arg(&c, "-skip");
  cmd_argi(&c, skip);
  cmd_arg(&c, "-qp");
  cmd_argi(&c, 34);
  cmd_arg(&c, "-log2_sb_size");
  cmd_argi(&c, 6);
  cmd_arg(&c, "-num_reorder_pics");
  cmd_argi(&c, nrp);
  cmd_arg(&c, "-max_num_ref");
  cmd_argi(&c, 2);
  cmd_arg(&c, "-dyadic_coding");
  cmd_argi(&c, dyadic);
  cmd_arg(&c, "-snrcalc");
  cmd_argi(&c, 0);
  cmd_arg(&c, "-cdef");
  cmd_argi(&c, 0);
  if (input_bitdepth != 8)
  {
    cmd_arg(&c, "-input_bitdepth");
    cmd_argi(&c, input_bitdepth);
  }
  if (bitdepth != 8)
  {
    cmd_arg(&c, "-bitdepth");
    cmd_argi(&c, bitdepth);
  }

  logfd = open(log_out, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (logfd < 0)
    return -1;
  pid = cmd_spawn(&c, pipe_data ? &wr : NULL, logfd, logfd);
  close(logfd);
  if (pid < 0)
    return -1;
  if (pipe_data)
  {
    /* SIGPIPE is ignored by the caller; a short write just means the
       encoder stopped reading (e.g. -n reached or a fatal error). */
    write_all(wr, pipe_data, pipe_len);
    close(wr);
  }
  status = wait_pid(pid, 120000);
  return status;
}

/* Extract the per-frame picture types from an encoder log, in coding
   order, as a NUL-terminated string like "IPBBBP". */
static int read_frame_types(const char *path, char *out, int cap)
{
  FILE *f = fopen(path, "r");
  char line[512];
  int n = 0;
  if (!f)
    return -1;
  while (fgets(line, sizeof(line), f))
  {
    int v;
    char t;
    if (sscanf(line, " %d %c", &v, &t) == 2 && (t == 'I' || t == 'P' || t == 'B'))
    {
      if (n < cap - 1)
        out[n++] = t;
    }
  }
  fclose(f);
  out[n] = 0;
  return n;
}

/* ------------------------------------------------------------------ */
/* StreamInput: unit tests of the reader                               */
/* ------------------------------------------------------------------ */

/* Raw stream: probe must not eat leading pixels, frames arrive whole,
   clean EOF on a frame boundary. */
static int case_raw_probe_and_frames(void)
{
  enum { W = 16, H = 16, NF = 3, FS = W * H * 3 / 2 };
  uint8_t buf[NF * FS];
  input_stream_info_t info;
  input_stream_t *is;
  yuv_frame_t *f0;
  int n;

  for (n = 0; n < NF; n++)
    gen_frame_8(buf + n * FS, W, H, n);

  is = stream_from_bytes(buf, sizeof(buf));
  TASK_CHECK(is != NULL);
  TASK_CHECK(input_stream_is_y4m(is) == 0);

  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_configure(is, &info, 8, 3) == 0);

  TASK_CHECK(input_stream_ensure(is, 0) == 1);
  f0 = (yuv_frame_t *)input_stream_frame(is, 0);
  TASK_CHECK(f0 != NULL);
  /* The very first bytes of the stream were probed for the Y4M magic;
     they are pixels and must have been preserved. */
  TASK_CHECK(f0->y[0] == (uint8_t)(0 * 3 + 0 * 2 + 0 * 17));
  TASK_CHECK(check_slot_8(f0, W, H, 0));

  TASK_CHECK(input_stream_ensure(is, 2) == 1);
  TASK_CHECK(check_slot_8((yuv_frame_t *)input_stream_frame(is, 1), W, H, 1));
  TASK_CHECK(check_slot_8((yuv_frame_t *)input_stream_frame(is, 2), W, H, 2));

  /* EOF exactly on a complete-frame boundary: normal end. */
  TASK_CHECK(input_stream_ensure(is, 3) == 0);
  TASK_CHECK(input_stream_frames_read(is) == NF);

  input_stream_close(is);
  return 0;
}

/* Y4M stream: header tags, X extensions and variable-length FRAME tags. */
static int case_y4m_header_and_tags(void)
{
  enum { W = 16, H = 16, NF = 3, FS = W * H * 3 / 2 };
  static uint8_t buf[8192];
  size_t len = 0;
  input_stream_info_t info;
  input_stream_t *is;
  char tag[600];
  int n;

  len += snprintf((char *)buf + len, sizeof(buf) - len,
                  "YUV4MPEG2 W16 H16 F25:1 Ip A1:1 C420jpeg Xcomment=stream Xpad=%.*s\n",
                  180, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
  for (n = 0; n < NF; n++)
  {
    int tlen;
    if (n == 0)
      tlen = snprintf(tag, sizeof(tag), "FRAME\n");
    else if (n == 1)
      tlen = snprintf(tag, sizeof(tag), "FRAME idx=1\n");
    else
      tlen = snprintf(tag, sizeof(tag), "FRAME idx=2 note=variable-length-tags-are-ignored pad=%.*s\n",
                      300, "yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy");
    memcpy(buf + len, tag, (size_t)tlen);
    len += (size_t)tlen;
    gen_frame_8(buf + len, W, H, n);
    len += FS;
  }

  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  TASK_CHECK(input_stream_is_y4m(is) == 1);

  info = mk_info(999, 888, 444, 8, 8); /* must be overridden by the header */
  TASK_CHECK(input_stream_parse_header(is, &info) == 0);
  TASK_CHECK(info.width == W);
  TASK_CHECK(info.height == H);
  TASK_CHECK(info.frame_rate == 25.0f);
  TASK_CHECK(info.subsample == 420);
  TASK_CHECK(info.input_bitdepth == 8);
  TASK_CHECK(info.aspectnum == 1 && info.aspectden == 1);

  TASK_CHECK(input_stream_configure(is, &info, 8, 3) == 0);
  TASK_CHECK(input_stream_ensure(is, 2) == 1);
  for (n = 0; n < NF; n++)
    TASK_CHECK(check_slot_8((yuv_frame_t *)input_stream_frame(is, n), W, H, n));
  TASK_CHECK(input_stream_ensure(is, 3) == 0);

  input_stream_close(is);
  return 0;
}

/* 10 bit little-endian Y4M must give the same pixels as the equivalent
   raw 10 bit stream. */
static int case_y4m_p10_matches_raw(void)
{
  enum { W = 16, H = 16, NF = 2, FS = W * H * 3 / 2 * 2 };
  static uint8_t pix[NF * FS];
  static uint8_t y4m[4096];
  size_t ylen = 0;
  input_stream_info_t info;
  input_stream_t *is_y4m, *is_raw;
  yuv_frame_t *a, *b;
  int n;

  for (n = 0; n < NF; n++)
    gen_frame_10le(pix + n * FS, W, H, n);

  ylen += snprintf((char *)y4m + ylen, sizeof(y4m) - ylen,
                   "YUV4MPEG2 W16 H16 F30:1 Ip A1:1 C420p10\n");
  for (n = 0; n < NF; n++)
  {
    memcpy(y4m + ylen, "FRAME\n", 6);
    ylen += 6;
    memcpy(y4m + ylen, pix + n * FS, FS);
    ylen += FS;
  }

  is_y4m = stream_from_bytes(y4m, ylen);
  TASK_CHECK(is_y4m != NULL);
  TASK_CHECK(input_stream_is_y4m(is_y4m) == 1);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is_y4m, &info) == 0);
  TASK_CHECK(info.input_bitdepth == 10);
  TASK_CHECK(info.frame_bitdepth == 16);
  TASK_CHECK(info.subsample == 420);
  TASK_CHECK(input_stream_configure(is_y4m, &info, 10, 2) == 0);
  TASK_CHECK(input_stream_ensure(is_y4m, NF - 1) == 1);

  is_raw = stream_from_bytes(pix, sizeof(pix));
  TASK_CHECK(is_raw != NULL);
  TASK_CHECK(input_stream_is_y4m(is_raw) == 0);
  info = mk_info(W, H, 420, 10, 16);
  TASK_CHECK(input_stream_configure(is_raw, &info, 10, 2) == 0);
  TASK_CHECK(input_stream_ensure(is_raw, NF - 1) == 1);

  for (n = 0; n < NF; n++)
  {
    a = (yuv_frame_t *)input_stream_frame(is_y4m, n);
    b = (yuv_frame_t *)input_stream_frame(is_raw, n);
    TASK_CHECK(a != NULL && b != NULL);
    TASK_CHECK(memcmp(a->y, b->y, (size_t)H * (size_t)a->stride_y * 2) == 0);
    TASK_CHECK(memcmp(a->u, b->u, (size_t)(H / 2) * (size_t)a->stride_c * 2) == 0);
    TASK_CHECK(memcmp(a->v, b->v, (size_t)(H / 2) * (size_t)a->stride_c * 2) == 0);
  }
  /* Spot-check actual sample values (little-endian 10 bit). */
  a = (yuv_frame_t *)input_stream_frame(is_y4m, 0);
  TASK_CHECK(((uint16_t *)a->y)[3] == (3 * 5 + 0 * 3 + 0 * 29));
  TASK_CHECK(((uint16_t *)a->y)[a->stride_y + 2] == (2 * 5 + 1 * 3));
  TASK_CHECK(((uint16_t *)a->u)[0] == 512);
  TASK_CHECK(((uint16_t *)a->v)[0] == (512 - 112));

  input_stream_close(is_y4m);
  input_stream_close(is_raw);
  return 0;
}

/* Malformed headers, FRAME markers and truncated frames must be
   reported, never silently encoded. */
static int case_header_and_frame_errors(void)
{
  enum { W = 16, H = 16, FS = W * H * 3 / 2 };
  static uint8_t buf[16384];
  size_t len;
  input_stream_info_t info;
  input_stream_t *is;
  int i;

  /* Unknown pixel format */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 C444\n");
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL && input_stream_is_y4m(is) == 1);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) != 0);
  input_stream_close(is);

  /* Interlaced input is rejected */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 It C420\n");
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) != 0);
  input_stream_close(is);

  /* Header longer than 4096 bytes */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 Xpad=");
  memset(buf + len, 'q', 5000);
  len += 5000;
  buf[len++] = '\n';
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) != 0);
  input_stream_close(is);

  /* Truncated header (EOF before the newline) */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H");
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) != 0);
  input_stream_close(is);

  /* FRAME line longer than 4096 bytes */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 C420\nFRAME ");
  memset(buf + len, 't', 5000);
  len += 5000;
  buf[len++] = '\n';
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) == 0);
  TASK_CHECK(input_stream_configure(is, &info, 8, 2) == 0);
  TASK_CHECK(input_stream_ensure(is, 0) == -1);
  input_stream_close(is);

  /* Bad FRAME marker */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 C420\nFRAMEX\n");
  gen_frame_8(buf + len, W, H, 0);
  len += FS;
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) == 0);
  TASK_CHECK(input_stream_configure(is, &info, 8, 2) == 0);
  TASK_CHECK(input_stream_ensure(is, 0) == -1);
  input_stream_close(is);

  /* Truncated FRAME line */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 C420\nFRA");
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) == 0);
  TASK_CHECK(input_stream_configure(is, &info, 8, 2) == 0);
  TASK_CHECK(input_stream_ensure(is, 0) == -1);
  input_stream_close(is);

  /* FRAME marker followed by half a pixel plane */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 C420\nFRAME\n");
  memset(buf + len, 77, 100);
  len += 100;
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) == 0);
  TASK_CHECK(input_stream_configure(is, &info, 8, 2) == 0);
  TASK_CHECK(input_stream_ensure(is, 0) == -1);
  input_stream_close(is);

  /* Raw stream truncated halfway through the second frame */
  for (i = 0; i < 2; i++)
    gen_frame_8(buf + i * FS, W, H, i);
  is = stream_from_bytes(buf, FS + 100);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_configure(is, &info, 8, 2) == 0);
  TASK_CHECK(input_stream_ensure(is, 0) == 1);
  TASK_CHECK(input_stream_ensure(is, 1) == -1);
  input_stream_close(is);

  /* Empty raw stream: zero frames, clean end */
  is = stream_from_bytes(buf, 0);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_configure(is, &info, 8, 2) == 0);
  TASK_CHECK(input_stream_ensure(is, 0) == 0);
  input_stream_close(is);

  /* Y4M stream ending cleanly right after a complete frame */
  len = snprintf((char *)buf, sizeof(buf), "YUV4MPEG2 W16 H16 C420\nFRAME\n");
  gen_frame_8(buf + len, W, H, 0);
  len += FS;
  is = stream_from_bytes(buf, len);
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) == 0);
  TASK_CHECK(input_stream_configure(is, &info, 8, 2) == 0);
  TASK_CHECK(input_stream_ensure(is, 0) == 1);
  TASK_CHECK(input_stream_ensure(is, 1) == 0);
  input_stream_close(is);

  return 0;
}

/* Header and frames arriving in small pieces must be reassembled. */
static int case_chunked_delivery(void)
{
  enum { W = 16, H = 16, NF = 3, FS = W * H * 3 / 2 };
  static uint8_t buf[8192];
  size_t len = 0;
  int fds[2];
  pid_t pid;
  input_stream_info_t info;
  input_stream_t *is;
  FILE *f;
  int n, status;

  len += snprintf((char *)buf + len, sizeof(buf) - len, "YUV4MPEG2 W16 H16 F30:1 Ip C420\n");
  for (n = 0; n < NF; n++)
  {
    memcpy(buf + len, "FRAME\n", 6);
    len += 6;
    gen_frame_8(buf + len, W, H, n);
    len += FS;
  }

  TASK_CHECK(pipe(fds) == 0);
  pid = fork();
  TASK_CHECK(pid >= 0);
  if (pid == 0)
  {
    /* Child: drip-feed the stream in 7 byte chunks */
    size_t off = 0;
    close(fds[0]);
    while (off < len)
    {
      size_t c = len - off < 7 ? len - off : 7;
      if (write_all(fds[1], buf + off, c) != 0)
        _exit(1);
      off += c;
    }
    close(fds[1]);
    _exit(0);
  }

  close(fds[1]);
  f = fdopen(fds[0], "rb");
  TASK_CHECK(f != NULL);
  is = input_stream_wrap(f);
  TASK_CHECK(is != NULL);
  TASK_CHECK(input_stream_is_y4m(is) == 1);
  info = mk_info(W, H, 420, 8, 8);
  TASK_CHECK(input_stream_parse_header(is, &info) == 0);
  TASK_CHECK(info.width == W && info.height == H);
  TASK_CHECK(input_stream_configure(is, &info, 8, 3) == 0);
  TASK_CHECK(input_stream_ensure(is, NF - 1) == 1);
  for (n = 0; n < NF; n++)
    TASK_CHECK(check_slot_8((yuv_frame_t *)input_stream_frame(is, n), W, H, n));
  TASK_CHECK(input_stream_ensure(is, NF) == 0);
  input_stream_close(is);

  TASK_CHECK(waitpid(pid, &status, 0) == pid);
  TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  return 0;
}

/* ------------------------------------------------------------------ */
/* StreamReorder: reordering and lookahead window                      */
/* ------------------------------------------------------------------ */

/* For every supported reorder depth the stream entry must produce a
   bitstream identical to the seekable file entry. */
static int case_reorder_bitexact(void)
{
  enum { W = 64, H = 64, NF = 20, FS = W * H * 3 / 2 };
  static const int nrp_values[5] = { 0, 1, 3, 7, 15 };
  static uint8_t frames[NF * FS];
  char *input;
  int n, r, d;

  TASK_CHECK(make_test_dir("reorder") == 0);
  for (n = 0; n < NF; n++)
    gen_frame_8(frames + n * FS, W, H, n);
  input = test_path("input.yuv");
  TASK_CHECK(write_file(input, frames, sizeof(frames)) == 0);

  for (r = 0; r < 5; r++)
    for (d = 0; d < 2; d++)
    {
      char tag[32];
      char *fb, *sb, *fl, *sl;
      int st_f, st_s;
      snprintf(tag, sizeof(tag), "r%d-d%d", nrp_values[r], d);
      fb = test_path(tag);  strcat(fb, ".bit");
      fl = test_path(tag);  strcat(fl, ".log");
      sb = test_path(tag);  strcat(sb, ".stream.bit");
      sl = test_path(tag);  strcat(sl, ".stream.log");

      st_f = run_encode(fb, fl, NULL, 0, input, NULL, 0, W, H, NF, 0, nrp_values[r], d, 8, 8);
      TASK_CHECK(exit_ok(st_f));
      st_s = run_encode(sb, sl, NULL, 1, input, NULL, 0, W, H, NF, 0, nrp_values[r], d, 8, 8);
      TASK_CHECK(exit_ok(st_s));
      TASK_CHECK(files_equal(fb, sb));
    }

  cleanup_test_dir();
  return 0;
}

/* The lookahead window recycles its num_reorder_pics+2 slots without
   corrupting frames that are still needed. */
static int case_window_ring_recycle(void)
{
  enum { W = 16, H = 16, NF = 9, FS = W * H * 3 / 2 };
  uint8_t buf[NF * FS];
  input_stream_info_t info;
  input_stream_t *is;
  int n;

  for (n = 0; n < NF; n++)
    gen_frame_8(buf + n * FS, W, H, n);
  is = stream_from_bytes(buf, sizeof(buf));
  TASK_CHECK(is != NULL);
  info = mk_info(W, H, 420, 8, 8);
  /* num_reorder_pics = 3 -> window of 5 slots */
  TASK_CHECK(input_stream_configure(is, &info, 8, 5) == 0);

  TASK_CHECK(input_stream_ensure(is, 0) == 1);
  TASK_CHECK(check_slot_8((yuv_frame_t *)input_stream_frame(is, 0), W, H, 0));

  TASK_CHECK(input_stream_ensure(is, 4) == 1);
  for (n = 1; n <= 4; n++)
    TASK_CHECK(check_slot_8((yuv_frame_t *)input_stream_frame(is, n), W, H, n));

  TASK_CHECK(input_stream_ensure(is, 8) == 1);
  for (n = 5; n <= 8; n++)
    TASK_CHECK(check_slot_8((yuv_frame_t *)input_stream_frame(is, n), W, H, n));

  /* Frames that fell out of the window are gone, recent ones stay. */
  TASK_CHECK(input_stream_frame(is, 3) == NULL);
  TASK_CHECK(input_stream_frame(is, 4) != NULL);
  TASK_CHECK(input_stream_frames_read(is) == NF);

  input_stream_close(is);
  return 0;
}

/* Reconstructed output in display order must match between the two
   entries and against the decoder output. */
static int case_display_order_recon(void)
{
  enum { W = 64, H = 64, NF = 9, FS = W * H * 3 / 2 };
  static uint8_t frames[NF * FS];
  char *input, *fb, *sb, *fr, *sr, *dec, *fl, *sl;
  int st, n;
  cmd_t c;
  int logfd;
  pid_t pid;

  TASK_CHECK(make_test_dir("recon") == 0);
  for (n = 0; n < NF; n++)
    gen_frame_8(frames + n * FS, W, H, n);
  input = test_path("input.yuv");
  TASK_CHECK(write_file(input, frames, sizeof(frames)) == 0);

  fb = test_path("file.bit");
  fl = test_path("file.log");
  fr = test_path("file.recon.yuv");
  sb = test_path("stream.bit");
  sl = test_path("stream.log");
  sr = test_path("stream.recon.yuv");
  dec = test_path("decoded.yuv");

  st = run_encode(fb, fl, fr, 0, input, NULL, 0, W, H, NF, 0, 3, 1, 8, 8);
  TASK_CHECK(exit_ok(st));
  st = run_encode(sb, sl, sr, 1, input, NULL, 0, W, H, NF, 0, 3, 1, 8, 8);
  TASK_CHECK(exit_ok(st));

  TASK_CHECK(files_equal(fb, sb));
  TASK_CHECK(files_equal(fr, sr));

  /* Decode the stream-produced bitstream; must match the recon. */
  cmd_init(&c, decoder_path());
  cmd_arg(&c, sb);
  cmd_arg(&c, dec);
  logfd = open(test_path("dec.log"), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  TASK_CHECK(logfd >= 0);
  pid = cmd_spawn(&c, NULL, logfd, logfd);
  close(logfd);
  TASK_CHECK(pid > 0);
  st = wait_pid(pid, 60000);
  TASK_CHECK(exit_ok(st));
  TASK_CHECK(files_equal(sr, dec));

  cleanup_test_dir();
  return 0;
}

/* ------------------------------------------------------------------ */
/* StreamProcess: end-to-end process behaviour                         */
/* ------------------------------------------------------------------ */

static int is_frame_log_line(const char *s, size_t len)
{
  size_t i = 0;
  while (i < len && s[i] == ' ')
    i++;
  if (i >= len || !isdigit((unsigned char)s[i]))
    return 0;
  while (i < len && isdigit((unsigned char)s[i]))
    i++;
  if (i >= len || s[i] != ' ')
    return 0;
  i++;
  if (i >= len)
    return 0;
  return s[i] == 'I' || s[i] == 'P' || s[i] == 'B';
}

/* Producer/consumer handshake: after the producer has delivered the
   first lookahead window (num_reorder_pics+2 frames) it keeps the pipe
   open; the encoder must show progress on stdout before any further
   frame is sent. */
static int case_handshake_progress(void)
{
  enum { W = 64, H = 64, NF = 9, FS = W * H * 3 / 2, WINDOW = 5 };
  static uint8_t frames[NF * FS];
  char *input, *bit, *refbit, *reflog;
  int out_fds[2];
  int wr = -1;
  pid_t pid;
  cmd_t c;
  char buf[65536];
  size_t used = 0, line_start = 0, i;
  int lines = 0, progress_ok, status, n;
  struct pollfd pfd;
  int errfd;

  signal(SIGPIPE, SIG_IGN);
  TASK_CHECK(make_test_dir("handshake") == 0);
  for (n = 0; n < NF; n++)
    gen_frame_8(frames + n * FS, W, H, n);
  input = test_path("input.yuv");
  TASK_CHECK(write_file(input, frames, sizeof(frames)) == 0);
  bit = test_path("hs.bit");
  refbit = test_path("ref.bit");
  reflog = test_path("ref.log");

  TASK_CHECK(pipe(out_fds) == 0);

  cmd_init(&c, encoder_path());
  cmd_arg(&c, "-stream_input");
  cmd_arg(&c, "1");
  cmd_arg(&c, "-if");
  cmd_arg(&c, "-");
  cmd_arg(&c, "-of");
  cmd_arg(&c, bit);
  cmd_arg(&c, "-width");
  cmd_argi(&c, W);
  cmd_arg(&c, "-height");
  cmd_argi(&c, H);
  cmd_arg(&c, "-n");
  cmd_argi(&c, NF);
  cmd_arg(&c, "-qp");
  cmd_argi(&c, 34);
  cmd_arg(&c, "-log2_sb_size");
  cmd_argi(&c, 6);
  cmd_arg(&c, "-num_reorder_pics");
  cmd_argi(&c, 3);
  cmd_arg(&c, "-max_num_ref");
  cmd_argi(&c, 2);
  cmd_arg(&c, "-dyadic_coding");
  cmd_argi(&c, 1);
  cmd_arg(&c, "-snrcalc");
  cmd_argi(&c, 0);
  cmd_arg(&c, "-cdef");
  cmd_argi(&c, 0);

  errfd = open(test_path("hs.err"), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  TASK_CHECK(errfd >= 0);
  pid = cmd_spawn(&c, &wr, out_fds[1], errfd);
  close(errfd);
  close(out_fds[1]);
  TASK_CHECK(pid > 0);

  /* Deliver the first lookahead window and keep the write end open. */
  TASK_CHECK(write_all(wr, frames, (size_t)WINDOW * FS) == 0);

  /* The encoder must make progress (frame logs on stdout) without any
     further input. */
  progress_ok = 0;
  pfd.fd = out_fds[0];
  pfd.events = POLLIN;
  for (;;)
  {
    int pr = poll(&pfd, 1, 30000);
    ssize_t rd;
    if (pr <= 0)
      break; /* timeout or error: no progress */
    rd = read(out_fds[0], buf + used, sizeof(buf) - used);
    if (rd <= 0)
      break;
    used += (size_t)rd;
    for (i = line_start; i < used; i++)
    {
      if (buf[i] == '\n')
      {
        if (is_frame_log_line(buf + line_start, i - line_start))
          lines++;
        line_start = i + 1;
      }
    }
    if (lines >= WINDOW)
    {
      progress_ok = 1;
      break;
    }
  }
  if (!progress_ok)
  {
    kill(pid, SIGKILL);
    wait_pid(pid, 1000);
    close(wr);
    close(out_fds[0]);
  }
  TASK_CHECK(progress_ok);

  /* Deliver the remaining frames; the encoder must finish cleanly. */
  TASK_CHECK(write_all(wr, frames + (size_t)WINDOW * FS, (size_t)(NF - WINDOW) * FS) == 0);
  close(wr);

  /* Drain remaining output. */
  for (;;)
  {
    ssize_t rd = read(out_fds[0], buf + used, sizeof(buf) - used);
    if (rd <= 0)
      break;
    used += (size_t)rd;
  }
  close(out_fds[0]);
  for (i = line_start; i < used; i++)
  {
    if (buf[i] == '\n')
    {
      if (is_frame_log_line(buf + line_start, i - line_start))
        lines++;
      line_start = i + 1;
    }
  }

  status = wait_pid(pid, 30000);
  TASK_CHECK(exit_ok(status));
  TASK_CHECK(lines == NF);

  /* And the produced bitstream must match the seekable entry. */
  status = run_encode(refbit, reflog, NULL, 0, input, NULL, 0, W, H, NF, 0, 3, 1, 8, 8);
  TASK_CHECK(exit_ok(status));
  TASK_CHECK(files_equal(bit, refbit));

  cleanup_test_dir();
  return 0;
}

/* A tail shorter than one GOP falls back to PPP coding, identically in
   both input modes. */
static int case_tail_ppp_conversion(void)
{
  enum { W = 64, H = 64, NF = 6, FS = W * H * 3 / 2 };
  static uint8_t frames[NF * FS];
  char *input, *fb, *sb, *fl, *sl;
  char types[32];
  int st, n;

  TASK_CHECK(make_test_dir("tail") == 0);
  for (n = 0; n < NF; n++)
    gen_frame_8(frames + n * FS, W, H, n);
  input = test_path("input.yuv");
  TASK_CHECK(write_file(input, frames, sizeof(frames)) == 0);

  fb = test_path("f.bit");
  fl = test_path("f.log");
  sb = test_path("s.bit");
  sl = test_path("s.log");

  st = run_encode(fb, fl, NULL, 0, input, NULL, 0, W, H, NF, 0, 3, 1, 8, 8);
  TASK_CHECK(exit_ok(st));
  st = run_encode(sb, sl, NULL, 1, input, NULL, 0, W, H, NF, 0, 3, 1, 8, 8);
  TASK_CHECK(exit_ok(st));
  TASK_CHECK(files_equal(fb, sb));

  /* Coding order must be I P B B B and a P tail (no dropped/padded frames). */
  TASK_CHECK(read_frame_types(sl, types, sizeof(types)) == NF);
  TASK_CHECK(strcmp(types, "IPBBBP") == 0);

  cleanup_test_dir();
  return 0;
}

/* -skip/-n take the same segment of the sequence in both modes, and the
   encoder does not wait for EOF once the requested count is encoded. */
static int case_skip_n_segments(void)
{
  enum { W = 64, H = 64, NF = 9, FS = W * H * 3 / 2 };
  static const int segs[3][2] = { { 2, 5 }, { 0, 3 }, { 3, 4 } };
  static uint8_t frames[NF * FS];
  char *input;
  int st, n, s;

  signal(SIGPIPE, SIG_IGN);
  TASK_CHECK(make_test_dir("skipn") == 0);
  for (n = 0; n < NF; n++)
    gen_frame_8(frames + n * FS, W, H, n);
  input = test_path("input.yuv");
  TASK_CHECK(write_file(input, frames, sizeof(frames)) == 0);

  for (s = 0; s < 3; s++)
  {
    char tag[32];
    char *fb, *sb, *fl, *sl;
    snprintf(tag, sizeof(tag), "skip%d-n%d", segs[s][0], segs[s][1]);
    fb = test_path(tag);  strcat(fb, ".bit");
    fl = test_path(tag);  strcat(fl, ".log");
    sb = test_path(tag);  strcat(sb, ".stream.bit");
    sl = test_path(tag);  strcat(sl, ".stream.log");
    st = run_encode(fb, fl, NULL, 0, input, NULL, 0, W, H, segs[s][1], segs[s][0], 3, 1, 8, 8);
    TASK_CHECK(exit_ok(st));
    st = run_encode(sb, sl, NULL, 1, input, NULL, 0, W, H, segs[s][1], segs[s][0], 3, 1, 8, 8);
    TASK_CHECK(exit_ok(st));
    TASK_CHECK(files_equal(fb, sb));
  }

  /* With -n 3 the encoder finishes after 3 frames even though the
     producer keeps the pipe open (no wait for EOF).  Exactly the 3
     frames it needs are offered; if it tried to read more (or waited
     for EOF) it would hang and be killed by the timeout. */
  {
    int fds[2];
    pid_t pid;
    cmd_t c;
    int status;
    char *bit = test_path("noeof.bit");
    char *log = test_path("noeof.log");
    char types[32];
    int logfd;

    TASK_CHECK(pipe(fds) == 0);
    cmd_init(&c, encoder_path());
    cmd_arg(&c, "-stream_input");
    cmd_arg(&c, "1");
    cmd_arg(&c, "-if");
    cmd_arg(&c, "-");
    cmd_arg(&c, "-of");
    cmd_arg(&c, bit);
    cmd_arg(&c, "-width");
    cmd_argi(&c, W);
    cmd_arg(&c, "-height");
    cmd_argi(&c, H);
    cmd_arg(&c, "-n");
    cmd_argi(&c, 3);
    cmd_arg(&c, "-qp");
    cmd_argi(&c, 34);
    cmd_arg(&c, "-log2_sb_size");
    cmd_argi(&c, 6);
    cmd_arg(&c, "-num_reorder_pics");
    cmd_argi(&c, 3);
    cmd_arg(&c, "-max_num_ref");
    cmd_argi(&c, 2);
    cmd_arg(&c, "-dyadic_coding");
    cmd_argi(&c, 1);
    cmd_arg(&c, "-snrcalc");
    cmd_argi(&c, 0);
    cmd_arg(&c, "-cdef");
    cmd_argi(&c, 0);

    logfd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    TASK_CHECK(logfd >= 0);
    pid = fork();
    TASK_CHECK(pid >= 0);
    if (pid == 0)
    {
      dup2(fds[0], STDIN_FILENO);
      dup2(logfd, STDOUT_FILENO);
      dup2(logfd, STDERR_FILENO);
      close(fds[0]);
      close(fds[1]);
      c.argv[c.argc] = NULL;
      execv(c.argv[0], c.argv);
      _exit(127);
    }
    close(logfd);
    close(fds[0]);

    /* Offer exactly 3 frames and keep the write end open: the encoder
       must exit on its own once the requested count is encoded. */
    TASK_CHECK(write_all(fds[1], frames, 3 * FS) == 0);
    status = wait_pid(pid, 30000);
    close(fds[1]);
    TASK_CHECK(exit_ok(status));
    TASK_CHECK(read_frame_types(log, types, sizeof(types)) == 3);
  }

  cleanup_test_dir();
  return 0;
}

/* Truncated or malformed streams must make the encoder exit nonzero. */
static int case_truncation_nonzero(void)
{
  enum { W = 64, H = 64, FS = W * H * 3 / 2 };
  static uint8_t frames[2 * FS];
  static uint8_t y4m[16384];
  size_t ylen;
  int st, n;
  char *bit, *log;

  signal(SIGPIPE, SIG_IGN);
  TASK_CHECK(make_test_dir("trunc") == 0);
  for (n = 0; n < 2; n++)
    gen_frame_8(frames + n * FS, W, H, n);
  bit = test_path("out.bit");
  log = test_path("enc.log");

  /* Raw stream ending in the middle of a pixel plane */
  st = run_encode(bit, log, NULL, 1, NULL, frames, FS + 100, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(!exit_ok(st));

  /* Y4M stream ending in the middle of a pixel plane */
  ylen = snprintf((char *)y4m, sizeof(y4m), "YUV4MPEG2 W64 H64 F30:1 Ip C420\nFRAME\n");
  memcpy(y4m + ylen, frames, 100);
  ylen += 100;
  st = run_encode(bit, log, NULL, 1, NULL, y4m, ylen, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(!exit_ok(st));

  /* Truncated Y4M header */
  ylen = snprintf((char *)y4m, sizeof(y4m), "YUV4MPEG2 W64 H");
  st = run_encode(bit, log, NULL, 1, NULL, y4m, ylen, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(!exit_ok(st));

  /* Truncated FRAME line */
  ylen = snprintf((char *)y4m, sizeof(y4m), "YUV4MPEG2 W64 H64 C420\nFRA");
  st = run_encode(bit, log, NULL, 1, NULL, y4m, ylen, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(!exit_ok(st));

  /* Unknown pixel format */
  ylen = snprintf((char *)y4m, sizeof(y4m), "YUV4MPEG2 W64 H64 C444\n");
  st = run_encode(bit, log, NULL, 1, NULL, y4m, ylen, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(!exit_ok(st));

  /* Interlaced input */
  ylen = snprintf((char *)y4m, sizeof(y4m), "YUV4MPEG2 W64 H64 It C420\n");
  st = run_encode(bit, log, NULL, 1, NULL, y4m, ylen, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(!exit_ok(st));

  cleanup_test_dir();
  return 0;
}

/* FIFO input works like any other stream, and 10 bit Y4M matches the
   equivalent raw input pixel-for-pixel through the encoder. */
static int case_fifo_and_p10(void)
{
  enum { W = 64, H = 64, NF = 3, FS8 = W * H * 3 / 2, FS10 = FS8 * 2 };
  static uint8_t frames8[9 * FS8];
  static uint8_t pix10[NF * FS10];
  static uint8_t y4m[4096 + NF * FS10 + 64];
  size_t ylen = 0;
  char *fifo, *input, *fb, *sb, *fl, *sl;
  char *y4mfile, *raw10, *abit, *bbit, *cbit, *alog, *blog, *clog, *arec, *brec;
  int st, n;
  pid_t pid;
  int fd;

  signal(SIGPIPE, SIG_IGN);
  TASK_CHECK(make_test_dir("fifop10") == 0);

  /* --- FIFO --- */
  for (n = 0; n < 9; n++)
    gen_frame_8(frames8 + n * FS8, W, H, n);
  fifo = test_path("input.fifo");
  TASK_CHECK(mkfifo(fifo, 0644) == 0);
  fb = test_path("fifo.file.bit");
  fl = test_path("fifo.file.log");
  sb = test_path("fifo.stream.bit");
  sl = test_path("fifo.stream.log");

  pid = fork();
  TASK_CHECK(pid >= 0);
  if (pid == 0)
  {
    fd = open(fifo, O_WRONLY);
    if (fd < 0)
      _exit(1);
    if (write_all(fd, frames8, sizeof(frames8)) != 0)
      _exit(1);
    close(fd);
    _exit(0);
  }
  st = run_encode(sb, sl, NULL, 1, fifo, NULL, 0, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(exit_ok(st));
  TASK_CHECK(exit_ok(wait_pid(pid, 30000)));

  input = test_path("fifo.input.yuv");
  TASK_CHECK(write_file(input, frames8, sizeof(frames8)) == 0);
  st = run_encode(fb, fl, NULL, 0, input, NULL, 0, W, H, 9, 0, 3, 1, 8, 8);
  TASK_CHECK(exit_ok(st));
  TASK_CHECK(files_equal(fb, sb));

  /* --- 10 bit Y4M vs equivalent raw input --- */
  for (n = 0; n < NF; n++)
    gen_frame_10le(pix10 + n * FS10, W, H, n);
  ylen += snprintf((char *)y4m + ylen, sizeof(y4m) - ylen, "YUV4MPEG2 W64 H64 F60:1 Ip A1:1 C420p10\n");
  for (n = 0; n < NF; n++)
  {
    memcpy(y4m + ylen, "FRAME\n", 6);
    ylen += 6;
    memcpy(y4m + ylen, pix10 + n * FS10, FS10);
    ylen += FS10;
  }
  y4mfile = test_path("in10.y4m");
  TASK_CHECK(write_file(y4mfile, y4m, ylen) == 0);
  raw10 = test_path("in10.yuv");
  TASK_CHECK(write_file(raw10, pix10, sizeof(pix10)) == 0);

  abit = test_path("y4m10.bit");
  alog = test_path("y4m10.log");
  arec = test_path("y4m10.recon.yuv");
  bbit = test_path("raw10.stream.bit");
  blog = test_path("raw10.stream.log");
  brec = test_path("raw10.stream.recon.yuv");
  cbit = test_path("raw10.file.bit");
  clog = test_path("raw10.file.log");

  /* Y4M C420p10 through the stream entry */
  st = run_encode(abit, alog, arec, 1, y4mfile, NULL, 0, W, H, NF, 0, 1, 1, 8, 10);
  TASK_CHECK(exit_ok(st));
  /* Same 10 bit samples as a raw stream */
  st = run_encode(bbit, blog, brec, 1, raw10, NULL, 0, W, H, NF, 0, 1, 1, 10, 10);
  TASK_CHECK(exit_ok(st));
  /* And through the original seekable entry */
  st = run_encode(cbit, clog, NULL, 0, raw10, NULL, 0, W, H, NF, 0, 1, 1, 10, 10);
  TASK_CHECK(exit_ok(st));

  TASK_CHECK(files_equal(abit, bbit));
  TASK_CHECK(files_equal(bbit, cbit));
  TASK_CHECK(files_equal(arec, brec));

  cleanup_test_dir();
  return 0;
}

/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
  { "StreamInput", "raw_probe_and_frames", case_raw_probe_and_frames },
  { "StreamInput", "y4m_header_and_tags", case_y4m_header_and_tags },
  { "StreamInput", "y4m_p10_matches_raw", case_y4m_p10_matches_raw },
  { "StreamInput", "header_and_frame_errors", case_header_and_frame_errors },
  { "StreamInput", "chunked_delivery", case_chunked_delivery },
  { "StreamReorder", "reorder_bitexact", case_reorder_bitexact },
  { "StreamReorder", "window_ring_recycle", case_window_ring_recycle },
  { "StreamReorder", "display_order_recon", case_display_order_recon },
  { "StreamProcess", "handshake_progress", case_handshake_progress },
  { "StreamProcess", "tail_ppp_conversion", case_tail_ppp_conversion },
  { "StreamProcess", "skip_n_segments", case_skip_n_segments },
  { "StreamProcess", "truncation_nonzero", case_truncation_nonzero },
  { "StreamProcess", "fifo_and_p10", case_fifo_and_p10 },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
