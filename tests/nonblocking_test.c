/*
** Regression tests for the non-blocking SINC callback API:
** src_callback_new_nonblocking() / src_callback_read_nonblocking().
**
** Registered through the task_support/check.h harness (no main() here).
** Cases are grouped as "streaming", "ownership" and "termination".
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <samplerate.h>
#include "check.h"

#define NB_ARRAY_LEN(x)	((int) (sizeof (x) / sizeof ((x) [0])))

#define	NB_IN		700			/* Input frames of each synthetic recording. */
#define	NB_CAP		2200		/* Output frame capacity (generous). */
#define	NB_BLOCK	37			/* Max frames handed over per callback. */
#define	NB_SCRATCH	80			/* Borrowed scratch capacity in frames. */

static float g_in [NB_IN * 6] ;
static float g_ref [NB_CAP * 6] ;
static float g_out_a [NB_CAP * 6] ;
static float g_out_b [NB_CAP * 6] ;
static float g_scratch [NB_SCRATCH * 6] ;

typedef struct
{	const float	*backing ;
	long		total ;
	long		cursor ;
	int			channels ;

	float		*scratch ;
	long		scratch_frames ;

	int			wait_mod ;		/* Return -1 when (calls % wait_mod) == 0. */
	long		fail_call ;		/* Callback call count that returns a failure (< -1), 0 = never. */

	long		calls ;
	long		wait_calls ;
	long		eof_calls ;
} NB_SRC ;

static long
nb_callback (void *cb_data, float **data)
{	NB_SRC *src = (NB_SRC *) cb_data ;

	src->calls ++ ;

	if (src->fail_call != 0 && src->calls == src->fail_call)
		return -5 ;

	if (src->cursor >= src->total)
	{	src->eof_calls ++ ;
		return 0 ;
		} ;

	if (src->wait_mod != 0 && (src->calls % src->wait_mod) == 0)
	{	src->wait_calls ++ ;
		return -1 ;
		} ;

	long n = src->total - src->cursor ;
	if (n > NB_BLOCK)
		n = NB_BLOCK ;

	memcpy (src->scratch, src->backing + src->cursor * src->channels,
					n * src->channels * sizeof (float)) ;
	src->scratch_frames = n ;
	*data = src->scratch ;
	src->cursor += n ;

	return n ;
} /* nb_callback */

static void
nb_source_init (NB_SRC *src, int channels, int wait_mod)
{
	memset (src, 0, sizeof (*src)) ;
	src->backing = g_in ;
	src->total = NB_IN ;
	src->channels = channels ;
	src->scratch = g_scratch ;
	src->scratch_frames = 0 ;
	src->wait_mod = wait_mod ;
} /* nb_source_init */

static void
fill_input (int channels, double phase)
{
	for (long i = 0 ; i < NB_IN ; i++)
		for (int c = 0 ; c < channels ; c++)
		{
			float v = (float) (0.4 * sin (0.05 * i + 0.7 * c + phase)
							+ 0.2 * cos (0.013 * i + 0.3 * c - phase)) ;
			/* Strong pulses, including one in the very last frame. */
			if (i == 5)
				v += 0.55f ;
			if (i == NB_IN - 1)
				v += 0.6f ;
			g_in [i * channels + c] = v ;
			} ;
} /* fill_input */

static void
poison_scratch (int channels)
{
	for (long i = 0 ; i < NB_SCRATCH * channels ; i++)
		g_scratch [i] = 999.25f ;
} /* poison_scratch */

/* Reference conversion driven through the real src_process() API. */
static long
ref_process (int converter, int channels, double ratio)
{
	int error = 0 ;
	SRC_STATE *state = src_new (converter, channels, &error) ;
	if (!state)
		return -1 ;

	SRC_DATA data ;
	long cur_in = 0, cur_out = 0 ;

	for (;;)
	{
		long ib = NB_IN - cur_in ;
		if (ib > 73)
			ib = 73 ;

		memset (&data, 0, sizeof (data)) ;
		data.data_in = g_in + cur_in * channels ;
		data.input_frames = ib ;
		data.data_out = g_ref + cur_out * channels ;
		data.output_frames = 97 ;
		data.src_ratio = ratio ;
		data.end_of_input = (cur_in + ib >= NB_IN) ? 1 : 0 ;

		if (src_process (state, &data) != 0)
		{	src_delete (state) ;
			return -1 ;
			} ;

		cur_in += data.input_frames_used ;
		cur_out += data.output_frames_gen ;

		if (cur_out >= NB_CAP)
		{	src_delete (state) ;
			return -1 ;
			} ;

		if (data.end_of_input && data.output_frames_gen == 0)
			break ;
		} ;

	src_delete (state) ;

	if (cur_in != NB_IN)
		return -1 ;

	return cur_out ;
} /* ref_process */

