/* Render worker: drives a resumable libSoX render session on demand.
 *
 * Protocol (all integers little-endian):
 *   stdin  : repeated 4-byte frame-budget commands
 *            0xffffffff  -> cancel: exit successfully without a response
 *   stdout : for every other command, an 8-byte response
 *              uint32 actual_frames
 *              uint32 status (0 = continue, 1 = finished, 2 = failure)
 *            followed by actual_frames * 2 channels * 4 bytes of s32le PCM
 *
 * A zero budget gets a response without advancing the session.  A clean
 * EOF at a command boundary exits successfully; a partial command makes
 * the worker exit non-zero.
 */
#include "sox.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

#define WORKER_CHANNELS 2
#define WORKER_FRAMES   128
#define CANCEL_BUDGET   0xffffffffu
#define BUFSIZ_SAMPLES  8192

typedef struct {
  size_t pos;
} worker_source_t;

static int source_drain(sox_effect_t * effp, sox_sample_t * obuf, size_t * osamp)
{
  worker_source_t * s = *(worker_source_t **)effp->priv;
  size_t want = *osamp, left, i;

  left = (WORKER_FRAMES * WORKER_CHANNELS) - s->pos;
  if (want > left)
    want = left;
  want -= want % WORKER_CHANNELS;
  for (i = 0; i < want; ++i) {
    size_t frame = (s->pos + i) / WORKER_CHANNELS;
    if (i % WORKER_CHANNELS == 0)
      obuf[i] = (sox_sample_t)((long)(frame + 1) * 256);
    else
      obuf[i] = (sox_sample_t)(-(long)(frame + 1) * 256);
  }
  s->pos += want;
  *osamp = want;
  return want ? SOX_SUCCESS : SOX_EOF;
}

static const sox_effect_handler_t source_handler = {
  "worker_source", NULL, SOX_EFF_MCHAN, 0, 0, 0, source_drain, 0, 0,
  sizeof(worker_source_t *)
};

/* Sink keeps only the current step's samples; the host process writes them
 * out and the buffer is reset each step, so storage is fixed. */
typedef struct {
  sox_sample_t buf[BUFSIZ_SAMPLES];
  size_t got;
  sox_bool failed;
} worker_sink_t;

static int sink_flow(sox_effect_t * effp, sox_sample_t const * ibuf,
    sox_sample_t * obuf, size_t * isamp, size_t * osamp)
{
  worker_sink_t * s = *(worker_sink_t **)effp->priv;
  (void)obuf;
  *osamp = 0;   /* A sink produces no samples of its own */
  if (s->failed)
    return SOX_EOF;
  if (*isamp > sizeof(s->buf) / sizeof(*s->buf) - s->got) {
    s->failed = sox_true;
    *isamp = 0;
    return SOX_EOF;
  }
  memcpy(s->buf + s->got, ibuf, *isamp * sizeof(*ibuf));
  s->got += *isamp;
  return SOX_SUCCESS;
}

static const sox_effect_handler_t sink_handler = {
  "worker_sink", NULL, SOX_EFF_MCHAN, 0, 0, sink_flow, 0, 0, 0,
  sizeof(worker_sink_t *)
};

static void put_le32(unsigned char * p, uint32_t v)
{
  p[0] = (unsigned char)v;
  p[1] = (unsigned char)(v >> 8);
  p[2] = (unsigned char)(v >> 16);
  p[3] = (unsigned char)(v >> 24);
}

static int write_full(int fd, const void * buf, size_t len)
{
  const unsigned char * p = buf;
  while (len) {
    ssize_t n = write(fd, p, len);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      return -1;
    }
    if (n == 0)
      return -1;
    p += n;
    len -= (size_t)n;
  }
  return 0;
}

/* Reads exactly len bytes.  Returns 0 on success, 1 on clean EOF before any
 * byte (command boundary), -1 on a partial read or I/O error. */
static int read_full_stdin(void * buf, size_t len)
{
  unsigned char * p = buf;
  size_t got = 0;
  while (got < len) {
    ssize_t n = read(STDIN_FILENO, p + got, len - got);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      return -1;
    }
    if (n == 0)
      return got == 0 ? 1 : -1;
    got += (size_t)n;
  }
  return 0;
}

