package app

import "math"

// Geometry is the full kinematic/geometric state at one angle theta.
// Pitch is the roller-center trajectory point C; Normal is the unit outward
// normal N=J C'/|C'|; Profile is the actual cam contour P=C-rN (a true
// normal offset, never a radial shrink of the center point).
type Geometry struct {
	Theta         float64
	SegmentID     string
	Lift          float64 // s(theta)
	D1            float64 // s'(theta), length/radian
	D2            float64 // s''(theta), length/radian^2
	Pitch         [2]float64
	Normal        [2]float64
	Profile       [2]float64
	PressureAngle float64 // alpha = atan2(e-s', y), signed radians
	Curvature     float64 // kappa = cross(C',C'')/|C'|^3
	Margin        float64 // m = 1 + r*kappa
}

// rotateMinus applies R(-theta)(x,y):
// (x cosθ + y sinθ, -x sinθ + y cosθ).
func rotateMinus(theta, x, y float64) (float64, float64) {
	c := math.Cos(theta)
	sn := math.Sin(theta)
	return x*c + y*sn, -x*sn + y*c
}

// EvaluateAt computes the geometry at theta using the segment that owns it.
func (m *Model) EvaluateAt(theta float64) Geometry {
	seg := m.SegmentAt(theta)
	u := seg.UAt(theta)
	s := polyEval(seg.S, u)
	su := polyEval(seg.Su, u)
	suu := polyEval(seg.Suu, u)
	h := seg.H
	s1 := su / h
	s2 := suu / (h * h)
	return m.EvaluateState(theta, seg.ID, s, s1, s2)
}

// EvaluateState applies the public formulas from CONTRACT.md line 3. All
// angular derivatives are true theta derivatives (already divided by h).
func (m *Model) EvaluateState(theta float64, segmentID string, s, s1, s2 float64) Geometry {
	p := m.Project
	y := m.Y0 + s

	cx, cy := rotateMinus(theta, p.Offset, y)
	dx, dy := rotateMinus(theta, y, s1-p.Offset)
	v := math.Hypot(dx, dy)
	// Lift feasibility keeps y >= ~1, so |C'| = sqrt(y^2+(s'-e)^2) > 0.
	if v == 0 {
		v = 1e-300
	}
	nx, ny := -dy/v, dx/v // J C'/|C'|, J(x,y)=(-y,x)
	px, py := cx-p.RollerRadius*nx, cy-p.RollerRadius*ny

	c2x, c2y := rotateMinus(theta, 2*s1-p.Offset, s2-y)
	cross := dx*c2y - dy*c2x
	kappa := cross / (v * v * v)
	margin := 1 + p.RollerRadius*kappa
	alpha := math.Atan2(p.Offset-s1, y)

	return Geometry{
		Theta:         theta,
		SegmentID:     segmentID,
		Lift:          s,
		D1:            s1,
		D2:            s2,
		Pitch:         [2]float64{cx, cy},
		Normal:        [2]float64{nx, ny},
		Profile:       [2]float64{px, py},
		PressureAngle: alpha,
		Curvature:     kappa,
		Margin:        margin,
	}
}

// StatusClass classifies the local normal-fold margin m=1+r*kappa.
func StatusClass(minMargin float64) string {
	switch {
	case minMargin > 1e-8:
		return "regular"
	case minMargin < -1e-8:
		return "undercut"
	default:
		return "critical"
	}
}
