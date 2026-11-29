
/*
    pbrt source code Copyright(c) 1998-2010 Matt Pharr and Greg Humphreys.

    This file is part of pbrt.

    pbrt is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.  Note that the text contents of
    the book "Physically Based Rendering" are *not* licensed under the
    GNU GPL.

    pbrt is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.

 */

#ifndef PBRT_SPECTRAL_TRANSFER_H
#define PBRT_SPECTRAL_TRANSFER_H
// spectral_transfer.h*
//
// A small, value-owning linear operator on pbrt's three discrete spectral
// samples.  Entries are stored row-major as m[outgoing][incident], so applying
// the operator to an incident spectrum x computes
//
//     y_i = sum_j m[i][j] * x_j,
//
// i.e. entry (i,j) is the coefficient taking incident channel j to outgoing
// channel i.  Channel order is that of Spectrum / COLOR_SAMPLES as defined by
// color.h; see color.h for how those three samples are weighted into XYZ.
//
// Composition follows the usual linear-operator convention: Compose(rhs)
// returns the operator that applies rhs first and then *this:
//
//     (A.Compose(B))(x) == A.Apply(B.Apply(x)),
//     (A * B)[i][j] == sum_k A[i][k] * B[k][j].
//
// A default-constructed operator is the zero operator, not an identity; use
// Identity() where an identity is wanted.
#include "pbrt.h"
#include "color.h"
class COREDLL SpectralTransfer {
public:
	// Constructors
	SpectralTransfer();
	SpectralTransfer(const float matrix[COLOR_SAMPLES][COLOR_SAMPLES]);
	// Useful operators
	static SpectralTransfer Zero();
	static SpectralTransfer Identity();
	// Adapt a per-channel (diagonal) Spectrum to an operator
	static SpectralTransfer Diagonal(const Spectrum &d);
	// Element access, row-major, m[outgoing][incident]
	float &operator()(int outgoing, int incident);
	float operator()(int outgoing, int incident) const;
	const float *Row(int outgoing) const { return m[outgoing]; }
	// Apply the operator to an incident Spectrum
	Spectrum Apply(const Spectrum &incident) const;
	Spectrum operator()(const Spectrum &incident) const {
		return Apply(incident);
	}
	// Diagonal part of the operator, as a Spectrum
	Spectrum DiagonalSpectrum() const;
	// Arithmetic
	SpectralTransfer operator+(const SpectralTransfer &o) const;
	SpectralTransfer &operator+=(const SpectralTransfer &o);
	SpectralTransfer operator-(const SpectralTransfer &o) const;
	SpectralTransfer &operator-=(const SpectralTransfer &o);
	SpectralTransfer operator*(float s) const;
	SpectralTransfer &operator*=(float s);
	SpectralTransfer operator/(float s) const;
	SpectralTransfer &operator/=(float s);
	// Matrix composition: this * rhs (rhs applied first)
	SpectralTransfer Compose(const SpectralTransfer &rhs) const;
	SpectralTransfer operator*(const SpectralTransfer &rhs) const {
		return Compose(rhs);
	}
	SpectralTransfer &operator*=(const SpectralTransfer &rhs) {
		*this = Compose(rhs);
		return *this;
	}
	// Entire operator is zero (every entry of every row vanishing).  A
	// purely off-diagonal operator is NOT zero and must not be treated as
	// absorption.
	bool IsZero() const;
	bool Black() const { return IsZero(); }
	// Set every entry
	void SetAll(float v);
private:
	float m[COLOR_SAMPLES][COLOR_SAMPLES];
};
// Alternate spelling used by the renderer's operator-valued BxDF interface.
typedef SpectralTransfer SpectralOperator;
inline SpectralTransfer operator*(float s, const SpectralTransfer &o) {
	return o * s;
}
#endif // PBRT_SPECTRAL_TRANSFER_H
