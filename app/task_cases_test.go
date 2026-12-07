package app

import (
	"encoding/json"
	"io"
	"math"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"taskapp/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Test helpers
// ---------------------------------------------------------------------------

func tcRequest(t *testing.T, h http.Handler, method, path, body string) (int, map[string]any, []byte) {
	t.Helper()
	var rdr io.Reader
	if body != "" {
		rdr = strings.NewReader(body)
	}
	req := httptest.NewRequest(method, path, rdr)
	if body != "" {
		req.Header.Set("Content-Type", "application/json")
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, req)
	raw := w.Body.Bytes()
	var m map[string]any
	if len(raw) > 0 {
		_ = json.Unmarshal(raw, &m)
	}
	return w.Code, m, raw
}

func tcPost(t *testing.T, c *taskcheck.C, h http.Handler, path, body string) (int, map[string]any) {
	t.Helper()
	code, m, _ := tcRequest(t, h, http.MethodPost, path, body)
	return code, m
}

func tcNum(v any) float64        { f, _ := v.(float64); return f }
func tcMap(v any) map[string]any { m, _ := v.(map[string]any); return m }
func tcArr(v any) []any          { a, _ := v.([]any); return a }

func fixtureMap(t *testing.T) map[string]any {
	t.Helper()
	var m map[string]any
	if err := json.Unmarshal(DefaultScenario, &m); err != nil {
		t.Fatalf("embedded fixture: %v", err)
	}
	return m
}

func marshalMap(t *testing.T, m map[string]any) string {
	t.Helper()
	b, err := json.Marshal(m)
	if err != nil {
		t.Fatalf("marshal: %v", err)
	}
	return string(b)
}

// independentRiseRoot replicates the CONTRACT public bisection for the
// 4f'(u)^2 - f”(u)(12+4f(u)) = 0 root in (0.05, 0.5).
func independentRiseRoot() (u, peak float64) {
	f := func(x float64) float64 { return 10*x*x*x - 15*x*x*x*x + 6*x*x*x*x*x }
	fp := func(x float64) float64 { return 30*x*x - 60*x*x*x + 30*x*x*x*x }
	fpp := func(x float64) float64 { return 60*x - 180*x*x + 120*x*x*x }
	lo, hi := 0.05, 0.5
	for j := 0; j < 70; j++ {
		tt := (lo + hi) / 2
		q := 4*fp(tt)*fp(tt) - fpp(tt)*(12+4*f(tt))
		if q < 0 {
			lo = tt
		} else {
			hi = tt
		}
	}
	u = (lo + hi) / 2
	peak = math.Atan((8 / math.Pi * fp(u)) / (12 + 4*f(u)))
	return u, peak
}

func circleProject(e float64) map[string]any {
	return map[string]any{
		"provenance":    "人工构造的公开合成输入",
		"baseRadius":    10.0,
		"rollerRadius":  2.0,
		"offset":        e,
		"pressureLimit": 0.45,
		"knots": []any{
			map[string]any{"id": "start", "theta": 0.0, "lift": 0.0, "d1": 0.0, "d2": 0.0},
			map[string]any{"id": "cycle-end", "theta": 2 * math.Pi, "lift": 0.0, "d1": 0.0, "d2": 0.0},
		},
	}
}

// ---------------------------------------------------------------------------
// TestTaskNormal — physical math, continuous extrema, root isolation, flat
// segments, offset normal geometry and the public analytical cases.
// ---------------------------------------------------------------------------

func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := NewHandler(DefaultScenario)

		// --- versioned project + raw read-only input ---------------------
		code, projEnv, _ := tcRequest(t, h, http.MethodGet, "/project", "")
		c.Check(code == 200, "GET /project status=200, got %d", code)
		c.Check(tcNum(projEnv["version"]) == 1, "NewHandler starts at version 1, got %v", projEnv["version"])
		proj := tcMap(projEnv["project"])
		c.Check(tcNum(proj["baseRadius"]) == 10 && tcNum(proj["rollerRadius"]) == 2 && tcNum(proj["offset"]) == 0,
			"fixture geometry preserved")
		c.Check(len(tcArr(proj["knots"])) == 4 && tcNum(tcMap(tcArr(proj["knots"])[0])["theta"]) == 0,
			"GET /project returns the full knot table (4 knots, first theta 0)")
		code, _, inputRaw := tcRequest(t, h, http.MethodGet, "/input", "")
		c.Check(code == 200 && bytesEqual(inputRaw, DefaultScenario), "GET /input returns the exact raw input bytes")

		// --- public quintic rise at theta=pi/4: physical radian derivatives
		m, ferr := ParseAndBuild(DefaultScenario)
		c.Check(ferr == nil, "fixture builds: %+v", ferr)
		g := m.EvaluateAt(math.Pi / 4)
		wantD1 := 15 / math.Pi
		c.Check(math.Abs(g.Lift-2) < 1e-9, "rise midpoint lift=2, got %.12g", g.Lift)
		c.Check(math.Abs(g.D1-wantD1) < 1e-9, "radian first derivative s'=15/pi, got %.12g want %.12g", g.D1, wantD1)
		c.Check(math.Abs(g.D2) < 1e-9, "rise midpoint second derivative s''=0, got %.3g", g.D2)

		// --- normal offset contact point vs the public hand calculation ---
		v := math.Hypot(14, wantD1)
		wantX := 14/math.Sqrt2 - 2*(14-wantD1)/(math.Sqrt2*v)
		wantY := 14/math.Sqrt2 - 2*(14+wantD1)/(math.Sqrt2*v)
		c.Check(math.Abs(g.Profile[0]-wantX) < 1e-7 && math.Abs(g.Profile[1]-wantY) < 1e-7,
			"contact P matches normal-offset formula (%.9f,%.9f) vs (%.9f,%.9f)",
			g.Profile[0], g.Profile[1], wantX, wantY)
		// It must NOT be a radial shrink of the center point.
		radial := [2]float64{g.Pitch[0] * 10 / math.Hypot(g.Pitch[0], g.Pitch[1]),
			g.Pitch[1] * 10 / math.Hypot(g.Pitch[0], g.Pitch[1])}
		c.Check(math.Hypot(g.Profile[0]-radial[0], g.Profile[1]-radial[1]) > 0.5,
			"P is the normal offset, not a radial shrink (distance %.3f)",
			math.Hypot(g.Profile[0]-radial[0], g.Profile[1]-radial[1]))
		// N is unit and P = C - rN exactly.
		c.Check(math.Abs(math.Hypot(g.Normal[0], g.Normal[1])-1) < 1e-12, "normal is unit length")
		c.Check(math.Abs(g.Profile[0]-(g.Pitch[0]-2*g.Normal[0])) < 1e-12 &&
			math.Abs(g.Profile[1]-(g.Pitch[1]-2*g.Normal[1])) < 1e-12, "P=C-rN")

		// --- continuous pressure peak vs independent bisection ------------
		uRoot, peak := independentRiseRoot()
		peakTheta := math.Pi * uRoot / 2
		a := Analyze(m)
		c.Check(math.Abs(a.MaxAbsPressure.Theta-peakTheta) <= 1e-6,
			"continuous pressure peak theta %.12g vs analytic %.12g", a.MaxAbsPressure.Theta, peakTheta)
		c.Check(math.Abs(a.MaxAbsPressure.Value-peak) <= 1e-7,
			"continuous pressure peak value %.12g vs analytic %.12g", a.MaxAbsPressure.Value, peak)
		c.Check(a.MaxAbsPressure.Kind == "stationary" && a.MaxAbsPressure.SegmentID == "start",
			"rise peak provenance stationary/start, got %s/%s", a.MaxAbsPressure.Kind, a.MaxAbsPressure.SegmentID)
		// Tie between the rise and the mirrored return peak -> earliest angle.
		c.Check(a.MaxAbsPressure.Theta < math.Pi/2, "tied symmetric peaks resolve to earliest rise root, theta=%.6f", a.MaxAbsPressure.Theta)

		// --- display step must not change continuous analysis -------------
		code, an7 := tcPost(t, c, h, "/analyze", `{"displayStep":0.7}`)
		c.Check(code == 200, "/analyze step 0.7 status %d", code)
		code, an1 := tcPost(t, c, h, "/analyze", `{"displayStep":0.01}`)
		c.Check(code == 200, "/analyze step 0.01 status %d", code)
		p7 := tcMap(an7["maxAbsPressure"])
		p1 := tcMap(an1["maxAbsPressure"])
		c.Check(math.Abs(tcNum(p7["value"])-tcNum(p1["value"])) < 1e-9,
			"display sampling does not move the pressure extremum")
		c.Check(math.Abs(tcNum(p7["theta"])-tcNum(p1["theta"])) < 1e-12,
			"display sampling does not move the peak angle")

		// --- root isolation including even/unchanging-multiplicity roots ---
		doublePoly := polyMul([]float64{-0.3, 1}, polyMul([]float64{-0.3, 1}, []float64{-0.7, 1}))
		dr := AllRoots(doublePoly, 0, 1)
		c.Check(len(dr) == 2 && math.Abs(dr[0]-0.3) < 1e-8 && math.Abs(dr[1]-0.7) < 1e-8,
			"double root (u-.3)^2(u-.7) isolated including even root: %v", dr)
		triple := polyMul([]float64{-0.25, 1}, polyMul([]float64{-0.25, 1}, []float64{-0.25, 1}))
		tr := AllRoots(triple, 0, 1)
		c.Check(len(tr) == 1 && math.Abs(tr[0]-0.25) < 1e-8, "triple root isolated: %v", tr)
		narrow := polyMul([]float64{-0.30, 1}, []float64{-0.31, 1})
		nr := AllRoots(narrow, 0, 1)
		c.Check(len(nr) == 2 && math.Abs(nr[0]-0.30) < 1e-9 && math.Abs(nr[1]-0.31) < 1e-9,
			"narrow close root pair isolated: %v", nr)
		// The real H polynomial of the rise carries the analytic interior root.
		seg0 := m.Segments[0]
		hRoots := AllRoots(seg0.Hpoly, 0, 1)
		foundAnalytic := false
		for _, ru := range hRoots {
			if math.Abs(ru-uRoot) < 1e-9 {
				foundAnalytic = true
			}
		}
		c.Check(foundAnalytic, "segment H polynomial contains independent bisection root u=%.12g; roots=%v", uRoot, hRoots)
		c.Check(seg0.HFlat() == false && seg0.GFlat() == false, "rise segment equations are non-flat")

		// --- circular stationary fixture: flat labels + public curvature --
		cb := marshalMap(t, circleProject(0))
		code, circ := tcPost(t, c, h, "/project", cb)
		c.Check(code == 200 && tcNum(circ["version"]) == 2, "circle project accepted as version 2, code=%d", code)
		code, can := tcPost(t, c, h, "/analyze", `{"displayStep":0.3}`)
		c.Check(code == 200, "circle analyze status %d", code)
		mc := tcMap(can["minCurvature"])
		mm := tcMap(can["minMargin"])
		mp := tcMap(can["maxAbsPressure"])
		c.Check(math.Abs(tcNum(mc["value"])+1.0/12) < 1e-7, "circle kappa=-1/12, got %.12g", tcNum(mc["value"]))
		c.Check(math.Abs(tcNum(mm["value"])-5.0/6) < 1e-7, "circle margin m=5/6, got %.12g", tcNum(mm["value"]))
		c.Check(tcNum(mp["value"]) < 1e-9, "circle pressure angle zero, got %.3g", tcNum(mp["value"]))
		c.Check(mc["kind"] == "flat" && mm["kind"] == "flat" && mp["kind"] == "flat",
			"constant circle segment explicitly labeled flat (kinds %s/%s/%s)", mc["kind"], mm["kind"], mp["kind"])
		c.Check(can["status"] == "regular", "circle status regular, got %v", can["status"])

		// --- offset circle e=3 at theta=0: public P=(2.5, sqrt135*5/6) ----
		off := circleProject(3)
		code, offResp := tcPost(t, c, h, "/project", marshalMap(t, off))
		c.Check(code == 200 && tcNum(offResp["version"]) == 3, "offset project accepted version 3, code=%d", code)
		code, pose0 := tcPost(t, c, h, "/pose", `{"theta":0}`)
		c.Check(code == 200, "offset pose status %d", code)
		prof := tcArr(pose0["profile"])
		c.Check(math.Abs(tcNum(prof[0])-2.5) < 1e-7 &&
			math.Abs(tcNum(prof[1])-math.Sqrt(135)*5/6) < 1e-7,
			"offset circle contact P=(2.5, sqrt135*5/6), got (%.9f,%.9f)", tcNum(prof[0]), tcNum(prof[1]))
		pitch := tcArr(pose0["pitch"])
		c.Check(math.Abs(tcNum(pitch[0])-3) < 1e-9 && math.Abs(tcNum(pitch[1])-math.Sqrt(135)) < 1e-9,
			"offset rotating-frame center C=(e,y0)=(3,sqrt135)")

		// --- nonzero endpoint derivatives + periodic seam closure ----------
		ne := map[string]any{
			"baseRadius": 10.0, "rollerRadius": 2.0, "offset": 0.0, "pressureLimit": 0.45,
			"knots": []any{
				map[string]any{"id": "seam-a", "theta": 0.0, "lift": 1.0, "d1": 0.35, "d2": 0.2},
				map[string]any{"id": "seam-b", "theta": 2 * math.Pi, "lift": 1.0, "d1": 0.35, "d2": 0.2},
			},
		}
		nem, nferr := ParseAndBuild([]byte(marshalMap(t, ne)))
		c.Check(nferr == nil, "nonzero-derivative seam project builds: %+v", nferr)
		if nferr == nil {
			g0 := nem.EvaluateAt(0)
			gN := nem.EvaluateAt(2 * math.Pi)
			c.Check(math.Abs(g0.D1-0.35) < 1e-9 && math.Abs(g0.D2-0.2) < 1e-9,
				"true theta derivatives at seam start honor knot d1/d2 (d1=%.9g d2=%.9g)", g0.D1, g0.D2)
			c.Check(math.Abs(gN.D1-0.35) < 1e-9 && math.Abs(gN.D2-0.2) < 1e-9,
				"last-segment end derivatives equal seam conditions")
			c.Check(math.Abs(g0.Profile[0]-gN.Profile[0]) < 1e-9 && math.Abs(g0.Profile[1]-gN.Profile[1]) < 1e-9,
				"geometry closes across the 0/2pi seam")
			c.Check(gN.SegmentID == "seam-a", "2pi belongs to the last (only) segment, got %s", gN.SegmentID)
		}

		// --- narrow peak must be found continuously, not by sampling ------
		delta := 0.05
		narrowProj := map[string]any{
			"baseRadius": 10.0, "rollerRadius": 2.0, "offset": 0.0, "pressureLimit": 0.45,
			"knots": []any{
				map[string]any{"id": "start", "theta": 0.0, "lift": 0.0, "d1": 0.0, "d2": 0.0},
				map[string]any{"id": "peak", "theta": delta, "lift": 4.0, "d1": 0.0, "d2": 0.0},
				map[string]any{"id": "back", "theta": 2 * delta, "lift": 0.0, "d1": 0.0, "d2": 0.0},
				map[string]any{"id": "end", "theta": 2 * math.Pi, "lift": 0.0, "d1": 0.0, "d2": 0.0},
			},
		}
		nh := NewHandler([]byte(marshalMap(t, narrowProj)))
		code, na7 := tcPost(t, c, nh, "/analyze", `{"displayStep":0.7}`)
		c.Check(code == 200, "narrow project analyze status %d", code)
		code, na01 := tcPost(t, c, nh, "/analyze", `{"displayStep":0.01}`)
		c.Check(code == 200, "narrow project fine analyze status %d", code)
		npk := tcMap(na7["maxAbsPressure"])
		expTheta := delta * uRoot
		expVal := math.Atan(((4 / delta) * fpPub(uRoot)) / (12 + 4*fPub(uRoot)))
		c.Check(math.Abs(tcNum(npk["theta"])-expTheta) <= 1e-6,
			"narrow peak angle %.9g vs expected %.9g (coarse grid still continuous)", tcNum(npk["theta"]), expTheta)
		c.Check(math.Abs(tcNum(npk["value"])-expVal) <= 1e-7,
			"narrow peak value %.9g vs expected %.9g", tcNum(npk["value"]), expVal)
		c.Check(math.Abs(tcNum(tcMap(na01["maxAbsPressure"])["value"])-tcNum(npk["value"])) < 1e-12,
			"narrow peak stable across display steps")
		nstat := tcMap(na7)["status"]
		c.Check(nstat == "undercut" || nstat == "critical" || nstat == "regular", "narrow project gets a status %v", nstat)
	})
}

