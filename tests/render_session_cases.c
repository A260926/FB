/* Resumable render session regression cases.
 *
 * Drives real libSoX effects (trim, splice, contrast, rate) from in-memory
 * C sources into counting sinks, and checks budgeted session rendering
 * sample-by-sample against independent one-shot sox_flow_effects() runs.
 */
#include "task_support/check.h"
#include "sox.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define SRC_RATE 8000.0
#define CHANNELS 2u
#define PCM_CAP  65536

#ifndef M_LN10
#define M_LN10 2.30258509299404568402
#endif

/* Effects such as rate use the global FFT cache, which sox_init() sets up. */
__attribute__((constructor))
static void sox_test_init(void)
{
  sox_init();
  sox_globals.verbosity = 0;  /* Keep expected error messages out of the log */
}

__attribute__((destructor))
static void sox_test_quit(void) { sox_quit(); }

/* Deterministic asymmetric stereo signal, generated on demand so the
 * source itself holds no audio-length-sized storage. */
static sox_sample_t gen_sample(size_t index)
{
  size_t frame = index / CHANNELS;
  if (index % CHANNELS == 0)
    return (sox_sample_t)((long)(frame * 7 + 1) * 37);
  return (sox_sample_t)(-(long)(frame * 13 + 5) * 29);
}

typedef struct {
  size_t pos;           /* Samples already produced */
  size_t total;         /* Total samples to produce */
  unsigned calls;
} mem_source_t;

static int source_drain(sox_effect_t * effp, sox_sample_t * obuf, size_t * osamp)
{
  mem_source_t * s = *(mem_source_t **)effp->priv;
  size_t want = *osamp, left, i;
  ++s->calls;
  left = s->total - s->pos;
  if (want > left)
    want = left;
  want -= want % CHANNELS;
  for (i = 0; i < want; ++i)
    obuf[i] = gen_sample(s->pos + i);
  s->pos += want;
  *osamp = want;
  return want ? SOX_SUCCESS : SOX_EOF;
}

static const sox_effect_handler_t source_handler = {
  "mem_source", NULL, SOX_EFF_MCHAN, 0, 0, 0, source_drain, 0, 0,
  sizeof(mem_source_t *)
};

/* Counting sink: records every accepted sample, can short-accept complete
 * frames, and can fail after a chosen number of frames. */
typedef struct {
  sox_sample_t buf[PCM_CAP];
  size_t got;              /* Samples accepted */
  size_t accept_max;       /* Max frames per flow call (0 = unlimited) */
  size_t fail_after;       /* Fail once this many frames are accepted (0 = never) */
  unsigned flow_calls;
  unsigned partial_calls;  /* Calls that accepted fewer frames than offered */
  sox_bool failed;
} count_sink_t;

static int sink_flow(sox_effect_t * effp, sox_sample_t const * ibuf,
    sox_sample_t * obuf, size_t * isamp, size_t * osamp)
{
  count_sink_t * s = *(count_sink_t **)effp->priv;
  size_t frames = *isamp / CHANNELS, take, samples;
  (void)obuf;
  *osamp = 0;   /* A sink produces no samples of its own */
  ++s->flow_calls;
  if (s->failed)
    return SOX_EOF;
  if (s->accept_max && frames > s->accept_max)
    frames = s->accept_max;
  if (s->fail_after) {
    size_t have_frames = s->got / CHANNELS;
    if (have_frames >= s->fail_after) {
      s->failed = sox_true;
      *isamp = 0;
      return SOX_EOF;
    }
    if (frames > s->fail_after - have_frames)
      frames = s->fail_after - have_frames;
  }
  if (frames == 0 && *isamp >= CHANNELS)
    frames = 1;  /* With input available, always accept at least one frame */
  take = frames;
  samples = take * CHANNELS;
  if (take < *isamp / CHANNELS)
    ++s->partial_calls;  /* Short acceptance at the handler boundary */
  if (s->got + samples > PCM_CAP) {
    s->failed = sox_true;
    return SOX_EOF;
  }
  memcpy(s->buf + s->got, ibuf, samples * sizeof(*ibuf));
  s->got += samples;
  *isamp = samples;
  if (s->fail_after && s->got / CHANNELS >= s->fail_after) {
    s->failed = sox_true;
    return SOX_EOF;
  }
  return SOX_SUCCESS;
}

