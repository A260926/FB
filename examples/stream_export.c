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
 * Streaming export example.
 *
 * Generates nine 64x64 I420 frames in memory and feeds them to a real Thorenc
 * process over a POSIX pipe, deliberately splitting every write into small
 * chunks to prove the encoder consumes a non-seekable, piecewise byte stream
 * without a whole-sequence YUV file.  The bitstream and the encoder
 * reconstruction are written into the directory passed as the only argument.
 *
 * Build (see task_support/run.sh):
 *   cc -std=c99 -D_POSIX_C_SOURCE=200809L examples/stream_export.c -o stream_export
 * Run:
 *   ./stream_export <output-directory>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <errno.h>

#define WIDTH 64
#define HEIGHT 64
#define NUM_FRAMES 9
#define Y_SIZE (WIDTH * HEIGHT)
#define C_SIZE ((WIDTH / 2) * (HEIGHT / 2))
#define FRAME_SIZE (Y_SIZE + 2 * C_SIZE)

/* Largest single write() handed to the pipe, to exercise chunked delivery. */
#define CHUNK 377

static const char *encoder_path(void)
{
  const char *p = getenv("THORENC_BIN");
  return (p != NULL && p[0] != '\0') ? p : ".task-build/Thorenc";
}

static void join_paths(char *dst, size_t dst_size, const char *dir, const char *name)
{
  size_t n = (size_t)snprintf(dst, dst_size, "%s/%s", dir, name);
  if (n >= dst_size) {
    fprintf(stderr, "output path too long\n");
    exit(2);
  }
}

/* Deterministic I420 content, one frame at a time into buf. */
static void generate_frame(uint8_t *buf, int frame_index)
{
  int x, y, p, i;
  for (y = 0; y < HEIGHT; ++y)
    for (x = 0; x < WIDTH; ++x)
      *buf++ = (uint8_t)(x * 3 + y * 2 + frame_index * 17 +
                         (x > frame_index * 3 && x < frame_index * 3 + 12 ? 40 : 0));
  for (p = 0; p < 2; ++p)
    for (i = 0; i < C_SIZE; ++i)
      *buf++ = (uint8_t)(96 + p * 40 + frame_index * 2);
}

/* Write all bytes through the fd in small chunks, retrying short writes. */
static int write_all_chunked(int fd, const uint8_t *data, size_t len)
{
  size_t done = 0;
  while (done < len) {
    size_t take = len - done;
    ssize_t n;
    if (take > CHUNK)
      take = CHUNK;
    do {
      n = write(fd, data + done, take);
    } while (n < 0 && errno == EINTR);
    if (n < 0) {
      fprintf(stderr, "pipe write failed: %s\n", strerror(errno));
      return -1;
    }
    done += (size_t)n;
  }
  return 0;
}

int main(int argc, char **argv)
{
  char bit_path[4096], recon_path[4096];
  char nframes[16], qp[16];
  int in_pipe[2];
  pid_t pid;
  int status;
  int frame;

  if (argc != 2) {
    fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
    return 2;
  }
  if (mkdir(argv[1], 0755) != 0 && errno != EEXIST) {
    fprintf(stderr, "cannot create output directory %s: %s\n",
            argv[1], strerror(errno));
    return 2;
  }
  join_paths(bit_path, sizeof(bit_path), argv[1], "out.bit");
  join_paths(recon_path, sizeof(recon_path), argv[1], "decoded.yuv");

  if (pipe(in_pipe) != 0) {
    fprintf(stderr, "pipe() failed: %s\n", strerror(errno));
    return 2;
  }

  pid = fork();
  if (pid < 0) {
    fprintf(stderr, "fork() failed: %s\n", strerror(errno));
    return 2;
  }

  if (pid == 0) {
    /* Child: become Thorenc, reading the frame stream from stdin. */
    char *args[] = {
      (char *)encoder_path(),
      "-stream_input", "1",
      "-if", "-",
      "-of", bit_path,
      "-rf", recon_path,
      "-width", "64",
      "-height", "64",
      "-n", nframes,
      "-qp", qp,
      "-log2_sb_size", "6",
      "-num_reorder_pics", "3",
      "-max_num_ref", "2",
      "-dyadic_coding", "1",
      "-snrcalc", "0",
      "-cdef", "0",
      NULL
    };
    snprintf(nframes, sizeof(nframes), "%d", NUM_FRAMES);
    snprintf(qp, sizeof(qp), "%d", 34);

    if (dup2(in_pipe[0], STDIN_FILENO) < 0)
      _exit(127);
    close(in_pipe[0]);
    close(in_pipe[1]);
    execv(encoder_path(), args);
    fprintf(stderr, "execv(%s) failed: %s\n", encoder_path(), strerror(errno));
    _exit(127);
  }

  /* Parent: generate and stream the frames in small chunks, then close. */
  close(in_pipe[0]);
  for (frame = 0; frame < NUM_FRAMES; ++frame) {
    uint8_t buf[FRAME_SIZE];
    generate_frame(buf, frame);
    if (write_all_chunked(in_pipe[1], buf, sizeof(buf)) != 0) {
      close(in_pipe[1]);
      waitpid(pid, &status, 0);
      return 1;
    }
  }
  close(in_pipe[1]);

  if (waitpid(pid, &status, 0) < 0) {
    fprintf(stderr, "waitpid failed: %s\n", strerror(errno));
    return 1;
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    fprintf(stderr, "Thorenc exited unsuccessfully (status=0x%x)\n", status);
    return 1;
  }

  printf("stream_export: wrote %s and %s (%d frames)\n",
         bit_path, recon_path, NUM_FRAMES);
  return 0;
}
