/*
 * stream_export.c -- streaming export example for Thorenc.
 *
 * Build (from the repository root, no third party dependencies):
 *
 *     cc -std=c99 -O1 -D_POSIX_C_SOURCE=200809L \
 *        examples/stream_export.c -o stream_export
 *
 * Run:
 *
 *     ./stream_export <output_directory>
 *
 * The program generates nine 64x64 I420 frames (the same deterministic
 * pattern as task_support/fixture.c), pushes them to the real Thorenc binary
 * through a POSIX pipe in small chunks with "-stream_input 1 -if -" (so B
 * frame reordering is preserved inside the encoder and no whole YUV file is
 * ever written), then runs Thordec on the produced bitstream.  The output
 * directory receives:
 *
 *     out.bit       - the Thorenc bitstream
 *     recon.yuv     - the encoder's display-order reconstruction (if -rf)
 *     decoded.yuv   - Thordec output, pixel-identical to recon.yuv
 *     decode.log    - decoder console output
 *
 * Thorenc/Thordec are located from $THORENC/$THORDEC when set, otherwise next
 * to this executable (the task build puts them in .task-build/), and finally
 * on PATH.
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/types.h>

#define EX_W 64
#define EX_H 64
#define EX_FRAMES 9
#define EX_Y_SIZE (EX_W * EX_H)
#define EX_C_SIZE ((EX_W / 2) * (EX_H / 2))
#define EX_FRAME_SIZE (EX_Y_SIZE + 2 * EX_C_SIZE)   /* 6144 for 64x64 I420 */

static void die(const char *what)
{
    fprintf(stderr, "stream_export: %s: %s\n", what, strerror(errno));
    exit(1);
}

/* Resolve a tool binary: env override -> sibling of argv[0] -> PATH name. */
static const char *resolve_tool(const char *env_name, const char *fallback_name,
                               char *buf, size_t bufsz, const char *argv0)
{
    const char *env = getenv(env_name);
    if (env != NULL && env[0] != '\0' && access(env, X_OK) == 0)
    {
        snprintf(buf, bufsz, "%s", env);
        return buf;
    }
    if (argv0 != NULL)
    {
        const char *slash = strrchr(argv0, '/');
        if (slash != NULL)
        {
            size_t dirlen = (size_t)(slash - argv0);
            int n = snprintf(buf, bufsz, "%.*s/%s", (int)dirlen, argv0, fallback_name);
            if (n > 0 && (size_t)n < bufsz && access(buf, X_OK) == 0)
                return buf;
        }
    }
    return fallback_name;   /* execvp() searches PATH */
}

/* Fill frame n with the deterministic 64x64 I420 pattern. */
static void make_frame(int n, uint8_t *frame)
{
    int x, y, p, i, off = 0;
    for (y = 0; y < EX_H; y++)
    {
        for (x = 0; x < EX_W; x++)
        {
            int v = x * 3 + y * 2 + n * 17;
            if (x > n * 3 && x < n * 3 + 12)
                v += 40;
            frame[off++] = (uint8_t)(v & 255);
        }
    }
    for (p = 0; p < 2; p++)
    {
        int base = 96 + p * 40 + n * 2;
        for (i = 0; i < EX_C_SIZE; i++)
            frame[off++] = (uint8_t)(base & 255);
    }
    if (off != EX_FRAME_SIZE)
   {
        fprintf(stderr, "stream_export: internal frame size error (%d)\n", off);
        exit(2);
    }
}

static void write_all(int fd, const uint8_t *buf, size_t len)
{
    size_t done = 0;
    while (done < len)
    {
        ssize_t n = write(fd, buf + done, len - done);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            die("write to encoder pipe");
        }
        done += (size_t)n;
    }
}

/* Write one frame in irregular small chunks so the reader must assemble
 * arbitrarily split arrivals. */
static void write_frame_chunked(int fd, const uint8_t *frame)
{
    size_t off = 0;
    while (off < EX_FRAME_SIZE)
    {
        size_t chunk = 257 + (off % 900);   /* 257..1156 bytes */
        if (chunk > EX_FRAME_SIZE - off)
            chunk = EX_FRAME_SIZE - off;
        write_all(fd, frame + off, chunk);
        off += chunk;
    }
}

static int run_decoder(const char *thordec, const char *in_bit,
                       const char *out_yuv, const char *log_path)
{
    pid_t pid = fork();
    if (pid < 0)
        die("fork Thordec");

    if (pid == 0)
    {
        int logfd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (logfd >= 0)
        {
            dup2(logfd, STDOUT_FILENO);
            dup2(logfd, STDERR_FILENO);
            if (logfd > STDERR_FILENO)
                close(logfd);
        }
        execlp(thordec, "Thordec", in_bit, out_yuv, (char *)NULL);
        fprintf(stderr, "stream_export: cannot exec %s: %s\n", thordec, strerror(errno));
        _exit(127);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0)
        die("waitpid Thordec");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
    {
        fprintf(stderr, "stream_export: Thordec failed (status=0x%x, see %s)\n",
                status, log_path);
        return -1;
    }
    return 0;
}

static long file_size(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    return (long)st.st_size;
}

