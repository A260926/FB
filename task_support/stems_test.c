// verification for single-pass reverb stem export (dry / early reflection / late tail)
//
// covers:
//   - bit-identical mix versus sf_reverb_process across oversampling factors 1/2/4 and
//     negative, zero and positive predelay
//   - dry + eref + tail == original output (small float tolerance)
//   - stems carry energy at their physically correct positions, not proportional slices of
//     the output (frame 0 is dry-only, early reflections begin after the ER filter chain, the
//     tail is zero on frame 0 and dominates the long decay)
//   - the dry stem uses the real oversampling filters and inpdelay/lastdelay lines: filtered
//     impulse spread at osf>1, an 882-frame shifted dry branch under negative predelay, and the
//     wet path shifted under positive predelay
//   - disabling an export buffer mid-stream changes neither state nor mix, and re-enabled stems
//     continue sample-accurately
//   - in-place usage where input doubles as the mix buffer, also across chunks
//
// note on determinism: the library generates its fractal noise with a process-global RNG, so two
// independently initialized states get different noise and therefore different modulation. every
// comparison below runs from a memcpy of one template state whose noise buffer is pre-generated,
// with runs short enough that the buffer never regenerates mid-run
//
// exits non-zero on any failure
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/reverb.h"

#define RATE   44100
#define N      8192
#define CHUNK  257
#define PI     3.14159265358979323846

static int checks = 0;
static int failures = 0;

#define CHECK(cond, ...) do {                                                    \
	checks++;                                                                    \
	if (!(cond)){                                                                \
		failures++;                                                              \
		printf("  FAIL: ");                                                      \
		printf(__VA_ARGS__);                                                     \
		printf("\n");                                                            \
	}                                                                            \
} while (0)

static float db2lin_test(float db){
	return powf(10.0f, 0.05f * db);
}

static void mkstate(sf_reverb_state_st *st, int osf, float delay){
	// same parameters as SF_REVERB_PRESET_DEFAULT, but with selectable oversampling/predelay
	sf_advancereverb(st, RATE, osf,
		0.40f,       // ertolate: early reflections still excite the late network
		-9.0f,       // erefwet dB
		-10.0f,      // dry dB
		1.6f,        // ereffactor
		0.7f,        // erefwidth
		1.0f,        // width
		0.0f,        // wet dB
		0.27f,       // wander
		0.15f,       // bassb
		0.7f,        // spin
		17000.0f, 500.0f, 7000.0f, 10000.0f,
		3.2f,        // rt60
		delay);
}

// clearly asymmetric L/R impulses plus a sustained, differently pitched tone on each channel
static void mkinput(sf_sample_st *in, int n){
	memset(in, 0, sizeof(*in) * n);
	in[0].L = 0.9f;
	in[7].R = -0.7f;
	for (int i = 2000; i < 3000; i++){
		double t = (double)i / RATE;
		in[i].L = (float)(0.5 * sin(2.0 * PI * 220.0 * t));
		in[i].R = (float)(0.5 * sin(2.0 * PI * 330.0 * t + PI));
	}
}

static sf_sample_st *alloc(int n){
	sf_sample_st *p = calloc((size_t)n, sizeof(*p));
	if (!p){ fprintf(stderr, "out of memory\n"); exit(2); }
	return p;
}

// build one template per (osf, delay); all share an identical pre-generated noise buffer
static sf_reverb_state_st *template_of(int osf, float delay, const sf_rv_noise_st *warmNoise){
	sf_reverb_state_st *t = calloc(1, sizeof(*t));
	mkstate(t, osf, delay);
	t->noise = *warmNoise; // full 32k buffer, pos reset to 0 by the caller
	return t;
}

static sf_reverb_state_st *fresh(const sf_reverb_state_st *t){
	sf_reverb_state_st *s = calloc(1, sizeof(*s));
	memcpy(s, t, sizeof(*s));
	return s;
}

static void run_ref_chunked(sf_reverb_state_st *st, sf_sample_st *in, sf_sample_st *out, int n){
	for (int off = 0; off < n; off += CHUNK){
		int c = n - off < CHUNK ? n - off : CHUNK;
		sf_reverb_process(st, c, in + off, out + off);
	}
}