// small public quintic helpers for the narrow-peak expectation
func fPub(u float64) float64  { return 10*u*u*u - 15*u*u*u*u + 6*u*u*u*u*u }
func fpPub(u float64) float64 { return 30*u*u - 60*u*u*u + 30*u*u*u*u }

func bytesEqual(a, b []byte) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

// ---------------------------------------------------------------------------
// TestTaskInteraction — HTTP surface, grid/export contract, interval rebuild,
// boundary segment ownership and save/reopen fidelity.
// ---------------------------------------------------------------------------

func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := NewHandler(DefaultScenario)

		// --- pose payload completeness at pi/4 ---------------------------
		code, pose := tcPost(t, c, h, "/pose", `{"theta":0.7853981633974483}`)
		c.Check(code == 200, "pose status %d", code)
		for _, key := range []string{"version", "theta", "segmentId", "lift", "d1", "d2",
			"pitch", "normal", "profile", "pressureAngle", "curvature", "margin"} {
			v, ok := pose[key]
			c.Check(ok, "pose contains %s", key)
			_ = v
		}
		c.Check(tcNum(pose["version"]) == 1 && pose["segmentId"] == "start", "initial pose version/segment")
		c.Check(len(tcArr(pose["pitch"])) == 2 && len(tcArr(pose["normal"])) == 2 && len(tcArr(pose["profile"])) == 2,
			"pose vectors are 2D")

		// --- boundary ownership: knot -> later segment; 2pi -> last ------
		_, pKnot := tcPost(t, c, h, "/pose", `{"theta":1.5707963267948966}`)
		c.Check(pKnot["segmentId"] == "raised", "theta=pi/2 boundary belongs to later segment 'raised', got %v", pKnot["segmentId"])
		_, pEnd := tcPost(t, c, h, "/pose", `{"theta":6.283185307179586}`)
		c.Check(pEnd["segmentId"] == "returned", "theta=2pi belongs to last segment 'returned', got %v", pEnd["segmentId"])
		_, pZero := tcPost(t, c, h, "/pose", `{"theta":0}`)
		c.Check(pZero["segmentId"] == "start", "theta=0 belongs to first segment")

		// --- analyze grid union: 0, j*step<2pi, knots, 2pi ---------------
		code, an := tcPost(t, c, h, "/analyze", `{"displayStep":0.02}`)
		c.Check(code == 200, "analyze status %d", code)
		samples := tcArr(an["samples"])
		c.Check(len(samples) > 100, "fine grid has many samples, got %d", len(samples))
		prev := -1.0
		mono := true
		for _, s := range samples {
			th := tcNum(tcMap(s)["theta"])
			if th < prev-1e-12 {
				mono = false
			}
			prev = th
		}
		c.Check(mono, "sample angles strictly/non-decreasing")
		c.Check(tcNum(tcMap(samples[0])["theta"]) == 0, "grid starts at 0")
		c.Check(math.Abs(tcNum(tcMap(samples[len(samples)-1])["theta"])-TwoPi) < 1e-12, "grid ends at 2pi")
		proj := fixtureMap(t)
		for _, k := range tcArr(proj["knots"]) {
			kt := tcNum(tcMap(k)["theta"])
			hit := false
			for _, s := range samples {
				if math.Abs(tcNum(tcMap(s)["theta"])-kt) <= 1e-10 {
					hit = true
					break
				}
			}
			c.Check(hit, "grid retains knot angle %.12g", kt)
		}
		// Every sample is a real pose with finite profile.
		for _, s := range samples[:minInt(10, len(samples))] {
			pm := tcMap(s)
			pr := tcArr(pm["profile"])
			c.Check(finite(tcNum(pr[0])) && finite(tcNum(pr[1])), "sample profile finite")
		}
		// Segment stats are present for the page highlighting.
		segs := tcArr(an["segments"])
		c.Check(len(segs) == 3, "three fixture segments reported, got %d", len(segs))

		// --- export: closed SVG + points, same contour as the grid poses --
		code, ex := tcPost(t, c, h, "/export", `{"step":0.2}`)
		c.Check(code == 200, "export status %d", code)
		pts := tcArr(ex["points"])
		c.Check(len(pts) >= 30, "export has >=30 points at step 0.2, got %d", len(pts))
		p0 := tcArr(pts[0])
		pN := tcArr(pts[len(pts)-1])
		c.Check(math.Abs(tcNum(p0[0])-tcNum(pN[0])) < 1e-8 && math.Abs(tcNum(p0[1])-tcNum(pN[1])) < 1e-8,
			"export points are closed (first~last within 1e-8)")
		svgStr, _ := ex["svg"].(string)
		c.Check(strings.Contains(svgStr, "<svg") && strings.Contains(svgStr, "<path") && strings.Contains(svgStr, " Z"),
			"export SVG is standalone with a closed path")
		// Points must equal true P on the CONTRACT grid (cross-check the
		// internal grid builder and evaluator against the HTTP payload).
		p, perr := ParseProject(DefaultScenario)
		c.Check(perr == nil, "parse fixture for grid cross-check")
		if perr == nil {
			grid := AngleGrid(0.2, p)
			mm, merr := ParseAndBuild(DefaultScenario)
			c.Check(merr == nil, "rebuild fixture for export cross-check")
			c.Check(len(grid) == len(pts), "export point count matches grid %d vs %d", len(grid), len(pts))
			for i, t := range grid {
				if merr == nil {
					gg := mm.EvaluateAt(t)
					pp := tcArr(pts[i])
					c.Check(math.Abs(tcNum(pp[0])-gg.Profile[0]) < 1e-12 && math.Abs(tcNum(pp[1])-gg.Profile[1]) < 1e-12,
						"export point %d at theta %.6g is the true P", i, t)
				}
				if i > 5 {
					break
				}
			}
		}

		// --- changing a knot interval rebuilds derivatives in real radians
		edited := fixtureMap(t)
		ks := tcArr(edited["knots"])
		tcMap(ks[1])["theta"] = math.Pi / 3 // was pi/2; interval 0..pi/3 now
		code, upd := tcPost(t, c, h, "/project", marshalMap(t, edited))
		c.Check(code == 200 && tcNum(upd["version"]) == 2, "interval edit accepted -> version 2, code=%d", code)
		code, _ = tcPost(t, c, h, "/pose", `{"theta":1.0471975511965976}`) // pi/3 = the moved knot
		c.Check(code == 200, "pose at moved knot status %d", code)
		code, mid := tcPost(t, c, h, "/pose", `{"theta":0.5235987755982988}`) // pi/6 midpoint of 0..pi/3
		c.Check(code == 200, "pose at new midpoint status %d", code)
		c.Check(math.Abs(tcNum(mid["lift"])-2) < 1e-7, "new interval midpoint lift still 2 (shape preserved in u)")
		c.Check(math.Abs(tcNum(mid["d1"])-(22.5/math.Pi)) < 1e-7,
			"derivative rescaled by the REAL interval h=pi/3: d1=22.5/pi, got %.9g", tcNum(mid["d1"]))
		c.Check(math.Abs(tcNum(mid["d1"])-(15/math.Pi)) > 1e-6,
			"old pi/2 scaling 15/pi must NOT survive the interval change")

		// --- save full JSON and reopen on a fresh handler ----------------
		code, getEnv, _ := tcRequest(t, h, http.MethodGet, "/project", "")
		c.Check(code == 200 && tcNum(getEnv["version"]) == 2, "GET project after edit version 2")
		savedProject := tcMap(getEnv["project"])
		savedBytes, _ := json.Marshal(savedProject)
		h2 := NewHandler(savedBytes)
		code, env2, _ := tcRequest(t, h2, http.MethodGet, "/project", "")
		c.Check(code == 200 && tcNum(env2["version"]) == 1, "reimported JSON starts a new project at version 1")
		for _, th := range []float64{0, math.Pi / 6, math.Pi / 3, 1.234, math.Pi, 4.2, TwoPi} {
			body := `{"theta":` + jsonNumber(th) + `}`
			_, pa := tcPost(t, c, h, "/pose", body)
			_, pb := tcPost(t, c, h2, "/pose", body)
			c.Check(math.Abs(tcNum(pa["lift"])-tcNum(pb["lift"])) < 1e-12 &&
				math.Abs(tcNum(pa["d1"])-tcNum(pb["d1"])) < 1e-12 &&
				math.Abs(tcNum(pa["d2"])-tcNum(pb["d2"])) < 1e-12 &&
				math.Abs(tcNum(tcArr(pa["profile"])[0])-tcNum(tcArr(pb["profile"])[0])) < 1e-12,
				"saved/reopened motion identical at theta=%.6f", th)
		}
		c.Check(tcNum(tcMap(env2["project"])["baseRadius"]) == 10 &&
			tcNum(tcMap(env2["project"])["rollerRadius"]) == 2, "geometry parameters survive save/reopen")

		// --- the whole {version,project} envelope is also importable -------
		envelope := map[string]any{"version": 99, "project": savedProject}
		code, envPost := tcPost(t, c, h2, "/project", marshalMap(t, envelope))
		c.Check(code == 200 && tcNum(envPost["version"]) == 2, "envelope re-import replaces and increments version to 2")

		// --- page and static entry are served by the handler ---------------
		code, _, pageRaw := tcRequest(t, h, http.MethodGet, "/", "")
		c.Check(code == 200 && strings.Contains(string(pageRaw), "camSvg") && strings.Contains(string(pageRaw), "凸轮"),
			"interactive page served at / with cam SVG and Chinese UI")
		code, _, _ = tcRequest(t, h, http.MethodGet, "/index.html", "")
		c.Check(code == 200, "/index.html served")
		code, _, _ = tcRequest(t, h, http.MethodGet, "/no-such-path", "")
		c.Check(code == 404, "unknown path 404, got %d", code)
		// GET on a POST-only API path is absorbed by the GET page catch-all,
		// which reports unknown routes as 404 (never serves the app shell for
		// an API path); wrong method on the exact /input entry yields 405.
		code, _, _ = tcRequest(t, h, http.MethodGet, "/pose", "")
		c.Check(code == 404, "GET /pose hits the page catch-all -> 404, got %d", code)
		code, _, _ = tcRequest(t, h, http.MethodPost, "/input", `{}`)
		c.Check(code == 405, "POST on read-only /input -> 405, got %d", code)
	})
}

