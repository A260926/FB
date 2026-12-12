package mab

import "math"

// betaCDFThreshold is the smallest shape parameter for which the Edgeworth
// approximation is used instead of gonum's incomplete beta function. Below this
// threshold gonum is accurate and fast; above it gonum's continued fraction can
// lose precision for large, similarly-sized parameters, while the Edgeworth
// expansion stays accurate to a few parts in 1e-4.
const betaCDFThreshold = 50

// betaCDF evaluates the regularized incomplete beta function I_x(a, b).
func betaCDF(a, b, x float64) float64 {
	switch {
	case x <= 0:
		return 0
	case x >= 1:
		return 1
	case math.Min(a, b) >= betaCDFThreshold:
		return betaCDFLarge(a, b, x)
	default:
		return Beta(a, b).CDF(x)
	}
}

// betaCDFLarge approximates the Beta CDF with an Edgeworth expansion. The
// expansion is accurate to a few parts in 1e-4 once both shape parameters are
// around betaCDFThreshold or larger, which covers the large-exposure regime
// where gonum's continued fraction can lose precision for similarly-sized
// parameters.
func betaCDFLarge(a, b, x float64) float64 {
	mu, sigma, skew, exKurt := betaMoments(a, b)
	z := (x - mu) / sigma
	if z < -12 {
		return 0
	}
	if z > 12 {
		return 1
	}
	z2 := z * z
	// h2, h3, h5 are probabilists' Hermite polynomials H_{k-1}(z).
	h2 := z2 - 1
	h3 := z*z2 - 3*z
	h5 := z*z2*z2 - 10*z*z2 + 15*z
	c := skew/6*h2 + exKurt/24*h3 + skew*skew/72*h5
	v := normalCDF(z) - normalPDF(z)*c
	if v < 0 {
		return 0
	}
	if v > 1 {
		return 1
	}
	return v
}

// betaMoments returns the mean, standard deviation, skewness and excess
// kurtosis of Beta(a, b).
func betaMoments(a, b float64) (mu, sigma, skew, exKurt float64) {
	s := a + b
	mu = a / s
	sigma = math.Sqrt(a * b / (s * s * (s + 1)))
	skew = 2 * (b - a) * math.Sqrt(s+1) / ((s + 2) * math.Sqrt(a*b))
	num := (a-b)*(a-b)*(s+1) - a*b*(s+2)
	exKurt = 6 * num / (a * b * (s + 2) * (s + 3))
	return
}

func normalCDF(z float64) float64 {
	return 0.5 * math.Erfc(-z*0.5*math.Sqrt2)
}

func normalPDF(z float64) float64 {
	return math.Exp(-0.5*z*z) / math.Sqrt(2*math.Pi)
}

// betaLogPDF returns log(pdf(x)) for Beta(a, b).
func betaLogPDF(a, b, x float64) float64 {
	if x <= 0 || x >= 1 {
		return math.Inf(-1)
	}
	return (a-1)*math.Log(x) + (b-1)*math.Log(1-x) - betaLogNorm(a, b)
}

// betaLogNorm returns log(B(a, b)).
func betaLogNorm(a, b float64) float64 {
	la, _ := math.Lgamma(a)
	lb, _ := math.Lgamma(b)
	lab, _ := math.Lgamma(a + b)
	return la + lb - lab
}
