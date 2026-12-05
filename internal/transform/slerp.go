package transform

import "math"

// Slerp interpolates between two unit quaternions along the shortest great
// arc. Opposite signs describe the same orientation, so b is flipped when
// the dot product is negative: the interpolated orientation never takes the
// long way around (angle > π). t=0 returns a, t=1 returns an orientation
// equal to b (possibly with the opposite sign, which is the same pose).
func Slerp(a, b Quat, t float64) Quat {
	a, err := a.Normalized()
	if err != nil {
		return a
	}
	b, err = b.Normalized()
	if err != nil {
		return a
	}

	dot := a.W*b.W + a.X*b.X + a.Y*b.Y + a.Z*b.Z
	if dot < 0 {
		b = Quat{W: -b.W, X: -b.X, Y: -b.Y, Z: -b.Z}
		dot = -dot
	}

	// Quaternions are nearly parallel: linear interpolation with
	// normalization is numerically stabler than the sin-based formula.
	if dot > 0.9995 {
		r := Quat{
			W: a.W + t*(b.W-a.W),
			X: a.X + t*(b.X-a.X),
			Y: a.Y + t*(b.Y-a.Y),
			Z: a.Z + t*(b.Z-a.Z),
		}
		n, err := r.Normalized()
		if err != nil {
			return a
		}
		return n
	}

	dot = clamp(dot, -1, 1)
	theta0 := math.Acos(dot) // angle of the shortest arc, in [0, π)
	theta := theta0 * t
	sinTheta0 := math.Sin(theta0)
	s0 := math.Cos(theta) - dot*math.Sin(theta)/sinTheta0
	s1 := math.Sin(theta) / sinTheta0
	return Quat{
		W: s0*a.W + s1*b.W,
		X: s0*a.X + s1*b.X,
		Y: s0*a.Y + s1*b.Y,
		Z: s0*a.Z + s1*b.Z,
	}
}

// LerpPoint linearly interpolates a translation.
func LerpPoint(a, b Vec3, t float64) Vec3 {
	return Vec3{
		X: a.X + (b.X-a.X)*t,
		Y: a.Y + (b.Y-a.Y)*t,
		Z: a.Z + (b.Z-a.Z)*t,
	}
}