static double
max_abs_diff (const float *a, const float *b, long frames, int channels)
{
	double maxerr = 0.0 ;
	for (long i = 0 ; i < frames * channels ; i++)
	{
		if (!isfinite (a [i]) || !isfinite (b [i]))
			return 1.0e30 ;
		double e = fabs ((double) a [i] - (double) b [i]) ;
		if (e > maxerr)
			maxerr = e ;
		} ;
	return maxerr ;
} /* max_abs_diff */

/* Fixed-ratio non-blocking run until EOF is fully drained. */
static long
nb_run_fixed (int converter, int channels, double ratio, int *final_status, NB_SRC *src)
{
	int error = 0 ;
	SRC_STATE *state = src_callback_new_nonblocking (nb_callback, converter, channels, &error, src) ;
	if (!state)
		return -1 ;

	long produced = 0 ;
	int status = SRC_CB_DATA ;

	for (long step = 0 ; step < 100000 ; step++)
	{
		long slot = 1 + ((produced * 7 + step * 3) % 19) ;
		long got = src_callback_read_nonblocking (state, ratio, slot,
						g_out_a + produced * channels, &status) ;
		poison_scratch (channels) ;
		produced += got ;

		if (produced >= NB_CAP)
		{	src_delete (state) ;
			return -1 ;
			} ;

		if (status == SRC_CB_EOF && got == 0)
			break ;
		if (status == SRC_CB_ERROR)
		{	src_delete (state) ;
			if (final_status)
				*final_status = status ;
			return produced ;
			} ;
		} ;

	src_delete (state) ;
	if (final_status)
		*final_status = status ;
	return produced ;
} /* nb_run_fixed */

static double
vari_ratio_at (long produced)
{
	if (produced < 200)
		return 1.0 ;
	if (produced < 500)
		return 1.5 ;
	return 0.6 ;
} /* vari_ratio_at */

/*
** Varispeed run. Ratio switches happen through src_set_ratio() at
** deterministic output positions. Every output frame is its own read, so the
** output-side call arrangement (slot size, ratio and src_set_ratio()
** position) is identical whether or not WAITs are interleaved; WAITs only
** add process calls that produce zero output, which do not perturb audio.
** The SINC gradient rule therefore needs no extra chunk-invariance.
*/
static long
nb_run_varispeed (int converter, int channels, int *final_status, NB_SRC *src, float *out)
{
	int error = 0 ;
	SRC_STATE *state = src_callback_new_nonblocking (nb_callback, converter, channels, &error, src) ;
	if (!state)
		return -1 ;

	long produced = 0 ;
	int status = SRC_CB_DATA ;
	double current = -1.0 ;

	for (long step = 0 ; step < 100000 ; step++)
	{
		double ratio = vari_ratio_at (produced) ;
		if (ratio != current)
		{
			if (src_set_ratio (state, ratio) != 0)
			{	src_delete (state) ;
				return -1 ;
				} ;
			current = ratio ;
			} ;

		long got = src_callback_read_nonblocking (state, ratio, 1,
						out + produced * channels, &status) ;
		poison_scratch (channels) ;
		produced += got ;

		if (produced >= NB_CAP)
		{	src_delete (state) ;
			return -1 ;
			} ;

		if (status == SRC_CB_EOF && got == 0)
			break ;
		if (status == SRC_CB_ERROR)
		{	src_delete (state) ;
			if (final_status)
				*final_status = status ;
			return produced ;
			} ;
		} ;

	src_delete (state) ;
	if (final_status)
		*final_status = status ;
	return produced ;
} /* nb_run_varispeed */

/*==========================================================================
** Streaming group.
*/

