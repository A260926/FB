/*
TRBDF2Moog - a high-cutoff-friendly Moog ladder model.

Discretizes the shared four-stage transistor-ladder equations (the single
production definition in LadderPhysics.h, VT = 0.312, drive = 1) with the
TR-BDF2 scheme at gamma = 2 - sqrt(2):

  stage 1 - implicit trapezoidal step over gamma*h:
      Vg = Vn + (gamma*h/2) * (f(Vn, u) + f(Vg, u))
  stage 2 - non-equidistant BDF2 over the remaining (1-gamma)*h, using the
      points (t_n, Vn), (t_n + gamma*h, Vg), (t_n + h, V1):
      V1 = w0*Vn + w1*Vg + beta*h * f(V1, u)
      w0 = -(1-gamma)^2 / (gamma*(2-gamma))
      w1 =  1 / (gamma*(2-gamma))
      beta = (1-gamma) / (2-gamma)

Each input sample is held constant over its time step (zero-order hold),
h = 1/sampleRate, and g = 4*pi*VT*cutoff with NO empirical frequency
correction. The model simulates the ladder itself: no output limiting, no
cutoff reduction and no oversampling are used to buy stability. TR-BDF2 is
second-order and L-stable, so stiff decays at high cutoff die out instead
of ringing on a two-sample (Nyquist) period.

Both stages close all four stage states AND the stage-4 -> stage-1
feedback simultaneously: each stage solves one coupled 4x4 nonlinear
system; no previous-sample state is ever substituted for a current-stage
unknown (unlike the historical stage-wise update of ImprovedMoog, which
this model does not use as a numerical reference).

Convergence safeguards and cost bound
-------------------------------------
  - Newton iteration with the exact analytic Jacobian of the ladder
    equations, solved directly in O(4) through its bidiagonal-plus-corner
    structure (the cyclic elimination factor 1 - q3 >= 1 always, so the
    solve can never break down);
  - damped steps: up to 8 backtracking halvings on the normalized-residual
    merit function guard against overshoot on hard transients;
  - a stage is accepted only when every equation's normalized residual
        |F_i| / (1 + sum of |terms of equation i|) <= 1e-10;
  - every residual evaluation counts against the per-stage iteration
    budget (default 32, i.e. below 64; clamped to [1, 256]). Per-sample
    work is therefore bounded by 2*budget residual evaluations (~5 tanh
    each) plus at most 2*budget exact 4x4 solves, and the success path
    performs no heap allocation;
  - if a stage exhausts the budget, the sample fails explicitly
    (GetLastError() / Stats::numFailedSamples): the four states are
    restored to their values at the start of the failed sample and the
    output holds the previous state - the last iterate is never emitted
    as if it were a converged result. Processing can simply continue.

Contract: sample rate 8000..192000 Hz (clamped), cutoff 0..0.45*sampleRate
(clamped), resonance 0..3.8 (clamped), input magnitude up to 20 (clamped).
Parameters are meant to be changed between Process calls and take effect
from the next sample's two stages simultaneously. At exactly zero cutoff
the integration state is strictly frozen. Process(.., 0) never touches
the buffer. Reset() clears the state (and statistics) but keeps the
parameters.
*/

#pragma once

#ifndef TRBDF2_MODEL_H
#define TRBDF2_MODEL_H

#include "LadderFilterBase.h"
#include "LadderPhysics.h"

#include <cmath>
#include <cstdint>

class TRBDF2Moog : public LadderFilterBase
{
public:

	// TR-BDF2 coefficients for gamma = 2 - sqrt(2).
	static constexpr double kGamma = 2.0 - MOOG_SQRT2;
	static constexpr double kBdfW0 = -((1.0 - kGamma) * (1.0 - kGamma)) / (kGamma * (2.0 - kGamma));
	static constexpr double kBdfW1 = 1.0 / (kGamma * (2.0 - kGamma));
	static constexpr double kBdfBeta = (1.0 - kGamma) / (2.0 - kGamma);

