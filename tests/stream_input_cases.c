/*
 * stream_input_cases.c -- acceptance cases for the Thorenc streaming input.
 *
 * Registered with task_support/check.h under three groups:
 *   StreamInput   - chunked/Y4M parsing, geometry, pixel delivery, error reporting
 *   StreamReorder - coding-order schedule oracle and the bounded lookahead ring
 *   StreamProcess - real Thorenc/Thordec subprocess scenarios, including the
 *                   parent/child pipe handshake, skip/n segments, short GOP
 *                   tails, truncation and 10-bit Y4M equivalence
 *
 * Build (see task_support/run.sh):
 *   cc -std=c99 -O1 -D_POSIX_C_SOURCE=200809L -I . -I common \
 *      task_support/driver.c tests/stream_input_cases.c <enc/common objects> -lm \
 *      -o .task-build/target
 */

#define _POSIX_C_SOURCE 200809L

#include "task_support/check.h"
#include "enc/input_stream.h"
#include "types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/types.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

/* The test TU uses the default (8-bit) yuv_frame_t view; the lbd frame
 * constructors live in common/common_frame.c and are linked from the objects. */
extern void create_yuv_frame_lbd(yuv_frame_t *frame, int width, int height,
                                 int subsample, int pad_hor, int pad_ver,
                                 int bitdepth, int input_bitdepth);
extern void close_yuv_frame_lbd(yuv_frame_t *frame);

#define T_W 64
#define T_H 64
#define T_CS ((T_W / 2) * (T_H / 2))
#define T_FS (T_W * T_H + 2 * T_CS)   /* 6144 bytes per 64x64 I420 frame */

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static char g_dir[1100];
static int g_dir_ready = 0;

static const char *test_dir(void)
{
    if (!g_dir_ready)
    {
        const char *t = getenv("TMPDIR");
        if (t == NULL || t[0] == '\0')
            t = "/tmp";
        snprintf(g_dir, sizeof(g_dir), "%s/stream_input_cases_%d", t, (int)getpid());
        if (mkdir(g_dir, 0755) != 0 && errno != EEXIST)
        {
            /* Fall back to the task build tree when the temp root is unusable. */
            snprintf(g_dir, sizeof(g_dir), ".task-build/scratch/cases_%d", (int)getpid());
            mkdir(".task-build/scratch", 0755);
            mkdir(g_dir, 0755);
        }
        g_dir_ready = 1;
    }
    return g_dir;
}

static void tp(char *buf, size_t n, const char *name)
{
    snprintf(buf, n, "%s/%s", test_dir(), name);
}

static const char *find_tool(const char *env_name, const char *name,
                             char *buf, size_t n)
{
    const char *e = getenv(env_name);
    if (e != NULL && e[0] != '\0' && access(e, X_OK) == 0)
    {
        snprintf(buf, n, "%s", e);
        return buf;
    }
    snprintf(buf, n, ".task-build/%s", name);
    if (access(buf, X_OK) == 0)
        return buf;
#if defined(__APPLE__)
    {
        char path[4096];
        uint32_t sz = sizeof(path);
        if (_NSGetExecutablePath(path, &sz) == 0)
        {
            char *slash = strrchr(path, '/');
            if (slash != NULL)
            {
                size_t dl = (size_t)(slash - path);
                snprintf(buf, n, "%.*s/%s", (int)dl, path, name);
                if (access(buf, X_OK) == 0)
                    return buf;
            }
        }
    }
#endif
    {
        char link[4096];
        ssize_t r = readlink("/proc/self/exe", link, sizeof(link) - 1);
        if (r > 0)
        {
            link[r] = '\0';
            char *slash = strrchr(link, '/');
            if (slash != NULL)
            {
                size_t dl = (size_t)(slash - link);
                snprintf(buf, n, "%.*s/%s", (int)dl, link, name);
                if (access(buf, X_OK) == 0)
                    return buf;
            }
        }
    }
    snprintf(buf, n, ".task-build/%s", name);
    return buf;
}

static int file_size_bytes(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    return (int)st.st_size;
}

static int files_equal(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb");
    FILE *fb = fopen(b, "rb");
    int ca, cb, same = 1;
    if (fa == NULL || fb == NULL)
    {
        if (fa) fclose(fa);
        if (fb) fclose(fb);
        return 0;
    }
    for (;;)
    {
        ca = fgetc(fa);
        cb = fgetc(fb);
        if (ca == EOF || cb == EOF)
        {
            if (ca != cb)
                same = 0;
            break;
        }
        if (ca != cb)
        {
            same = 0;
            break;
        }
    }
    fclose(fa);
    fclose(fb);
    return same;
}

static uint8_t *read_file_all(const char *path, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    size_t rd;
    if (f == NULL)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    fseek(f, 0, SEEK_SET);
    buf = (uint8_t *)malloc((size_t)sz + 1);
    if (buf == NULL) { fclose(f); return NULL; }
    rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = 0;
    if (out_len)
        *out_len = rd;
    return buf;
}

/* Deterministic 64x64 I420 pattern identical to task_support/fixture.c. */
static int expected_y(int x, int y, int n)
{
    int v = x * 3 + y * 2 + n * 17;
    if (x > n * 3 && x < n * 3 + 12)
        v += 40;
    return v & 255;
}

static void gen_frame8(int n, uint8_t *f)
{
    int x, y, p, i, o = 0;
    for (y = 0; y < T_H; y++)
        for (x = 0; x < T_W; x++)
            f[o++] = (uint8_t)expected_y(x, y, n);
    for (p = 0; p < 2; p++)
        for (i = 0; i < T_CS; i++)
            f[o++] = (uint8_t)((96 + p * 40 + n * 2) & 255);
}

static int write_raw8(const char *path, int nframes)
{
    FILE *f = fopen(path, "wb");
    uint8_t fr[T_FS];
    int n;
    if (f == NULL)
        return -1;
    for (n = 0; n < nframes; n++)
    {
        gen_frame8(n, fr);
        if (fwrite(fr, 1, T_FS, f) != (size_t)T_FS)
        {
            fclose(f);
            return -1;
        }
    }
    return fclose(f) != 0 ? -1 : 0;
}

static int write_raw10le(const char *path, int nframes)
{
    FILE *f = fopen(path, "wb");
    uint8_t fr[T_FS];
    int n, i;
    if (f == NULL)
        return -1;
    for (n = 0; n < nframes; n++)
    {
        gen_frame8(n, fr);
        for (i = 0; i < T_FS; i++)
        {
            unsigned v = (unsigned)(fr[i] << 2) & 0x3FFu;   /* 8-bit value in 10-bit */
            fputc((int)(v & 0xFF), f);
            fputc((int)(v >> 8), f);                       /* little endian */
        }
    }
    return fclose(f) != 0 ? -1 : 0;
}

