/*
Example: feed raw I420 frames into Thorenc through a POSIX pipe using
the -stream_input 1 mode, then decode the resulting bitstream.

Usage: stream_export <output-directory>

Writes <output-directory>/out.bit and <output-directory>/decoded.yuv.
The encoder/decoder binaries are taken from the THORENC/THORDEC
environment variables, defaulting to .task-build/Thorenc and
.task-build/Thordec (run from the repository root).
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

#define WIDTH 64
#define HEIGHT 64
#define NUM_FRAMES 9
#define FRAME_SIZE (WIDTH * HEIGHT * 3 / 2)
/* Deliberately odd chunk size so the stream reader sees the header and
   frames arrive in arbitrary pieces. */
#define CHUNK 793

static void gen_frame(unsigned char *dst, int n)
{
  int x, y, p;
  for (y = 0; y < HEIGHT; y++)
    for (x = 0; x < WIDTH; x++)
      *dst++ = (unsigned char)(x * 3 + y * 2 + n * 17 + (x > n * 3 && x < n * 3 + 12 ? 40 : 0));
  for (p = 0; p < 2; p++)
    for (y = 0; y < HEIGHT / 2; y++)
      for (x = 0; x < WIDTH / 2; x++)
        *dst++ = (unsigned char)(96 + p * 40 + n * 2);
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

static int wait_ok(pid_t pid)
{
  int status;
  while (waitpid(pid, &status, 0) < 0)
  {
    if (errno != EINTR)
      return 0;
  }
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(int argc, char **argv)
{
  const char *dir = argc > 1 ? argv[1] : ".";
  const char *encoder = getenv("THORENC");
  const char *decoder = getenv("THORDEC");
  char out_bit[1024], decoded[1024], enc_log[1024], dec_log[1024];
  unsigned char frame[FRAME_SIZE];
  int fds[2];
  pid_t pid;
  int n;

  if (!encoder)
    encoder = ".task-build/Thorenc";
  if (!decoder)
    decoder = ".task-build/Thordec";

  snprintf(out_bit, sizeof(out_bit), "%s/out.bit", dir);
  snprintf(decoded, sizeof(decoded), "%s/decoded.yuv", dir);
  snprintf(enc_log, sizeof(enc_log), "%s/encode.log", dir);
  snprintf(dec_log, sizeof(dec_log), "%s/decode.log", dir);

  /* A broken pipe must not kill us while the encoder is finishing. */
  signal(SIGPIPE, SIG_IGN);

  if (pipe(fds) != 0)
  {
    perror("pipe");
    return 1;
  }

  pid = fork();
  if (pid < 0)
  {
    perror("fork");
    return 1;
  }
  if (pid == 0)
  {
    /* Child: run Thorenc reading the stream from stdin. */
    dup2(fds[0], STDIN_FILENO);
    close(fds[0]);
    close(fds[1]);
    if (!freopen(enc_log, "w", stdout))
      _exit(126);
    execl(encoder, "Thorenc",
          "-stream_input", "1",
          "-if", "-",
          "-of", out_bit,
          "-width", "64",
          "-height", "64",
          "-n", "9",
          "-qp", "34",
          "-log2_sb_size", "6",
          "-num_reorder_pics", "3",
          "-max_num_ref", "2",
          "-dyadic_coding", "1",
          "-snrcalc", "0",
          "-cdef", "0",
          (char *)NULL);
    _exit(127);
  }

  /* Parent: produce NUM_FRAMES frames in small chunks. */
  close(fds[0]);
  for (n = 0; n < NUM_FRAMES; n++)
  {
    size_t off = 0;
    gen_frame(frame, n);
    while (off < FRAME_SIZE)
    {
      size_t len = FRAME_SIZE - off < CHUNK ? FRAME_SIZE - off : CHUNK;
      if (write_all(fds[1], frame + off, len) != 0)
      {
        fprintf(stderr, "stream_export: failed to feed encoder\n");
        close(fds[1]);
        wait_ok(pid);
        return 1;
      }
      off += len;
    }
  }
  close(fds[1]);

  if (!wait_ok(pid))
  {
    fprintf(stderr, "stream_export: encoder failed\n");
    return 1;
  }

  /* Decode the bitstream we just produced. */
  pid = fork();
  if (pid < 0)
  {
    perror("fork");
    return 1;
  }
  if (pid == 0)
  {
    if (!freopen(dec_log, "w", stdout))
      _exit(126);
    execl(decoder, "Thordec", out_bit, decoded, (char *)NULL);
    _exit(127);
  }
  if (!wait_ok(pid))
  {
    fprintf(stderr, "stream_export: decoder failed\n");
    return 1;
  }

  printf("stream_export: wrote %s and %s (%d frames of %dx%d I420 via pipe)\n",
         out_bit, decoded, NUM_FRAMES, WIDTH, HEIGHT);
  return 0;
}