static void run_stem_chunked(sf_reverb_state_st *st, sf_sample_st *in, sf_sample_st *out,
	sf_sample_st *d, sf_sample_st *e, sf_sample_st *t, unsigned mask, int n){
	for (int off = 0; off < n; off += CHUNK){
		int c = n - off < CHUNK ? n - off : CHUNK;
		sf_reverb_process_stems(st, c, in + off, out + off,
			d ? d + off : NULL, e ? e + off : NULL, t ? t + off : NULL, mask);
	}
}

// returns first frame whose magnitude exceeds thresh on the given channel, or -1
static int first_nz(const sf_sample_st *b, int left, float thresh, int n){
	for (int i = 0; i < n; i++){
		float v = left ? b[i].L : b[i].R;
		if (fabsf(v) > thresh)
			return i;
	}
	return -1;
}

static double energy(const sf_sample_st *b, int from, int to){
	double e = 0;
	for (int i = from; i < to; i++)
		e += (double)b[i].L * b[i].L + (double)b[i].R * b[i].R;
	return e;
}

static int bitdiff(const sf_sample_st *a, const sf_sample_st *b, int n){
	for (int i = 0; i < n; i++)
		if (a[i].L != b[i].L || a[i].R != b[i].R)
			return i + 1;
	return 0;
}

static float maxdiff3(const sf_sample_st *out, const sf_sample_st *d,
	const sf_sample_st *e, const sf_sample_st *t, int n){
	float m = 0.0f;
	for (int i = 0; i < n; i++){
		float dl = fabsf((d[i].L + e[i].L + t[i].L) - out[i].L);
		float dr = fabsf((d[i].R + e[i].R + t[i].R) - out[i].R);
		if (dl > m) m = dl;
		if (dr > m) m = dr;
	}
	return m;
}

static int all_finite(const sf_sample_st *b, int n){
	for (int i = 0; i < n; i++)
		if (!isfinite(b[i].L) || !isfinite(b[i].R))
			return 0;
	return 1;
}