static int
case_stream_fixed (void)
{
	int converters [] = { SRC_SINC_FASTEST, SRC_SINC_MEDIUM_QUALITY, SRC_SINC_BEST_QUALITY } ;
	int channels [] = { 1, 2, 6 } ;
	double ratios [] = { 1.25, 0.75 } ;

	for (size_t k = 0 ; k < NB_ARRAY_LEN (converters) ; k++)
		for (size_t c = 0 ; c < NB_ARRAY_LEN (channels) ; c++)
			for (size_t r = 0 ; r < NB_ARRAY_LEN (ratios) ; r++)
			{
				int ch = channels [c] ;
				double ratio = ratios [r] ;

				fill_input (ch, 0.0) ;
				poison_scratch (ch) ;

				long ref_frames = ref_process (converters [k], ch, ratio) ;
				TASK_CHECK (ref_frames > 0 && ref_frames < NB_CAP) ;

				NB_SRC src ;
				nb_source_init (&src, ch, 3) ;
				int status = SRC_CB_DATA ;
				long got = nb_run_fixed (converters [k], ch, ratio, &status, &src) ;

				TASK_CHECK (got == ref_frames) ;
				TASK_CHECK (status == SRC_CB_EOF) ;
				TASK_CHECK (src.wait_calls > 0) ;
				TASK_CHECK (src.eof_calls == 1) ;
				TASK_CHECK (max_abs_diff (g_out_a, g_ref, got, ch) <= 2e-6) ;
				} ;

	return 0 ;
} /* case_stream_fixed */

static int
case_stream_varispeed (void)
{
	int converters [] = { SRC_SINC_FASTEST, SRC_SINC_MEDIUM_QUALITY, SRC_SINC_BEST_QUALITY } ;
	int channels [] = { 1, 2, 6 } ;

	for (size_t k = 0 ; k < NB_ARRAY_LEN (converters) ; k++)
		for (size_t c = 0 ; c < NB_ARRAY_LEN (channels) ; c++)
		{
			int ch = channels [c] ;
			fill_input (ch, 0.4) ;
			poison_scratch (ch) ;

			NB_SRC paused_src, live_src ;
			int paused_status = 0, live_status = 0 ;

			nb_source_init (&paused_src, ch, 2) ;
			long paused = nb_run_varispeed (converters [k], ch, &paused_status, &paused_src, g_out_a) ;

			nb_source_init (&live_src, ch, 0) ;
			long live = nb_run_varispeed (converters [k], ch, &live_status, &live_src, g_out_b) ;

			TASK_CHECK (paused > 0 && paused < NB_CAP) ;
			TASK_CHECK (paused == live) ;
			TASK_CHECK (paused_status == SRC_CB_EOF && live_status == SRC_CB_EOF) ;
			TASK_CHECK (paused_src.wait_calls > 0) ;
			TASK_CHECK (live_src.wait_calls == 0) ;
			TASK_CHECK (paused_src.eof_calls == 1 && live_src.eof_calls == 1) ;
			TASK_CHECK (max_abs_diff (g_out_a, g_out_b, paused, ch) <= 2e-6) ;
			} ;

	return 0 ;
} /* case_stream_varispeed */

/*==========================================================================
** Ownership group.
*/

static int
case_own_borrowed_overwrite (void)
{
	int converters [] = { SRC_SINC_FASTEST, SRC_SINC_MEDIUM_QUALITY, SRC_SINC_BEST_QUALITY } ;
	int channels [] = { 1, 2, 6 } ;

	for (size_t k = 0 ; k < NB_ARRAY_LEN (converters) ; k++)
		for (size_t c = 0 ; c < NB_ARRAY_LEN (channels) ; c++)
		{
			int ch = channels [c] ;
			fill_input (ch, 0.9) ;
			poison_scratch (ch) ;

			long ref_frames = ref_process (converters [k], ch, 1.1) ;
			TASK_CHECK (ref_frames > 0) ;

			/* Every read returns and immediately clobbers the borrowed array. */
			NB_SRC src ;
			nb_source_init (&src, ch, 4) ;

			int error = 0 ;
			SRC_STATE *state = src_callback_new_nonblocking (nb_callback, converters [k], ch, &error, &src) ;
			TASK_CHECK (state != NULL && error == 0) ;

			long produced = 0 ;
			int status = SRC_CB_DATA ;
			for (long step = 0 ; step < 100000 ; step++)
			{
				long slot = (step % 5 == 0) ? 1 : 5 ;	/* Very short output slots. */
				long got = src_callback_read_nonblocking (state, 1.1, slot,
								g_out_a + produced * ch, &status) ;
				poison_scratch (ch) ;
				produced += got ;
				TASK_CHECK (produced < NB_CAP) ;
				if (status == SRC_CB_EOF && got == 0)
					break ;
				TASK_CHECK (status != SRC_CB_ERROR) ;
				} ;

			src_delete (state) ;

			TASK_CHECK (produced == ref_frames) ;
			TASK_CHECK (src.wait_calls > 0 && src.eof_calls == 1) ;
			TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;
			} ;

	return 0 ;
} /* case_own_borrowed_overwrite */

