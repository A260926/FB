package app

import (
	"math"
	"sort"
)

// Extremum is one continuous-cycle extremum with its provenance kind:
// endpoint (knot/segment boundary), stationary (root of H or G) or flat
// (identically-zero stationarity equation / constant quantity).
type Extremum struct {
	Theta     float64 `json:"theta"`
	Value     float64 `json:"value"`
	SegmentID string  `json:"segmentId"`
	Kind      string  `json:"kind"`
}

// SegmentStat is the continuous per-segment summary used to highlight the
// corresponding motion segment on the page.
type SegmentStat struct {
	SegmentID      string  `json:"segmentId"`
	Theta0         float64 `json:"theta0"`
	Theta1         float64 `json:"theta1"`
	MaxAbsPressure float64 `json:"maxAbsPressure"`
	MinCurvature   float64 `json:"minCurvature"`
	MinMargin      float64 `json:"minMargin"`
	Status         string  `json:"status"`
}

// Analysis is the result of the continuous (sampling-independent) analysis.
type Analysis struct {
	MaxAbsPressure   Extremum      `json:"maxAbsPressure"`
	MinCurvature     Extremum      `json:"minCurvature"`
	MinMargin        Extremum      `json:"minMargin"`
	Status           string        `json:"status"`
	PressureExceeded bool          `json:"pressureExceeded"`
	Segments         []SegmentStat `json:"segments"`
}

type candidate struct {
	theta    float64
	pressure float64 // abs(alpha)
	kappa    float64
	margin   float64
	segID    string
	kind     string
}

// Analyze performs the full continuous-period extremum search. Display/export
// sampling never feeds this result.
func Analyze(m *Model) *Analysis {
	var pressureCands, curvatureCands, marginCands []candidate
	stats := make([]SegmentStat, 0, len(m.Segments))

	for _, seg := range m.Segments {
		// Per-segment candidate set; every candidate carries all metrics.
		var cs []candidate
		addAtU := func(u float64, kind string) {
			theta := seg.Theta0 + seg.H*u
			g := m.EvaluateAt(theta)
			cs = append(cs, candidate{
				theta:    theta,
				pressure: math.Abs(g.PressureAngle),
				kappa:    g.Curvature,
				margin:   g.Margin,
				segID:    seg.ID,
				kind:     kind,
			})
		}

		hFlat := seg.HFlat()
		gFlat := seg.GFlat()

		// Every segment contributes its two endpoints (knot angles).
		addAtU(0, "endpoint")
		addAtU(1, "endpoint")

		if hFlat {
			// H identically zero => alpha constant on the whole segment.
			addAtU(0, "flat")
		} else {
			for _, u := range AllRoots(seg.Hpoly, 0, 1) {
				addAtU(u, "stationary")
			}
		}

		if gFlat {
			// G identically zero => kappa (and m) constant on the segment.
			addAtU(0, "flat")
		} else {
			for _, u := range AllRoots(seg.Gpoly, 0, 1) {
				addAtU(u, "stationary")
			}
		}

		cs = mergeCandidates(cs)

		st := SegmentStat{SegmentID: seg.ID, Theta0: seg.Theta0, Theta1: seg.Theta1}
		st.MaxAbsPressure = math.Inf(-1)
		st.MinCurvature = math.Inf(1)
		st.MinMargin = math.Inf(1)
		for _, c := range cs {
			if c.pressure > st.MaxAbsPressure {
				st.MaxAbsPressure = c.pressure
			}
			if c.kappa < st.MinCurvature {
				st.MinCurvature = c.kappa
			}
			if c.margin < st.MinMargin {
				st.MinMargin = c.margin
			}
		}
		if math.IsInf(st.MaxAbsPressure, -1) {
			// Defensive: should never happen.
			g := m.EvaluateAt(seg.Theta0)
			st.MaxAbsPressure = math.Abs(g.PressureAngle)
			st.MinCurvature = g.Curvature
			st.MinMargin = g.Margin
		}
		st.Status = StatusClass(st.MinMargin)
		stats = append(stats, st)

		for _, c := range cs {
			pressureCands = append(pressureCands, c)
			curvatureCands = append(curvatureCands, c)
			marginCands = append(marginCands, c)
		}
	}

	pressureCands = mergeCandidates(pressureCands)
	curvatureCands = mergeCandidates(curvatureCands)
	marginCands = mergeCandidates(marginCands)

	pa := pickExtremum(pressureCands, func(c candidate) float64 { return c.pressure }, true)
	mc := pickExtremum(curvatureCands, func(c candidate) float64 { return c.kappa }, false)
	mm := pickExtremum(marginCands, func(c candidate) float64 { return c.margin }, false)

	a := &Analysis{
		MaxAbsPressure:   pa,
		MinCurvature:     mc,
		MinMargin:        mm,
		Status:           StatusClass(mm.Value),
		PressureExceeded: pa.Value > m.Project.PressureLimit+1e-8,
		Segments:         stats,
	}
	return a
}

// mergeCandidates sorts by angle and collapses duplicates within 1e-8 radians
// (cross-segment knots and root/endpoint coincidences). The earliest angle is
// kept as the representative; kind precedence flat > stationary > endpoint
// makes explicitly constant segments label as flat.
func mergeCandidates(cs []candidate) []candidate {
	if len(cs) == 0 {
		return cs
	}
	sort.SliceStable(cs, func(i, j int) bool { return cs[i].theta < cs[j].theta })
	out := make([]candidate, 0, len(cs))
	for _, c := range cs {
		if len(out) == 0 || math.Abs(c.theta-out[len(out)-1].theta) > angleMergeTol {
			out = append(out, c)
			continue
		}
		last := &out[len(out)-1]
		if kindRank(c.kind) > kindRank(last.kind) {
			// Keep the earliest theta but adopt the stronger provenance kind
			// and its metric values at the merged angle.
			earliest := last.theta
			*last = c
			last.theta = earliest
		}
	}
	return out
}

func kindRank(k string) int {
	switch k {
	case "flat":
		return 3
	case "stationary":
		return 2
	default:
		return 1
	}
}

// pickExtremum selects the global max (max=true) or min. Candidates are
// angle-sorted; values within absolute 1e-7 are treated as tied and the
// earliest angle wins.
func pickExtremum(cs []candidate, val func(candidate) float64, maximize bool) Extremum {
	best := cs[0]
	bestV := val(best)
	for _, c := range cs[1:] {
		v := val(c)
		if maximize {
			if v > bestV+valueTieTol {
				best, bestV = c, v
			}
		} else {
			if v < bestV-valueTieTol {
				best, bestV = c, v
			}
		}
	}
	return Extremum{Theta: best.theta, Value: bestV, SegmentID: best.segID, Kind: best.kind}
}

// AngleGrid builds the display/export grid: 0 and every j*step < 2*pi, all
// knot angles and 2*pi, sorted and union-merged within 1e-10. Both closed
// endpoints are present and every knot angle is retained.
func AngleGrid(step float64, p *Project) []float64 {
	g := make([]float64, 0, 64+len(p.Knots))
	for j := 0; ; j++ {
		t := float64(j) * step
		if t >= TwoPi {
			break
		}
		g = append(g, t)
	}
	for _, k := range p.Knots {
		g = append(g, k.Theta)
	}
	g = append(g, TwoPi)
	sort.Float64s(g)
	out := make([]float64, 0, len(g))
	for _, t := range g {
		if len(out) == 0 || t-out[len(out)-1] > 1e-10 {
			out = append(out, t)
		}
	}
	// Guarantee exact closed endpoints.
	out[0] = 0
	out[len(out)-1] = TwoPi
	return out
}
