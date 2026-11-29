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

// spectral_transfer.cpp*
#include "spectral_transfer.h"

// SpectralTransfer Method Definitions
SpectralTransfer::SpectralTransfer() {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			c[i][j] = (i == j) ? 1.f : 0.f;
}

SpectralTransfer::SpectralTransfer(
		const float m[COLOR_SAMPLES][COLOR_SAMPLES]) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			c[i][j] = m[i][j];
}

SpectralTransfer SpectralTransfer::Zero() {
	float m[COLOR_SAMPLES][COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] = 0.f;
	return SpectralTransfer(m);
}

SpectralTransfer SpectralTransfer::Identity() {
	float m[COLOR_SAMPLES][COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] = (i == j) ? 1.f : 0.f;
	return SpectralTransfer(m);
}

SpectralTransfer SpectralTransfer::FromDiagonal(const Spectrum &s) {
	float m[COLOR_SAMPLES][COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] = (i == j) ? s[i] : 0.f;
	return SpectralTransfer(m);
}

SpectralTransfer SpectralTransfer::FromRowMajor(
		const float m[COLOR_SAMPLES*COLOR_SAMPLES]) {
	float rows[COLOR_SAMPLES][COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			rows[i][j] = m[COLOR_SAMPLES*i + j];
	return SpectralTransfer(rows);
}

SpectralTransfer SpectralTransfer::operator+(
		const SpectralTransfer &t) const {
	SpectralTransfer ret;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			ret.c[i][j] = c[i][j] + t.c[i][j];
	return ret;
}

SpectralTransfer SpectralTransfer::operator-(
		const SpectralTransfer &t) const {
	SpectralTransfer ret;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			ret.c[i][j] = c[i][j] - t.c[i][j];
	return ret;
}

SpectralTransfer SpectralTransfer::operator*(float a) const {
	SpectralTransfer ret;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			ret.c[i][j] = c[i][j] * a;
	return ret;
}

SpectralTransfer &SpectralTransfer::operator*=(float a) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			c[i][j] *= a;
	return *this;
}

SpectralTransfer SpectralTransfer::operator*(
		const SpectralTransfer &t) const {
	SpectralTransfer ret;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j) {
			float sum = 0.f;
			for (int k = 0; k < COLOR_SAMPLES; ++k)
				sum += c[i][k] * t.c[k][j];
			ret.c[i][j] = sum;
		}
	return ret;
}

Spectrum SpectralTransfer::Apply(const Spectrum &s) const {
	float out[COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i) {
		float sum = 0.f;
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			sum += c[i][j] * s[j];
		out[i] = sum;
	}
	return Spectrum(out);
}

Spectrum SpectralTransfer::Diagonal() const {
	float d[COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		d[i] = c[i][i];
	return Spectrum(d);
}

bool SpectralTransfer::IsZero() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (c[i][j] != 0.f) return false;
	return true;
}

bool SpectralTransfer::IsIdentity() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j) {
			float want = (i == j) ? 1.f : 0.f;
			if (c[i][j] != want) return false;
		}
	return true;
}

bool SpectralTransfer::IsFinite() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (isnan(c[i][j]) || isinf(c[i][j])) return false;
	return true;
}

bool SpectralTransfer::IsNonNegative() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (c[i][j] < 0.f) return false;
	return true;
}

bool SpectralTransfer::ColumnSumsAtMostOne() const {
	for (int j = 0; j < COLOR_SAMPLES; ++j) {
		float sum = 0.f;
		for (int i = 0; i < COLOR_SAMPLES; ++i)
			sum += c[i][j];
		if (sum > 1.f) return false;
	}
	return true;
}