static int
case_own_clone_drain (void)
{
	int converters [] = { SRC_SINC_FASTEST, SRC_SINC_MEDIUM_QUALITY, SRC_SINC_BEST_QUALITY } ;
	int channels [] = { 2, 6 } ;

	for (size_t k = 0 ; k < NB_ARRAY_LEN (converters) ; k++)
	for (size_t c = 0 ; c < NB_ARRAY_LEN (channels) ; c++)
	{
		int conv = converters [k] ;
		int ch = channels [c] ;
		fill_input (ch, 1.3) ;
		poison_scratch (ch) ;

		long ref_frames = ref_process (conv, ch, 1.25) ;
		TASK_CHECK (ref_frames > 0) ;

		NB_SRC src ;
		nb_source_init (&src, ch, 3) ;

		int error = 0 ;
		SRC_STATE *state = src_callback_new_nonblocking (nb_callback, conv, ch, &error, &src) ;
		TASK_CHECK (state != NULL && error == 0) ;

		/* Drive with one-frame slots until EOF is confirmed while tail frames remain. */
		long produced = 0 ;
		int status = SRC_CB_DATA ;
		while (src.eof_calls == 0 && produced < ref_frames)
		{
			long got = src_callback_read_nonblocking (state, 1.25, 1,
							g_out_a + produced * ch, &status) ;
			poison_scratch (ch) ;
			produced += got ;
			TASK_CHECK (produced < NB_CAP && status != SRC_CB_ERROR) ;
			} ;

		TASK_CHECK (src.eof_calls == 1) ;
		TASK_CHECK (produced < ref_frames) ;	/* Filter still draining. */

		long produced_at_clone = produced ;
		long calls_at_clone = src.calls ;

		/* Clone copies remainder, filter window and EOF progress, but not the source. */
		SRC_STATE *clone = src_clone (state, &error) ;
		TASK_CHECK (clone != NULL && error == 0) ;

		/* Clobber every borrowed array; the clone must rely on its own copy. */
		poison_scratch (ch) ;

		long produced_clone = produced_at_clone ;
		long guard = 0 ;
		while (guard++ < 100000)
		{
			long slot = 1 + ((produced % 5)) ;
			int status_a = SRC_CB_DATA, status_b = SRC_CB_DATA ;

			long got_a = src_callback_read_nonblocking (state, 1.25, slot,
							g_out_a + produced * ch, &status_a) ;
			long got_b = src_callback_read_nonblocking (clone, 1.25, slot,
							g_out_b + produced_clone * ch, &status_b) ;

			TASK_CHECK (got_a == got_b) ;
			TASK_CHECK (status_a == status_b) ;

			produced += got_a ;
			produced_clone += got_b ;
			TASK_CHECK (produced < NB_CAP && produced_clone < NB_CAP) ;

			if (status_a == SRC_CB_EOF && got_a == 0)
				break ;
			} ;

		TASK_CHECK (produced == ref_frames) ;
		TASK_CHECK (produced_clone == ref_frames) ;

		/* Neither handle may have touched the source after the clone. */
		TASK_CHECK (src.calls == calls_at_clone) ;
		TASK_CHECK (src.eof_calls == 1) ;

		/* Original handle matches the full src_process reference. */
		TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;

		/*
		** The clone only wrote frames from produced_at_clone onwards; compare
		** exactly that tail against both the reference and the original.
		*/
		long tail_frames = produced_clone - produced_at_clone ;
		TASK_CHECK (tail_frames > 0) ;
		TASK_CHECK (max_abs_diff (g_out_b + produced_at_clone * ch,
						g_ref + produced_at_clone * ch, tail_frames, ch) <= 2e-6) ;
		TASK_CHECK (max_abs_diff (g_out_b + produced_at_clone * ch,
						g_out_a + produced_at_clone * ch, tail_frames, ch) <= 2e-6) ;

		src_delete (clone) ;
		src_delete (state) ;
		} ;

	return 0 ;
} /* case_own_clone_drain */