static int write_y4m(const char *path, int nframes, const char *ctag,
                    int tenbit, int variable_labels)
{
    FILE *f = fopen(path, "wb");
    uint8_t fr[T_FS];
    int n, i;
    if (f == NULL)
        return -1;
    /* ctag is the complete colorspace token, e.g. "C420jpeg", "C420", "C420p10". */
    fprintf(f, "YUV4MPEG2 W%d H%d F30:1 Ip A1:1 %s XTEST=extension-ignored\n",
            T_W, T_H, ctag);
    for (n = 0; n < nframes; n++)
    {
        if (variable_labels)
            fprintf(f, "FRAME XFRAME=%d LABEL=variable-length-tag-%03d-abcdefghij\n", n, n);
        else
            fputs("FRAME\n", f);
        gen_frame8(n, fr);
        if (tenbit)
        {
            for (i = 0; i < T_FS; i++)
            {
                unsigned v = (unsigned)(fr[i] << 2) & 0x3FFu;
                fputc((int)(v & 0xFF), f);
                fputc((int)(v >> 8), f);
            }
        }
        else if (fwrite(fr, 1, T_FS, f) != (size_t)T_FS)
        {
            fclose(f);
            return -1;
        }
    }
    return fclose(f) != 0 ? -1 : 0;
}

/* Malformed / truncated assets used by the error assertions. */
static void write_error_assets(const char *d)
{
    char p[1024];
    FILE *f;
    int i;

    tp(p, sizeof p, "err_long_header.y4m");
    f = fopen(p, "wb");
    if (f)
    {
        fputs("YUV4MPEG2 W64 H64 F30:1 Ip C420jpeg X", f);
        for (i = 0; i < 5000; i++) fputc('A', f);
        fputc('\n', f);
        uint8_t fr[T_FS]; gen_frame8(0, fr);
        fwrite(fr, 1, T_FS, f);
        fclose(f);
    }

    tp(p, sizeof p, "err_cfmt.y4m");
    f = fopen(p, "wb");
    if (f)
    {
        fputs("YUV4MPEG2 W64 H64 F30:1 Ip C444\nFRAME\n", f);
        uint8_t fr[T_FS]; gen_frame8(0, fr);
        fwrite(fr, 1, T_FS * 3 / 2 * 2 / 2, f); /* not reached: rejected at header */
        fclose(f);
    }

    tp(p, sizeof p, "err_interlace.y4m");
    f = fopen(p, "wb");
    if (f)
    {
        fputs("YUV4MPEG2 W64 H64 F30:1 It C420jpeg\nFRAME\n", f);
        uint8_t fr[T_FS]; gen_frame8(0, fr);
        fwrite(fr, 1, T_FS, f);
        fclose(f);
    }

    tp(p, sizeof p, "err_long_marker.y4m");
    f = fopen(p, "wb");
    if (f)
    {
        fputs("YUV4MPEG2 W64 H64 F30:1 Ip C420\n", f);
        fputs("FRAME X", f);
        for (i = 0; i < 5000; i++) fputc('B', f);
        fputc('\n', f);
        uint8_t fr[T_FS]; gen_frame8(0, fr);
        fwrite(fr, 1, T_FS, f);
        fclose(f);
    }

    tp(p, sizeof p, "err_trunc_frame.y4m");
    f = fopen(p, "wb");
    if (f)
    {
        fputs("YUV4MPEG2 W64 H64 F30:1 Ip C420\nFRAME\n", f);
        uint8_t fr[T_FS]; gen_frame8(0, fr);
        fwrite(fr, 1, T_FS - 200, f);   /* half a pixel plane is missing */
        fclose(f);
    }

    tp(p, sizeof p, "err_trunc_header.y4m");
    f = fopen(p, "wb");
    if (f)
    {
        fwrite("YUV4MPEG2 W64 H64", 1, 18, f);
        fclose(f);
    }

    tp(p, sizeof p, "err_trunc_raw.yuv");
    {
        uint8_t *all;
        size_t len;
        char src[1024];
        tp(src, sizeof src, "proc_raw9.yuv");
        if (write_raw8(src, 9) == 0 && (all = read_file_all(src, &len)) != NULL)
        {
            f = fopen(p, "wb");
            if (f)
            {
                fwrite(all, 1, len - 123, f);
                fclose(f);
            }
            free(all);
        }
    }
}

static void write_chunked_fd(int fd, const uint8_t *frame)
{
    size_t off = 0;
    while (off < T_FS)
    {
        size_t chunk = 257 + (off % 900);
        ssize_t w;
        if (chunk > T_FS - off)
            chunk = T_FS - off;
        while (chunk > 0)
        {
            w = write(fd, frame + off, chunk);
            if (w < 0)
            {
                if (errno == EINTR) continue;
                return;
            }
            off += (size_t)w;
            chunk -= (size_t)w;
        }
    }
}

/* ------------------------------------------------------------ */
/* subprocess helpers                                           */
/* ------------------------------------------------------------ */

static int run_argv(const char *exe, char **args, const char *stdin_file,
                    const char *stdout_log, const char *stderr_log)
{
    pid_t pid = fork();
    int st;
    if (pid < 0)
        return -999;
    if (pid == 0)
    {
        if (stdin_file != NULL)
        {
            int fd = open(stdin_file, O_RDONLY);
            if (fd >= 0) { dup2(fd, 0); if (fd > 2) close(fd); }
        }
        if (stdout_log != NULL)
        {
            int fd = open(stdout_log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) { dup2(fd, 1); if (fd > 2) close(fd); }
        }
        if (stderr_log != NULL)
        {
            int fd = open(stderr_log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) { dup2(fd, 2); if (fd > 2) close(fd); }
        }
        execv(exe, args);
        fprintf(stderr, "execv %s failed: %s\n", exe, strerror(errno));
        _exit(127);
    }
    if (waitpid(pid, &st, 0) < 0)
        return -998;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1000;
}

static int run_argv_pipe_stdin(const char *exe, char **args,
                               const uint8_t *data, size_t len,
                               const char *stdout_log, const char *stderr_log)
{
    int p[2];
    pid_t pid;
    int st;
    size_t off = 0;
    if (pipe(p) != 0)
        return -999;
    pid = fork();
    if (pid < 0)
        return -999;
    if (pid == 0)
    {
        dup2(p[0], 0);
        close(p[0]);
        close(p[1]);
        if (stdout_log != NULL)
        {
            int fd = open(stdout_log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) { dup2(fd, 1); if (fd > 2) close(fd); }
        }
        if (stderr_log != NULL)
        {
            int fd = open(stderr_log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) { dup2(fd, 2); if (fd > 2) close(fd); }
        }
        execv(exe, args);
        _exit(127);
    }
    close(p[0]);
    signal(SIGPIPE, SIG_IGN);
    while (off < len)
    {
        ssize_t w = write(p[1], data + off, len - off);
        if (w < 0)
        {
            if (errno == EINTR) continue;
            break;
        }
        off += (size_t)w;
    }
    close(p[1]);
    if (waitpid(pid, &st, 0) < 0)
        return -998;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1000;
}

static int build_enc_args(char **argv, int max, const char *input_arg, int stream,
                          const char *bit, const char *rec,
                          const char *const *extra)
{
    int a = 0;
    argv[a++] = (char *)"Thorenc";
    if (stream)
    {
        argv[a++] = (char *)"-stream_input";
        argv[a++] = (char *)"1";
    }
    argv[a++] = (char *)"-if";
    argv[a++] = (char *)(input_arg != NULL ? input_arg : "-");
    argv[a++] = (char *)"-of";
    argv[a++] = (char *)bit;
    argv[a++] = (char *)"-rf";
    argv[a++] = (char *)rec;
    argv[a++] = (char *)"-width";
    argv[a++] = (char *)"64";
    argv[a++] = (char *)"-height";
    argv[a++] = (char *)"64";
    argv[a++] = (char *)"-qp";
    argv[a++] = (char *)"34";
    argv[a++] = (char *)"-log2_sb_size";
    argv[a++] = (char *)"6";
    argv[a++] = (char *)"-snrcalc";
    argv[a++] = (char *)"0";
    argv[a++] = (char *)"-cdef";
    argv[a++] = (char *)"0";
    if (extra != NULL)
    {
        int i;
        for (i = 0; extra[i] != NULL && a < max - 1; i++)
            argv[a++] = (char *)extra[i];
    }
    argv[a] = NULL;
    return a;
}