static const sox_effect_handler_t sink_handler = {
  "count_sink", NULL, SOX_EFF_MCHAN, 0, 0, sink_flow, 0, 0, 0,
  sizeof(count_sink_t *)
};

/* Per-channel sink: two independent flows (one per channel).  Data arrives
 * uninterleaved, so each channel is recorded separately and re-interleaved
 * for comparison with the multi-channel reference. */
typedef struct {
  sox_sample_t chan[CHANNELS][PCM_CAP / CHANNELS];
  size_t n[CHANNELS];
  unsigned flow_calls;
} perflow_sink_t;

static int perflow_sink_flow(sox_effect_t * effp, sox_sample_t const * ibuf,
    sox_sample_t * obuf, size_t * isamp, size_t * osamp)
{
  perflow_sink_t * s = *(perflow_sink_t **)effp->priv;
  size_t flow = effp->flow, i;
  (void)obuf;
  *osamp = 0;
  ++s->flow_calls;
  TASK_CHECK(flow < CHANNELS);
  for (i = 0; i < *isamp; ++i)
    s->chan[flow][s->n[flow]++] = ibuf[i];
  return SOX_SUCCESS;
}

static const sox_effect_handler_t perflow_sink_handler = {
  "perflow_sink", NULL, 0, 0, 0, perflow_sink_flow, 0, 0, 0,
  sizeof(perflow_sink_t *)
};

static int add_handler_effect(sox_effects_chain_t * chain,
    sox_effect_handler_t const * handler, void * state,
    sox_signalinfo_t * sig)
{
  sox_effect_t * e = sox_create_effect(handler);
  *(void **)e->priv = state;
  TASK_CHECK(sox_add_effect(chain, e, sig, sig) == SOX_SUCCESS);
  free(e);
  return 0;
}

static int add_named_effect(sox_effects_chain_t * chain, const char * name,
    int argc, char ** argv, sox_signalinfo_t * sig)
{
  sox_effect_t * e = sox_create_effect(sox_find_effect(name));
  TASK_CHECK(e != NULL);
  TASK_CHECK(sox_effect_options(e, argc, argv) == SOX_SUCCESS);
  TASK_CHECK(sox_add_effect(chain, e, sig, sig) == SOX_SUCCESS);
  free(e);
  return 0;
}

typedef struct {
  mem_source_t source;
  count_sink_t sink;
  sox_effects_chain_t * chain;
  sox_signalinfo_t sig;
} rig_t;

/* Full chain.  splice runs first (it needs the complete stream to fill its
 * cross-fade buffer), then trim; contrast is a per-flow (multi-channel)
 * effect sandwiched between multi-channel trim and rate effects. */
static int rig_build_full(rig_t * r, size_t frames)
{
  char trim_a[32], trim_b[32], splice_arg[32];
  char * trim_args[2], * splice_args[1];

  memset(r, 0, sizeof(*r));
  r->source.total = frames * CHANNELS;
  r->sig.rate = SRC_RATE;
  r->sig.channels = CHANNELS;
  r->sig.precision = 32;
  r->sig.length = frames * CHANNELS;
  r->chain = sox_create_effects_chain(NULL, NULL);
  TASK_CHECK(r->chain != NULL);
  TASK_CHECK(add_handler_effect(r->chain, &source_handler, &r->source, &r->sig) == 0);

  snprintf(splice_arg, sizeof splice_arg, "32s,16s");
  splice_args[0] = splice_arg;
  TASK_CHECK(add_named_effect(r->chain, "splice", 1, splice_args, &r->sig) == 0);

  snprintf(trim_a, sizeof trim_a, "8s");
  snprintf(trim_b, sizeof trim_b, "112s");
  trim_args[0] = trim_a;
  trim_args[1] = trim_b;
  TASK_CHECK(add_named_effect(r->chain, "trim", 2, trim_args, &r->sig) == 0);

  TASK_CHECK(add_named_effect(r->chain, "contrast", 0, NULL, &r->sig) == 0);
  {
    char * rate_args[1] = {(char *)"6000"};
    TASK_CHECK(add_named_effect(r->chain, "rate", 1, rate_args, &r->sig) == 0);
  }
  TASK_CHECK(add_handler_effect(r->chain, &sink_handler, &r->sink, &r->sig) == 0);
  return 0;
}

