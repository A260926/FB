// Package transform implements rigid-body frames (translation + unit
// quaternion) and the coordinate conversions used by the teach-point
// application.
//
// Conventions
//
//   - Vectors are column vectors, distances are stored in millimetres.
//   - Quaternions are [w, x, y, z] (scalar first), Hamilton product.
//   - A Transform T = (p, q) maps a point x expressed in the local frame
//     to the parent frame as q*x*q^-1 + p.
//   - Zero value Transform is the identity: (0, identity quaternion).
package transform

import (
	"errors"
	"math"
)

// Vec3 is a 3D translation or direction.
type Vec3 struct {
	X float64 `json:"x"`
	Y float64 `json:"y"`
	Z float64 `json:"z"`
}

// Quat is a unit quaternion ordered (W, X, Y, Z). Q and -Q describe the
// same orientation; callers must not treat the sign as meaningful.
type Quat struct {
	W float64 `json:"w"`
	X float64 `json:"x"`
	Y float64 `json:"y"`
	Z float64 `json:"z"`
}

// Transform is a rigid frame: rotation Q followed by translation P.
type Transform struct {
	P Vec3 `json:"p"`
	Q Quat `json:"q"`
}

// Identity returns the identity transform.
func Identity() Transform { return Transform{Q: Quat{W: 1}} }

// ErrNotUnitQuaternion is returned when a quaternion cannot be normalized
// because its norm is (numerically) zero.
var ErrNotUnitQuaternion = errors.New("transform: quaternion has zero norm")

// Norm returns the Euclidean norm of the quaternion.
func (q Quat) Norm() float64 {
	return math.Sqrt(q.W*q.W + q.X*q.X + q.Y*q.Y + q.Z*q.Z)
}

// Normalized returns q scaled to unit length.
func (q Quat) Normalized() (Quat, error) {
	n := q.Norm()
	if n < 1e-15 {
		return Quat{}, ErrNotUnitQuaternion
	}
	return Quat{W: q.W / n, X: q.X / n, Y: q.Y / n, Z: q.Z / n}, nil
}

// Mul returns the Hamilton product a*b, meaning "apply b then a".
func (a Quat) Mul(b Quat) Quat {
	return Quat{
		W: a.W*b.W - a.X*b.X - a.Y*b.Y - a.Z*b.Z,
		X: a.W*b.X + a.X*b.W + a.Y*b.Z - a.Z*b.Y,
		Y: a.W*b.Y - a.X*b.Z + a.Y*b.W + a.Z*b.X,
		Z: a.W*b.Z + a.X*b.Y - a.Y*b.X + a.Z*b.W,
	}
}

// Conj returns the conjugate, which for a unit quaternion is its inverse.
func (q Quat) Conj() Quat { return Quat{W: q.W, X: -q.X, Y: -q.Y, Z: -q.Z} }

// Rotate rotates vector v by the unit quaternion q.
func (q Quat) Rotate(v Vec3) Vec3 {
	qv := Quat{W: 0, X: v.X, Y: v.Y, Z: v.Z}
	r := q.Mul(qv).Mul(q.Conj())
	return Vec3{X: r.X, Y: r.Y, Z: r.Z}
}

// Add returns a+b.
func (a Vec3) Add(b Vec3) Vec3 { return Vec3{a.X + b.X, a.Y + b.Y, a.Z + b.Z} }

// Sub returns a-b.
func (a Vec3) Sub(b Vec3) Vec3 { return Vec3{a.X - b.X, a.Y - b.Y, a.Z - b.Z} }

// Scale returns v*s.
func (v Vec3) Scale(s float64) Vec3 { return Vec3{v.X * s, v.Y * s, v.Z * s} }

// Dot returns the scalar product a·b.
func (a Vec3) Dot(b Vec3) float64 { return a.X*b.X + a.Y*b.Y + a.Z*b.Z }

// Cross returns a×b.
func (a Vec3) Cross(b Vec3) Vec3 {
	return Vec3{
		X: a.Y*b.Z - a.Z*b.Y,
		Y: a.Z*b.X - a.X*b.Z,
		Z: a.X*b.Y - a.Y*b.X,
	}
}

// Norm returns the Euclidean length of v.
func (v Vec3) Norm() float64 { return math.Sqrt(v.Dot(v)) }

// Compose returns the transform equivalent to applying b first, then a:
// Compose(a, b) = a ∘ b.
func Compose(a, b Transform) Transform {
	return Transform{
		P: a.P.Add(a.Q.Rotate(b.P)),
		Q: a.Q.Mul(b.Q),
	}
}

// Inverse returns the transform that undoes t.
func (t Transform) Inverse() Transform {
	qi := t.Q.Conj()
	return Transform{P: qi.Rotate(t.P).Scale(-1), Q: qi}
}

// Apply maps a point from the local frame to the parent frame.
func (t Transform) Apply(v Vec3) Vec3 { return t.P.Add(t.Q.Rotate(v)) }

// ApplyInverse maps a point from the parent frame back into the local frame.
func (t Transform) ApplyInverse(v Vec3) Vec3 { return t.Inverse().Apply(v) }

// FromAxisAngle builds a unit quaternion for a rotation of angle radians
// around the (non-zero) axis.
func FromAxisAngle(axis Vec3, angle float64) (Quat, error) {
	n := axis.Norm()
	if n < 1e-15 {
		return Quat{}, ErrNotUnitQuaternion
	}
	h := angle * 0.5
	s := math.Sin(h) / n
	return Quat{W: math.Cos(h), X: axis.X * s, Y: axis.Y * s, Z: axis.Z * s}, nil
}

// AxisAngle decomposes a unit quaternion into an axis and an angle in
// [0, π]. Q and -Q describe the same orientation, so a negative-scalar
// quaternion is sign-flipped first; the returned axis then belongs to
// the shortest rotation. The identity reports the +Z axis and zero.
func (q Quat) AxisAngle() (axis Vec3, angle float64) {
	if q.W < 0 {
		q = Quat{W: -q.W, X: -q.X, Y: -q.Y, Z: -q.Z}
	}
	w := clamp(q.W, -1, 1)
	angle = 2 * math.Acos(w)
	s := math.Sqrt(math.Max(0, 1-w*w))
	if s < 1e-12 {
		return Vec3{Z: 1}, 0
	}
	return Vec3{X: q.X / s, Y: q.Y / s, Z: q.Z / s}, angle
}

func clamp(x, lo, hi float64) float64 {
	if x < lo {
		return lo
	}
	if x > hi {
		return hi
	}
	return x
}