static int run_decoder(const char *thordec, const char *in_bit,
                       const char *out_yuv, const char *log_path)
{
    char *args[4];
    args[0] = (char *)"Thordec";
    args[1] = (char *)in_bit;
    args[2] = (char *)out_yuv;
    args[3] = NULL;
    return run_argv(thordec, args, NULL, log_path, log_path);
}

/* Parse the "  0 I ..." per-frame records from an encoder log. */
static int line_is_frame_record(const char *s, const char *end)
{
    const char *p = s;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    if (p >= end || !isdigit((unsigned char)*p)) return 0;
    while (p < end && isdigit((unsigned char)*p)) p++;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    if (p >= end || (*p != 'I' && *p != 'P' && *p != 'B')) return 0;
    p++;
    if (p < end && *p != ' ' && *p != '\t' && *p != '\r') return 0;
    return 1;
}

static int parse_frame_seq(const char *log_path, int *seq, int max)
{
    FILE *f = fopen(log_path, "rb");
    long sz;
    char *buf;
    size_t rd;
    int count = 0;
    char *line;
    if (f == NULL)
        return -1;
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)sz + 1);
    if (buf == NULL) { fclose(f); return -1; }
    rd = fread(buf, 1, (size_t)sz, f);
    buf[rd] = '\0';
    fclose(f);

    line = buf;
    while (line != NULL && *line != '\0')
    {
        char *nl = strchr(line, '\n');
        char *end = nl != NULL ? nl : line + strlen(line);
        if (line_is_frame_record(line, end))
        {
            if (count < max)
                seq[count] = atoi(line);
            count++;
        }
        if (nl == NULL)
            break;
        line = nl + 1;
    }
    free(buf);
    return count;
}

static int buffer_has_progress(const char *buf, size_t len)
{
    size_t i = 0;
    while (i < len)
    {
        size_t start = i;
        while (i < len && buf[i] != '\n') i++;
        if (line_is_frame_record(buf + start, buf + i))
            return 1;
        if (i < len) i++;
    }
    return 0;
}

static int expect_seq(int n, int M, int nrp, int dyadic,
                      const int *expected, int en)
{
    int got[128];
    int count = stream_schedule_sequence(n, M, nrp, dyadic, got, 128);
    int i;
    if (count != en)
    {
        printf("  schedule count mismatch n=%d M=%d nrp=%d dy=%d: got %d expected %d\n",
               n, M, nrp, dyadic, count, en);
        return 0;
    }
    for (i = 0; i < en; i++)
    {
        if (got[i] != expected[i])
        {
            printf("  schedule mismatch at %d: got %d expected %d\n", i, got[i], expected[i]);
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* StreamInput group                                                   */
/* ------------------------------------------------------------------ */

static int case_input_raw_pixels(void)
{
    char path[1024], err[256];
    stream_geo_t geo, geo2;
    stream_window_t *w = NULL;
    stream_input_t *s = NULL;
    yuv_frame_t f, f2;
    int n;

    tp(path, sizeof path, "si_raw5.yuv");
    TASK_CHECK(write_raw8(path, 5) == 0);

    memset(&geo, 0, sizeof geo);
    geo.width = T_W; geo.height = T_H;
    geo.fps_num = 30; geo.fps_den = 1; geo.frame_rate = 30.0f;
    geo.subsample = 420; geo.input_bitdepth = 8;
    geo.aspectnum = 1; geo.aspectden = 1;
    memset(err, 0, sizeof err);

    TASK_CHECK(stream_window_create(&w, path, &geo, 3, err, sizeof err) == STREAM_OK);
    if (w == NULL) { printf("  create failed: %s\n", err); return 1; }
    TASK_CHECK(geo.is_y4m == 0);
    TASK_CHECK(geo.width == T_W && geo.height == T_H);
    TASK_CHECK(stream_window_capacity(w) == 5);   /* num_reorder_pics+2 */

    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);
    for (n = 0; n < 5; n++)
    {
        TASK_CHECK(stream_window_fetch(w, n, &f) == STREAM_OK);
        TASK_CHECK(f.y[1] == (uint8_t)expected_y(1, 0, n));
        TASK_CHECK(f.y[5 * f.stride_y + 10] == (uint8_t)expected_y(10, 5,n));
        TASK_CHECK(f.y[63 * f.stride_y + 63] == (uint8_t)expected_y(63, 63, n));
        TASK_CHECK(f.u[0] == (uint8_t)((96 + n * 2) & 255));
        TASK_CHECK(f.v[0] == (uint8_t)((136 + n * 2) & 255));
    }
    close_yuv_frame_lbd(&f);
    stream_window_destroy(w);

    /* A direct probe of a non-Y4M stream must preserve the first pixels. */
    geo2 = geo;
    TASK_CHECK(stream_input_open(&s, path, &geo2, err, sizeof err) == STREAM_OK);
    TASK_CHECK(geo2.is_y4m == 0);
    memset(&f2, 0, sizeof f2);
    create_yuv_frame_lbd(&f2, T_W, T_H, 420, 0, 0, 8, 8);
    TASK_CHECK(stream_input_read_frame(s, &f2, &geo2) == STREAM_OK);
    TASK_CHECK(f2.y[0] == (uint8_t)expected_y(0, 0, 0));
    TASK_CHECK(f2.y[1] == (uint8_t)expected_y(1, 0, 0));
    close_yuv_frame_lbd(&f2);
    stream_input_close(s);
    return 0;
}

static int case_input_chunked_fifo(void)
{
    char fifo[1024], err[256];
    stream_geo_t geo;
    stream_window_t *w = NULL;
    yuv_frame_t f;
    pid_t child;
    int n, status;

    tp(fifo, sizeof fifo, "si_chunked.fifo");
    unlink(fifo);
    TASK_CHECK(mkfifo(fifo, 0644) == 0);

    child = fork();
    TASK_CHECK(child >= 0);
    if (child == 0)
    {
        int fd = open(fifo, O_WRONLY);
        uint8_t fr[T_FS];
        int k, off;
        if (fd < 0) _exit(20);
        for (n = 0; n < 4; n++)
        {
            gen_frame8(n, fr);
            off = 0;
            while (off < T_FS)
            {
                int chunk = 13;                 /* hostilely small chunks */
                if (chunk > T_FS - off) chunk = T_FS - off;
                for (k = 0; k < chunk; k++)
                    if (write(fd, fr + off + k, 1) != 1) _exit(21);
                off += chunk;
            }
        }
        close(fd);
        _exit(0);
    }

    memset(&geo, 0, sizeof geo);
    geo.width = T_W; geo.height = T_H; geo.frame_rate = 30.0f;
    geo.subsample = 420; geo.input_bitdepth = 8;
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, fifo, &geo, 1, err, sizeof err) == STREAM_OK);
    if (w == NULL)
    {
        printf("  fifo create failed: %s\n", err);
        kill(child, SIGKILL);
        waitpid(child, &status, 0);
        return 1;
    }
    TASK_CHECK(stream_window_capacity(w) == 3);
    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);
    for (n = 0; n < 4; n++)
    {
        TASK_CHECK(stream_window_fetch(w, n, &f) == STREAM_OK);
        TASK_CHECK(f.y[5 * f.stride_y + 10] == (uint8_t)expected_y(10, 5,n));
        TASK_CHECK(f.u[0] == (uint8_t)((96 + n * 2) & 255));
    }
    close_yuv_frame_lbd(&f);
    stream_window_destroy(w);
    TASK_CHECK(waitpid(child, &status, 0) == child);
    TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    unlink(fifo);
    return 0;
}