func minInt(a, b int) int {
	if a < b {
		return a
	}
	return b
}

func jsonNumber(v float64) string {
	b, _ := json.Marshal(v)
	return string(b)
}

// ---------------------------------------------------------------------------
// TestTaskFailure — every invalid revision is rejected with structured error,
// the valid project and version are retained, and no half-progress occurs.
// ---------------------------------------------------------------------------

func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := NewHandler(DefaultScenario)

		// Malformed JSON.
		code, bad := tcPost(t, c, h, "/project", `{not json`)
		c.Check(code == 422, "malformed JSON -> 422, got %d", code)
		c.Check(tcMap(bad["error"])["code"] != nil, "error.code present")

		// Field-domain violations, each locating the path.
		badCases := []struct {
			name string
			mut  func(map[string]any)
			code string
			path string
		}{
			{"rollerRadius negative", func(m map[string]any) { m["rollerRadius"] = -1.0 }, "validation.rollerRadius", "rollerRadius"},
			{"rollerRadius too small", func(m map[string]any) { m["rollerRadius"] = 0.001 }, "validation.rollerRadius", "rollerRadius"},
			{"rollerRadius too large", func(m map[string]any) { m["rollerRadius"] = 1001.0 }, "validation.rollerRadius", "rollerRadius"},
			{"baseRadius zero", func(m map[string]any) { m["baseRadius"] = 0.0 }, "validation.baseRadius", "baseRadius"},
			{"baseRadius too large", func(m map[string]any) { m["baseRadius"] = 20000.0 }, "validation.baseRadius", "baseRadius"},
			{"offset at bound", func(m map[string]any) { m["offset"] = 12.0 }, "validation.offset", "offset"},
			{"offset too large", func(m map[string]any) { m["offset"] = 999.0 }, "validation.offset", "offset"},
			{"pressureLimit equals pi/2", func(m map[string]any) { m["pressureLimit"] = math.Pi / 2 }, "validation.pressureLimit", "pressureLimit"},
			{"pressureLimit negative", func(m map[string]any) { m["pressureLimit"] = -0.2 }, "validation.pressureLimit", "pressureLimit"},
			{"only one knot", func(m map[string]any) { m["knots"] = []any{tcArr(m["knots"])[0]} }, "validation.knots", "knots"},
			{"duplicate ids", func(m map[string]any) {
				ks := tcArr(m["knots"])
				tcMap(ks[1])["id"] = tcMap(ks[0])["id"]
			}, "validation.knotId", "knots[1].id"},
			{"empty id", func(m map[string]any) { tcMap(tcArr(m["knots"])[0])["id"] = "" }, "validation.knotId", "knots[0].id"},
			{"first theta nonzero", func(m map[string]any) { tcMap(tcArr(m["knots"])[0])["theta"] = 0.5 }, "validation.theta", "knots[0].theta"},
			{"last theta not 2pi", func(m map[string]any) { tcMap(tcArr(m["knots"])[len(tcArr(m["knots"]))-1])["theta"] = 6.0 }, "validation.theta", "knots[3].theta"},
			{"non-increasing theta", func(m map[string]any) { tcMap(tcArr(m["knots"])[2])["theta"] = 1.0 }, "validation.theta", "knots[2].theta"},
			{"gap below 0.001", func(m map[string]any) { tcMap(tcArr(m["knots"])[1])["theta"] = 0.0005 }, "validation.theta", "knots[1].theta"},
			{"negative node lift", func(m map[string]any) { tcMap(tcArr(m["knots"])[1])["lift"] = -0.01 }, "validation.lift", "knots[1].lift"},
			{"lift above 1000", func(m map[string]any) { tcMap(tcArr(m["knots"])[1])["lift"] = 1001.0 }, "validation.lift", "knots[1].lift"},
			{"d1 out of range", func(m map[string]any) { tcMap(tcArr(m["knots"])[1])["d1"] = 1001.0 }, "validation.d1", "knots[1].d1"},
			{"d2 out of range", func(m map[string]any) { tcMap(tcArr(m["knots"])[1])["d2"] = -10001.0 }, "validation.d2", "knots[1].d2"},
			{"seam mismatch", func(m map[string]any) { tcMap(tcArr(m["knots"])[3])["lift"] = 1.0 }, "project.seam_mismatch", "knots"},
		}
		for _, bc := range badCases {
			proj := fixtureMap(t)
			bc.mut(proj)
			code, resp := tcPost(t, c, h, "/project", marshalMap(t, proj))
			er := tcMap(resp["error"])
			c.Check(code == 422, "%s -> 422 (got %d body=%v)", bc.name, code, resp)
			c.Check(er["code"] == bc.code, "%s error.code=%s want %s (got %v)", bc.name, er["code"], bc.code, er["code"])
			c.Check(er["path"] == bc.path, "%s error.path=%q want %q", bc.name, er["path"], bc.path)
		}

		// 33 knots -> count rejection (build a valid-ish dense list).
		dense := fixtureMap(t)
		dk := make([]any, 0, 33)
		for i := 0; i < 33; i++ {
			dk = append(dk, map[string]any{
				"id":    "k" + string(rune('a'+i%26)) + string(rune('0'+i/26)),
				"theta": float64(i) * TwoPi / 32, "lift": 0.0, "d1": 0.0, "d2": 0.0,
			})
		}
		dense["knots"] = dk
		code, resp := tcPost(t, c, h, "/project", marshalMap(t, dense))
		c.Check(code == 422 && tcMap(resp["error"])["code"] == "validation.knots", "33 knots rejected")

		// --- internal negative lift despite non-negative node lifts -------
		neg := map[string]any{
			"baseRadius": 10.0, "rollerRadius": 2.0, "offset": 0.0, "pressureLimit": 0.45,
			"knots": []any{
				map[string]any{"id": "hidden-dip", "theta": 0.0, "lift": 0.0, "d1": 10.0, "d2": 0.0},
				map[string]any{"id": "cycle-end", "theta": 2 * math.Pi, "lift": 0.0, "d1": 10.0, "d2": 0.0},
			},
		}
		code, nresp := tcPost(t, c, h, "/project", marshalMap(t, neg))
		nerr := tcMap(nresp["error"])
		c.Check(code == 422, "internally negative segment -> 422, got %d", code)
		c.Check(nerr["code"] == "motion.negative_lift", "negative-lift code, got %v", nerr["code"])
		c.Check(nerr["segmentId"] == "hidden-dip", "error carries segmentId of the bad start knot, got %v", nerr["segmentId"])
		c.Check(tcNum(nerr["theta"]) > math.Pi && tcNum(nerr["theta"]) < TwoPi,
			"error locates the internal dip angle %.4f", tcNum(nerr["theta"]))
		c.Check(tcNum(nerr["value"]) < 0, "error reports negative value %.6g", tcNum(nerr["value"]))

		// --- version atomicity: valid edit -> 2; failures never advance ----
		edited := fixtureMap(t)
		tcMap(tcArr(edited["knots"])[1])["theta"] = math.Pi / 3
		code, ok2 := tcPost(t, c, h, "/project", marshalMap(t, edited))
		c.Check(code == 200 && tcNum(ok2["version"]) == 2, "valid edit advances to version 2")

		badRadius := fixtureMap(t)
		badRadius["rollerRadius"] = -1
		code, _ = tcPost(t, c, h, "/project", marshalMap(t, badRadius))
		c.Check(code == 422, "bad radius after valid edit rejected")
		_, getEnv, _ := tcRequest(t, h, http.MethodGet, "/project", "")
		c.Check(tcNum(getEnv["version"]) == 2, "failed revision did not advance version (still 2)")
		kept := tcMap(getEnv["project"])
		c.Check(tcNum(kept["rollerRadius"]) == 2, "old valid geometry retained (rollerRadius=2)")
		c.Check(math.Abs(tcNum(tcMap(tcArr(kept["knots"])[1])["theta"])-math.Pi/3) < 1e-12,
			"old valid knot interval retained")
		_, keptPose := tcPost(t, c, h, "/pose", `{"theta":0.5235987755982988}`)
		c.Check(math.Abs(tcNum(keptPose["d1"])-(22.5/math.Pi)) < 1e-7,
			"retained valid project still serves rebuilt derivative")

		// The negative-lift draft must also not replace the good project.
		code, _ = tcPost(t, c, h, "/project", marshalMap(t, neg))
		c.Check(code == 422, "negative-lift draft rejected on retained handler")
		_, getEnv2, _ := tcRequest(t, h, http.MethodGet, "/project", "")
		c.Check(tcNum(getEnv2["version"]) == 2, "version still 2 after negative-lift rejection")

		// --- endpoint parameter validation on other endpoints -------------
		for _, body := range []string{`{"theta":-0.1}`, `{"theta":7}`, `{"theta":NaN}`, `{}`} {
			code, pr := tcPost(t, c, h, "/pose", body)
			c.Check(code == 422, "pose bad body %s -> 422 (got %d)", body, code)
			c.Check(tcMap(pr["error"])["code"] != nil, "pose error has code for %s", body)
		}
		for _, body := range []string{`{"displayStep":0.0001}`, `{"displayStep":2}`, `{}`} {
			// {} is valid (default); only the first two must fail.
			if body == `{}` {
				continue
			}
			code, ar := tcPost(t, c, h, "/analyze", body)
			c.Check(code == 422, "analyze bad step %s -> 422 (got %d)", body, code)
			_ = ar
		}
		code, er := tcPost(t, c, h, "/export", `{"step":0}`)
		c.Check(code == 422 && tcMap(er["error"])["code"] == "request.step_invalid", "export step=0 rejected")
		code, _ = tcPost(t, c, h, "/export", `{"step":1.5}`)
		c.Check(code == 422, "export step=1.5 rejected")

		// --- handler with an unusable initial input still constructs -------
		badInit := NewHandler([]byte(`{"baseRadius":0}`))
		code, _, _ = tcRequest(t, badInit, http.MethodGet, "/project", "")
		c.Check(code == 422, "invalid NewHandler input surfaces 422 on GET /project, got %d", code)
		// A valid POST can recover the handler (its version starts at 0).
		code, rec := tcPost(t, c, badInit, "/project", marshalMap(t, fixtureMap(t)))
		c.Check(code == 200 && tcNum(rec["version"]) == 1, "handler recovers via valid POST (version -> 1)")
	})
}