static int
case_own_reset_reuse (void)
{
	int ch = 2 ;
	fill_input (ch, 0.0) ;
	poison_scratch (ch) ;

	long ref_one = ref_process (SRC_SINC_MEDIUM_QUALITY, ch, 0.9) ;
	TASK_CHECK (ref_one > 0) ;

	NB_SRC src ;
	nb_source_init (&src, ch, 3) ;

	int error = 0 ;
	SRC_STATE *state = src_callback_new_nonblocking (nb_callback, SRC_SINC_MEDIUM_QUALITY, ch, &error, &src) ;
	TASK_CHECK (state != NULL && error == 0) ;

	long produced = 0 ;
	int status = SRC_CB_DATA ;
	for (long step = 0 ; step < 100000 ; step++)
	{
		long got = src_callback_read_nonblocking (state, 0.9, 7,
						g_out_a + produced * ch, &status) ;
		poison_scratch (ch) ;
		produced += got ;
		TASK_CHECK (produced < NB_CAP) ;
		if (status == SRC_CB_EOF && got == 0)
			break ;
		} ;

	TASK_CHECK (produced == ref_one) ;
	TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;

	/* Terminal EOF cannot reconnect to a new recording by itself. */
	long calls_before = src.calls ;
	src.cursor = 0 ;	/* The source would now hand out fresh data. */
	float tmp [12] ;
	long got = src_callback_read_nonblocking (state, 0.9, 6, tmp, &status) ;
	TASK_CHECK (got == 0 && status == SRC_CB_EOF) ;
	TASK_CHECK (src.calls == calls_before) ;

	/* Reset clears audio and terminal state; caller reuses the same callback. */
	TASK_CHECK (src_reset (state) == 0) ;

	fill_input (ch, 2.1) ;	/* A genuinely new recording (same length, new content). */
	poison_scratch (ch) ;
	long ref_two = ref_process (SRC_SINC_MEDIUM_QUALITY, ch, 0.9) ;
	TASK_CHECK (ref_two > 0) ;
	TASK_CHECK (max_abs_diff (g_ref, g_out_a, ref_two, ch) > 1e-3) ; /* Content really differs. */

	src.cursor = 0 ;
	src.calls = src.wait_calls = src.eof_calls = 0 ;

	produced = 0 ;
	for (long step = 0 ; step < 100000 ; step++)
	{
		got = src_callback_read_nonblocking (state, 0.9, 7,
						g_out_b + produced * ch, &status) ;
		poison_scratch (ch) ;
		produced += got ;
		TASK_CHECK (produced < NB_CAP) ;
		if (status == SRC_CB_EOF && got == 0)
			break ;
		} ;

	TASK_CHECK (produced == ref_two) ;
	TASK_CHECK (src.calls > 0 && src.eof_calls == 1) ;
	TASK_CHECK (max_abs_diff (g_out_b, g_ref, produced, ch) <= 2e-6) ;
	/* The reused instance processed the new recording, not stale audio. */
	TASK_CHECK (max_abs_diff (g_out_b, g_out_a, produced, ch) > 1e-3) ;

	src_delete (state) ;
	return 0 ;
} /* case_own_reset_reuse */