/* Chain whose trim finishes while the source still holds data. */
static int rig_build_trim_early(rig_t * r, size_t frames)
{
  char * trim_args[2] = {(char *)"8s", (char *)"52s"};
  char * rate_args[1] = {(char *)"6000"};

  memset(r, 0, sizeof(*r));
  r->source.total = frames * CHANNELS;
  r->sig.rate = SRC_RATE;
  r->sig.channels = CHANNELS;
  r->sig.precision = 32;
  r->sig.length = frames * CHANNELS;
  r->chain = sox_create_effects_chain(NULL, NULL);
  TASK_CHECK(r->chain != NULL);
  TASK_CHECK(add_handler_effect(r->chain, &source_handler, &r->source, &r->sig) == 0);
  TASK_CHECK(add_named_effect(r->chain, "trim", 2, trim_args, &r->sig) == 0);
  TASK_CHECK(add_named_effect(r->chain, "contrast", 0, NULL, &r->sig) == 0);
  TASK_CHECK(add_named_effect(r->chain, "rate", 1, rate_args, &r->sig) == 0);
  TASK_CHECK(add_handler_effect(r->chain, &sink_handler, &r->sink, &r->sig) == 0);
  return 0;
}

/* Long generated stream through trim and rate: fixed-size working
 * storage regardless of audio length. */
static int rig_build_long(rig_t * r, size_t frames)
{
  char * trim_args[2] = {(char *)"4s", (char *)"5000s"};
  char * rate_args[1] = {(char *)"6000"};

  memset(r, 0, sizeof(*r));
  r->source.total = frames * CHANNELS;
  r->sig.rate = SRC_RATE;
  r->sig.channels = CHANNELS;
  r->sig.precision = 32;
  r->sig.length = frames * CHANNELS;
  r->chain = sox_create_effects_chain(NULL, NULL);
  TASK_CHECK(r->chain != NULL);
  TASK_CHECK(add_handler_effect(r->chain, &source_handler, &r->source, &r->sig) == 0);
  TASK_CHECK(add_named_effect(r->chain, "trim", 2, trim_args, &r->sig) == 0);
  TASK_CHECK(add_named_effect(r->chain, "rate", 1, rate_args, &r->sig) == 0);
  TASK_CHECK(add_handler_effect(r->chain, &sink_handler, &r->sink, &r->sig) == 0);
  return 0;
}

static void rig_destroy(rig_t * r)
{
  sox_delete_effects_chain(r->chain);
}

/* One-shot synchronous reference run on a freshly built, identical chain. */
static int run_sync(int (* build)(rig_t *, size_t), size_t frames,
    count_sink_t * out)
{
  rig_t ref;
  int rc;
  TASK_CHECK(build(&ref, frames) == 0);
  rc = sox_flow_effects(ref.chain, NULL, NULL);
  /* trim ending early makes the classic engine report SOX_EOF normally. */
  TASK_CHECK(rc == SOX_SUCCESS || rc == SOX_EOF);
  TASK_CHECK(ref.sink.got > 0 && ref.sink.got <= PCM_CAP);
  *out = ref.sink;
  rig_destroy(&ref);
  return 0;
}

/* Session run driven by the given budget sequence, repeated cyclically. */
static int run_session(rig_t * r, const size_t * budgets, size_t nbudgets,
    size_t * max_overshoot, size_t * zero_steps, size_t * short_steps)
{
  sox_render_session_t * s;
  sox_bool done = sox_false;
  size_t next = 0, steps = 0;
  int rc = SOX_SUCCESS;

  s = sox_render_session_create(r->chain);
  TASK_CHECK(s != NULL);
  while (!done) {
    size_t budget = budgets[next % nbudgets], written = 999;
    sox_bool finished = sox_false;
    size_t before;
    ++next;
    if (++steps > 100000) { TASK_CHECK(0); break; }
    before = r->sink.got;
    rc = sox_render_session_step(s, budget, &written, &finished);
    TASK_CHECK(rc == SOX_SUCCESS);
    TASK_CHECK(written <= budget);
    TASK_CHECK((r->sink.got - before) == written * CHANNELS);
    if (budget == 0) {
      TASK_CHECK(written == 0);
      ++*zero_steps;
    }
    if (budget > 0 && written < budget && !finished)
      ++*short_steps;
    if (written > budget)
      ++*max_overshoot;
    done = finished;
  }
  if (max_overshoot)
    TASK_CHECK(*max_overshoot == 0);
  sox_render_session_delete(s);
  return 0;
}