static int case_input_y4m_header(void)
{
    char tagged[1024], c420[1024], err[256];
    stream_geo_t geo, g2;
    stream_window_t *w = NULL;
    stream_input_t *s = NULL;
    yuv_frame_t f;
    int n;

    tp(tagged, sizeof tagged, "si_tags.y4m");
    tp(c420, sizeof c420, "si_c420.y4m");
    TASK_CHECK(write_y4m(tagged, 4, "C420jpeg", 0, 1) == 0);
    TASK_CHECK(write_y4m(c420, 2, "C420", 0, 0) == 0);

    memset(&geo, 0, sizeof geo);
    geo.width = 1920; geo.height = 1080;          /* CLI defaults must be overridden */
    geo.frame_rate = 60.0f; geo.subsample = 420; geo.input_bitdepth = 8;
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, tagged, &geo, 0, err, sizeof err) == STREAM_OK);
    if (w == NULL) { printf("  y4m create: %s\n", err); return 1; }
    TASK_CHECK(geo.is_y4m == 1);
    TASK_CHECK(geo.width == T_W && geo.height == T_H);
    TASK_CHECK(geo.fps_num == 30 && geo.fps_den == 1);
    TASK_CHECK(geo.frame_rate > 29.9f && geo.frame_rate < 30.1f);
    TASK_CHECK(geo.subsample == 420);
    TASK_CHECK(geo.input_bitdepth == 8);
    TASK_CHECK(geo.aspectnum == 1 && geo.aspectden == 1);

    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);
    for (n = 0; n < 4; n++)
    {
        TASK_CHECK(stream_window_fetch(w, n, &f) == STREAM_OK);
        /* Variable FRAME labels and the X header extension must not change content/order. */
        TASK_CHECK(f.y[5 * f.stride_y + 10] == (uint8_t)expected_y(10, 5,n));
    }
    close_yuv_frame_lbd(&f);
    stream_window_destroy(w);

    g2 = geo;
    TASK_CHECK(stream_input_open(&s, c420, &g2, err, sizeof err) == STREAM_OK);
    TASK_CHECK(g2.is_y4m == 1 && g2.input_bitdepth == 8 && g2.subsample == 420);
    stream_input_close(s);
    return 0;
}

static int case_input_y4m10_le(void)
{
    char y4m10[1024], raw10[1024], err[256];
    stream_geo_t geo;
    stream_window_t *wy = NULL, *wr = NULL;
    yuv_frame_t f;
    int n;

    tp(y4m10, sizeof y4m10, "si_p10.y4m");
    tp(raw10, sizeof raw10, "si_raw10.yuv");
    TASK_CHECK(write_y4m(y4m10, 3, "C420p10", 1, 1) == 0);
    TASK_CHECK(write_raw10le(raw10, 3) == 0);

    /* Y4M C420p10 header selects 10-bit source parsing and normalizes to 8-bit. */
    memset(&geo, 0, sizeof geo);
    geo.width = T_W; geo.height = T_H; geo.frame_rate = 30.0f;
    geo.subsample = 420; geo.input_bitdepth = 8;
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&wy, y4m10, &geo, 1, err, sizeof err) == STREAM_OK);
    if (wy == NULL) { printf("  p10 y4m create: %s\n", err); return 1; }
    TASK_CHECK(geo.input_bitdepth == 10);

    /* Equivalent raw little-endian 10-bit input with -input_bitdepth 10 semantics. */
    {
        stream_geo_t g2 = geo;
        g2.is_y4m = 0;
        g2.input_bitdepth = 10;
        TASK_CHECK(stream_window_create(&wr, raw10, &g2, 1, err, sizeof err) == STREAM_OK);
        if (wr == NULL) { printf("  p10 raw create: %s\n", err); stream_window_destroy(wy); return 1; }
    }

    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);
    for (n = 0; n < 3; n++)
    {
        TASK_CHECK(stream_window_fetch(wy, n, &f) == STREAM_OK);
        TASK_CHECK(f.y[5 * f.stride_y + 10] == (uint8_t)expected_y(10, 5,n));
        TASK_CHECK(f.u[0] == (uint8_t)((96 + n * 2) & 255));
        TASK_CHECK(stream_window_fetch(wr, n, &f) == STREAM_OK);
        TASK_CHECK(f.y[5 * f.stride_y + 10] == (uint8_t)expected_y(10, 5,n));
    }
    close_yuv_frame_lbd(&f);
    stream_window_destroy(wy);
    stream_window_destroy(wr);
    return 0;
}

static int case_input_parse_errors(void)
{
    const char *d = test_dir();
    char p[1024], err[256];
    stream_geo_t geo;
    stream_window_t *w = NULL;
    yuv_frame_t f;

    write_error_assets(d);
    memset(&geo, 0, sizeof geo);
    geo.width = T_W; geo.height = T_H; geo.frame_rate = 30.0f;
    geo.subsample = 420; geo.input_bitdepth = 8;

    tp(p, sizeof p, "err_long_header.y4m");
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, p, &geo, 0, err, sizeof err) == STREAM_ERROR);
    TASK_CHECK(err[0] != '\0');
    if (w) stream_window_destroy(w);
    w = NULL;

    tp(p, sizeof p, "err_cfmt.y4m");
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, p, &geo, 0, err, sizeof err) == STREAM_ERROR);
    TASK_CHECK(strstr(err, "pixel format") != NULL);
    if (w) stream_window_destroy(w);
    w = NULL;

    tp(p, sizeof p, "err_interlace.y4m");
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, p, &geo, 0, err, sizeof err) == STREAM_ERROR);
    TASK_CHECK(strstr(err, "interlaced") != NULL);
    if (w) stream_window_destroy(w);
    w = NULL;

    tp(p, sizeof p, "err_trunc_header.y4m");
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, p, &geo, 0, err, sizeof err) == STREAM_ERROR);
    if (w) stream_window_destroy(w);
    w = NULL;

    /* Marker line too long: header accepted, first frame marker rejected. */
    tp(p, sizeof p, "err_long_marker.y4m");
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, p, &geo, 0, err, sizeof err) == STREAM_OK);
    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);
    TASK_CHECK(stream_window_fetch(w, 0, &f) == STREAM_ERROR);
    close_yuv_frame_lbd(&f);
    stream_window_destroy(w);
    w = NULL;

    /* Truncated frame payload at a non-boundary. */
    tp(p, sizeof p, "err_trunc_frame.y4m");
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, p, &geo, 0, err, sizeof err) == STREAM_OK);
    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);
    TASK_CHECK(stream_window_fetch(w, 0, &f) == STREAM_ERROR);
    close_yuv_frame_lbd(&f);
    stream_window_destroy(w);
    return 0;
}

