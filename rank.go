package regression

import (
	"math"

	"gonum.org/v1/gonum/mat"
)

// rankTol is the relative size below which a diagonal entry of the R factor
// is treated as zero: the corresponding column adds no direction that the
// columns before it do not already span.
const rankTol = 1e-8

// independentColumns returns, in order, the indices of the columns of x that
// are not (numerically) linear combinations of the columns before them.
func independentColumns(x *mat.Dense) []int {
	_, n := x.Dims()
	var qr mat.QR
	qr.Factorize(x)
	var r mat.Dense
	qr.RTo(&r)

	largest := 0.0
	for j := 0; j < n; j++ {
		largest = math.Max(largest, math.Abs(r.At(j, j)))
	}

	keep := make([]int, 0, n)
	for j := 0; j < n; j++ {
		if math.Abs(r.At(j, j)) > rankTol*largest {
			keep = append(keep, j)
		}
	}
	return keep
}

// selectColumns copies the given columns of x into a new matrix.
func selectColumns(x *mat.Dense, cols []int) *mat.Dense {
	m, _ := x.Dims()
	out := mat.NewDense(m, len(cols), nil)
	for j, col := range cols {
		for i := 0; i < m; i++ {
			out.Set(i, j, x.At(i, col))
		}
	}
	return out
}
