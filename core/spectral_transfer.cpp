
/*
    spectral_transfer.cpp*
    Implementation of the owning discrete-channel linear operator.
*/

#include "spectral_transfer.h"
#include <cmath>
#include <cstdio>

// SpectralTransfer Method Definitions
SpectralTransfer::SpectralTransfer() {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] = 0.f;
}

SpectralTransfer::SpectralTransfer(const float values[COLOR_SAMPLES * COLOR_SAMPLES]) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] = values[i * COLOR_SAMPLES + j];
}

SpectralTransfer SpectralTransfer::Identity() {
	SpectralTransfer t;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		t.m[i][i] = 1.f;
	return t;
}

SpectralTransfer SpectralTransfer::Diagonal(const Spectrum &s) {
	SpectralTransfer t;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		t.m[i][i] = s.Channel(i);
	return t;
}

SpectralTransfer SpectralTransfer::Diagonal(float v) {
	SpectralTransfer t;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		t.m[i][i] = v;
	return t;
}

SpectralTransfer &SpectralTransfer::operator+=(const SpectralTransfer &other) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] += other.m[i][j];
	return *this;
}

SpectralTransfer SpectralTransfer::operator+(const SpectralTransfer &other) const {
	SpectralTransfer r = *this;
	r += other;
	return r;
}

SpectralTransfer &SpectralTransfer::operator-=(const SpectralTransfer &other) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] -= other.m[i][j];
	return *this;
}

SpectralTransfer SpectralTransfer::operator-(const SpectralTransfer &other) const {
	SpectralTransfer r = *this;
	r -= other;
	return r;
}

SpectralTransfer &SpectralTransfer::operator*=(float scalar) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			m[i][j] *= scalar;
	return *this;
}

SpectralTransfer SpectralTransfer::operator*(float scalar) const {
	SpectralTransfer r = *this;
	r *= scalar;
	return r;
}

SpectralTransfer operator*(float scalar, const SpectralTransfer &m) {
	return m * scalar;
}

SpectralTransfer SpectralTransfer::operator*(const SpectralTransfer &other) const {
	// Standard row-times-column composition:
	// (this * other)[i][j] = sum_k this[i][k] * other[k][j].
	SpectralTransfer r;
	for (int i = 0; i < COLOR_SAMPLES; ++i) {
		for (int j = 0; j < COLOR_SAMPLES; ++j) {
			float sum = 0.f;
			for (int k = 0; k < COLOR_SAMPLES; ++k)
				sum += m[i][k] * other.m[k][j];
			r.m[i][j] = sum;
		}
	}
	return r;
}

Spectrum SpectralTransfer::Apply(const Spectrum &x) const {
	float c[COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i) {
		float sum = 0.f;
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			sum += m[i][j] * x.Channel(j);
		c[i] = sum;
	}
	return Spectrum(c);
}

Spectrum SpectralTransfer::DiagonalSpectrum() const {
	float c[COLOR_SAMPLES];
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		c[i] = m[i][i];
	return Spectrum(c);
}

bool SpectralTransfer::IsZero() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (m[i][j] != 0.f)
				return false;
	return true;
}

bool SpectralTransfer::IsFinite() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (!std::isfinite(m[i][j]))
				return false;
	return true;
}

bool SpectralTransfer::IsNonNegative() const {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (m[i][j] < 0.f)
				return false;
	return true;
}

float SpectralTransfer::ColumnSum(int j) const {
	float sum = 0.f;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		sum += m[i][j];
	return sum;
}

bool SpectralTransfer::IsEnergySafe(const Spectrum &kd) const {
	if (!IsFinite() || !IsNonNegative())
		return false;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		if (!std::isfinite(kd.Channel(i)) || kd.Channel(i) < 0.f)
			return false;
	// Small tolerance for decimal parameter values and float summation.
	const float eps = 1e-6f;
	for (int j = 0; j < COLOR_SAMPLES; ++j) {
		float budget = ColumnSum(j) + kd.Channel(j);
		if (!std::isfinite(budget) || budget > 1.f + eps)
			return false;
	}
	return true;
}

bool SpectralTransfer::MakeChecked(const float *values, int count,
		const Spectrum &kd, SpectralTransfer *out) {
	if (!values || !out || count != COLOR_SAMPLES * COLOR_SAMPLES)
		return false;
	SpectralTransfer candidate(values);
	if (!candidate.IsEnergySafe(kd))
		return false;
	*out = candidate;
	return true;
}

void SpectralTransfer::Print(FILE *f) const {
	if (!f) return;
	for (int i = 0; i < COLOR_SAMPLES; ++i) {
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			fprintf(f, "%s%g", j == 0 ? "" : " ", m[i][j]);
		fprintf(f, "\n");
	}
}