	// Solver contract.
	static constexpr double kResidualTolerance = 1e-10; // max normalized residual of an accepted stage
	static constexpr int kMinIterationBudget = 1;
	static constexpr int kMaxIterationBudget = 256;
	static constexpr int kDefaultIterationBudget = 32; // default cap, below 64

	// Parameter contract.
	static constexpr double kMinSampleRate = 8000.0;
	static constexpr double kMaxSampleRate = 192000.0;
	static constexpr double kMaxCutoffRatio = 0.45; // cutoff <= 0.45 * sampleRate
	static constexpr double kMaxResonance = 3.8;
	static constexpr double kMaxInput = 20.0;

	enum class Error
	{
		None = 0,	// last sample advanced normally (or was frozen at zero cutoff)
		NotConverged	// iteration budget exhausted; the state was rolled back
	};

	struct Stats
	{
		uint64_t numSamples = 0;	// samples successfully advanced (frozen samples included)
		uint64_t numFailedSamples = 0;	// samples rolled back after exhausting the budget
		uint64_t numIterations = 0;	// residual evaluations spent by the implicit solves
		uint32_t maxStageIterations = 0;	// worst single-stage iteration count so far
		int lastStageIterations[2] = {0, 0};	// per-stage iterations of the most recent sample
		double lastStageResidual[2] = {0.0, 0.0};	// per-stage normalized residuals of the most recent sample
	};

	TRBDF2Moog(float sampleRate, int iterationBudget = kDefaultIterationBudget)
		: LadderFilterBase(ClampSampleRate(sampleRate))
	{
		h = 1.0 / this->sampleRate;
		budget = ClampBudget(iterationBudget);
		g = 0.0;
		Reset();
		SetCutoff(1000.0f);
		SetResonance(0.1f);
	}

	virtual ~TRBDF2Moog() {}

	// Clears the integration state and the solver statistics; keeps the
	// cutoff, resonance, sample rate and iteration budget.
	void Reset()
	{
		for (int k = 0; k < 4; ++k)
		{
			V[k] = 0.0;
			stageState[k] = 0.0;
		}
		stats = Stats();
		lastError = Error::None;
	}

	virtual void Process(float * samples, uint32_t n) override
	{
		if (samples == nullptr || n == 0)
			return; // zero frames: the buffer is never touched

		for (uint32_t i = 0; i < n; ++i)
		{
			const double u = ClampInput(samples[i]);

			if (g == 0.0)
			{
				// Zero cutoff: the integration state is strictly frozen.
				for (int k = 0; k < 4; ++k)
					stageState[k] = V[k];
				stats.lastStageIterations[0] = 0;
				stats.lastStageIterations[1] = 0;
				stats.lastStageResidual[0] = 0.0;
				stats.lastStageResidual[1] = 0.0;
				stats.numSamples++;
				lastError = Error::None;
				samples[i] = (float)V[3];
				continue;
			}

			const double Vn[4] = { V[0], V[1], V[2], V[3] }; // rollback point

			// Stage 1: implicit trapezoidal step over gamma*h.
			double fn[4];
			MoogLadderPhysics::Derivatives(Vn, u, resonance, g, fn);
			const double c1 = 0.5 * kGamma * h;
			double known1[4], known2[4], Vg[4];
			for (int k = 0; k < 4; ++k)
			{
				known1[k] = Vn[k];
				known2[k] = c1 * fn[k];
				Vg[k] = Vn[k] + kGamma * h * fn[k]; // explicit Euler predictor
			}
			int it1 = 0, it2 = 0;
			double res1 = 0.0, res2 = 0.0;
			const bool ok1 = SolveImplicit(known1, known2, c1, u, Vg, it1, res1);
			stats.lastStageIterations[0] = it1;
			stats.lastStageResidual[0] = res1;
			stats.numIterations += (uint64_t)it1;
			if (it1 > (int)stats.maxStageIterations)
				stats.maxStageIterations = (uint32_t)it1;
			if (!ok1)
			{
				FailSample(samples, i, Vn);
				continue;
			}

			// Stage 2: non-equidistant BDF2 over the remaining (1-gamma)*h.
			const double c2 = kBdfBeta * h;
			double V1[4];
			for (int k = 0; k < 4; ++k)
			{
				known1[k] = kBdfW0 * Vn[k];
				known2[k] = kBdfW1 * Vg[k];
				V1[k] = Vn[k] + (Vg[k] - Vn[k]) / kGamma; // secant predictor through (0,Vn) and (gamma*h,Vg)
			}
			const bool ok2 = SolveImplicit(known1, known2, c2, u, V1, it2, res2);
			stats.lastStageIterations[1] = it2;
			stats.lastStageResidual[1] = res2;
			stats.numIterations += (uint64_t)it2;
			if (it2 > (int)stats.maxStageIterations)
				stats.maxStageIterations = (uint32_t)it2;
			if (!ok2)
			{
				FailSample(samples, i, Vn);
				continue;
			}

			// Both stages converged: commit.
			for (int k = 0; k < 4; ++k)
			{
				V[k] = V1[k];
				stageState[k] = Vg[k];
			}
			stats.numSamples++;
			lastError = Error::None;
			samples[i] = (float)V[3];
		}
	}