/* ------------------------------------------------------------------ */
/* StreamReorder group                                                 */
/* ------------------------------------------------------------------ */

static int case_reorder_schedule_golden(void)
{
    static const int e9_3[] = {0,4,2,1,3,8,6,5,7};
    static const int e9_7[] = {0,4,2,1,3,5,6};
    static const int e9_4[] = {0,1,2,3};
    static const int e6_6[] = {0,4,2,1,3,5};
    static const int e16_dy0[] = {0,4,1,2,3,8,5,6,7,12,9,10,11,13,14,15};
    static const int e32_nrp0[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
                                   16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31};
    static const int e32_nrp1[] = {0,2,1,4,3,6,5,8,7,10,9,12,11,14,13,16,
                                   15,18,17,20,19,22,21,24,23,26,25,28,27,30,29,31};
    static const int e32_nrp3[] = {0,4,2,1,3,8,6,5,7,12,10,9,11,16,14,13,
                                   15,20,18,17,19,24,22,21,23,28,26,25,27,29,30,31};
    static const int e32_nrp7[] = {0,8,4,2,6,1,3,5,7,16,12,10,14,9,11,13,
                                   15,24,20,18,22,17,19,21,23,25,26,27,28,29,30,31};
    static const int e32_nrp15[] = {0,16,8,4,12,2,6,10,14,1,3,5,7,9,11,13,
                                    15,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31};

    TASK_CHECK(expect_seq(9, 9, 3, 1, e9_3, 9));
    TASK_CHECK(expect_seq(9, 7, 3, 1, e9_7, 7));    /* insufficient GOP tail */
    TASK_CHECK(expect_seq(9, 4, 3, 1, e9_4, 4));   /* whole segment < one GOP */
    TASK_CHECK(expect_seq(6, 6, 3, 1, e6_6, 6));
    TASK_CHECK(expect_seq(16, 16, 3, 0, e16_dy0, 16)); /* dyadic switch off */
    TASK_CHECK(expect_seq(32, 32, 0, 1, e32_nrp0, 32));
    TASK_CHECK(expect_seq(32, 32, 1, 1, e32_nrp1, 32));
    TASK_CHECK(expect_seq(32, 32, 3, 1, e32_nrp3, 32));
    TASK_CHECK(expect_seq(32, 32, 7, 1, e32_nrp7, 32));
    TASK_CHECK(expect_seq(32, 32, 15, 1, e32_nrp15, 32));
    return 0;
}

static int case_reorder_window_follows_schedule(void)
{
    char path[1024], err[256];
    stream_geo_t geo;
    yuv_frame_t f;
    static const int nrps[5] = {0, 1, 3, 7, 15};
    int ni;

    tp(path, sizeof path, "reorder32.yuv");
    TASK_CHECK(write_raw8(path, 32) == 0);

    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);

    for (ni = 0; ni < 5; ni++)
    {
        int nrp = nrps[ni];
        stream_window_t *w = NULL;
        int seq[128];
        int count, i;
        memset(&geo, 0, sizeof geo);
        geo.width = T_W; geo.height = T_H; geo.frame_rate = 30.0f;
        geo.subsample = 420; geo.input_bitdepth = 8;
        memset(err, 0, sizeof err);
        TASK_CHECK(stream_window_create(&w, path, &geo, nrp, err, sizeof err) == STREAM_OK);
        if (w == NULL) { printf("  nrp=%d create: %s\n", nrp, err); break; }
        TASK_CHECK(stream_window_capacity(w) == nrp + 2);

        count = stream_schedule_sequence(32, 32, nrp, 1, seq, 128);
        TASK_CHECK(count == 32);
        for (i = 0; i < count; i++)
        {
            int rel = seq[i];
            TASK_CHECK(stream_window_fetch(w, rel, &f) == STREAM_OK);
            TASK_CHECK(f.y[5 * f.stride_y + 10] == (uint8_t)expected_y(10, 5,rel));
        }
        stream_window_destroy(w);
    }
    close_yuv_frame_lbd(&f);
    return 0;
}

static int case_reorder_skip_frames(void)
{
    char path9[1024], path3[1024], err[256];
    stream_geo_t geo;
    stream_window_t *w = NULL;
    yuv_frame_t f;

    tp(path9, sizeof path9, "skip9.yuv");
    tp(path3, sizeof path3, "skip3.yuv");
    TASK_CHECK(write_raw8(path9, 9) == 0);
    TASK_CHECK(write_raw8(path3, 3) == 0);

    memset(&geo, 0, sizeof geo);
    geo.width = T_W; geo.height = T_H; geo.frame_rate = 30.0f;
    geo.subsample = 420; geo.input_bitdepth = 8;
    memset(err, 0, sizeof err);
    TASK_CHECK(stream_window_create(&w, path9, &geo, 3, err, sizeof err) == STREAM_OK);
    TASK_CHECK(stream_window_skip(w, 2) == STREAM_OK);
    memset(&f, 0, sizeof f);
    create_yuv_frame_lbd(&f, T_W, T_H, 420, 0, 0, 8, 8);
    /* Segment rel 0 is the third complete input frame (display index 2). */
    TASK_CHECK(stream_window_fetch(w, 0, &f) == STREAM_OK);
    TASK_CHECK(f.y[5 * f.stride_y + 10] == (uint8_t)expected_y(10, 5,2));
    close_yuv_frame_lbd(&f);
    stream_window_destroy(w);

    /* Skipping more complete frames than exist must be a clear error. */
    TASK_CHECK(stream_window_create(&w, path3, &geo, 1, err, sizeof err) == STREAM_OK);
    TASK_CHECK(stream_window_skip(w, 5) == STREAM_ERROR);
    stream_window_destroy(w);
    return 0;
}

/* ------------------------------------------------------------------ */
/* StreamProcess group                                                 */
/* ------------------------------------------------------------------ */

static char g_thorenc[4096];
static char g_thordec[4096];
static int g_tools_ready = 0;

static void ensure_tools(void)
{
    if (!g_tools_ready)
    {
        find_tool("THORENC", "Thorenc", g_thorenc, sizeof g_thorenc);
        find_tool("THORDEC", "Thordec", g_thordec, sizeof g_thordec);
        g_tools_ready = 1;
    }
}

