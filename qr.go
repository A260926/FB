package regression

import "math"

// rankTol is the relative size below which a diagonal entry of the R factor
// is treated as zero: the corresponding column adds no direction that the
// columns before it do not already span. The comparison happens after every
// column has been normalized to unit 2-norm, so it is independent of the
// units each feature happens to be recorded in.
const rankTol = 1e-8

// leastSquares solves min ||y - X b||² in O(m n²) time and O(mn) space.
//
// a holds the augmented design matrix [X | y] in row-major order with stride
// n+1: m observations, n feature columns (column 0 is the intercept) followed
// by one column of observations. It is overwritten by the QR factorization.
//
// Each feature column is normalized by its 2-norm before the factorization,
// which makes the rank decision and the fit invariant under per-column
// rescaling of the inputs. Columns that are linear combinations of earlier
// columns get a coefficient of exactly 0; the remaining coefficients are the
// same as if the redundant columns had never been present. The returned slice
// has length n and holds the coefficients in the original, unnormalized
// units.
func leastSquares(a []float64, m, n int) []float64 {
	stride := n + 1

	// norms of the feature columns; a zero-norm column is redundant (it is
	// the zero vector, spanned by anything) and is left untouched.
	scale := make([]float64, n)
	for j := 0; j < n; j++ {
		var s float64
		for i := 0; i < m; i++ {
			v := a[i*stride+j]
			s += v * v
		}
		scale[j] = math.Sqrt(s)
		if scale[j] > 0 {
			inv := 1 / scale[j]
			for i := 0; i < m; i++ {
				a[i*stride+j] *= inv
			}
		}
	}

	// In-place Householder QR. Reflectors are applied straight away to the
	// trailing columns (including the observation column), so Q is never
	// materialized. With unit-norm input columns the R diagonals are residual
	// norms bounded by one, making the absolute tolerance scale-invariant.
	keep := make([]int, 0, n)
	largest := 0.0
	for k := 0; k < n; k++ {
		if scale[k] == 0 {
			continue
		}

		alpha := a[k*stride+k]
		var sigma float64
		for i := k + 1; i < m; i++ {
			v := a[i*stride+k]
			sigma += v * v
		}
		sigma = math.Sqrt(sigma)

		if sigma == 0 {
			// The column is already triangular below the diagonal; no
			// reflector is needed and alpha is its R diagonal.
			if math.Abs(alpha) > rankTol*largest {
				keep = append(keep, k)
				if math.Abs(alpha) > largest {
					largest = math.Abs(alpha)
				}
			}
			continue
		}

		beta := -math.Copysign(math.Hypot(alpha, sigma), alpha)
		tau := (beta - alpha) / beta
		denom := alpha - beta

		// Store the Householder vector in column k, with v[0] = 1.
		for i := k + 1; i < m; i++ {
			a[i*stride+k] /= denom
		}
		a[k*stride+k] = 1
		for j := k + 1; j <= n; j++ {
			var w float64
			for i := k; i < m; i++ {
				w += a[i*stride+k] * a[i*stride+j]
			}
			w *= tau
			for i := k; i < m; i++ {
				a[i*stride+j] -= w * a[i*stride+k]
			}
		}
		a[k*stride+k] = beta

		if math.Abs(beta) > rankTol*largest {
			keep = append(keep, k)
			if math.Abs(beta) > largest {
				largest = math.Abs(beta)
			}
		}
	}

	// Back-substitute R b = Qᵀy on the independent columns. The observation
	// column holds Qᵀy, and row kp of the factor holds the R entries of
	// independent column kp.
	rank := len(keep)
	normalized := make([]float64, rank)
	for p := rank - 1; p >= 0; p-- {
		kp := keep[p]
		v := a[kp*stride+n]
		for q := p + 1; q < rank; q++ {
			v -= normalized[q] * a[kp*stride+keep[q]]
		}
		normalized[p] = v / a[kp*stride+kp]
	}

	// Undo the column normalization to express the coefficients in the
	// original units. Redundant columns stay exactly zero.
	coeff := make([]float64, n)
	for p, kp := range keep {
		coeff[kp] = normalized[p] / scale[kp]
	}
	return coeff
}