// main matrix: output equivalence, sum reconstruction, stem placement, channel separation
static void test_config(int osf, float delay, const sf_reverb_state_st *tmpl, sf_sample_st *in){
	printf("config osf=%d delay=%+.3f\n", osf, delay);

	sf_reverb_state_st *refst = fresh(tmpl);
	sf_reverb_state_st *stemst = fresh(tmpl);

	sf_sample_st *ref = alloc(N), *out = alloc(N);
	sf_sample_st *dry = alloc(N), *eref = alloc(N), *tail = alloc(N);

	run_ref_chunked(refst, in, ref, N);
	run_stem_chunked(stemst, in, out, dry, eref, tail,
		SF_REVERB_STEM_DRY | SF_REVERB_STEM_EREF | SF_REVERB_STEM_TAIL, N);

	int bd = bitdiff(ref, out, N);
	CHECK(bd == 0, "stem mix differs from sf_reverb_process at frame %d (osf=%d delay=%+.3f)",
		bd ? bd - 1 : -1, osf, delay);

	CHECK(all_finite(out, N) && all_finite(dry, N) && all_finite(eref, N) && all_finite(tail, N),
		"non-finite samples present (osf=%d)", osf);

	float md = maxdiff3(out, dry, eref, tail, N);
	CHECK(md < 1e-6f, "dry+eref+tail reconstruction error %.3e >= 1e-6", md);

	// dry stem: the outer mix lands exactly on the impulse frames; frame 0 has no R path at all
	CHECK(first_nz(dry, 1, 1e-8f, N) == 0, "dry.L does not start on the left impulse frame");
	CHECK(first_nz(dry, 0, 1e-8f, N) == 7, "dry.R does not start on the right impulse frame");
	CHECK(dry[0].R == 0.0f, "dry stem has a right component on the left-only impulse frame");
	CHECK(fabsf(dry[0].L - 0.9f * db2lin_test(-10.0f)) < 1e-7f,
		"dry frame 0 gain %.7f, expected outer dry gain", dry[0].L);
	// at frame 7 only the inpdelay ringdown of the earlier L impulse can leak, and it is tiny
	CHECK(fabsf(dry[7].L) < 1e-3f && fabsf(dry[7].R) > 0.1f,
		"dry stem channel separation broken at frame 7 (L=%.3e R=%.3e)", dry[7].L, dry[7].R);

	// early reflections: exactly zero for the first frames, then the ER filter chain responds
	// (measured onset is frame 15); well separated from the frame-0 dry impulse
	CHECK(eref[0].L == 0.0f && eref[0].R == 0.0f, "early reflection present on frame 0");
	int erStart = first_nz(eref, 1, 1e-8f, N);
	CHECK(erStart >= 11 && erStart <= 40, "early reflection start frame %d outside [11,40]",
		erStart);
	CHECK(energy(eref, erStart, erStart + 64) > 1e-5,
		"early reflection has no energy at its physical onset");

	// tail: zero on frame 0, then present and alive far beyond every input component
	CHECK(tail[0].L == 0.0f && tail[0].R == 0.0f, "tail present on frame 0");
	CHECK(first_nz(tail, 1, 1e-8f, N) >= 1, "tail has no nonzero component");
	CHECK(energy(tail, 0, N) > 1e-4f, "tail stem carries no energy");

	// not proportional slices: frame 0 is exactly dry-only; a dedicated impulse test below checks
	// the opposite extreme (tail-only decay) and the early-reflection-only onset
	CHECK(out[0].L == dry[0].L && eref[0].L == 0.0f && tail[0].L == 0.0f,
		"frame 0 is not dry-only");
	// each stem has to contribute its own substantial energy
	CHECK(energy(dry, 0, N) > 1e-4 && energy(eref, 0, N) > 1e-4,
		"dry/eref stem energy too low");

	free(refst); free(stemst);
	free(ref); free(out); free(dry); free(eref); free(tail);
}

// every enable mask, including NULL buffers, must leave the mix and every exported stem
// bit-identical to the all-enabled run, because all internal state advances unconditionally
static void test_enable_masks(const sf_reverb_state_st *tmpl, sf_sample_st *in){
	printf("enable masks / disabled export buffers\n");
	sf_reverb_state_st *base = fresh(tmpl);
	sf_sample_st *refOut = alloc(N), *refDry = alloc(N), *refEref = alloc(N), *refTail = alloc(N);
	run_stem_chunked(base, in, refOut, refDry, refEref, refTail,
		SF_REVERB_STEM_DRY | SF_REVERB_STEM_EREF | SF_REVERB_STEM_TAIL, N);

	for (unsigned mask = 0; mask <= 7; mask++){
		sf_reverb_state_st *st = fresh(tmpl);
		sf_sample_st *out = alloc(N), *dry = alloc(N), *eref = alloc(N), *tail = alloc(N);
		// poison the stem buffers: disabled exports must not be touched
		for (int i = 0; i < N; i++){
			dry[i] = (sf_sample_st){ 1234.0f, 1234.0f };
			eref[i] = (sf_sample_st){ 1234.0f, 1234.0f };
			tail[i] = (sf_sample_st){ 1234.0f, 1234.0f };
		}
		sf_sample_st *dp = (mask & SF_REVERB_STEM_DRY) ? dry : NULL;
		sf_sample_st *ep = (mask & SF_REVERB_STEM_EREF) ? eref : NULL;
		sf_sample_st *tp = (mask & SF_REVERB_STEM_TAIL) ? tail : NULL;
		run_stem_chunked(st, in, out, dp, ep, tp, mask, N);

		CHECK(bitdiff(refOut, out, N) == 0, "mask %u changed the mix", mask);
		if (dp){
			CHECK(bitdiff(refDry, dry, N) == 0, "mask %u dry stem differs from full run", mask);
		}else{
			int poisoned = 1;
			for (int i = 0; i < N; i++)
				if (dry[i].L != 1234.0f || dry[i].R != 1234.0f){ poisoned = 0; break; }
			CHECK(poisoned, "mask %u wrote the disabled dry buffer", mask);
		}
		if (ep){
			CHECK(bitdiff(refEref, eref, N) == 0, "mask %u eref stem differs from full run", mask);
		}else{
			int poisoned = 1;
			for (int i = 0; i < N; i++)
				if (eref[i].L != 1234.0f || eref[i].R != 1234.0f){ poisoned = 0; break; }
			CHECK(poisoned, "mask %u wrote the disabled eref buffer", mask);
		}
		if (tp){
			CHECK(bitdiff(refTail, tail, N) == 0, "mask %u tail stem differs from full run", mask);
		}else{
			int poisoned = 1;
			for (int i = 0; i < N; i++)
				if (tail[i].L != 1234.0f || tail[i].R != 1234.0f){ poisoned = 0; break; }
			CHECK(poisoned, "mask %u wrote the disabled tail buffer", mask);
		}
		free(st); free(out); free(dry); free(eref); free(tail);
	}

	// enabled in the mask but NULL pointer: must behave like a disabled export
	sf_reverb_state_st *st = fresh(tmpl);
	sf_sample_st *out = alloc(N);
	run_stem_chunked(st, in, out, NULL, NULL, NULL, 7, N);
	CHECK(bitdiff(refOut, out, N) == 0, "NULL stem pointers with full mask changed the mix");

	free(base); free(st); free(out);
	free(refOut); free(refDry); free(refEref); free(refTail);
}