	virtual void SetResonance(float r) override
	{
		resonance = r < 0.0f ? 0.0f : (r > (float)kMaxResonance ? (float)kMaxResonance : r);
	}

	virtual void SetCutoff(float c) override
	{
		const float maxCutoff = (float)(kMaxCutoffRatio * (double)sampleRate);
		cutoff = c < 0.0f ? 0.0f : (c > maxCutoff ? maxCutoff : c);
		// Raw tuning of the continuous model: g = 4*pi*VT*cutoff, no
		// empirical frequency correction.
		g = 4.0 * MOOG_PI * MoogLadderPhysics::VT * (double)cutoff;
	}

	// Committed four-stage state (double internally).
	double GetState(int stage) const { return V[stage & 3]; }
	void GetStates(double out[4]) const { for (int k = 0; k < 4; ++k) out[k] = V[k]; }

	// Intermediate (gamma-stage) state of the most recent successful sample.
	double GetIntermediateState(int stage) const { return stageState[stage & 3]; }
	void GetIntermediateStates(double out[4]) const { for (int k = 0; k < 4; ++k) out[k] = stageState[k]; }

	const Stats & GetStats() const { return stats; }
	Error GetLastError() const { return lastError; }
	int GetIterationBudget() const { return budget; }

private:

	static float ClampSampleRate(float sr)
	{
		if (!(sr >= (float)kMinSampleRate)) return (float)kMinSampleRate; // also catches NaN
		if (sr > (float)kMaxSampleRate) return (float)kMaxSampleRate;
		return sr;
	}

	static int ClampBudget(int b)
	{
		return b < kMinIterationBudget ? kMinIterationBudget
			: (b > kMaxIterationBudget ? kMaxIterationBudget : b);
	}

	static double ClampInput(double x)
	{
		if (x > kMaxInput) return kMaxInput;
		if (x < -kMaxInput) return -kMaxInput;
		return x; // NaN passes through and is caught by the solver's finite check
	}

	// Rolls the four states back to the start of the failed sample and
	// holds the previous output; the last iterate is never emitted.
	void FailSample(float * samples, uint32_t i, const double Vn[4])
	{
		for (int k = 0; k < 4; ++k)
			V[k] = Vn[k];
		stats.numFailedSamples++;
		lastError = Error::NotConverged;
		samples[i] = (float)V[3];
	}