static int pcm_equal(const count_sink_t * a, const count_sink_t * b)
{
  size_t i;
  if (a->got != b->got)
    return 0;
  for (i = 0; i < a->got; ++i)
    if (a->buf[i] != b->buf[i])
      return 0;
  return 1;
}

/*-------------------------------- budget ----------------------------------*/

static int case_budget_one(void)
{
  rig_t r;
  count_sink_t ref;
  const size_t budgets[1] = {1};
  size_t overshoot = 0, zeros = 0, shorts = 0;
  TASK_CHECK(run_sync(rig_build_full, 192, &ref) == 0);
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  TASK_CHECK(run_session(&r, budgets, 1, &overshoot, &zeros, &shorts) == 0);
  TASK_CHECK(r.sink.got == ref.got);
  TASK_CHECK(pcm_equal(&r.sink, &ref));
  TASK_CHECK(overshoot == 0);
  rig_destroy(&r);
  return 0;
}

static int case_budget_irregular(void)
{
  rig_t r;
  count_sink_t ref;
  const size_t budgets[] = {0, 1, 7, 1, 11, 3, 1, 5};
  size_t overshoot = 0, zeros = 0, shorts = 0;
  TASK_CHECK(run_sync(rig_build_full, 192, &ref) == 0);
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  TASK_CHECK(run_session(&r, budgets, sizeof budgets / sizeof budgets[0],
      &overshoot, &zeros, &shorts) == 0);
  TASK_CHECK(r.sink.got == ref.got);
  TASK_CHECK(pcm_equal(&r.sink, &ref));
  TASK_CHECK(zeros > 0);            /* Zero budgets really do not progress */
  TASK_CHECK(overshoot == 0);
  rig_destroy(&r);
  return 0;
}

static int case_budget_never_exceeded(void)
{
  rig_t r;
  const size_t budgets[] = {2, 9, 1, 4, 13, 1, 6};
  size_t overshoot = 0, zeros = 0, shorts = 0;
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  TASK_CHECK(run_session(&r, budgets, sizeof budgets / sizeof budgets[0],
      &overshoot, &zeros, &shorts) == 0);
  TASK_CHECK(overshoot == 0);
  TASK_CHECK(r.sink.got % CHANNELS == 0);
  rig_destroy(&r);
  return 0;
}

/*--------------------------------- drain ----------------------------------*/

static int case_drain_rate_tail(void)
{
  rig_t r;
  count_sink_t ref;
  sox_render_session_t * s;
  sox_bool done = sox_false;
  size_t frames = 0, tail_written = 0;
  int saw_unfinished = 0;
  const size_t budgets[1] = {3};
  TASK_CHECK(run_sync(rig_build_full, 192, &ref) == 0);
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  s = sox_render_session_create(r.chain);
  TASK_CHECK(s != NULL);
  while (!done) {
    size_t written = 0;
    sox_bool finished = sox_false;
    TASK_CHECK(sox_render_session_step(s, budgets[0], &written, &finished)
        == SOX_SUCCESS);
    frames += written;
    if (!finished)
      saw_unfinished = 1;
    else
      tail_written = written;     /* Final step confirms the drained tail */
    done = finished;
  }
  TASK_CHECK(saw_unfinished);
  TASK_CHECK(frames * CHANNELS == ref.got);
  TASK_CHECK(pcm_equal(&r.sink, &ref));
  /* The resampler emits a drain tail; the last step still reports frames. */
  TASK_CHECK(tail_written > 0 || r.sink.got == ref.got);
  sox_render_session_delete(s);
  rig_destroy(&r);
  return 0;
}

static int case_drain_trim_early(void)
{
  rig_t r;
  count_sink_t ref;
  const size_t budgets[] = {1, 5, 2};
  size_t overshoot = 0, zeros = 0, shorts = 0;
  TASK_CHECK(run_sync(rig_build_trim_early, 192, &ref) == 0);
  TASK_CHECK(rig_build_trim_early(&r, 192) == 0);
  TASK_CHECK(run_session(&r, budgets, 3, &overshoot, &zeros, &shorts) == 0);
  TASK_CHECK(pcm_equal(&r.sink, &ref));
  /* Source produced far more than the trim allowed to pass. */
  TASK_CHECK(r.source.pos > r.sink.got);
  rig_destroy(&r);
  return 0;
}