// single L impulse runs; proves the dry stem is the real processed branch, never raw input
static void impulse_run(const sf_reverb_state_st *tmpl, sf_sample_st *dry, sf_sample_st *tail,
	sf_sample_st *out){
	sf_reverb_state_st *st = fresh(tmpl);
	sf_sample_st *in = alloc(N);
	in[0].L = 1.0f;
	run_stem_chunked(st, in, out, dry, NULL, tail,
		SF_REVERB_STEM_DRY | SF_REVERB_STEM_TAIL, N);
	free(st);
	free(in);
}

static void test_dry_realness(const sf_reverb_state_st *tOs1Pos, const sf_reverb_state_st *tOs2Pos,
	const sf_reverb_state_st *tOs2Neg, const sf_reverb_state_st *tOs4Pos){
	printf("dry branch uses real oversampling filters and predelay lines\n");
	sf_sample_st *out = alloc(N), *dry = alloc(N), *tail = alloc(N);
	float g = db2lin_test(-10.0f);

	// osf 1, positive predelay: no oversampling filters; the outer dry gain is exact, and the
	// size-1 inpdelay line repeats frame 0 exactly once on frame 1
	impulse_run(tOs1Pos, dry, tail, out);
	CHECK(fabsf(dry[0].L - g) < 1e-7f, "osf1 dry frame 0 = %.7f, expected %.7f", dry[0].L, g);
	CHECK(fabsf(dry[1].L - g) < 1e-7f, "osf1 size-1 inpdelay repeat missing on frame 1");
	// the size-1 line then carries the early-reflection-fed input ringdown; it must decay rather
	// than persist, and crucially there is no 882-frame-shifted copy of the impulse anywhere
	CHECK(energy(dry, 6000, N) < energy(dry, 2, 200) * 0.05,
		"osf1 inpdelay ringdown did not decay (late %.3e vs early %.3e)",
		energy(dry, 6000, N), energy(dry, 2, 200));
	CHECK(energy(dry, 876, 892) < 1e-8, "positive predelay shifted the dry branch (it must not)");

	// osf 2, positive predelay: the up/down biquads spread the impulse into neighbouring frames
	impulse_run(tOs2Pos, dry, tail, out);
	CHECK(fabsf(dry[0].L - g) < 1e-7f, "osf2 dry frame 0 lost its outer gain");
	CHECK(energy(dry, 1, 16) > 1e-6f, "osf2 dry stem shows no oversampling filter spread");
	CHECK(energy(dry, 876, 892) < 1e-8, "osf2 positive predelay shifted the dry branch");

	// osf 4, positive predelay: same story, wider filter spread
	impulse_run(tOs4Pos, dry, tail, out);
	CHECK(energy(dry, 1, 32) > 1e-6f, "osf4 dry stem shows no oversampling filter spread");
	CHECK(energy(dry, 876, 892) < 1e-8, "osf4 positive predelay shifted the dry branch");

	// osf 2, negative predelay: the 882-frame inpdelay line lands the dry branch on zero-input
	// frames, so it cannot be a copy of the raw input; the outer dry component still sits on
	// frame 0 and nothing appears at that offset on frame 1
	impulse_run(tOs2Neg, dry, tail, out);
	CHECK(first_nz(dry, 1, 1e-8f, N) == 0, "negative predelay lost the outer dry component");
	CHECK(dry[1].L == 0.0f, "negative predelay produced a size-1 repeat (wrong delay line)");
	CHECK(energy(dry, 876, 892) > 0.02f,
		"negative predelay dry branch missing around frame 882 (energy %.3e)",
		energy(dry, 876, 892));

	// positive predelay delays the wet path (lastdelay) by 882 frames; negative predelay leaves
	// the wet path on its natural onset
	sf_sample_st *tp = alloc(N), *tn = alloc(N);
	sf_reverb_state_st *ttp = fresh(tOs2Pos), *ttn = fresh(tOs2Neg);
	sf_sample_st *in = alloc(N); in[0].L = 1.0f;
	run_stem_chunked(ttp, in, out, NULL, NULL, tp, SF_REVERB_STEM_TAIL, N);
	run_stem_chunked(ttn, in, out, NULL, NULL, tn, SF_REVERB_STEM_TAIL, N);
	int fp = first_nz(tp, 1, 1e-8f, N);
	int fn = first_nz(tn, 1, 1e-8f, N);
	CHECK(fp >= 880 && fp <= 890, "positive-predelay tail onset frame %d, expected ~885", fp);
	CHECK(fn >= 1 && fn <= 10, "negative-predelay tail onset frame %d, expected <= 10", fn);
	CHECK(fp - fn >= 875, "positive predelay did not shift the wet path (delta %d)", fp - fn);

	// strict stem independence on a single impulse with all three stems exported
	{
		sf_reverb_state_st *s = fresh(tOs2Pos);
		sf_sample_st *ii = alloc(N), *oo = alloc(N);
		sf_sample_st *dd = alloc(N), *ee = alloc(N), *tt = alloc(N);
		ii[0].L = 1.0f;
		run_stem_chunked(s, ii, oo, dd, ee, tt, 7, N);

		// frame 0: exactly the dry stem, nothing else on either channel
		CHECK(ee[0].L == 0.0f && tt[0].L == 0.0f && ee[0].R == 0.0f && tt[0].R == 0.0f,
			"impulse frame 0 is not dry-only");
		// wet predelay: the tail stem is exactly zero until the lastdelay line elapses
		CHECK(energy(tt, 0, 800) == 0.0, "tail nonzero before the wet predelay elapsed");
		// early reflections are already alive in that window
		CHECK(energy(ee, 15, 400) > 1e-6f, "early reflection silent in the pre-tail window");
		// long after every input component: the feedback tail dominates; the ER chain's 4Hz HPF
		// leaves a small physical ringdown, so compare against the tail energy relatively
		double lateD = energy(dd, 6000, N), lateE = energy(ee, 6000, N), lateT = energy(tt, 6000, N);
		CHECK(lateT > 1e-6f, "tail has no energy in the late decay");
		CHECK(lateD < lateT * 0.001, "dry stem is %.2f%% of the late-decay tail",
			100.0 * lateD / lateT);
		CHECK(lateE < lateT * 0.005, "eref stem is %.2f%% of the late-decay tail",
			100.0 * lateE / lateT);

		free(s); free(ii); free(oo); free(dd); free(ee); free(tt);
	}

	free(out); free(dry); free(tail); free(tp); free(tn); free(in);
	free(ttp); free(ttn);
}