static int case_process_handshake(void)
{
    const char *d = test_dir();
    char src[1024], bit[1024], rec[1024], refbit[1024], refrec[1024];
    char hslog[1024], hserr[1024], reflog[1024], declog[1024], decyuv[1024];
    char *hargs[64], *rargs[64], *dargs[4];
    static const char *extra[] = {"-n", "16", "-num_reorder_pics", "3",
                                  "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    int inp[2], outp[2];
    pid_t pid;
    int n, progress = 0, status = 0, it;
    char cap[1 << 18];
    size_t caplen = 0;

    ensure_tools();
    tp(src, sizeof src, "hs16.yuv");
    tp(bit, sizeof bit, "hs.bit");
    tp(rec, sizeof rec, "hs.rec.yuv");
    tp(refbit, sizeof refbit, "hs.ref.bit");
    tp(refrec, sizeof refrec, "hs.ref.rec.yuv");
    tp(hslog, sizeof hslog, "hs.stdout.log");
    tp(hserr, sizeof hserr, "hs.stderr.log");
    tp(reflog, sizeof reflog, "hs.ref.log");
    tp(declog, sizeof declog, "hs.decode.log");
    tp(decyuv, sizeof decyuv, "hs.dec.yuv");
    TASK_CHECK(write_raw8(src, 16) == 0);

    build_enc_args(hargs, 64, "-", 1, bit, rec, extra);

    TASK_CHECK(pipe(inp) == 0);
    TASK_CHECK(pipe(outp) == 0);
    signal(SIGPIPE, SIG_IGN);

    pid = fork();
    TASK_CHECK(pid >= 0);
    if (pid == 0)
    {
        int ef;
        dup2(inp[0], STDIN_FILENO);
        dup2(outp[1], STDOUT_FILENO);
        ef = open(hserr, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (ef >= 0) { dup2(ef, STDERR_FILENO); if (ef > 2) close(ef); }
        close(inp[0]); close(inp[1]);
        close(outp[0]); close(outp[1]);
        execv(g_thorenc, hargs);
        _exit(127);
    }

    close(inp[0]);
    close(outp[1]);

    /* Producer: send the first lookahead window (4 complete frames for
     * num_reorder_pics=3) in chunks, then keep the write end open. */
    for (n = 0; n < 4; n++)
    {
        uint8_t fr[T_FS];
        gen_frame8(n, fr);
        write_chunked_fd(inp[1], fr);
    }

    /* Wait for encoder output progress BEFORE sending the remaining frames.
     * The per-frame records are flushed by Thorenc after every encoded frame. */
    for (it = 0; it < 900 && !progress; it++)
    {
        struct pollfd pfd;
        ssize_t r;
        pfd.fd = outp[0];
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 100) > 0 && (pfd.revents & POLLIN))
        {
            r = read(outp[0], cap + caplen, sizeof cap - caplen - 1);
            if (r > 0)
            {
                caplen += (size_t)r;
                cap[caplen] = '\0';
                if (buffer_has_progress(cap, caplen))
                    progress = 1;
            }
            else if (r == 0)
                break;
        }
    }

    if (!progress)
    {
        char eb[4096];
        FILE *ef = fopen(hserr, "rb");
        printf("  HANDSHAKE: no encoder progress after first window\n");
        if (ef)
        {
            size_t rd = fread(eb, 1, sizeof eb - 1, ef);
            eb[rd] = '\0';
            printf("  encoder stderr:\n%s\n", eb);
            fclose(ef);
        }
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        close(inp[1]); close(outp[0]);
        return 1;
    }
    printf("  handshake: encoder reported progress after the first window while pipe stayed open\n");

    /* Now send the rest of the frames and close the write end. */
    for (n = 4; n < 16; n++)
    {
        uint8_t fr[T_FS];
        gen_frame8(n, fr);
        write_chunked_fd(inp[1], fr);
    }
    close(inp[1]);

    for (;;)
    {
        ssize_t r = read(outp[0], cap + caplen, sizeof cap - caplen - 1);
        if (r <= 0) break;
        caplen += (size_t)r;
        if (caplen >= sizeof cap - 1) break;
    }
    close(outp[0]);

    TASK_CHECK(waitpid(pid, &status, 0) == pid);
    TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    TASK_CHECK(file_size_bytes(bit) > 0);
    TASK_CHECK(file_size_bytes(rec) == 16 * T_FS);

    /* The handshake stream must match the seekable entry byte for byte. */
    build_enc_args(rargs, 64, src, 0, refbit, refrec, extra);
    TASK_CHECK(run_argv(g_thorenc, rargs, NULL, reflog, reflog) == 0);
    TASK_CHECK(files_equal(bit, refbit));
    TASK_CHECK(files_equal(rec, refrec));

    dargs[0] = (char *)"Thordec";
    dargs[1] = (char *)bit;
    dargs[2] = (char *)decyuv;
    dargs[3] = NULL;
    TASK_CHECK(run_argv(g_thordec, dargs, NULL, declog, declog) == 0);
    TASK_CHECK(file_size_bytes(decyuv) == 16 * T_FS);
    TASK_CHECK(files_equal(rec, decyuv));
    return 0;
}

struct seg_scenario
{
    const char *name;
    const char *file;
    const char *const *extra;
};

static int case_process_byte_identity(void)
{
    char seg16[1024], seg32[1024];
    static const char *ex_n9[] = {"-n", "9", "-num_reorder_pics", "3",
                                   "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const char *ex_skip2[] = {"-skip", "2", "-n", "9", "-num_reorder_pics", "3",
                                    "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const char *ex_skip4[] = {"-skip", "4", "-n", "8", "-num_reorder_pics", "3",
                                     "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const char *ex_nrp1[] = {"-n", "32", "-num_reorder_pics", "1",
                                    "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const char *ex_nrp7[] = {"-n", "32", "-num_reorder_pics", "7",
                                     "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const char *ex_nrp15[] = {"-n", "32", "-num_reorder_pics", "15",
                                    "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const char *ex_nrp0[] = {"-n", "32", "-num_reorder_pics", "0",
                                    "-max_num_ref", "1", NULL};
    static const char *ex_dy0[] = {"-n", "16", "-num_reorder_pics", "3",
                                    "-max_num_ref", "2", "-dyadic_coding", "0", NULL};
    static const struct seg_scenario scenarios[] = {
        {"n9_nrp3",      "proc_seg16.yuv", ex_n9},
        {"skip2_n9",     "proc_seg16.yuv", ex_skip2},
        {"skip4_n8",     "proc_seg16.yuv", ex_skip4},
        {"n32_nrp1",     "proc_seg32.yuv", ex_nrp1},
        {"n32_nrp7",     "proc_seg32.yuv", ex_nrp7},
        {"n32_nrp15",    "proc_seg32.yuv", ex_nrp15},
        {"n32_nrp0",     "proc_seg32.yuv", ex_nrp0},
        {"n16_nrp3_dy0", "proc_seg16.yuv", ex_dy0},
    };
    char src16[1024], src32[1024];
    size_t len16, len32;
    uint8_t *data16, *data32;
    unsigned si;

    ensure_tools();
    tp(src16, sizeof src16, "proc_seg16.yuv");
    tp(src32, sizeof src32, "proc_seg32.yuv");
    TASK_CHECK(write_raw8(src16, 16) == 0);
    TASK_CHECK(write_raw8(src32, 32) == 0);
    data16 = read_file_all(src16, &len16);
    data32 = read_file_all(src32, &len32);
    TASK_CHECK(data16 != NULL && data32 != NULL);

    for (si = 0; si < sizeof scenarios / sizeof scenarios[0]; si++)
    {
        const struct seg_scenario *sc = &scenarios[si];
        char src[1024], sb[1024], fb[1024], pb[1024], sr[1024], fr[1024], pr[1024];
        char slog[1024], flog[1024], plog[1024];
        char *sargs[64], *fargs[64], *pargs[64];
        const uint8_t *pdata;
        size_t plen;

        tp(src, sizeof src, sc->file);
        snprintf(sb, sizeof sb, "%s/%s.seek.bit", test_dir(), sc->name);
        snprintf(fb, sizeof fb, "%s/%s.file.bit", test_dir(), sc->name);
        snprintf(pb, sizeof pb, "%s/%s.pipe.bit", test_dir(), sc->name);
        snprintf(sr, sizeof sr, "%s/%s.seek.rec", test_dir(), sc->name);
        snprintf(fr, sizeof fr, "%s/%s.file.rec", test_dir(), sc->name);
        snprintf(pr, sizeof pr, "%s/%s.pipe.rec", test_dir(), sc->name);
        snprintf(slog, sizeof slog, "%s/%s.seek.log", test_dir(), sc->name);
        snprintf(flog, sizeof flog, "%s/%s.file.log", test_dir(), sc->name);
        snprintf(plog, sizeof plog, "%s/%s.pipe.log", test_dir(), sc->name);

        pdata = (strcmp(sc->file, "proc_seg32.yuv") == 0) ? data32 : data16;
        plen = (strcmp(sc->file, "proc_seg32.yuv") == 0) ? len32 : len16;

        build_enc_args(sargs, 64, src, 0, sb, sr, sc->extra);
        build_enc_args(fargs, 64, src, 1, fb, fr, sc->extra);
        build_enc_args(pargs, 64, "-", 1, pb, pr, sc->extra);

        TASK_CHECK(run_argv(g_thorenc, sargs, NULL, slog, slog) == 0);
        TASK_CHECK(run_argv(g_thorenc, fargs, NULL, flog, flog) == 0);
        TASK_CHECK(run_argv_pipe_stdin(g_thorenc, pargs, pdata, plen, plog, plog) == 0);

        TASK_CHECK(files_equal(sb, fb));   /* addressable file vs stream file */
        TASK_CHECK(files_equal(sb, pb));   /* addressable file vs stdin pipe */
        TASK_CHECK(files_equal(sr, fr));
        TASK_CHECK(files_equal(sr, pr));
        if (!files_equal(sb, pb))
            printf("  scenario %s bitstream mismatch\n", sc->name);
    }
    free(data16);
    free(data32);
    return 0;
}