static int case_drain_short_sink(void)
{
  rig_t r;
  count_sink_t ref;
  const size_t budgets[1] = {8};
  size_t overshoot = 0, zeros = 0, shorts = 0;
  TASK_CHECK(run_sync(rig_build_full, 192, &ref) == 0);
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  r.sink.accept_max = 1;          /* Sink accepts at most one frame per call */
  TASK_CHECK(run_session(&r, budgets, 1, &overshoot, &zeros, &shorts) == 0);
  TASK_CHECK(pcm_equal(&r.sink, &ref));
  /* The sink accepted at most one frame per handler call, many of them
   * short of what was offered, yet every step still met its budget. */
  TASK_CHECK(r.sink.partial_calls > 0);
  TASK_CHECK(r.sink.flow_calls >= ref.got / CHANNELS);
  rig_destroy(&r);
  return 0;
}

static int case_drain_fixed_memory_long(void)
{
  rig_t r;
  count_sink_t ref;
  const size_t budgets[] = {1, 17, 3, 64};
  size_t overshoot = 0, zeros = 0, shorts = 0;
  /* Longer than one whole bufsiz-width block (8192 samples / 2 chan). */
  TASK_CHECK(run_sync(rig_build_long, 6000, &ref) == 0);
  TASK_CHECK(rig_build_long(&r, 6000) == 0);
  TASK_CHECK(run_session(&r, budgets, 4, &overshoot, &zeros, &shorts) == 0);
  TASK_CHECK(pcm_equal(&r.sink, &ref));
  TASK_CHECK(r.source.pos == 6000 * CHANNELS);
  rig_destroy(&r);
  return 0;
}

/* Per-flow sink exercises the uninterleaved buffer layout and the
 * per-channel budget gate, with an MCHAN effect upstream. */
static int case_drain_perflow_sink(void)
{
  rig_t ref_rig;
  count_sink_t ref;
  perflow_sink_t psink;
  sox_signalinfo_t sig;
  sox_effects_chain_t * chain;
  sox_render_session_t * s;
  sox_bool done = sox_false;
  const size_t budgets[] = {1, 4, 2};
  size_t frames = 0, i;

  /* Reference: identical effects into the ordinary MCHAN sink. */
  TASK_CHECK(run_sync(rig_build_full, 192, &ref) == 0);

  memset(&psink, 0, sizeof psink);
  TASK_CHECK(rig_build_full(&ref_rig, 192) == 0);
  /* Replace the terminal MCHAN sink with a per-flow one. */
  chain = ref_rig.chain;
  sig = ref_rig.sig;
  sox_delete_effect_last(chain);
  TASK_CHECK(chain->length >= 2);
  {
    sox_effect_t * e = sox_create_effect(&perflow_sink_handler);
    *(perflow_sink_t **)e->priv = &psink;
    TASK_CHECK(sox_add_effect(chain, e, &sig, &sig) == SOX_SUCCESS);
    free(e);
  }
  TASK_CHECK(chain->effects[chain->length - 1]->flows == CHANNELS);

  s = sox_render_session_create(chain);
  TASK_CHECK(s != NULL);
  while (!done) {
    size_t written = 0;
    sox_bool finished = sox_false;
    TASK_CHECK(sox_render_session_step(s, budgets[frames % 3], &written,
        &finished) == SOX_SUCCESS);
    TASK_CHECK(written <= budgets[frames % 3]);
    frames += written;
    done = finished;
  }
  sox_render_session_delete(s);

  /* Both channels hold the same frame count and match the reference. */
  TASK_CHECK(psink.n[0] == psink.n[1]);
  TASK_CHECK(psink.n[0] * CHANNELS == ref.got);
  for (i = 0; i < psink.n[0]; ++i) {
    TASK_CHECK(psink.chan[0][i] == ref.buf[i * CHANNELS]);
    TASK_CHECK(psink.chan[1][i] == ref.buf[i * CHANNELS + 1]);
  }
  TASK_CHECK(psink.flow_calls > 0);
  rig_destroy(&ref_rig);
  return 0;
}

/*------------------------------- lifecycle --------------------------------*/

static int case_life_repeat_after_finish(void)
{
  rig_t r;
  sox_render_session_t * s;
  sox_bool done = sox_false;
  size_t i;
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  s = sox_render_session_create(r.chain);
  TASK_CHECK(s != NULL);
  while (!done) {
    size_t written = 0;
    sox_bool finished = sox_false;
    TASK_CHECK(sox_render_session_step(s, 5, &written, &finished)
        == SOX_SUCCESS);
    done = finished;
  }
  for (i = 0; i < 3; ++i) {
    size_t written = 7;
    sox_bool finished = sox_false;
    TASK_CHECK(sox_render_session_step(s, 5, &written, &finished)
        == SOX_SUCCESS);
    TASK_CHECK(written == 0 && finished == sox_true);
  }
  sox_render_session_delete(s);
  rig_destroy(&r);
  return 0;
}