// early reflection export switched off for the first half of the stream, then re-enabled
static void test_cancel_eref(const sf_reverb_state_st *tmpl, sf_sample_st *in){
	printf("mid-stream early-reflection export cancellation\n");
	sf_reverb_state_st *stFull = fresh(tmpl);
	sf_reverb_state_st *stCancel = fresh(tmpl);

	sf_sample_st *outFull = alloc(N), *dryF = alloc(N), *erefF = alloc(N), *tailF = alloc(N);
	sf_sample_st *outCancel = alloc(N), *dryC = alloc(N), *erefC = alloc(N), *tailC = alloc(N);
	for (int i = 0; i < N; i++)
		erefC[i] = (sf_sample_st){ 5678.0f, 5678.0f };

	int mid = N / 2;
	// full reference, same chunk boundaries as the cancelled run
	for (int off = 0; off < N; off += CHUNK){
		int c = N - off < CHUNK ? N - off : CHUNK;
		sf_reverb_process_stems(stFull, c, in + off, outFull + off,
			dryF + off, erefF + off, tailF + off, 7);
	}
	// cancelled run: no eref buffer and no eref bit on the chunks before mid, full after
	for (int off = 0; off < N; off += CHUNK){
		int c = N - off < CHUNK ? N - off : CHUNK;
		int after = off >= mid;
		unsigned mask = SF_REVERB_STEM_DRY | SF_REVERB_STEM_TAIL |
			(after ? SF_REVERB_STEM_EREF : 0);
		sf_reverb_process_stems(stCancel, c, in + off, outCancel + off,
			dryC + off, after ? erefC + off : NULL, tailC + off, mask);
	}

	CHECK(bitdiff(outFull, outCancel, N) == 0, "cancelling eref export changed the mix");
	CHECK(bitdiff(dryF, dryC, N) == 0, "cancelling eref export changed the dry stem");
	CHECK(bitdiff(tailF, tailC, N) == 0, "cancelling eref export changed the tail stem");

	// the disabled region stays untouched; the re-enabled region matches sample-for-sample.
	// mid may fall inside a chunk, so compare from the first chunk boundary at or after mid
	int resumeAt = ((mid + CHUNK - 1) / CHUNK) * CHUNK;
	int poisoned = 1;
	for (int i = 0; i < mid; i++)
		if (erefC[i].L != 5678.0f || erefC[i].R != 5678.0f){ poisoned = 0; break; }
	CHECK(poisoned, "disabled eref region was written");
	int resumeOk = 1;
	for (int i = resumeAt; i < N; i++)
		if (erefC[i].L != erefF[i].L || erefC[i].R != erefF[i].R){ resumeOk = 0; break; }
	CHECK(resumeOk, "eref stem after re-enable does not match the uninterrupted run");

	// variant: valid pointer but bit cleared - same guarantees
	sf_reverb_state_st *st2 = fresh(tmpl);
	sf_sample_st *out2 = alloc(N), *eref2 = alloc(N);
	for (int off = 0; off < N; off += CHUNK){
		int c = N - off < CHUNK ? N - off : CHUNK;
		unsigned mask = SF_REVERB_STEM_DRY | SF_REVERB_STEM_TAIL |
			(off >= mid ? SF_REVERB_STEM_EREF : 0);
		sf_reverb_process_stems(st2, c, in + off, out2 + off, NULL, eref2 + off, NULL, mask);
	}
	CHECK(bitdiff(outFull, out2, N) == 0, "eref bit cleared changed the mix");
	int ok2 = 1;
	for (int i = resumeAt; i < N; i++)
		if (eref2[i].L != erefF[i].L || eref2[i].R != erefF[i].R){ ok2 = 0; break; }
	CHECK(ok2, "eref re-enable with valid pointer does not match");

	free(stFull); free(stCancel); free(st2);
	free(outFull); free(dryF); free(erefF); free(tailF);
	free(outCancel); free(dryC); free(erefC); free(tailC); free(out2); free(eref2);
}

