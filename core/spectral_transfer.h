
/*
    spectral_transfer.h*
    Discrete-channel linear transfer operator for the spectralmix material.

    This is a self-contained, owning value type: a COLOR_SAMPLES x COLOR_SAMPLES
    row-major matrix C with

        out[i] = sum_j C[i][j] * in[j]

    i.e. C[i][j] is the coefficient that moves incident channel j into outgoing
    channel i.  With the task snapshot's COLOR_SAMPLES == 3 the discrete channel
    order is (red, green, blue), the same order used by Spectrum's YWeight
    { 0.212671, 0.715160, 0.072169 }.  In particular the requested
    blue -> green conversion is C[1][2] (row green=1, column blue=2).

    Matrix composition follows the same convention: (A * B)[i][j] =
    sum_k A[i][k] B[k][j], so A * B means "apply B first, then A" to a column
    channel vector.  Along an eye-to-light path the accumulated throughput
    operator T is therefore updated with T = T * F for each new scattering F
    (the newest scattering acts closest to the light and is the right factor).
*/

#ifndef PBRT_SPECTRAL_TRANSFER_H
#define PBRT_SPECTRAL_TRANSFER_H

#include "pbrt.h"
#include "color.h"

class COREDLL SpectralTransfer {
public:
	// SpectralTransfer Public Methods
	// Construct the zero operator.
	SpectralTransfer();
	// Construct from a row-major array of exactly COLOR_SAMPLES*COLOR_SAMPLES
	// values: values[i*COLOR_SAMPLES + j] == C[i][j].  The caller is
	// responsible for the element count; use MakeChecked() for validated
	// construction from parameter data.
	explicit SpectralTransfer(const float values[COLOR_SAMPLES * COLOR_SAMPLES]);
	SpectralTransfer(const SpectralTransfer &) = default;
	SpectralTransfer &operator=(const SpectralTransfer &) = default;

	// Constructors / adaptors
	static SpectralTransfer Identity();
	// Diagonal operator whose diagonal entries are the Spectrum channels:
	// Diagonal(s).Apply(x)[i] == s.Channel(i) * x.Channel(i).  Every ordinary
	// per-channel Spectrum BxDF/throughput is represented this way.
	static SpectralTransfer Diagonal(const Spectrum &s);
	static SpectralTransfer Diagonal(float v);

	// Element access, row i (output channel), column j (input channel).
	float &operator()(int i, int j) { return m[i][j]; }
	float operator()(int i, int j) const { return m[i][j]; }
	float At(int i, int j) const { return m[i][j]; }

	// Operator algebra (value semantics)
	SpectralTransfer &operator+=(const SpectralTransfer &other);
	SpectralTransfer operator+(const SpectralTransfer &other) const;
	SpectralTransfer &operator-=(const SpectralTransfer &other);
	SpectralTransfer operator-(const SpectralTransfer &other) const;
	SpectralTransfer &operator*=(float scalar);
	SpectralTransfer operator*(float scalar) const;
	// Matrix composition: returns this * other.
	SpectralTransfer operator*(const SpectralTransfer &other) const;

	// Apply the operator to a discrete channel Spectrum.
	Spectrum Apply(const Spectrum &x) const;
	Spectrum operator*(const Spectrum &x) const { return Apply(x); }

	// The diagonal part of the operator, as a Spectrum (used to define the
	// legacy Spectrum-only BSDF query for a transfer lobe).
	Spectrum DiagonalSpectrum() const;

	// Predicates
	bool IsZero() const;
	bool IsFinite() const;
	bool IsNonNegative() const;
	// Sum of column j: total coefficient moving incident channel j into all
	// outgoing channels.
	float ColumnSum(int j) const;
	// Energy convention for spectralmix: for every incident channel j,
	//
	//     sum_i C[i][j] + Kd.Channel(j) <= 1
	//
	// because the C/pi cosine-weighted lobe integrates to the column sum and
	// the Lambertian Kd lobe integrates to Kd per channel.  Negative or
	// non-finite entries are rejected as well.
	bool IsEnergySafe(const Spectrum &kd) const;

	// Validate raw parameter data and build the operator.  Returns false
	// (and leaves *out untouched) unless count is exactly
	// COLOR_SAMPLES*COLOR_SAMPLES, every value is finite and non-negative,
	// Kd is finite/non-negative and the column energy constraint holds.
	static bool MakeChecked(const float *values, int count,
	                        const Spectrum &kd, SpectralTransfer *out);

	void Print(FILE *f) const;

	// SpectralTransfer Public Data
	// Row-major matrix storage; m[i][j] is incident channel j to outgoing i.
	float m[COLOR_SAMPLES][COLOR_SAMPLES];
};

// Scalar multiplication on the left: scalar * M.
COREDLL SpectralTransfer operator*(float scalar, const SpectralTransfer &m);

#endif // PBRT_SPECTRAL_TRANSFER_H
