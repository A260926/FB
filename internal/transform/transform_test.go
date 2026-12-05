package transform

import (
	"math"
	"testing"
)

func approxEq(t *testing.T, name string, got, want float64) {
	t.Helper()
	if math.Abs(got-want) > 1e-10 {
		t.Errorf("%s = %.12f, want %.12f", name, got, want)
	}
}

func vecEq(t *testing.T, name string, got, want Vec3) {
	t.Helper()
	approxEq(t, name+".x", got.X, want.X)
	approxEq(t, name+".y", got.Y, want.Y)
	approxEq(t, name+".z", got.Z, want.Z)
}

func TestQuaternionRotationAndInverse(t *testing.T) {
	// 90° about Z maps +X onto +Y.
	q, err := FromAxisAngle(Vec3{Z: 1}, math.Pi/2)
	if err != nil {
		t.Fatal(err)
	}
	vecEq(t, "rot90z", q.Rotate(Vec3{X: 1}), Vec3{Y: 1})

	// q * q^-1 is the identity quaternion.
	inv := q.Conj()
	prod := q.Mul(inv)
	approxEq(t, "inv.w", prod.W, 1)
	approxEq(t, "inv.x", prod.X, 0)
	approxEq(t, "inv.y", prod.Y, 0)
	approxEq(t, "inv.z", prod.Z, 0)

	axis, angle := q.AxisAngle()
	approxEq(t, "axisangle.angle", angle, math.Pi/2)
	approxEq(t, "axisangle.axis.z", axis.Z, 1)
}

func TestTransformComposeInverseRoundTrip(t *testing.T) {
	a := Transform{P: Vec3{X: 10, Y: 20, Z: 30}, Q: mustQuat(t, Vec3{Y: 1}, 0.7)}
	b := Transform{P: Vec3{X: 1, Y: 2, Z: 3}, Q: mustQuat(t, Vec3{X: 1}, -0.4)}
	c := Compose(a, b)
	back := Compose(c.Inverse(), c)
	vecEq(t, "roundtrip.p", back.P, Vec3{})
	approxEq(t, "roundtrip.q.w", back.Q.W, 1)
	approxEq(t, "roundtrip.q.x", back.Q.X, 0)
	approxEq(t, "roundtrip.q.y", back.Q.Y, 0)
	approxEq(t, "roundtrip.q.z", back.Q.Z, 0)

	p := Vec3{X: 5, Y: -7, Z: 11}
	vecEq(t, "apply roundtrip", a.Inverse().Apply(a.Apply(p)), p)
}

func mustQuat(t *testing.T, axis Vec3, angle float64) Quat {
	t.Helper()
	q, err := FromAxisAngle(axis, angle)
	if err != nil {
		t.Fatal(err)
	}
	return q
}

func TestSlerpShortestRotation(t *testing.T) {
	// 178° about Z: close to half a turn, the dangerous case for
	// long-way interpolation and sign handling.
	q0 := Quat{W: 1}
	q1, err := FromAxisAngle(Vec3{Z: 1}, 178*math.Pi/180)
	if err != nil {
		t.Fatal(err)
	}

	// Same end orientation expressed with the opposite quaternion sign.
	q1Opp := Quat{W: -q1.W, X: -q1.X, Y: -q1.Y, Z: -q1.Z}

	prev := 0.0
	for k := 0; k <= 10; k++ {
		u := float64(k) / 10
		qa := Slerp(q0, q1, u)
		qb := Slerp(q0, q1Opp, u)
		_, angA := qa.AxisAngle()
		_, angB := qb.AxisAngle()

		// Both sign conventions must produce identical orientations and
		// take the short way: angles grow monotonically and never pass π.
		approxEq(t, "sign-invariant angle", angA, angB)
		if angA < prev-1e-12 {
			t.Fatalf("angle decreased at u=%v: %v < %v (long way)", u, angA, prev)
		}
		if angA > math.Pi+1e-12 {
			t.Fatalf("angle %.6f exceeds π at u=%v", angA, u)
		}
		// Endpoints must equal the target orientation up to sign.
		if k == 10 {
			dot := math.Abs(qa.W*q1.W + qa.X*q1.X + qa.Y*q1.Y + qa.Z*q1.Z)
			approxEq(t, "endpoint dot", dot, 1)
		}
		prev = angA
	}

	// Midpoint of a 178° turn must be near 89°, never near 271°.
	qm := Slerp(q0, q1, 0.5)
	_, mid := qm.AxisAngle()
	approxEq(t, "mid angle", mid, 89*math.Pi/180)
}

func TestSlerpAntipodalSafe(t *testing.T) {
	// Exactly π apart: every path is equally "short"; it must still
	// return a valid unit quaternion instead of dividing by zero.
	q0 := Quat{W: 1}
	q1, err := FromAxisAngle(Vec3{X: 1}, math.Pi)
	if err != nil {
		t.Fatal(err)
	}
	qm := Slerp(q0, q1, 0.5)
	approxEq(t, "antipodal norm", qm.Norm(), 1)
}

func TestAxisAngleCanonicalizesSign(t *testing.T) {
	q, err := FromAxisAngle(Vec3{Z: 1}, 2.5)
	if err != nil {
		t.Fatal(err)
	}
	opp := Quat{W: -q.W, X: -q.X, Y: -q.Y, Z: -q.Z}

	_, angle := q.AxisAngle()
	axisOpp, angleOpp := opp.AxisAngle()
	approxEq(t, "angle", angle, 2.5)
	approxEq(t, "opposite-sign angle", angleOpp, 2.5)
	if angle > math.Pi || angleOpp > math.Pi {
		t.Fatal("AxisAngle must report the shortest rotation in [0, π]")
	}
	// Axis must flip together with the sign so the physical rotation
	// stays identical.
	origAxis, _ := q.AxisAngle()
	vecEq(t, "axis sign flip", axisOpp, origAxis)
}

func TestLerpPoint(t *testing.T) {
	got := LerpPoint(Vec3{X: 0, Y: 10}, Vec3{X: 10, Y: 0}, 0.25)
	vecEq(t, "lerp", got, Vec3{X: 2.5, Y: 7.5})
}