static int
case_own_failure (void)
{
	int ch = 6 ;
	fill_input (ch, 0.0) ;
	poison_scratch (ch) ;

	long ref_frames = ref_process (SRC_SINC_BEST_QUALITY, ch, 1.25) ;
	TASK_CHECK (ref_frames > 0) ;

	NB_SRC src ;
	nb_source_init (&src, ch, 0) ;
	src.fail_call = 6 ;	/* Irrecoverable source failure on the sixth callback. */

	int error = 0 ;
	SRC_STATE *state = src_callback_new_nonblocking (nb_callback, SRC_SINC_BEST_QUALITY, ch, &error, &src) ;
	TASK_CHECK (state != NULL && error == 0) ;

	long produced = 0 ;
	int status = SRC_CB_DATA ;
	int saw_failure = 0 ;
	long calls_at_failure = 0 ;

	for (long step = 0 ; step < 100000 ; step++)
	{
		long got = src_callback_read_nonblocking (state, 1.25, 11,
						g_out_a + produced * ch, &status) ;
		poison_scratch (ch) ;
		produced += got ;
		TASK_CHECK (produced < NB_CAP) ;

		if (status == SRC_CB_ERROR)
		{	saw_failure = 1 ;
			calls_at_failure = src.calls ;
			/* The prefix delivered in the failing read stays valid. */
			TASK_CHECK (produced > 0) ;
			break ;
			} ;
		} ;

	TASK_CHECK (saw_failure) ;
	TASK_CHECK (src_error (state) != 0) ;
	TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;

	/* Failure latches: further reads return ERROR without advancing the source. */
	float tmp [24] ;
	long got = src_callback_read_nonblocking (state, 1.25, 11, tmp, &status) ;
	TASK_CHECK (got == 0 && status == SRC_CB_ERROR) ;
	TASK_CHECK (src.calls == calls_at_failure) ;

	/* Reset clears the failure and the same source can be read from the start. */
	TASK_CHECK (src_reset (state) == 0) ;
	src.fail_call = 0 ;
	src.cursor = 0 ;
	src.calls = src.wait_calls = src.eof_calls = 0 ;
	poison_scratch (ch) ;

	produced = 0 ;
	for (long step = 0 ; step < 100000 ; step++)
	{
		got = src_callback_read_nonblocking (state, 1.25, 11,
						g_out_b + produced * ch, &status) ;
		poison_scratch (ch) ;
		produced += got ;
		TASK_CHECK (produced < NB_CAP) ;
		if (status == SRC_CB_EOF && got == 0)
			break ;
		} ;

	TASK_CHECK (status == SRC_CB_EOF) ;
	TASK_CHECK (produced == ref_frames) ;
	TASK_CHECK (max_abs_diff (g_out_b, g_ref, produced, ch) <= 2e-6) ;

	src_delete (state) ;
	return 0 ;
} /* case_own_failure */

/*==========================================================================
** Termination group.
*/

static int
case_term_drain_one_frame_slots (void)
{
	int converters [] = { SRC_SINC_FASTEST, SRC_SINC_MEDIUM_QUALITY, SRC_SINC_BEST_QUALITY } ;
	int channels [] = { 1, 2, 6 } ;

	for (size_t k = 0 ; k < NB_ARRAY_LEN (converters) ; k++)
		for (size_t c = 0 ; c < NB_ARRAY_LEN (channels) ; c++)
		{
			int ch = channels [c] ;
			fill_input (ch, 0.2) ;
			poison_scratch (ch) ;

			long ref_frames = ref_process (converters [k], ch, 1.25) ;
			TASK_CHECK (ref_frames > 0) ;

			NB_SRC src ;
			nb_source_init (&src, ch, 2) ;

			int error = 0 ;
			SRC_STATE *state = src_callback_new_nonblocking (nb_callback, converters [k], ch, &error, &src) ;
			TASK_CHECK (state != NULL && error == 0) ;

			long produced = 0 ;
			int status = SRC_CB_DATA ;
			for (long step = 0 ; step < 100000 ; step++)
			{
				long got = src_callback_read_nonblocking (state, 1.25, 1,
								g_out_a + produced * ch, &status) ;
				poison_scratch (ch) ;
				produced += got ;
				TASK_CHECK (produced < NB_CAP) ;
				if (status == SRC_CB_EOF && got == 0)
					break ;
				TASK_CHECK (status != SRC_CB_ERROR) ;
				} ;

			TASK_CHECK (produced == ref_frames) ;
			TASK_CHECK (status == SRC_CB_EOF) ;
			TASK_CHECK (src.eof_calls == 1) ;
			TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;

			/* Repeated reads after the filter is empty: zero frames, EOF, no source calls. */
			long calls_before = src.calls ;
			float tmp [6] ;
			for (int rep = 0 ; rep < 5 ; rep++)
			{
				long got = src_callback_read_nonblocking (state, 1.25, 1 + rep, tmp, &status) ;
				TASK_CHECK (got == 0 && status == SRC_CB_EOF) ;
				} ;
			TASK_CHECK (src.calls == calls_before) ;

			src_delete (state) ;
			} ;

	return 0 ;
} /* case_term_drain_one_frame_slots */