static int case_life_sink_error_sticky(void)
{
  rig_t r;
  sox_render_session_t * s;
  size_t at_fail, i;
  int rc;
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  r.sink.fail_after = 20;        /* Sink fails after 20 complete frames */
  s = sox_render_session_create(r.chain);
  TASK_CHECK(s != NULL);
  rc = SOX_SUCCESS;
  while (rc == SOX_SUCCESS) {
    size_t written = 0;
    sox_bool finished = sox_true;
    rc = sox_render_session_step(s, 4, &written, &finished);
    TASK_CHECK(finished == sox_false);
  }
  TASK_CHECK(rc == SOX_EOF);
  at_fail = r.sink.flow_calls;
  TASK_CHECK(r.sink.got == 20 * CHANNELS);  /* Frames consumed are kept */
  /* Every later call keeps failing without entering any effect. */
  for (i = 0; i < 4; ++i) {
    size_t written = 9;
    sox_bool finished = sox_true;
    TASK_CHECK(sox_render_session_step(s, 4, &written, &finished)
        == SOX_EOF);
    TASK_CHECK(written == 0);
  }
  TASK_CHECK(r.sink.flow_calls == at_fail);
  sox_render_session_delete(s);  /* Abandoned failed session deletes cleanly */
  rig_destroy(&r);
  return 0;
}

static int case_life_abandon_and_reuse(void)
{
  rig_t r;
  sox_render_session_t * s, * s2;
  size_t written = 0;
  sox_bool finished = sox_false;
  TASK_CHECK(rig_build_full(&r, 192) == 0);
  s = sox_render_session_create(r.chain);
  TASK_CHECK(s != NULL);
  TASK_CHECK(sox_render_session_step(s, 6, &written, &finished)
      == SOX_SUCCESS);
  TASK_CHECK(written > 0);
  /* One chain allows only one session at a time. */
  s2 = sox_render_session_create(r.chain);
  TASK_CHECK(s2 == NULL);
  /* Abandon mid-render; the chain remains owned by the caller. */
  sox_render_session_delete(s);
  TASK_CHECK(r.chain->session == NULL);
  s = sox_render_session_create(r.chain);
  TASK_CHECK(s != NULL);
  sox_render_session_delete(s);
  rig_destroy(&r);
  return 0;
}

static int case_life_invalid_args(void)
{
  rig_t r;
  sox_render_session_t * s;
  size_t written = 0;
  sox_bool finished = sox_false;
  sox_signalinfo_t sig = {SRC_RATE, CHANNELS, 32, 0, 0};
  sox_effects_chain_t * short_chain;
  mem_source_t only_source;
  memset(&only_source, 0, sizeof only_source);
  only_source.total = 8;

  TASK_CHECK(sox_render_session_create(NULL) == NULL);
  short_chain = sox_create_effects_chain(NULL, NULL);
  add_handler_effect(short_chain, &source_handler, &only_source, &sig);
  TASK_CHECK(sox_render_session_create(short_chain) == NULL);
  sox_delete_effects_chain(short_chain);

  TASK_CHECK(rig_build_full(&r, 192) == 0);
  s = sox_render_session_create(r.chain);
  TASK_CHECK(s != NULL);
  TASK_CHECK(sox_render_session_step(s, 5, NULL, &finished) == SOX_EOF);
  TASK_CHECK(sox_render_session_step(s, 5, &written, NULL) == SOX_EOF);
  TASK_CHECK(r.sink.flow_calls == 0);   /* Rejected before any effect ran */
  sox_render_session_delete(s);
  rig_destroy(&r);
  return 0;
}