// input buffer reused as the mix buffer, both one-shot and streamed in chunks
static void test_inplace(const sf_reverb_state_st *tmpl, sf_sample_st *in){
	printf("in-place input/output buffer reuse\n");
	sf_reverb_state_st *stRef = fresh(tmpl);
	sf_reverb_state_st *stIp = fresh(tmpl);

	sf_sample_st *refOut = alloc(N), *refDry = alloc(N), *refEref = alloc(N), *refTail = alloc(N);
	sf_reverb_process_stems(stRef, N, in, refOut, refDry, refEref, refTail, 7);

	// one-shot in-place
	sf_sample_st *buf = alloc(N);
	memcpy(buf, in, sizeof(*buf) * N);
	sf_sample_st *dry = alloc(N), *eref = alloc(N), *tail = alloc(N);
	sf_reverb_process_stems(stIp, N, buf, buf, dry, eref, tail, 7);
	CHECK(bitdiff(refOut, buf, N) == 0, "one-shot in-place mix differs");
	CHECK(bitdiff(refDry, dry, N) == 0 && bitdiff(refEref, eref, N) == 0 &&
		bitdiff(refTail, tail, N) == 0, "one-shot in-place stems differ");

	// chunked in-place on a fresh state, matching chunked reference
	sf_reverb_state_st *stRef2 = fresh(tmpl);
	sf_reverb_state_st *stIp2 = fresh(tmpl);
	sf_sample_st *ref2 = alloc(N);
	run_ref_chunked(stRef2, in, ref2, N);
	sf_sample_st *buf2 = alloc(N);
	memcpy(buf2, in, sizeof(*buf2) * N);
	for (int off = 0; off < N; off += CHUNK){
		int c = N - off < CHUNK ? N - off : CHUNK;
		sf_reverb_process(stIp2, c, buf2 + off, buf2 + off);
	}
	CHECK(bitdiff(ref2, buf2, N) == 0, "chunked in-place processing differs");

	free(stRef); free(stIp); free(stRef2); free(stIp2);
	free(refOut); free(refDry); free(refEref); free(refTail);
	free(buf); free(dry); free(eref); free(tail); free(ref2); free(buf2);
}