int main(int argc, char **argv)
{
    char dir[4096];
    char out_bit[4200], recon_yuv[4200], decoded_yuv[4200], decode_log[4200];
    char enc_path[4096], dec_path[4096];
    const char *thorenc, *thordec;
    int pipefd[2];
    uint8_t *frame;
    int n;

    if (argc != 2)
    {
        fprintf(stderr, "usage: %s <output_directory>\n", argv[0]);
        return 2;
    }
    snprintf(dir, sizeof(dir), "%s", argv[1]);
    if (mkdir(dir, 0777) != 0 && errno != EEXIST)
        die("mkdir output directory");

    snprintf(out_bit, sizeof(out_bit), "%s/out.bit", dir);
    snprintf(recon_yuv, sizeof(recon_yuv), "%s/recon.yuv", dir);
    snprintf(decoded_yuv, sizeof(decoded_yuv), "%s/decoded.yuv", dir);
    snprintf(decode_log, sizeof(decode_log), "%s/decode.log", dir);

    thorenc = resolve_tool("THORENC", "Thorenc", enc_path, sizeof(enc_path), argv[0]);
    thordec = resolve_tool("THORDEC", "Thordec", dec_path, sizeof(dec_path), argv[0]);
    printf("stream_export: encoder=%s\n", thorenc);
    printf("stream_export: decoder=%s\n", thordec);
    printf("stream_export: output directory=%s\n", dir);

    frame = (uint8_t *)malloc(EX_FRAME_SIZE);
    if (frame == NULL)
        die("malloc frame");

    if (pipe(pipefd) != 0)
        die("pipe");

    signal(SIGPIPE, SIG_IGN);

    /* Start the encoder with the read end of the pipe as stdin. */
    pid_t enc_pid = fork();
    if (enc_pid < 0)
        die("fork Thorenc");
    if (enc_pid == 0)
    {
        if (dup2(pipefd[0], STDIN_FILENO) < 0)
            _exit(127);
        close(pipefd[0]);
        close(pipefd[1]);
        char *args[32];
        int a = 0;
        args[a++] = (char *)"Thorenc";
        args[a++] = (char *)"-stream_input";
        args[a++] = (char *)"1";
        args[a++] = (char *)"-if";
        args[a++] = (char *)"-";
        args[a++] = (char *)"-of";
        args[a++] = out_bit;
        args[a++] = (char *)"-rf";
        args[a++] = recon_yuv;
        args[a++] = (char *)"-width";
        args[a++] = (char *)"64";
        args[a++] = (char *)"-height";
        args[a++] = (char *)"64";
        args[a++] = (char *)"-n";
        args[a++] = (char *)"9";
        args[a++] = (char *)"-qp";
        args[a++] = (char *)"34";
        args[a++] = (char *)"-log2_sb_size";
        args[a++] = (char *)"6";
        args[a++] = (char *)"-num_reorder_pics";
        args[a++] = (char *)"3";
        args[a++] = (char *)"-max_num_ref";
        args[a++] = (char *)"2";
        args[a++] = (char *)"-dyadic_coding";
        args[a++] = (char *)"1";
        args[a++] = (char *)"-snrcalc";
        args[a++] = (char *)"0";
        args[a++] = (char *)"-cdef";
        args[a++] = (char *)"0";
        args[a] = NULL;
        execvp(thorenc, args);
        fprintf(stderr, "stream_export: cannot exec %s: %s\n", thorenc, strerror(errno));
        _exit(127);
    }

    close(pipefd[0]);   /* parent only writes */

    /* Feed nine frames, chunk by chunk, keeping the pipe open until done. */
    for (n = 0; n < EX_FRAMES; n++)
    {
        make_frame(n, frame);
        write_frame_chunked(pipefd[1], frame);
        printf("stream_export: wrote frame %d (%d bytes, chunked)\n", n, EX_FRAME_SIZE);
        fflush(stdout);
    }
    close(pipefd[1]);

    int enc_status = 0;
    if (waitpid(enc_pid, &enc_status, 0) < 0)
        die("waitpid Thorenc");
    free(frame);
    if (!WIFEXITED(enc_status) || WEXITSTATUS(enc_status) != 0)
    {
        fprintf(stderr, "stream_export: Thorenc exited with status 0x%x\n", enc_status);
        return 1;
    }

    long bit_bytes = file_size(out_bit);
    long rec_bytes = file_size(recon_yuv);
    if (bit_bytes <= 0)
    {
        fprintf(stderr, "stream_export: %s is empty or missing\n", out_bit);
        return 1;
    }
    printf("stream_export: Thorenc produced %s (%ld bytes); recon %ld bytes\n",
           out_bit, bit_bytes, rec_bytes);

    if (run_decoder(thordec, out_bit, decoded_yuv, decode_log) != 0)
        return 1;

    long dec_bytes = file_size(decoded_yuv);
    if (dec_bytes != (long)EX_FRAMES * EX_FRAME_SIZE)
    {
        fprintf(stderr, "stream_export: decoded.yuv has %ld bytes, expected %d\n",
                dec_bytes, EX_FRAMES * EX_FRAME_SIZE);
        return 1;
    }
    if (rec_bytes == dec_bytes)
    {
        FILE *a = fopen(recon_yuv, "rb");
        FILE *b = fopen(decoded_yuv, "rb");
        int same = 1;
        if (a == NULL || b == NULL)
        {
            fprintf(stderr, "stream_export: cannot compare recon/decoded\n");
            return 1;
        }
        int ca, cb;
        for (;;)
        {
            ca = fgetc(a);
            cb = fgetc(b);
            if (ca == EOF || cb == EOF)
            {
                if (ca != cb)
                    same = 0;       /* length differs */
                break;
            }
            if (ca != cb) { same = 0; break; }
        }
        fclose(a);
        fclose(b);
        if (!same)
        {
            fprintf(stderr, "stream_export: recon.yuv and decoded.yuv differ\n");
            return 1;
        }
    }

    printf("stream_export: OK: %s and %s (%ld bytes, %d frames)\n",
           out_bit, decoded_yuv, dec_bytes, EX_FRAMES);
    return 0;
}