	// Newton solve of the coupled stage equation
	//     F(V) = V - known1 - known2 - c * f(V, u) = 0
	// where f is the shared ladder derivative (feedback included). Every
	// residual evaluation counts against the per-stage budget. Returns
	// true only when the normalized residual is <= kResidualTolerance;
	// on false (budget exhausted) V is indeterminate and the caller
	// rolls back. No heap allocation on any path.
	bool SolveImplicit(const double known1[4], const double known2[4], double c,
					   double u, double V[4], int & outIterations, double & outResidual) const
	{
		double F[4];
		double norm = ResidualNorm(V, known1, known2, c, u, F);
		int iterations = 1;
		while (!(norm <= kResidualTolerance)) // false for NaN: handled below
		{
			if (!std::isfinite(norm) || iterations >= budget)
			{
				outIterations = iterations;
				outResidual = norm;
				return false;
			}

			double a[4], au, delta[4];
			MoogLadderPhysics::DerivativeSlopes(V, u, resonance, g, a, au);
			SolveJacobian(a, au, c, F, delta);

			// Damped step: backtracking halvings on the normalized-residual
			// merit (the Newton direction is a descent direction for it).
			double alpha = 1.0;
			double Vt[4], Ft[4], normT = norm;
			for (int halving = 0; ; ++halving)
			{
				for (int k = 0; k < 4; ++k)
					Vt[k] = V[k] - alpha * delta[k];
				normT = ResidualNorm(Vt, known1, known2, c, u, Ft);
				++iterations;
				if (normT < norm || halving >= 7 || iterations >= budget)
					break;
				alpha *= 0.5;
			}
			for (int k = 0; k < 4; ++k)
			{
				V[k] = Vt[k];
				F[k] = Ft[k];
			}
			norm = normT;
		}
		outIterations = iterations;
		outResidual = norm;
		return true;
	}

	// Max over the four equations of |F_i| / (1 + sum of |terms|), with
	// the terms of equation i being V_i, known1_i, known2_i and c*f_i(V).
	double ResidualNorm(const double V[4], const double known1[4], const double known2[4],
						double c, double u, double F[4]) const
	{
		double f[4];
		MoogLadderPhysics::Derivatives(V, u, resonance, g, f);
		double worst = 0.0;
		for (int k = 0; k < 4; ++k)
		{
			const double cf = c * f[k];
			F[k] = V[k] - known1[k] - known2[k] - cf;
			const double scale = 1.0 + std::fabs(V[k]) + std::fabs(known1[k])
							   + std::fabs(known2[k]) + std::fabs(cf);
			const double rn = std::fabs(F[k]) / scale;
			if (!(rn <= worst)) // NaN-propagating max
				worst = rn;
		}
		return worst;
	}

	// Exact direct solve of (I - c*Jf) delta = F, where Jf is the Jacobian
	// of the ladder equations. With the factored slopes a[k], au the matrix
	// is bidiagonal plus one feedback corner:
	//   row 0: (1 + c*a0) d0                       + c*r*au * d3 = F0
	//   row k: -c*a(k-1) d(k-1) + (1 + c*ak) * dk           = Fk  (k=1..3)
	// Parametrizing dk = pk + qk*d3 and eliminating around the loop gives
	// q3 <= 0, hence the final divisor 1 - q3 >= 1: never singular.
	void SolveJacobian(const double a[4], double au, double c, const double F[4], double delta[4]) const
	{
		const double r = resonance;
		const double d0 = 1.0 + c * a[0];
		const double d1 = 1.0 + c * a[1];
		const double d2 = 1.0 + c * a[2];
		const double d3 = 1.0 + c * a[3];

		const double p0 = F[0] / d0;
		const double q0 = -c * r * au / d0;
		const double p1 = (F[1] + c * a[0] * p0) / d1;
		const double q1 = (c * a[0] * q0) / d1;
		const double p2 = (F[2] + c * a[1] * p1) / d2;
		const double q2 = (c * a[1] * q1) / d2;
		const double p3 = (F[3] + c * a[2] * p2) / d3;
		const double q3 = (c * a[2] * q2) / d3;

		delta[3] = p3 / (1.0 - q3);
		delta[0] = p0 + q0 * delta[3];
		delta[1] = p1 + q1 * delta[3];
		delta[2] = p2 + q2 * delta[3];
	}

	double V[4] = {0.0, 0.0, 0.0, 0.0};	// committed stage states
	double stageState[4] = {0.0, 0.0, 0.0, 0.0};	// gamma-stage state of the last successful sample
	double g = 0.0;	// 4*pi*VT*cutoff (raw, no empirical correction)
	double h = 0.0;	// 1 / sampleRate
	int budget = kDefaultIterationBudget;
	Stats stats;
	Error lastError = Error::None;
};

#endif
