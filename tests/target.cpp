// Target checks for TRBDF2Moog (src/TRBDF2Model.h).
//
//   Stages     - the two TR-BDF2 stage equations verified independently,
//                zero/constant-input equilibria, 2nd-order convergence
//   Stiff      - high cutoff, strong drive, resonant impulse, shutdown tail
//   Automation - parameter changes at fixed sample points, block chunking,
//                zero-cutoff freeze/recovery, Reset, failure recovery

#include "task_support/check.h"

#include "src/TRBDF2Model.h"
#include "src/LadderPhysics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{

// ---------------------------------------------------------------------------
// Independent transcription of the continuous four-stage tanh ladder
// equations (VT = 0.312, drive = 1, g = 4*pi*VT*cutoff), written directly
// from the model definition so the production header is checked against a
// separate derivation. Used by the fine reference integration below.
// ---------------------------------------------------------------------------
void RefDeriv(const double V[4], double u, double r, double g, double dV[4])
{
	const double VT = 0.312;
	const double t0 = std::tanh(V[0] / (2.0 * VT));
	const double t1 = std::tanh(V[1] / (2.0 * VT));
	const double t2 = std::tanh(V[2] / (2.0 * VT));
	const double t3 = std::tanh(V[3] / (2.0 * VT));
	dV[0] = -g * (std::tanh((u + r * V[3]) / (2.0 * VT)) + t0);
	dV[1] = g * (t0 - t1);
	dV[2] = g * (t1 - t2);
	dV[3] = g * (t2 - t3);
}

void RefStepRK4(double V[4], double u, double r, double g, double h)
{
	double k1[4], k2[4], k3[4], k4[4], tmp[4];
	RefDeriv(V, u, r, g, k1);
	for (int i = 0; i < 4; ++i) tmp[i] = V[i] + 0.5 * h * k1[i];
	RefDeriv(tmp, u, r, g, k2);
	for (int i = 0; i < 4; ++i) tmp[i] = V[i] + 0.5 * h * k2[i];
	RefDeriv(tmp, u, r, g, k3);
	for (int i = 0; i < 4; ++i) tmp[i] = V[i] + h * k3[i];
	RefDeriv(tmp, u, r, g, k4);
	for (int i = 0; i < 4; ++i) V[i] += (h / 6.0) * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
}

// Fine integration of the zero-order-hold driven continuous equations:
// input[s] is held constant over [s*hIn, (s+1)*hIn) and integrated with
// `subdiv` classical RK4 substeps per sample interval.
void RefIntegrate(const std::vector<float> & input, double hIn, int subdiv,
				  double r, double cutoffHz, double V[4])
{
	const double g = 4.0 * MOOG_PI * 0.312 * cutoffHz;
	const double h = hIn / (double)subdiv;
	for (size_t s = 0; s < input.size(); ++s)
		for (int k = 0; k < subdiv; ++k)
			RefStepRK4(V, (double)input[s], r, g, h);
}

std::vector<float> RunModel(TRBDF2Moog & m, const std::vector<float> & in)
{
	std::vector<float> out = in;
	if (!out.empty())
		m.Process(out.data(), (uint32_t)out.size());
	return out;
}

double MaxAbs4(const double a[4], const double b[4])
{
	double e = 0.0;
	for (int k = 0; k < 4; ++k)
		e = std::max(e, std::fabs(a[k] - b[k]));
	return e;
}

