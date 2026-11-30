// Offline TRBDF2Moog demo: renders a cutoff sweep followed by a resonant
// tail (input switched off) and prints one machine-checkable summary line:
//
//     DEMO frames=<frames> energy=<sum of squares> tail=<late peak>
//
// Pure C++17, no external dependencies.

#include "src/TRBDF2Model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

int main()
{
	const float sampleRate = 48000.0f;
	TRBDF2Moog moog(sampleRate);

	const int sweepFrames = (int)(1.6 * sampleRate); // cutoff sweep with input
	const int tailFrames = (int)(0.5 * sampleRate);  // input off, resonant tail
	const int total = sweepFrames + tailFrames;

	std::vector<float> buffer((size_t)total, 0.0f);

	// Input: a few detuned partials at moderate level.
	for (int n = 0; n < sweepFrames; ++n)
	{
		const double t = n / (double)sampleRate;
		buffer[(size_t)n] = (float)(0.35 * std::sin(2.0 * MOOG_PI * 110.0 * t)
								  + 0.20 * std::sin(2.0 * MOOG_PI * 165.0 * t + 0.4)
								  + 0.10 * std::sin(2.0 * MOOG_PI * 277.0 * t + 1.7));
	}

	// Render in small chunks so the cutoff/resonance automation applies
	// between Process calls, exactly as in a plugin host.
	const int chunk = 32;
	for (int base = 0; base < total; base += chunk)
	{
		const int len = std::min(chunk, total - base);
		double cutoff, res;
		if (base < sweepFrames)
		{
			const double p = base / (double)sweepFrames;   // 0..1
			cutoff = 180.0 * std::pow(5000.0 / 180.0, p);  // exponential sweep up
			res = 1.2 + 2.3 * p;                           // resonance rises to 3.5
		}
		else
		{
			cutoff = 150.0; // held low so the resonant tail rings audibly
			res = 3.8;
		}
		moog.SetCutoff((float)cutoff);
		moog.SetResonance((float)res);
		moog.Process(buffer.data() + base, (uint32_t)len);
	}

	double energy = 0.0;
	for (size_t n = 0; n < buffer.size(); ++n)
		energy += (double)buffer[n] * (double)buffer[n];
	double tail = 0.0;
	for (int n = total - 4800; n < total; ++n)
		tail = std::max(tail, (double)std::fabs(buffer[(size_t)n]));

	std::printf("DEMO frames=%d energy=%.9g tail=%.9g\n", total, energy, tail);
	return 0;
}