static int
case_term_wait_is_not_eof (void)
{
	int ch = 2 ;
	fill_input (ch, 0.0) ;
	poison_scratch (ch) ;

	long ref_frames = ref_process (SRC_SINC_FASTEST, ch, 0.75) ;
	TASK_CHECK (ref_frames > 0) ;

	/* Aggressive WAIT schedule: many consecutive reads find no data. */
	NB_SRC src ;
	nb_source_init (&src, ch, 2) ;

	int error = 0 ;
	SRC_STATE *state = src_callback_new_nonblocking (nb_callback, SRC_SINC_FASTEST, ch, &error, &src) ;
	TASK_CHECK (state != NULL && error == 0) ;

	long produced = 0 ;
	int status = SRC_CB_DATA ;
	int saw_wait = 0 ;
	for (long step = 0 ; step < 100000 ; step++)
	{
		long slot = 3 ;
		long got = src_callback_read_nonblocking (state, 0.75, slot,
						g_out_a + produced * ch, &status) ;
		poison_scratch (ch) ;
		produced += got ;
		TASK_CHECK (produced < NB_CAP) ;
		if (status == SRC_CB_WAIT)
			saw_wait = 1 ;
		if (status == SRC_CB_EOF && got == 0)
			break ;
		TASK_CHECK (status != SRC_CB_ERROR) ;
		} ;

	/* WAIT must neither truncate nor zero-pad the stream. */
	TASK_CHECK (saw_wait) ;
	TASK_CHECK (produced == ref_frames) ;
	TASK_CHECK (status == SRC_CB_EOF) ;
	TASK_CHECK (src.eof_calls == 1) ;
	TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;

	src_delete (state) ;
	return 0 ;
} /* case_term_wait_is_not_eof */

static int
case_term_zero_cap_and_bad_args (void)
{
	int ch = 2 ;
	fill_input (ch, 0.0) ;
	poison_scratch (ch) ;

	NB_SRC src ;
	nb_source_init (&src, ch, 3) ;

	int error = 0 ;
	SRC_STATE *state = src_callback_new_nonblocking (nb_callback, SRC_SINC_FASTEST, ch, &error, &src) ;
	TASK_CHECK (state != NULL && error == 0) ;

	int status = SRC_CB_ERROR ;

	/* Zero capacity: no source call, no state advancement. */
	float tmp [24] ;
	long got = src_callback_read_nonblocking (state, 1.25, 0, tmp, &status) ;
	TASK_CHECK (got == 0 && status == SRC_CB_DATA) ;
	TASK_CHECK (src.calls == 0) ;

	/* Bad arguments are rejected before the source is ever consulted. */
	for (int i = 0 ; i < (int) NB_ARRAY_LEN (tmp) ; i++)
		tmp [i] = 777.0f ;

	got = src_callback_read_nonblocking (state, 999.0, 8, tmp, &status) ;
	TASK_CHECK (got == 0 && status == SRC_CB_ERROR) ;
	TASK_CHECK (src.calls == 0) ;

	got = src_callback_read_nonblocking (state, 1.25, -8, tmp, &status) ;
	TASK_CHECK (got == 0 && status == SRC_CB_ERROR) ;
	TASK_CHECK (src.calls == 0) ;

	got = src_callback_read_nonblocking (state, 1.25, 8, NULL, &status) ;
	TASK_CHECK (got == 0 && status == SRC_CB_ERROR) ;
	TASK_CHECK (src.calls == 0) ;

	/* Unwritten output positions retain their previous contents. */
	for (int i = 0 ; i < (int) NB_ARRAY_LEN (tmp) ; i++)
		TASK_CHECK (tmp [i] == 777.0f) ;

	/* The rejected calls did not advance the converter: normal run matches the reference. */
	long ref_frames = ref_process (SRC_SINC_FASTEST, ch, 1.25) ;
	TASK_CHECK (ref_frames > 0) ;

	long produced = 0 ;
	for (long step = 0 ; step < 100000 ; step++)
	{
		got = src_callback_read_nonblocking (state, 1.25, 9,
						g_out_a + produced * ch, &status) ;
		poison_scratch (ch) ;
		produced += got ;
		TASK_CHECK (produced < NB_CAP) ;
		if (status == SRC_CB_EOF && got == 0)
			break ;
		TASK_CHECK (status != SRC_CB_ERROR) ;
		} ;

	TASK_CHECK (produced == ref_frames) ;
	TASK_CHECK (status == SRC_CB_EOF) ;
	TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;

	src_delete (state) ;

	/* LINEAR and ZOH must be explicitly rejected in non-blocking mode. */
	NB_SRC other ;
	nb_source_init (&other, ch, 0) ;
	int err_linear = 0, err_zoh = 0 ;
	SRC_STATE *a = src_callback_new_nonblocking (nb_callback, SRC_LINEAR, ch, &err_linear, &other) ;
	SRC_STATE *b = src_callback_new_nonblocking (nb_callback, SRC_ZERO_ORDER_HOLD, ch, &err_zoh, &other) ;
	TASK_CHECK (a == NULL && err_linear != 0) ;
	TASK_CHECK (b == NULL && err_zoh != 0) ;
	TASK_CHECK (other.calls == 0) ;

	return 0 ;
} /* case_term_zero_cap_and_bad_args */