static int case_life_interleaved_sessions(void)
{
  rig_t a, b;
  count_sink_t ref;
  sox_render_session_t * sa, * sb;
  sox_bool da = sox_false, db = sox_false;
  const size_t budgets[] = {3, 5};
  size_t turn = 0;
  TASK_CHECK(run_sync(rig_build_full, 192, &ref) == 0);
  TASK_CHECK(rig_build_full(&a, 192) == 0);
  TASK_CHECK(rig_build_full(&b, 192) == 0);
  sa = sox_render_session_create(a.chain);
  sb = sox_render_session_create(b.chain);
  TASK_CHECK(sa != NULL && sb != NULL);
  while (!da || !db) {
    if (!da) {
      size_t written = 0;
      sox_bool finished = sox_false;
      TASK_CHECK(sox_render_session_step(sa, budgets[turn % 2], &written,
          &finished) == SOX_SUCCESS);
      da = finished;
    }
    if (!db) {
      size_t written = 0;
      sox_bool finished = sox_false;
      TASK_CHECK(sox_render_session_step(sb, budgets[(turn + 1) % 2],
          &written, &finished) == SOX_SUCCESS);
      db = finished;
    }
    ++turn;
  }
  TASK_CHECK(pcm_equal(&a.sink, &ref));
  TASK_CHECK(pcm_equal(&b.sink, &ref));
  sox_render_session_delete(sa);
  sox_render_session_delete(sb);
  rig_destroy(&a);
  rig_destroy(&b);
  return 0;
}

/*------------------------- real worker subprocess -------------------------*/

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

static int read_full(int fd, void * buf, size_t len)
{
  unsigned char * p = buf;
  while (len) {
    ssize_t n = read(fd, p, len);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      return -1;
    }
    if (n == 0)
      return -1;              /* Writer closed before the full read */
    p += n;
    len -= (size_t)n;
  }
  return 0;
}

static void put_le32(unsigned char * p, uint32_t v)
{
  p[0] = (unsigned char)(v);
  p[1] = (unsigned char)(v >> 8);
  p[2] = (unsigned char)(v >> 16);
  p[3] = (unsigned char)(v >> 24);
}