static sox_effects_chain_t * build_chain(worker_source_t * src,
    worker_sink_t * sink, sox_signalinfo_t * sig)
{
  sox_effects_chain_t * chain = sox_create_effects_chain(NULL, NULL);
  sox_effect_t * e;
  char * trim_args[2] = {(char *)"5s", (char *)"40s"};
  char * gain_args[1] = {(char *)"-6"};

  if (!chain)
    return NULL;

  e = sox_create_effect(&source_handler);
  *(worker_source_t **)e->priv = src;
  if (sox_add_effect(chain, e, sig, sig) != SOX_SUCCESS) goto fail;
  free(e);

  e = sox_create_effect(sox_find_effect("trim"));
  if (sox_effect_options(e, 2, trim_args) != SOX_SUCCESS) goto fail2;
  if (sox_add_effect(chain, e, sig, sig) != SOX_SUCCESS) goto fail2;
  free(e);

  e = sox_create_effect(sox_find_effect("gain"));
  if (sox_effect_options(e, 1, gain_args) != SOX_SUCCESS) goto fail2;
  if (sox_add_effect(chain, e, sig, sig) != SOX_SUCCESS) goto fail2;
  free(e);

  e = sox_create_effect(&sink_handler);
  *(worker_sink_t **)e->priv = sink;
  if (sox_add_effect(chain, e, sig, sig) != SOX_SUCCESS) goto fail;
  free(e);
  return chain;

fail2:
  free(e);
fail:
  sox_delete_effects_chain(chain);
  return NULL;
}

static int write_pcm_le32(const sox_sample_t * samples, size_t count)
{
  unsigned char out[4096];
  size_t i, used = 0;

  for (i = 0; i < count; ++i) {
    uint32_t v = (uint32_t)samples[i];
    put_le32(out + used, v);
    used += 4;
    if (used == sizeof out) {
      if (write_full(STDOUT_FILENO, out, used) != 0)
        return -1;
      used = 0;
    }
  }
  if (used && write_full(STDOUT_FILENO, out, used) != 0)
    return -1;
  return 0;
}

int main(void)
{
  worker_source_t src;
  worker_sink_t sink;
  sox_signalinfo_t sig;
  sox_effects_chain_t * chain;
  sox_render_session_t * session;
  int result = 0;

  if (sox_init() != SOX_SUCCESS)
    return 2;

  memset(&src, 0, sizeof src);
  memset(&sink, 0, sizeof sink);
  sig.rate = 8000;
  sig.channels = WORKER_CHANNELS;
  sig.precision = 32;
  sig.length = WORKER_FRAMES * WORKER_CHANNELS;
  sig.mult = NULL;

  chain = build_chain(&src, &sink, &sig);
  if (!chain) {
    sox_quit();
    return 2;
  }
  session = sox_render_session_create(chain);
  if (!session) {
    sox_delete_effects_chain(chain);
    sox_quit();
    return 2;
  }

  for (;;) {
    unsigned char cmd[4], hdr[8];
    uint32_t budget;
    size_t written = 0;
    sox_bool finished = sox_false;
    int rc, read_rc, status = 0;

    read_rc = read_full_stdin(cmd, sizeof cmd);
    if (read_rc == 1)
      break;                       /* Clean EOF at a command boundary */
    if (read_rc != 0) {
      result = 3;                 /* Half a command */
      break;
    }
    budget = (uint32_t)cmd[0] | ((uint32_t)cmd[1] << 8) |
        ((uint32_t)cmd[2] << 16) | ((uint32_t)cmd[3] << 24);
    if (budget == CANCEL_BUDGET)
      break;                       /* Cancelled: no response */

    sink.got = 0;
    rc = sox_render_session_step(session, (size_t)budget, &written,
        &finished);
    if (rc == SOX_EOF)
      status = 2;
    else if (finished)
      status = 1;

    put_le32(hdr, (uint32_t)written);
    put_le32(hdr + 4, (uint32_t)status);
    if (write_full(STDOUT_FILENO, hdr, sizeof hdr) != 0 ||
        write_pcm_le32(sink.buf, written * WORKER_CHANNELS) != 0) {
      result = 4;
      break;
    }
    /* On status 2 the loop simply continues: later commands keep getting the
     * session's sticky failure without re-entering any effect. */
  }

  sox_render_session_delete(session);
  sox_delete_effects_chain(chain);
  sox_quit();
  return result;
}
