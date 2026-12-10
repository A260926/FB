package regression

import "math"

// rankTol is the relative residual size below which a design column is
// treated as a linear combination of the columns before it (a duplicated
// column, a total of other columns, the square of a constant input, ...).
//
// Columns are normalized to unit Euclidean norm before the sequential QR
// test, so the comparison is scale invariant: multiplying a column (or the
// observed values) by a unit conversion factor cannot change which columns
// are considered redundant.
const rankTol = 1e-8

// noiseRelTol floors solved coefficients whose normalized-space magnitude is
// only roundoff noise. A full-rank but extremely ill-conditioned extra
// column can have a theoretically zero coefficient come out as ~eps*cond;
// such components are set to exactly zero. Real effects sit orders of
// magnitude above this floor in unit-normalized space.
const noiseRelTol = 1e-12

// independentColumns returns, in order, the indices of the columns of the
// unit-normalized row-major m x n matrix z that are not (numerically) linear
// combinations of the columns before them.
//
// An unpivoted Householder QR is run in column order. At step j the norm of
// the tail of column j is the residual of that column after projection onto
// the span of the earlier columns; because z's columns have unit norm this
// norm is a scale-free relative residual. Columns below rankTol are skipped
// (they add no span) and reported as redundant by the caller. The matrix z
// is overwritten by the factorization.
func independentColumns(z []float64, m, n int) []int {
	keep := make([]int, 0, n)
	v := make([]float64, m)
	for j := 0; j < n; j++ {
		var norm float64
		for i := j; i < m; i++ {
			x := z[i*n+j]
			norm += x * x
		}
		norm = math.Sqrt(norm)

		// On unit-normalized columns the tail norm is the relative residual.
		if norm <= rankTol {
			continue
		}
		keep = append(keep, j)

		// Stable Householder reflector H = I - tau v v^T sending the column
		// tail to (-sign(a0)*norm, 0, ...).
		a0 := z[j*n+j]
		alpha := -norm
		if a0 < 0 {
			alpha = norm
		}
		v[0] = a0 - alpha
		for i := j + 1; i < m; i++ {
			v[i-j] = z[i*n+j]
		}
		var vv float64
		for i := 0; i < m-j; i++ {
			vv += v[i] * v[i]
		}
		tau := 2 / vv

		for c := j; c < n; c++ {
			var dot float64
			for i := j; i < m; i++ {
				dot += v[i-j] * z[i*n+c]
			}
			for i := j; i < m; i++ {
				z[i*n+c] -= tau * v[i-j] * dot
			}
		}
	}
	return keep
}

// householderSolve solves the least-squares problem A beta = b for the
// row-major m x k matrix A (m >= k) using Householder QR. A is overwritten by
// the QR factor and b by Q^T b; the coefficients beta are returned. The
// columns of A are expected to be normalized to comparable scale; the
// caller unscales the result.
func householderSolve(a []float64, m, k int, b []float64) []float64 {
	v := make([]float64, m)
	for j := 0; j < k; j++ {
		var norm float64
		for i := j; i < m; i++ {
			x := a[i*k+j]
			norm += x * x
		}
		norm = math.Sqrt(norm)
		if norm == 0 {
			continue
		}

		a0 := a[j*k+j]
		alpha := -norm
		if a0 < 0 {
			alpha = norm
		}
		v[0] = a0 - alpha
		for i := j + 1; i < m; i++ {
			v[i-j] = a[i*k+j]
		}
		var vv float64
		for i := 0; i < m-j; i++ {
			vv += v[i] * v[i]
		}
		tau := 2 / vv

		for c := j; c < k; c++ {
			var dot float64
			for i := j; i < m; i++ {
				dot += v[i-j] * a[i*k+c]
			}
			for i := j; i < m; i++ {
				a[i*k+c] -= tau * v[i-j] * dot
			}
		}
		var dotb float64
		for i := j; i < m; i++ {
			dotb += v[i-j] * b[i]
		}
		for i := j; i < m; i++ {
			b[i] -= tau * v[i-j] * dotb
		}
	}

	beta := make([]float64, k)
	for i := k - 1; i >= 0; i-- {
		val := b[i]
		for j := i + 1; j < k; j++ {
			val -= a[i*k+j] * beta[j]
		}
		diag := a[i*k+i]
		if diag != 0 {
			beta[i] = val / diag
		}
	}
	return beta
}

// cleanNoiseCoeffs zeroes solved coefficients that are at the floating-point
// roundoff floor relative to the largest solved magnitude. It operates in
// column-normalized space, so the decision is invariant to unit scaling.
func cleanNoiseCoeffs(beta []float64) {
	largest := 0.0
	for _, v := range beta {
		largest = math.Max(largest, math.Abs(v))
	}
	if largest == 0 {
		return
	}
	floor := noiseRelTol * largest
	for i, v := range beta {
		if math.Abs(v) <= floor {
			beta[i] = 0
		}
	}
}
