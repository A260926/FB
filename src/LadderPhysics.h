/*
Shared continuous-time physics of the four-stage transistor ladder.

This header is the single production definition of the four-stage tanh
ladder equations and their state derivatives, shared by:

  - ImprovedMoog (ImprovedModel.h): keeps its historical stage-wise
    update, its empirical cutoff correction and its numerical behavior;
  - TRBDF2Moog (TRBDF2Model.h): couples the same equations through a
    TR-BDF2 implicit discretization with the raw g = 4*pi*VT*cutoff.

Keeping one definition here stops the two models from drifting apart;
the models differ only in how g is derived from the cutoff and in how
the equations are discretized in time.

Continuous model (VT = 0.312, drive = 1, u = input, r = resonance):

    dV0/dt = -g * (tanh((drive*u + r*V3) / (2*VT)) + tanh(V0 / (2*VT)))
    dV1/dt =  g * (tanh(V0 / (2*VT)) - tanh(V1 / (2*VT)))
    dV2/dt =  g * (tanh(V1 / (2*VT)) - tanh(V2 / (2*VT)))
    dV3/dt =  g * (tanh(V2 / (2*VT)) - tanh(V3 / (2*VT)))

The stage-4 state V3 is fed back into the first stage's saturator, so
the four equations form one coupled system.
*/

#pragma once

#ifndef LADDER_PHYSICS_H
#define LADDER_PHYSICS_H

#include <cmath>

struct MoogLadderPhysics
{
	// Thermal voltage of the transistor pair (26 millivolts at room
	// temperature), as in the original improved model.
	static constexpr double VT = 0.312;
	static constexpr double drive = 1.0;

	// Transistor-pair saturation S(x) = tanh(x / (2*VT)).
	static inline double Saturate(double x)
	{
		return std::tanh(x / (2.0 * VT));
	}

	// S'(x) = (1 - tanh^2(x / (2*VT))) / (2*VT), in (0, 1/(2*VT)].
	static inline double SaturateSlope(double x)
	{
		double t = Saturate(x);
		return (1.0 - t * t) / (2.0 * VT);
	}

	// First-stage derivative with the caller-supplied stage-0 saturation
	// tV0 = S(V0): dV0/dt = -g * (S(drive*u + r*V3) + tV0).
	static inline double InputStageDerivative(double u, double resonance, double v3, double tV0, double g)
	{
		return -g * (Saturate(drive * u + resonance * v3) + tV0);
	}

	// Ladder-stage derivative dVk/dt = g * (S(V(k-1)) - S(Vk)) from the
	// caller-supplied saturations of the previous and current stage.
	static inline double StageDerivative(double tPrev, double tCur, double g)
	{
		return g * (tPrev - tCur);
	}

	// Full state derivative dV/dt = f(V, u, r, g) of the continuous model.
	static inline void Derivatives(const double V[4], double u, double resonance, double g, double dV[4])
	{
		double t0 = Saturate(V[0]);
		double t1 = Saturate(V[1]);
		double t2 = Saturate(V[2]);
		double t3 = Saturate(V[3]);
		dV[0] = InputStageDerivative(u, resonance, V[3], t0, g);
		dV[1] = StageDerivative(t0, t1, g);
		dV[2] = StageDerivative(t1, t2, g);
		dV[3] = StageDerivative(t2, t3, g);
	}

	// Slopes of the state derivatives with respect to the states (the
	// Jacobian of f, in factored form):
	//   a[k] = g * S'(V[k]) >= 0,  au = g * S'(drive*u + r*V3) >= 0
	// so that
	//   df0/dV0 = -a[0], df0/dV3 = -resonance * au,
	//   dfk/dV(k-1) = +a[k-1], dfk/dVk = -a[k]   (k = 1..3).
	static inline void DerivativeSlopes(const double V[4], double u, double resonance, double g,
										double a[4], double & au)
	{
		au = g * SaturateSlope(drive * u + resonance * V[3]);
		for (int k = 0; k < 4; ++k)
			a[k] = g * SaturateSlope(V[k]);
	}
};

#endif
