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
#include "pbrt.h"
#include "color.h"

// SpectralTransfer Declarations
//
// A discrete-channel linear operator acting on a Spectrum.  The matrix is
// stored row-major and is owned by value: entry (i, j) is the coefficient
// from incident channel j to outgoing channel i.  Applying the operator
// computes out[i] = sum_j C(i, j) * in[j].
//
// The channel order is the same as Spectrum's (R, G, B for the three
// channel color representation used by pbrt), with the usual XYZ/color
// weights in color.cpp.  Composition (operator*) is ordinary matrix
// multiplication: (A * B)(i, j) = sum_k A(i, k) * B(k, j), so
// (A * B).Apply(x) == A.Apply(B.Apply(x)).
class COREDLL SpectralTransfer {
public:
	// SpectralTransfer Public Methods
	SpectralTransfer();
	explicit SpectralTransfer(const float m[COLOR_SAMPLES][COLOR_SAMPLES]);
	static SpectralTransfer Zero();
	static SpectralTransfer Identity();
	static SpectralTransfer FromDiagonal(const Spectrum &s);
	static SpectralTransfer FromRowMajor(
		const float m[COLOR_SAMPLES*COLOR_SAMPLES]);
	float operator()(int row, int column) const {
		Assert(row >= 0 && row < COLOR_SAMPLES);
		Assert(column >= 0 && column < COLOR_SAMPLES);
		return c[row][column];
	}
	float &operator()(int row, int column) {
		Assert(row >= 0 && row < COLOR_SAMPLES);
		Assert(column >= 0 && column < COLOR_SAMPLES);
		return c[row][column];
	}
	const float *Data() const { return &c[0][0]; }
	SpectralTransfer operator+(const SpectralTransfer &t) const;
	SpectralTransfer operator-(const SpectralTransfer &t) const;
	SpectralTransfer operator*(float a) const;
	SpectralTransfer &operator*=(float a);
	// Matrix composition.
	SpectralTransfer operator*(const SpectralTransfer &t) const;
	friend SpectralTransfer operator*(float a, const SpectralTransfer &t) {
		return t * a;
	}
	// Apply the operator to a spectrum, out[i] = sum_j C(i,j) * in[j].
	Spectrum Apply(const Spectrum &s) const;
	// The diagonal operator part (used by the legacy Spectrum-only queries).
	Spectrum Diagonal() const;
	bool IsZero() const;
	bool IsIdentity() const;
	bool IsFinite() const;
	bool IsNonNegative() const;
	// True if every column's entries sum to at most one.
	bool ColumnSumsAtMostOne() const;
private:
	// SpectralTransfer Private Data
	float c[COLOR_SAMPLES][COLOR_SAMPLES];
};
#endif // PBRT_SPECTRAL_TRANSFER_H