int main(void){
	sf_sample_st *in = alloc(N);
	mkinput(in, N);

	// pre-generate one fractal noise buffer: processing a single frame fills the whole 32k buffer
	// on the first noise_step; every template then borrows it with pos reset to 0
	sf_reverb_state_st *warm = calloc(1, sizeof(*warm));
	mkstate(warm, 1, 0.0f);
	sf_sample_st warmIn[1] = {{ 0.5f, -0.5f }}, warmOut[1];
	sf_reverb_process(warm, 1, warmIn, warmOut);
	CHECK(warm->noise.pos >= 1, "noise buffer warmup failed");
	warm->noise.pos = 0;

	int osfs[3] = { 1, 2, 4 };
	float delays[3] = { -0.02f, 0.0f, 0.02f };
	sf_reverb_state_st *tmpl[3][3];
	for (int o = 0; o < 3; o++)
		for (int d = 0; d < 3; d++){
			tmpl[o][d] = template_of(osfs[o], delays[d], &warm->noise);
			CHECK(tmpl[o][d]->noise.pos == 0, "template noise position not reset");
		}

	for (int o = 0; o < 3; o++)
		for (int d = 0; d < 3; d++)
			test_config(osfs[o], delays[d], tmpl[o][d], in);

	// mask/cancel/inplace checks use the osf2 / zero-delay template
	test_enable_masks(tmpl[1][1], in);
	test_dry_realness(tmpl[0][2], tmpl[1][2], tmpl[1][0], tmpl[2][2]);
	test_cancel_eref(tmpl[1][1], in);
	test_inplace(tmpl[1][0], in); // negative predelay exercises the inpdelay path in-place

	free(warm);
	for (int o = 0; o < 3; o++)
		for (int d = 0; d < 3; d++)
			free(tmpl[o][d]);
	free(in);
	printf("\n%d checks, %d failures\n", checks, failures);
	if (failures == 0)
		puts("sndfilter reverb stems: ALL CHECKS PASSED");
	return failures == 0 ? 0 : 1;
}