static int
case_term_wait_prefix_and_empty_eof (void)
{
	int ch = 2 ;

	/* Part 1: a WAIT must be able to return together with a valid prefix. */
	fill_input (ch, 0.5) ;
	poison_scratch (ch) ;
	long ref_frames = ref_process (SRC_SINC_FASTEST, ch, 1.25) ;
	TASK_CHECK (ref_frames > 0) ;

	NB_SRC src ;
	nb_source_init (&src, ch, 2) ;	/* Frequent temporary unavailability. */

	int error = 0 ;
	SRC_STATE *state = src_callback_new_nonblocking (nb_callback, SRC_SINC_FASTEST, ch, &error, &src) ;
	TASK_CHECK (state != NULL && error == 0) ;

	long produced = 0 ;
	int status = SRC_CB_DATA ;
	int wait_with_prefix = 0 ;
	for (long step = 0 ; step < 100000 ; step++)
	{
		/* Large slot: the read first drains held data, then may hit a WAIT. */
		long got = src_callback_read_nonblocking (state, 1.25, 131,
						g_out_a + produced * ch, &status) ;
		poison_scratch (ch) ;
		produced += got ;
		TASK_CHECK (produced < NB_CAP) ;
		if (status == SRC_CB_WAIT && got > 0)
			wait_with_prefix = 1 ;
		if (status == SRC_CB_EOF && got == 0)
			break ;
		TASK_CHECK (status != SRC_CB_ERROR) ;
		} ;

	TASK_CHECK (wait_with_prefix) ;
	TASK_CHECK (produced == ref_frames) ;
	TASK_CHECK (status == SRC_CB_EOF) ;
	TASK_CHECK (src.eof_calls == 1) ;
	TASK_CHECK (max_abs_diff (g_out_a, g_ref, produced, ch) <= 2e-6) ;
	src_delete (state) ;

	/* Part 2: an immediately empty recording reaches EOF cleanly once. */
	NB_SRC empty ;
	nb_source_init (&empty, ch, 0) ;
	empty.total = 0 ;

	SRC_STATE *es = src_callback_new_nonblocking (nb_callback, SRC_SINC_MEDIUM_QUALITY, ch, &error, &empty) ;
	TASK_CHECK (es != NULL && error == 0) ;

	float tmp [8] ;
	long got = src_callback_read_nonblocking (es, 1.25, 8, tmp, &status) ;
	TASK_CHECK (got == 0 && status == SRC_CB_EOF) ;
	TASK_CHECK (empty.eof_calls == 1 && empty.calls == 1) ;

	/* Repeated reads keep returning EOF and never re-enter the source. */
	for (int rep = 0 ; rep < 4 ; rep++)
	{
		got = src_callback_read_nonblocking (es, 1.25, 1 + rep, tmp, &status) ;
		TASK_CHECK (got == 0 && status == SRC_CB_EOF) ;
		} ;
	TASK_CHECK (empty.calls == 1 && empty.eof_calls == 1) ;
	src_delete (es) ;

	return 0 ;
} /* case_term_wait_prefix_and_empty_eof */

/*==========================================================================
** Harness registration.
*/

const struct task_case task_cases [] =
{
	{ "streaming", "fixed_ratio_against_src_process",	case_stream_fixed },
	{ "streaming", "varispeed_paused_vs_live",			case_stream_varispeed },

	{ "ownership", "borrowed_array_overwritten",		case_own_borrowed_overwrite },
	{ "ownership", "clone_mid_eof_drain",				case_own_clone_drain },
	{ "ownership", "reset_then_new_recording",			case_own_reset_reuse },
	{ "ownership", "source_failure_latches",			case_own_failure },

	{ "termination", "drain_with_one_frame_slots",		case_term_drain_one_frame_slots },
	{ "termination", "wait_is_not_end_of_input",		case_term_wait_is_not_eof },
	{ "termination", "zero_cap_and_bad_arguments",		case_term_zero_cap_and_bad_args },
	{ "termination", "wait_prefix_and_empty_eof",		case_term_wait_prefix_and_empty_eof },
} ;

const size_t task_case_count = NB_ARRAY_LEN (task_cases) ;
