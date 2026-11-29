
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
	SetAll(0.f);
}
SpectralTransfer::SpectralTransfer(
		const float matrix[COLOR_SAMPLES][COLOR_SAMPLES]) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] = matrix[i][j];
}
SpectralTransfer SpectralTransfer::Zero() {
	return SpectralTransfer();
}
SpectralTransfer SpectralTransfer::Identity() {
	SpectralTransfer ret;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		ret.m[i][i] = 1.f;
	return ret;
}
SpectralTransfer SpectralTransfer::Diagonal(const Spectrum &d) {
	SpectralTransfer ret;
	float values[COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		values[i] = d[i];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		ret.m[i][i] = values[i];
	return ret;
}
float &SpectralTransfer::operator()(int outgoing, int incident) {
	Assert(outgoing >= 0 && outgoing < COLOR_SAMPLES);
	Assert(incident >= 0 && incident < COLOR_SAMPLES);
	return m[outgoing][incident];
}
float SpectralTransfer::operator()(int outgoing,
		int incident) const {
	Assert(outgoing >= 0 && outgoing < COLOR_SAMPLES);
	Assert(incident >= 0 && incident < COLOR_SAMPLES);
	return m[outgoing][incident];
}
Spectrum SpectralTransfer::Apply(const Spectrum &incident) const {
	float out[COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i) {
		float v = 0.f;
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			v += m[i][j] * incident[j];
		out[i] = v;
	}
	return Spectrum(out);
}
Spectrum SpectralTransfer::DiagonalSpectrum() const {
	float out[COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		out[i] = m[i][i];
	return Spectrum(out);
}
SpectralTransfer SpectralTransfer::operator+(
		const SpectralTransfer &o) const {
	SpectralTransfer ret = *this;
	ret += o;
	return ret;
}
SpectralTransfer &SpectralTransfer::operator+=(
		const SpectralTransfer &o) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] += o.m[i][j];
	return *this;
}
SpectralTransfer SpectralTransfer::operator-(
		const SpectralTransfer &o) const {
	SpectralTransfer ret = *this;
	ret -= o;
	return ret;
}
SpectralTransfer &SpectralTransfer::operator-=(
		const SpectralTransfer &o) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] -= o.m[i][j];
	return *this;
}
SpectralTransfer SpectralTransfer::operator*(float s) const {
	SpectralTransfer ret = *this;
	ret *= s;
	return ret;
}
SpectralTransfer &SpectralTransfer::operator*=(float s) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] *= s;
	return *this;
}
SpectralTransfer SpectralTransfer::operator/(float s) const {
	Assert(s != 0.f);
	return *this * (1.f / s);
}
SpectralTransfer &SpectralTransfer::operator/=(float s) {
	Assert(s != 0.f);
	float inv = 1.f / s;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] *= inv;
	return *this;
}
SpectralTransfer SpectralTransfer::Compose(
		const SpectralTransfer &rhs) const {
	SpectralTransfer ret;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j) {
			float v = 0.f;
			for (int k = 0; k < COLOR_SAMPLES; ++k)
				v += m[i][k] * rhs.m[k][j];
			ret.m[i][j] = v;
		}
	return ret;
}
bool SpectralTransfer::IsZero() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (m[i][j] != 0.f) return false;
	return true;
}
void SpectralTransfer::SetAll(float v) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] = v;
}