// ---------------------------------------------------------------------------
// Stages: independently verify both stage equations after every sample,
// including across a mid-stream parameter change.
// ---------------------------------------------------------------------------
int CaseStageEquations()
{
	const double fs = 48000.0;
	const double h = 1.0 / fs;
	const double gamma = 2.0 - std::sqrt(2.0);
	const double w0 = -((1.0 - gamma) * (1.0 - gamma)) / (gamma * (2.0 - gamma));
	const double w1 = 1.0 / (gamma * (2.0 - gamma));
	const double beta = (1.0 - gamma) / (2.0 - gamma);
	TASK_CHECK(std::fabs(w0 + w1 - 1.0) < 1e-15); // BDF2 consistency

	// The shared production equations must agree with the independent
	// transcription above on a nontrivial state.
	{
		const double V[4] = {0.31, -0.17, 0.42, -0.05};
		double a[4], b[4];
		MoogLadderPhysics::Derivatives(V, 0.4, 2.5, 1234.0, a);
		RefDeriv(V, 0.4, 2.5, 1234.0, b);
		TASK_CHECK(MaxAbs4(a, b) <= 1e-13);
	}

	TRBDF2Moog m((float)fs);
	m.SetCutoff(9000.0f);
	m.SetResonance(2.5f);

	double maxR1 = 0.0, maxR2 = 0.0;
	for (int n = 0; n < 300; ++n)
	{
		if (n == 120) m.SetCutoff(15000.0f); // must take effect in both stages at once
		if (n == 121) m.SetResonance(3.4f);
		// Recompute the stage equations with the model's actual (float)
		// parameters, read back from the model itself.
		const double res = (double)m.GetResonance();
		const double g = 4.0 * MOOG_PI * 0.312 * (double)m.GetCutoff();

		double Vn[4];
		m.GetStates(Vn);
		float sample = (float)(0.8 * std::sin(2.0 * MOOG_PI * 430.0 * n / fs)
							 + 0.3 * std::sin(2.0 * MOOG_PI * 1700.0 * n / fs + 1.0));
		const double u = (double)sample;
		m.Process(&sample, 1);
		TASK_CHECK(m.GetLastError() == TRBDF2Moog::Error::None);

		double Vg[4], V1[4];
		m.GetIntermediateStates(Vg);
		m.GetStates(V1);

		double fN[4], fG[4], f1[4];
		RefDeriv(Vn, u, res, g, fN);
		RefDeriv(Vg, u, res, g, fG);
		RefDeriv(V1, u, res, g, f1);
		for (int k = 0; k < 4; ++k)
		{
			// Stage 1: Vg = Vn + (gamma*h/2) * (f(Vn,u) + f(Vg,u))
			const double c1 = 0.5 * gamma * h;
			const double tN = c1 * fN[k], tG = c1 * fG[k];
			const double r1 = Vg[k] - Vn[k] - tN - tG;
			const double n1 = std::fabs(r1) / (1.0 + std::fabs(Vg[k]) + std::fabs(Vn[k])
											 + std::fabs(tN) + std::fabs(tG));
			// Stage 2: V1 = w0*Vn + w1*Vg + beta*h * f(V1,u)
			const double s0 = w0 * Vn[k], s1 = w1 * Vg[k], s2 = beta * h * f1[k];
			const double r2 = V1[k] - s0 - s1 - s2;
			const double n2 = std::fabs(r2) / (1.0 + std::fabs(V1[k]) + std::fabs(s0)
											 + std::fabs(s1) + std::fabs(s2));
			maxR1 = std::max(maxR1, n1);
			maxR2 = std::max(maxR2, n2);
		}
		const TRBDF2Moog::Stats & st = m.GetStats();
		TASK_CHECK(st.lastStageResidual[0] <= 1e-10);
		TASK_CHECK(st.lastStageResidual[1] <= 1e-10);
		TASK_CHECK(st.lastStageIterations[0] >= 1 && st.lastStageIterations[0] <= m.GetIterationBudget());
		TASK_CHECK(st.lastStageIterations[1] >= 1 && st.lastStageIterations[1] <= m.GetIterationBudget());
		TASK_CHECK((double)sample == (double)(float)V1[3]);
	}
	TASK_CHECK(maxR1 <= 1e-10);
	TASK_CHECK(maxR2 <= 1e-10);
	std::printf("STAGES equations: independent residual stage1=%.3e stage2=%.3e\n", maxR1, maxR2);
	return 0;
}