static int case_process_short_tail_and_truncation(void)
{
    char m7[1024], m4[1024];
    char s7bit[1024], p7bit[1024], s7rec[1024], p7rec[1024];
    char s4bit[1024], p4bit[1024], s4rec[1024], p4rec[1024];
    char s7log[1024], p7log[1024], s4log[1024], p4log[1024];
    char *s7args[64], *p7args[64], *s4args[64], *p4args[64];
    static const char *ex9[] = {"-n", "9", "-num_reorder_pics", "3",
                                 "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const int exp7[] = {0,4,2,1,3,5,6};
    static const int exp4[] = {0,1,2,3};
    int seq[128], cnt;
    const char *d = test_dir();
    char path[1024], logp[1024], bitm[1024], recm[1024], *args[32];
    static const char *minimal[] = {"-n", "9", NULL};
    const char *bad_files[] = {"err_long_header.y4m", "err_cfmt.y4m",
                               "err_interlace.y4m", "err_long_marker.y4m",
                               "err_trunc_frame.y4m", "err_trunc_header.y4m",
                               "err_trunc_raw.yuv"};
    unsigned bi;

    ensure_tools();
    write_error_assets(d);
    tp(m7, sizeof m7, "proc_m7.yuv");
    tp(m4, sizeof m4, "proc_m4.yuv");
    TASK_CHECK(write_raw8(m7, 7) == 0);
    TASK_CHECK(write_raw8(m4, 4) == 0);

    /* Seven frames with -n 9: incomplete GOP tail -> PPP drain, golden order. */
    snprintf(s7bit, sizeof s7bit, "%s/tail7.seek.bit", d);
    snprintf(p7bit, sizeof p7bit, "%s/tail7.pipe.bit", d);
    snprintf(s7rec, sizeof s7rec, "%s/tail7.seek.rec", d);
    snprintf(p7rec, sizeof p7rec, "%s/tail7.pipe.rec", d);
    snprintf(s7log, sizeof s7log, "%s/tail7.seek.log", d);
    snprintf(p7log, sizeof p7log, "%s/tail7.pipe.log", d);
    build_enc_args(s7args, 64, m7, 0, s7bit, s7rec, ex9);
    build_enc_args(p7args, 64, "-", 1, p7bit, p7rec, ex9);
    TASK_CHECK(run_argv(g_thorenc, s7args, NULL, s7log, s7log) == 0);
    {
        uint8_t *data; size_t len;
        data = read_file_all(m7, &len);
        TASK_CHECK(data != NULL);
        TASK_CHECK(run_argv_pipe_stdin(g_thorenc, p7args, data, len, p7log, p7log) == 0);
        free(data);
    }
    TASK_CHECK(file_size_bytes(p7rec) == 7 * T_FS);
    TASK_CHECK(files_equal(s7bit, p7bit));
    TASK_CHECK(files_equal(s7rec, p7rec));
    cnt = parse_frame_seq(p7log, seq, 128);
    TASK_CHECK(cnt == 7);
    TASK_CHECK(memcmp(seq, exp7, sizeof exp7) == 0);

    /* Four frames with -n 9: the first sub-GOP does not fit -> PPP from frame 1. */
    snprintf(s4bit, sizeof s4bit, "%s/tail4.seek.bit", d);
    snprintf(p4bit, sizeof p4bit, "%s/tail4.pipe.bit", d);
    snprintf(s4rec, sizeof s4rec, "%s/tail4.seek.rec", d);
    snprintf(p4rec, sizeof p4rec, "%s/tail4.pipe.rec", d);
    snprintf(s4log, sizeof s4log, "%s/tail4.seek.log", d);
    snprintf(p4log, sizeof p4log, "%s/tail4.pipe.log", d);
    build_enc_args(s4args, 64, m4, 0, s4bit, s4rec, ex9);
    build_enc_args(p4args, 64, "-", 1, p4bit, p4rec, ex9);
    TASK_CHECK(run_argv(g_thorenc, s4args, NULL, s4log, s4log) == 0);
    {
        uint8_t *data; size_t len;
        data = read_file_all(m4, &len);
        TASK_CHECK(data != NULL);
        TASK_CHECK(run_argv_pipe_stdin(g_thorenc, p4args, data, len, p4log, p4log) == 0);
        free(data);
    }
    TASK_CHECK(file_size_bytes(p4rec) == 4 * T_FS);
    TASK_CHECK(files_equal(s4bit, p4bit));
    cnt = parse_frame_seq(p4log, seq, 128);
    TASK_CHECK(cnt == 4);
    TASK_CHECK(memcmp(seq, exp4, sizeof exp4) == 0);

    /* Every malformed/truncated input must make the encoder exit nonzero. */
    for (bi = 0; bi < sizeof bad_files / sizeof bad_files[0]; bi++)
    {
        char bitf[1024], recf[1024], logf[1024];
        int rc;
        tp(path, sizeof path, bad_files[bi]);
        snprintf(bitf, sizeof bitf, "%s/err-%s.bit", d, bad_files[bi]);
        snprintf(recf, sizeof recf, "%s/err-%s.rec", d, bad_files[bi]);
        snprintf(logf, sizeof logf, "%s/err-%s.log", d, bad_files[bi]);
        build_enc_args(args, 32, path, 1, bitf, recf, minimal);
        rc = run_argv(g_thorenc, args, NULL, logf, logf);
        TASK_CHECK(rc != 0);
        if (rc == 0)
            printf("  expected failure for %s but encoder succeeded\n", bad_files[bi]);
    }

    /* Missing input file also fails cleanly. */
    tp(path, sizeof path, "definitely_missing_input.yuv");
    snprintf(logp, sizeof logp, "%s/missing.log", d);
    snprintf(bitm, sizeof bitm, "%s/missing.bit", d);
    snprintf(recm, sizeof recm, "%s/missing.rec", d);
    build_enc_args(args, 32, path, 1, bitm, recm, minimal);
    TASK_CHECK(run_argv(g_thorenc, args, NULL, logp, logp) != 0);
    return 0;
}

static int case_process_y4m_equivalence(void)
{
    char p10[1024], r10[1024], r8[1024], jpeg[1024], c420[1024], tags[1024];
    char b_p10[1024], b_r10[1024], b_r8[1024], b_jpeg[1024], b_c420[1024], b_tags[1024];
    char r_p10[1024], r_r8[1024], d_p10[1024], d_r8[1024], lg[1024];
    char *a_p10[64], *a_r10[64], *a_r8[64], *a_j[64], *a_c[64], *a_t[64], *da[4];
    static const char *ex9[] = {"-n", "9", "-num_reorder_pics", "3",
                                "-max_num_ref", "2", "-dyadic_coding", "1", NULL};
    static const char *ex10[] = {"-n", "9", "-num_reorder_pics", "3",
                                 "-max_num_ref", "2", "-dyadic_coding", "1",
                                 "-input_bitdepth", "10", NULL};
    const char *d = test_dir();

    ensure_tools();
    tp(p10, sizeof p10, "proc_p10.y4m");
    tp(r10, sizeof r10, "proc_raw10.yuv");
    tp(r8, sizeof r8, "proc_raw8.yuv");
    tp(jpeg, sizeof jpeg, "proc_jpeg.y4m");
    tp(c420, sizeof c420, "proc_c420.y4m");
    tp(tags, sizeof tags, "proc_tags.y4m");
    TASK_CHECK(write_y4m(p10, 9, "C420p10", 1, 1) == 0);
    TASK_CHECK(write_raw10le(r10, 9) == 0);
    TASK_CHECK(write_raw8(r8, 9) == 0);
    TASK_CHECK(write_y4m(jpeg, 9, "C420jpeg", 0, 0) == 0);
    TASK_CHECK(write_y4m(c420, 9, "C420", 0, 0) == 0);
    TASK_CHECK(write_y4m(tags, 9, "C420", 0, 1) == 0);

    snprintf(b_p10, sizeof b_p10, "%s/y4m10.bit", d);
    snprintf(b_r10, sizeof b_r10, "%s/raw10.bit", d);
    snprintf(b_r8, sizeof b_r8, "%s/raw8.bit", d);
    snprintf(b_jpeg, sizeof b_jpeg, "%s/jpeg.bit", d);
    snprintf(b_c420, sizeof b_c420, "%s/c420.bit", d);
    snprintf(b_tags, sizeof b_tags, "%s/tags.bit", d);
    snprintf(r_p10, sizeof r_p10, "%s/y4m10.rec", d);
    snprintf(r_r8, sizeof r_r8, "%s/raw8.rec", d);
    snprintf(d_p10, sizeof d_p10, "%s/y4m10.dec.yuv", d);
    snprintf(d_r8, sizeof d_r8, "%s/raw8.dec.yuv", d);
    snprintf(lg, sizeof lg, "%s/y4m-equiv.log", d);

    build_enc_args(a_p10, 64, p10, 1, b_p10, r_p10, ex9);
    build_enc_args(a_r10, 64, r10, 1, b_r10, r_r8, ex10);
    build_enc_args(a_r8, 64, r8, 1, b_r8, r_r8, ex9);
    build_enc_args(a_j, 64, jpeg, 1, b_jpeg, r_r8, ex9);
    build_enc_args(a_c, 64, c420, 1, b_c420, r_r8, ex9);
    build_enc_args(a_t, 64, tags, 1, b_tags, r_r8, ex9);

    TASK_CHECK(run_argv(g_thorenc, a_p10, NULL, lg, lg) == 0);
    TASK_CHECK(run_argv(g_thorenc, a_r10, NULL, lg, lg) == 0);
    TASK_CHECK(run_argv(g_thorenc, a_r8, NULL, lg, lg) == 0);
    TASK_CHECK(run_argv(g_thorenc, a_j, NULL, lg, lg) == 0);
    TASK_CHECK(run_argv(g_thorenc, a_c, NULL, lg, lg) == 0);
    TASK_CHECK(run_argv(g_thorenc, a_t, NULL, lg, lg) == 0);

    /* 10-bit Y4M (little endian, samples = 8-bit values << 2) is equivalent
     * both to the matching raw 10-bit stream and to the down-shifted 8-bit raw. */
    TASK_CHECK(files_equal(b_p10, b_r10));
    TASK_CHECK(files_equal(b_p10, b_r8));
    /* The three 8-bit Y4M variants and the tagged variant carry the same pixels. */
    TASK_CHECK(files_equal(b_jpeg, b_r8));
    TASK_CHECK(files_equal(b_c420, b_r8));
    TASK_CHECK(files_equal(b_tags, b_c420));

    da[0] = (char *)"Thordec";
    da[1] = b_p10; da[2] = d_p10; da[3] = NULL;
    TASK_CHECK(run_argv(g_thordec, da, NULL, lg, lg) == 0);
    da[1] = b_r8; da[2] = d_r8;
    TASK_CHECK(run_argv(g_thordec, da, NULL, lg, lg) == 0);
    TASK_CHECK(file_size_bytes(d_p10) == 9 * T_FS);
    TASK_CHECK(file_size_bytes(d_r8) == 9 * T_FS);
    TASK_CHECK(files_equal(d_p10, d_r8));
    TASK_CHECK(files_equal(r_p10, d_p10));
    return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] =
{
    { "StreamInput",   "RawFramePixels",        case_input_raw_pixels },
    { "StreamInput",   "ChunkedFifoDelivery",    case_input_chunked_fifo },
    { "StreamInput",   "Y4MHeaderFieldsLabels",  case_input_y4m_header },
    { "StreamInput",   "Y4M10LittleEndian",     case_input_y4m10_le },
    { "StreamInput",   "ParseErrorReporting",   case_input_parse_errors },

    { "StreamReorder", "ScheduleGoldenSequences", case_reorder_schedule_golden },
    { "StreamReorder", "WindowFollowsSchedule",  case_reorder_window_follows_schedule },
    { "StreamReorder", "SkipCompleteFrames",     case_reorder_skip_frames },

    { "StreamProcess", "ParentChildHandshake",   case_process_handshake },
    { "StreamProcess", "ByteIdentitySegments",   case_process_byte_identity },
    { "StreamProcess", "ShortTailAndTruncation", case_process_short_tail_and_truncation },
    { "StreamProcess", "Y4M10PixelEquivalence",  case_process_y4m_equivalence },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