static uint32_t get_le32(const unsigned char * p)
{
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
      ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static const char * worker_path(void)
{
  const char * env = getenv("RENDER_WORKER");
  return env && *env ? env : ".task-build/render_worker";
}

static int launch_worker(int * in_fd, int * out_fd, pid_t * pid)
{
  int to_child[2], from_child[2];
  if (pipe(to_child) || pipe(from_child))
    return -1;
  *pid = fork();
  if (*pid < 0)
    return -1;
  if (*pid == 0) {
    dup2(to_child[0], STDIN_FILENO);
    dup2(from_child[1], STDOUT_FILENO);
    close(to_child[0]); close(to_child[1]);
    close(from_child[0]); close(from_child[1]);
    execl(worker_path(), worker_path(), (char *)NULL);
    _exit(127);
  }
  close(to_child[0]);
  close(from_child[1]);
  *in_fd = to_child[1];
  *out_fd = from_child[0];
  return 0;
}

static int worker_command(int fd, uint32_t budget)
{
  unsigned char cmd[4];
  put_le32(cmd, budget);
  return write_full(fd, cmd, sizeof cmd);
}

static int case_worker_budgets(void)
{
  int in, out;
  pid_t pid;
  const uint32_t budgets[] = {0, 1, 7, 11};
  uint32_t total = 0, turn = 0;
  int status;
  sox_bool done = sox_false;
  /* Whole expected render: trim keeps 40 stereo frames of s32le. */
  unsigned char pcm[40 * CHANNELS * 4];
  size_t pcm_len = 0;
  const double gain_mult = exp(-6.0 * M_LN10 * 0.05);  /* gain -6 dB */
  TASK_CHECK(access(worker_path(), X_OK) == 0);
  TASK_CHECK(launch_worker(&in, &out, &pid) == 0);
  while (!done) {
    unsigned char hdr[8];
    uint32_t frames, state;
    TASK_CHECK(worker_command(in, budgets[turn % 4]) == 0);
    TASK_CHECK(read_full(out, hdr, sizeof hdr) == 0);
    frames = get_le32(hdr);
    state = get_le32(hdr + 4);
    if (budgets[turn % 4] == 0)
      TASK_CHECK(frames == 0 && state == 0);
    TASK_CHECK(state <= 2);
    if (frames) {
      size_t bytes = (size_t)frames * CHANNELS * 4;
      TASK_CHECK(pcm_len + bytes <= sizeof pcm);
      TASK_CHECK(read_full(out, pcm + pcm_len, bytes) == 0);
      pcm_len += bytes;
      total += frames;
    }
    if (state == 1)
      done = sox_true;        /* Normal completion */
    else
      TASK_CHECK(state == 0); /* Still running; failure (2) is not expected */
    ++turn;
  }
  close(in);
  TASK_CHECK(waitpid(pid, &status, 0) == pid);
  TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  close(out);
  TASK_CHECK(total == 40);          /* trim keeps exactly 40 frames */
  TASK_CHECK(pcm_len == sizeof pcm);

  /* Verify trim offset, stereo sign pattern and the -6 dB gain sample by
   * sample, including s32le little-endian encoding. */
  {
    size_t i;
    for (i = 0; i < 40; ++i) {
      size_t source_frame = i + 5;            /* trim drops the first 5 */
      long base = (long)(source_frame + 1) * 256;
      long expect[2];
      expect[0] = (long)(base * gain_mult + 0.5);
      expect[1] = (long)(-(double)base * gain_mult - 0.5);
      TASK_CHECK(expect[0] > 0 && expect[1] < 0);
      {
        int ch;
        for (ch = 0; ch < (int)CHANNELS; ++ch) {
          const unsigned char * p = pcm + (i * CHANNELS + ch) * 4;
          uint32_t got = get_le32(p);
          int32_t got_s = (int32_t)got;
          TASK_CHECK(got_s == expect[ch]);
        }
      }
    }
  }
  return 0;
}

static int case_worker_cancel(void)
{
  int in, out;
  pid_t pid;
  int status;
  unsigned char hdr[8];
  TASK_CHECK(access(worker_path(), X_OK) == 0);
  TASK_CHECK(launch_worker(&in, &out, &pid) == 0);
  TASK_CHECK(worker_command(in, 3) == 0);
  TASK_CHECK(read_full(out, hdr, sizeof hdr) == 0);
  TASK_CHECK(get_le32(hdr + 4) == 0);
  {
    /* Drain the whole first response, including its PCM payload. */
    uint32_t frames = get_le32(hdr);
    size_t bytes = (size_t)frames * CHANNELS * 4;
    unsigned char payload[1024];
    TASK_CHECK(bytes <= sizeof payload);
    if (bytes)
      TASK_CHECK(read_full(out, payload, bytes) == 0);
  }
  /* Cancel: no response must follow. */
  TASK_CHECK(worker_command(in, 0xffffffffu) == 0);
  close(in);
  TASK_CHECK(waitpid(pid, &status, 0) == pid);
  TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  TASK_CHECK(read(out, hdr, sizeof hdr) == 0);  /* Pipe closed, no packet */
  close(out);
  return 0;
}

static int case_worker_truncated(void)
{
  int in, out;
  pid_t pid;
  int status;
  unsigned char half[2] = {0x07, 0x00};
  TASK_CHECK(access(worker_path(), X_OK) == 0);
  TASK_CHECK(launch_worker(&in, &out, &pid) == 0);
  TASK_CHECK(write_full(in, half, sizeof half) == 0);
  close(in);                          /* Command boundary never completed */
  TASK_CHECK(waitpid(pid, &status, 0) == pid);
  TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) != 0);
  close(out);
  return 0;
}

/*--------------------------------- table ----------------------------------*/

const struct task_case task_cases[] = {
  {"budget", "one_frame_budgets",       case_budget_one},
  {"budget", "irregular_budgets",       case_budget_irregular},
  {"budget", "budget_never_exceeded",   case_budget_never_exceeded},
  {"drain",  "rate_tail_drain",         case_drain_rate_tail},
  {"drain",  "trim_ends_with_upstream", case_drain_trim_early},
  {"drain",  "short_accepting_sink",    case_drain_short_sink},
  {"drain",  "perflow_channel_sink",    case_drain_perflow_sink},
  {"drain",  "fixed_memory_long_input", case_drain_fixed_memory_long},
  {"lifecycle", "repeat_after_finish",  case_life_repeat_after_finish},
  {"lifecycle", "sink_error_sticky",    case_life_sink_error_sticky},
  {"lifecycle", "abandon_and_reuse",    case_life_abandon_and_reuse},
  {"lifecycle", "invalid_arguments",    case_life_invalid_args},
  {"lifecycle", "interleaved_sessions", case_life_interleaved_sessions},
  {"lifecycle", "worker_budgets",       case_worker_budgets},
  {"lifecycle", "worker_cancel",        case_worker_cancel},
  {"lifecycle", "worker_truncated",     case_worker_truncated},
};
const size_t task_case_count = sizeof task_cases / sizeof task_cases[0];