// ---------------------------------------------------------------------------
// Stages: zero-input and nonzero constant-input equilibrium points.
// At equilibrium every stage state equals -u/(1+r) (zero for u = 0).
// ---------------------------------------------------------------------------
int CaseEquilibrium()
{
	const float fs = 48000.0f;

	// Zero input at zero state: exact equilibrium, output exactly zero.
	{
		TRBDF2Moog m(fs);
		m.SetCutoff(5000.0f);
		m.SetResonance(2.0f);
		std::vector<float> io(512, 0.0f);
		m.Process(io.data(), (uint32_t)io.size());
		for (size_t i = 0; i < io.size(); ++i)
			TASK_CHECK(io[i] == 0.0f);
		double V[4];
		m.GetStates(V);
		for (int k = 0; k < 4; ++k)
			TASK_CHECK(V[k] == 0.0);
		TASK_CHECK(m.GetStats().numFailedSamples == 0);
	}

	// Zero input from a nonzero state: decays to the zero equilibrium.
	{
		TRBDF2Moog m(fs);
		m.SetCutoff(2000.0f);
		m.SetResonance(0.0f);
		std::vector<float> io(96000, 0.0f);
		io[0] = 1.0f;
		m.Process(io.data(), (uint32_t)io.size());
		double V[4];
		m.GetStates(V);
		for (int k = 0; k < 4; ++k)
			TASK_CHECK(std::fabs(V[k]) < 1e-8);
		TASK_CHECK(std::fabs((double)io.back()) < 1e-8);
		TASK_CHECK(m.GetStats().numFailedSamples == 0);
	}

	// Nonzero constant input: all four states settle to -u/(1+r).
	// (The 1e-10 stage tolerance leaves a ~1e-8 limit cycle on the
	// near-oscillatory r = 3 case, and the float output quantization is
	// ~6e-8 at |veq| = 4/3, so the tolerances are 5e-8 / 1e-7 here.)
	{
		const float cases[3][2] = {{0.5f, 1.0f}, {-0.3f, 3.0f}, {2.0f, 0.5f}};
		for (int c = 0; c < 3; ++c)
		{
			const float u = cases[c][0], r = cases[c][1];
			TRBDF2Moog m(fs);
			m.SetCutoff(1500.0f);
			m.SetResonance(r);
			std::vector<float> io(3 * 48000, u);
			m.Process(io.data(), (uint32_t)io.size());
			const double veq = -(double)u / (1.0 + (double)r);
			double V[4];
			m.GetStates(V);
			for (int k = 0; k < 4; ++k)
				TASK_CHECK(std::fabs(V[k] - veq) < 5e-8);
			double mean = 0.0;
			for (size_t n = io.size() - 256; n < io.size(); ++n)
				mean += (double)io[n];
			mean /= 256.0;
			TASK_CHECK(std::fabs(mean - veq) < 1e-7);
			TASK_CHECK(std::fabs((double)io.back() - veq) < 1e-6);
			TASK_CHECK(m.GetStats().numFailedSamples == 0);
		}
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Stages: second-order convergence on a smooth input by step halving.
// The same physical system is integrated at h, h/2, h/4 (8/16/32 kHz);
// each rate is compared against a fine RK4 integration of the same
// zero-order-hold driven continuous equations.
// ---------------------------------------------------------------------------
int CaseSecondOrder()
{
	const double cutoff = 2000.0;
	const float res = 1.5f;
	const double T = 0.05;
	double err[3];
	for (int rate = 0; rate < 3; ++rate)
	{
		const double fs = 8000.0 * (double)(1 << rate);
		const int N = (int)(T * fs + 0.5);
		std::vector<float> in((size_t)N);
		for (int n = 0; n < N; ++n)
		{
			const double t = n / fs;
			in[(size_t)n] = (float)(0.6 * std::sin(2.0 * MOOG_PI * 330.0 * t)
								  + 0.25 * std::sin(2.0 * MOOG_PI * 97.0 * t + 0.7));
		}
		TRBDF2Moog m((float)fs);
		m.SetCutoff((float)cutoff);
		m.SetResonance(res);
		RunModel(m, in);
		TASK_CHECK(m.GetStats().numFailedSamples == 0);
		double Vm[4];
		m.GetStates(Vm);

		// Reference, validated by integrating once more with the step halved.
		double Va[4] = {0, 0, 0, 0}, Vb[4] = {0, 0, 0, 0};
		RefIntegrate(in, 1.0 / fs, 1024, res, cutoff, Va);
		RefIntegrate(in, 1.0 / fs, 2048, res, cutoff, Vb);
		TASK_CHECK(MaxAbs4(Va, Vb) < 1e-11);
		err[rate] = MaxAbs4(Vm, Vb);
	}
	const double ratio1 = err[0] / err[1];
	const double ratio2 = err[1] / err[2];
	std::printf("STAGES order: err=%.4e %.4e %.4e ratio=%.3f %.3f\n",
				err[0], err[1], err[2], ratio1, ratio2);
	TASK_CHECK(err[2] > 1e-11); // still above the solver noise floor: error really measured
	TASK_CHECK(ratio1 > 3.4 && ratio1 < 4.6);
	TASK_CHECK(ratio2 > 3.4 && ratio2 < 4.6);
	return 0;
}

// ---------------------------------------------------------------------------
// Stiff: high cutoff (0.40*fs, g*h ~ 1.6), strong drive (+-20 square wave),
// then silence. The stiff decay must die out quickly with no lingering
// alternating-sample (Nyquist) numerical tail.
// ---------------------------------------------------------------------------
int CaseStiffDecay()
{
	const float fs = 48000.0f;
	const float cutoff = 0.40f * fs; // 19200 Hz
	TRBDF2Moog m(fs);
	m.SetCutoff(cutoff);
	m.SetResonance(0.0f);

	const int nBurst = 576; // 12 ms of 500 Hz square wave at amplitude 20
	const int nTail = 24000;
	std::vector<float> in((size_t)(nBurst + nTail), 0.0f);
	for (int n = 0; n < nBurst; ++n)
		in[(size_t)n] = (n % 96) < 48 ? 20.0f : -20.0f;

	// Run the burst and compare against the fine independent integration.
	std::vector<float> burst(in.begin(), in.begin() + nBurst);
	std::vector<float> outBurst = RunModel(m, burst);
	TASK_CHECK(m.GetStats().numFailedSamples == 0);
	double Vm[4];
	m.GetStates(Vm);
	double Va[4] = {0, 0, 0, 0}, Vb[4] = {0, 0, 0, 0};
	RefIntegrate(burst, 1.0 / fs, 256, 0.0f, cutoff, Va);
	RefIntegrate(burst, 1.0 / fs, 512, 0.0f, cutoff, Vb);
	TASK_CHECK(MaxAbs4(Va, Vb) < 1e-8); // reference stable under step halving
	const double burstErr = MaxAbs4(Vm, Vb);
	TASK_CHECK(burstErr < 0.05); // coarse audio need not match pointwise

	// Then the shutdown tail.
	std::vector<float> tail(in.begin() + nBurst, in.end());
	std::vector<float> outTail = RunModel(m, tail);
	TASK_CHECK(m.GetStats().numFailedSamples == 0);
	for (size_t i = 0; i < outTail.size(); ++i)
		TASK_CHECK(std::isfinite(outTail[i]));
	const TRBDF2Moog::Stats & st = m.GetStats();
	TASK_CHECK(st.lastStageResidual[0] <= 1e-10);
	TASK_CHECK(st.lastStageResidual[1] <= 1e-10);
	TASK_CHECK(st.maxStageIterations <= (uint32_t)m.GetIterationBudget());

	// Stiff decay: the tail collapses to the solver tolerance floor within
	// tens of samples and stays there (no sustained numerical ringing;
	// anything left is bounded by the 1e-10 stage tolerance).
	double lateMax = 0.0;
	for (int n = 40; n < nTail; ++n)
		lateMax = std::max(lateMax, (double)std::fabs(outTail[(size_t)n]));
	TASK_CHECK(lateMax < 1e-9);

	// No residual alternating-sample (Nyquist) tail: above the solver
	// noise floor the decay shows only the few sign flips of the fast
	// L-stable stiff decay; a non-L-stable scheme would alternate at
	// signal amplitude for tens of samples.
	int alternations = 0;
	for (int n = 1; n < 200; ++n)
	{
		const double y0 = outTail[(size_t)(n - 1)], y1 = outTail[(size_t)n];
		if (std::max(std::fabs(y0), std::fabs(y1)) > 1e-6 && ((y0 < 0.0) != (y1 < 0.0)))
			++alternations;
	}
	TASK_CHECK(alternations <= 6);

	std::printf("STIFF decay: burst_err=%.3e late_max=%.3e alternations=%d max_stage_iter=%u avg_iter=%.2f\n",
				burstErr, lateMax, alternations, (unsigned)st.maxStageIterations,
				st.numSamples ? (double)st.numIterations / (2.0 * (double)st.numSamples) : 0.0);
	return 0;
}

// ---------------------------------------------------------------------------
// Stiff: resonant impulse (r = 3.8, amplitude 20) at high cutoff and the
// shutdown tail after the excitation. Checked against the fine independent
// integration over the first milliseconds; error and cost are recorded.
// ---------------------------------------------------------------------------
int CaseResonantTail()
{
	const float fs = 48000.0f;
	const float cutoff = 0.30f * fs; // 14400 Hz
	const float res = 3.8f;
	TRBDF2Moog m(fs);
	m.SetCutoff(cutoff);
	m.SetResonance(res);

	const int N = 48000; // 1 s
	std::vector<float> in((size_t)N, 0.0f);
	in[0] = 20.0f; // strong impulse
	std::vector<float> out = RunModel(m, in);

	const TRBDF2Moog::Stats & st = m.GetStats();
	TASK_CHECK(st.numFailedSamples == 0);
	TASK_CHECK(st.lastStageResidual[0] <= 1e-10);
	TASK_CHECK(st.lastStageResidual[1] <= 1e-10);
	double peak = 0.0;
	for (size_t i = 0; i < out.size(); ++i)
	{
		TASK_CHECK(std::isfinite(out[i]));
		peak = std::max(peak, (double)std::fabs(out[i]));
	}
	TASK_CHECK(peak > 0.01 && peak < 25.0); // rings, stays bounded

	// Compare against the fine independent integration over the first 2 ms.
	{
		const int W = 96;
		std::vector<float> head(in.begin(), in.begin() + W);
		TRBDF2Moog mh(fs);
		mh.SetCutoff(cutoff);
		mh.SetResonance(res);
		RunModel(mh, head);
		double Vm[4];
		mh.GetStates(Vm);
		double Va[4] = {0, 0, 0, 0}, Vb[4] = {0, 0, 0, 0};
		RefIntegrate(head, 1.0 / fs, 256, res, cutoff, Va);
		RefIntegrate(head, 1.0 / fs, 512, res, cutoff, Vb);
		TASK_CHECK(MaxAbs4(Va, Vb) < 1e-8); // reference stable under step halving
		const double headErr = MaxAbs4(Vm, Vb);
		TASK_CHECK(headErr < 0.05);
		std::printf("STIFF resonant: head_err=%.3e peak=%.6f max_stage_iter=%u avg_iter=%.2f\n",
					headErr, peak, (unsigned)st.maxStageIterations,
					st.numSamples ? (double)st.numIterations / (2.0 * (double)st.numSamples) : 0.0);
	}

	// The shutdown tail decays: later windows are quieter than earlier ones.
	auto windowMax = [&](int a, int b) {
		double w = 0.0;
		for (int n = a; n < b; ++n)
			w = std::max(w, (double)std::fabs(out[(size_t)n]));
		return w;
	};
	const double early = windowMax(96, 192);       // 2..4 ms: the ring itself
	const double mid = windowMax(192, 384);        // 4..8 ms
	const double late = windowMax(43200, 48000);   // 900..1000 ms
	TASK_CHECK(early > 1e-4);       // the tail is really ringing
	TASK_CHECK(mid < 0.2 * early);  // and decaying
	TASK_CHECK(late < 1e-6);        // no sustained numerical oscillation
	return 0;
}

// ---------------------------------------------------------------------------
// Automation: parameter changes at fixed sample points. Processing the whole
// block (one Process call per automation segment) must be bit-identical to
// processing in chunks of 1, 7 and 31 frames with the parameters re-asserted
// before every chunk. 217 = 7 * 31, so every automation point (multiples of
// 217) lands on a chunk boundary in all chunkings.
// ---------------------------------------------------------------------------
int CaseAutomationChunking()
{
	const float fs = 44100.0f;
	const int seg = 217;
	const int nSeg = 6;
	const int N = seg * nSeg;

	std::vector<float> in((size_t)N);
	for (int n = 0; n < N; ++n)
		in[(size_t)n] = (float)(1.2 * std::sin(2.0 * MOOG_PI * 220.0 * n / fs)
							  + 0.4 * std::sin(2.0 * MOOG_PI * 1237.0 * n / fs + 0.3));
	const float cuts[nSeg] = {500.0f, 8000.0f, 1200.0f, 15000.0f, 300.0f, 6000.0f};
	const float ress[nSeg] = {0.2f, 2.5f, 3.8f, 1.0f, 0.0f, 3.0f};

	auto runChunked = [&](int chunk, std::vector<float> & out, double finalState[4], uint64_t & failed) {
		TRBDF2Moog m(fs);
		out = in;
		for (int base = 0; base < N; base += chunk)
		{
			const int s = base / seg;
			m.SetCutoff(cuts[s]);
			m.SetResonance(ress[s]);
			m.Process(out.data() + base, (uint32_t)chunk);
		}
		m.GetStates(finalState);
		failed = m.GetStats().numFailedSamples;
	};

	std::vector<float> ref;
	double refState[4];
	uint64_t failed = 0;
	runChunked(seg, ref, refState, failed); // "whole block": one call per segment
	TASK_CHECK(failed == 0);
	for (float y : ref)
		TASK_CHECK(std::isfinite(y));

	const int chunks[3] = {1, 7, 31};
	for (int c = 0; c < 3; ++c)
	{
		std::vector<float> out;
		double st[4];
		runChunked(chunks[c], out, st, failed);
		TASK_CHECK(failed == 0);
		for (int n = 0; n < N; ++n)
			TASK_CHECK(out[(size_t)n] == ref[(size_t)n]); // bit-exact
		for (int k = 0; k < 4; ++k)
			TASK_CHECK(st[k] == refState[k]);
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Automation: zero-cutoff freeze and recovery, Reset semantics, explicit
// failure under a tiny iteration budget and continuation afterwards,
// parameter/input clamping, zero-frame calls.
// ---------------------------------------------------------------------------
int CaseAutomationRobustness()
{
	const float fs = 48000.0f;

	// Zero cutoff: strict freeze, then recovery.
	{
		TRBDF2Moog m(fs);
		m.SetCutoff(4000.0f);
		m.SetResonance(1.0f);
		std::vector<float> warm(256);
		for (size_t n = 0; n < warm.size(); ++n)
			warm[n] = (float)std::sin(2.0 * MOOG_PI * 300.0 * n / fs);
		m.Process(warm.data(), (uint32_t)warm.size());
		double frozen[4];
		m.GetStates(frozen);
		TASK_CHECK(std::fabs(frozen[3]) > 1e-6); // nontrivial state to freeze

		m.SetCutoff(0.0f);
		TASK_CHECK(m.GetCutoff() == 0.0f);
		std::vector<float> ice(128);
		for (size_t n = 0; n < ice.size(); ++n)
			ice[n] = (n % 2) ? 1.0f : -1.0f; // input is ignored while frozen
		m.Process(ice.data(), (uint32_t)ice.size());
		double now[4];
		m.GetStates(now);
		for (int k = 0; k < 4; ++k)
			TASK_CHECK(now[k] == frozen[k]); // bitwise frozen
		for (size_t n = 0; n < ice.size(); ++n)
			TASK_CHECK(ice[n] == (float)frozen[3]); // held output
		TASK_CHECK(m.GetStats().lastStageIterations[0] == 0);
		TASK_CHECK(m.GetStats().lastStageIterations[1] == 0);
		TASK_CHECK(m.GetStats().numFailedSamples == 0);

		m.SetCutoff(4000.0f); // recovery after zero cutoff
		std::vector<float> back(512);
		for (size_t n = 0; n < back.size(); ++n)
			back[n] = (float)(0.5 * std::sin(2.0 * MOOG_PI * 800.0 * n / fs));
		m.Process(back.data(), (uint32_t)back.size());
		for (size_t n = 0; n < back.size(); ++n)
			TASK_CHECK(std::isfinite(back[n]));
		TASK_CHECK(m.GetStats().numFailedSamples == 0);
		double moved[4];
		m.GetStates(moved);
		TASK_CHECK(moved[3] != frozen[3]); // integration resumed
		TASK_CHECK(m.GetStats().lastStageResidual[0] <= 1e-10);
		TASK_CHECK(m.GetStats().lastStageResidual[1] <= 1e-10);
	}

	// Zero frames never touch the buffer.
	{
		TRBDF2Moog m(fs);
		m.SetCutoff(3000.0f);
		m.SetResonance(1.0f);
		float x = 0.5f;
		m.Process(&x, 1);
		double before[4];
		m.GetStates(before);
		x = 123.0f;
		m.Process(nullptr, 0);
		m.Process(&x, 0);
		TASK_CHECK(x == 123.0f);
		double after[4];
		m.GetStates(after);
		for (int k = 0; k < 4; ++k)
			TASK_CHECK(after[k] == before[k]);
	}

	// Reset clears the state but keeps the parameters.
	{
		std::vector<float> in(600);
		for (size_t n = 0; n < in.size(); ++n)
			in[n] = (float)(0.7 * std::sin(2.0 * MOOG_PI * 500.0 * n / fs));

		TRBDF2Moog m(fs);
		m.SetCutoff(3000.0f);
		m.SetResonance(2.2f);
		{
			std::vector<float> io = in;
			m.Process(io.data(), (uint32_t)io.size());
		}
		m.Reset();
		double V[4];
		m.GetStates(V);
		for (int k = 0; k < 4; ++k)
			TASK_CHECK(V[k] == 0.0);
		TASK_CHECK(m.GetCutoff() == 3000.0f);
		TASK_CHECK(m.GetResonance() == 2.2f);
		TASK_CHECK(m.GetStats().numSamples == 0);
		TASK_CHECK(m.GetStats().numFailedSamples == 0);

		TRBDF2Moog fresh(fs);
		fresh.SetCutoff(3000.0f);
		fresh.SetResonance(2.2f);
		std::vector<float> a = in, b = in;
		m.Process(a.data(), (uint32_t)a.size());
		fresh.Process(b.data(), (uint32_t)b.size());
		for (size_t n = 0; n < a.size(); ++n)
			TASK_CHECK(a[n] == b[n]); // identical to a fresh instance
	}

	// Failure recovery with a tiny iteration budget.
	{
		TRBDF2Moog m(fs, 1); // one evaluation per stage: nontrivial samples must fail
		TASK_CHECK(m.GetIterationBudget() == 1);
		m.SetCutoff(8000.0f);
		m.SetResonance(2.0f);

		float zero = 0.0f;
		m.Process(&zero, 1); // trivially converged at the zero equilibrium
		TASK_CHECK(m.GetLastError() == TRBDF2Moog::Error::None);
		TASK_CHECK(m.GetStats().numFailedSamples == 0);

		double before[4];
		m.GetStates(before);
		float one = 1.0f;
		m.Process(&one, 1); // cannot converge with a single evaluation
		TASK_CHECK(m.GetLastError() == TRBDF2Moog::Error::NotConverged);
		TASK_CHECK(m.GetStats().numFailedSamples == 1);
		double after[4];
		m.GetStates(after);
		for (int k = 0; k < 4; ++k)
			TASK_CHECK(after[k] == before[k]); // rolled back to the sample start
		TASK_CHECK(one == (float)before[3]);   // held output, not the last iterate

		// The filter keeps working after failures and stays finite.
		std::vector<float> more(256, 0.0f);
		more[0] = 0.5f;
		m.Process(more.data(), (uint32_t)more.size());
		for (size_t n = 0; n < more.size(); ++n)
			TASK_CHECK(std::isfinite(more[n]));
		TASK_CHECK(m.GetStats().numFailedSamples >= 2);

		// The same stream with the default budget: no failures at all.
		TRBDF2Moog ok(fs);
		ok.SetCutoff(8000.0f);
		ok.SetResonance(2.0f);
		std::vector<float> same(256, 0.0f);
		same[0] = 0.5f;
		ok.Process(same.data(), (uint32_t)same.size());
		TASK_CHECK(ok.GetStats().numFailedSamples == 0);
		TASK_CHECK(ok.GetLastError() == TRBDF2Moog::Error::None);
	}

	// Parameter, input and budget clamping.
	{
		TRBDF2Moog lo(500.0f); // below 8 kHz: clamped
		lo.SetCutoff(1.0e9f);
		TASK_CHECK(lo.GetCutoff() == (float)(0.45 * 8000.0));
		TRBDF2Moog hi(1.0e6f); // above 192 kHz: clamped
		hi.SetCutoff(1.0e9f);
		TASK_CHECK(hi.GetCutoff() == (float)(0.45 * 192000.0));

		TRBDF2Moog r(fs);
		r.SetResonance(99.0f);
		TASK_CHECK(r.GetResonance() == 3.8f);
		r.SetResonance(-2.0f);
		TASK_CHECK(r.GetResonance() == 0.0f);
		r.SetCutoff(-100.0f);
		TASK_CHECK(r.GetCutoff() == 0.0f);

		// Input beyond +-20 is clamped to +-20.
		TRBDF2Moog a(fs), b(fs);
		a.SetCutoff(5000.0f);
		a.SetResonance(1.0f);
		b.SetCutoff(5000.0f);
		b.SetResonance(1.0f);
		std::vector<float> big(512, 1000.0f), twenty(512, 20.0f);
		a.Process(big.data(), (uint32_t)big.size());
		b.Process(twenty.data(), (uint32_t)twenty.size());
		for (size_t n = 0; n < big.size(); ++n)
			TASK_CHECK(big[n] == twenty[n]);

		TASK_CHECK(TRBDF2Moog(fs, 0).GetIterationBudget() == 1);
		TASK_CHECK(TRBDF2Moog(fs, 100000).GetIterationBudget() == 256);
		TASK_CHECK(TRBDF2Moog(fs).GetIterationBudget() <= 64);
	}
	return 0;
}

} // namespace

const struct task_case task_cases[] = {
	{"Stages", "StageEquations", CaseStageEquations},
	{"Stages", "Equilibrium", CaseEquilibrium},
	{"Stages", "SecondOrderConvergence", CaseSecondOrder},
	{"Stiff", "HighCutoffStiffDecay", CaseStiffDecay},
	{"Stiff", "ResonantImpulseTail", CaseResonantTail},
	{"Automation", "ChunkedParameterChanges", CaseAutomationChunking},
	{"Automation", "FreezeResetFailureRecovery", CaseAutomationRobustness},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
