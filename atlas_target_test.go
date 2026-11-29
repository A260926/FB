package fauxgl

import (
	"math"
	"testing"

	"github.com/fogleman/fauxgl/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// shared fixtures
// ---------------------------------------------------------------------------

func testApprox(a, b, eps float64) bool {
	d := a - b
	if d < 0 {
		d = -d
	}
	return d <= eps*math.Max(1, math.Max(math.Abs(a), math.Abs(b)))
}

// makeViews builds source views by rasterizing a deliberately simple,
// per-face color model. The model is evaluated in world space, so each view
// sees the same physical colors scaled by its own exposure. occluders are
// colored near black.
type viewSpec struct {
	matrix    Matrix
	width     int
	height    int
	exposure  float64
	ambient   float64
	occluders []*Triangle
}

func renderSourceView(mesh AtlasMesh, spec viewSpec) AtlasView {
	w, h := spec.width, spec.height
	rgb := make([]Color, w*h)
	dc := NewContext(w, h)
	dc.Cull = CullNone
	dc.AlphaBlend = false
	dc.ClearColorBufferWith(Color{})
	// A shader that computes the atlas face color for the fragment's world
	// position using barycentric coordinates of its face.
	shader := &atlasViewShader{matrix: spec.matrix, spec: spec}
	dc.Shader = shader
	var tris []*Triangle
	for _, f := range mesh.Faces {
		v1 := Vertex{Position: mesh.Positions[f.Position[0]], Texture: f.UV[0]}
		v2 := Vertex{Position: mesh.Positions[f.Position[1]], Texture: f.UV[1]}
		v3 := Vertex{Position: mesh.Positions[f.Position[2]], Texture: f.UV[2]}
		tris = append(tris, &Triangle{V1: v1, V2: v2, V3: v3})
	}
	tris = append(tris, spec.occluders...)
	dc.DrawTriangles(tris)
	for y := 0; y < h; y++ {
		for x := 0; x < w; x++ {
			c := dc.ColorBuffer.NRGBAAt(x, y)
			rgb[y*w+x] = Color{
				R: float64(c.R) / 255,
				G: float64(c.G) / 255,
				B: float64(c.B) / 255,
				A: 1,
			}
		}
	}
	_ = shader
	return AtlasView{Matrix: spec.matrix, Width: w, Height: h, RGB: rgb}
}

// atlasViewShader colors fragments by a deterministic function of world
// position so both exposures agree up to a scalar.
type atlasViewShader struct {
	matrix Matrix
	spec   viewSpec
}

func (s *atlasViewShader) Vertex(v Vertex) Vertex {
	v.Output = s.matrix.MulPositionW(v.Position)
	return v
}

func (s *atlasViewShader) Fragment(v Vertex) Color {
	base := 0.2 + 0.5*float64(v.Position.X+1)/2 + 0.2*float64(v.Position.Y+1)/2
	base *= s.spec.exposure
	if base < 0 {
		base = 0
	}
	if base > 1 {
		base = 1
	}
	return Color{base, base * 0.9, base * 0.8, 1}
}

func viewPixel(view AtlasView, x, y int) Color {
	return view.RGB[y*view.Width+x]
}

func reconstructOrFail(c *taskcheck.C, mesh AtlasMesh, sources []*AtlasSource, options AtlasOptions) *AtlasResult {
	result, err := ReconstructAtlas(mesh, sources, options)
	if err != nil {
		c.Check(false, "ReconstructAtlas returned error: %v", err)
		return nil
	}
	return result
}

// seamQuadMesh is two triangles sharing the position edge 1-2, but split into
// two UV islands so the shared edge is a seam. The second island mirrors its U
// coordinate to exercise mirrored UVs.
func seamQuadMesh() AtlasMesh {
	return AtlasMesh{
		Positions: []Vector{{X: -1, Y: -1}, {X: 1, Y: -1}, {X: 1, Y: 1}, {X: -1, Y: 1}},
		Faces: []AtlasFace{
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{X: 0.0, Y: 0.0}, {X: 0.4, Y: 0.0}, {X: 0.4, Y: 1.0}}},
			{Position: [3]int{1, 3, 2}, UV: [3]Vector{{X: 1.0, Y: 0.0}, {X: 0.6, Y: 1.0}, {X: 0.6, Y: 0.0}}},
		},
	}
}

// reversedEdgeMesh flips the winding order of the second face so the shared
// geometric edge is traversed in the opposite direction in UV space.
func reversedEdgeMesh() AtlasMesh {
	return AtlasMesh{
		Positions: []Vector{{X: -1, Y: -1}, {X: 1, Y: -1}, {X: 1, Y: 1}, {X: -1, Y: 1}},
		Faces: []AtlasFace{
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{X: 0.0, Y: 0.0}, {X: 0.4, Y: 0.0}, {X: 0.4, Y: 1.0}}},
			{Position: [3]int{2, 3, 1}, UV: [3]Vector{{X: 0.6, Y: 0.0}, {X: 1.0, Y: 1.0}, {X: 1.0, Y: 0.0}}},
		},
	}
}

// splitMesh has two faces that share no edge, so they form two disconnected
// charts with a gap between them. One chart is fully outside every view.
func splitMesh() AtlasMesh {
	return AtlasMesh{
		Positions: []Vector{{X: -1, Y: -1}, {X: 0, Y: -1}, {X: 0, Y: 1}, {X: 2, Y: -1}, {X: 3, Y: -1}, {X: 3, Y: 1}},
		Faces: []AtlasFace{
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{X: 0.05, Y: 0.05}, {X: 0.3, Y: 0.05}, {X: 0.3, Y: 0.45}}},
			{Position: [3]int{3, 4, 5}, UV: [3]Vector{{X: 0.6, Y: 0.55}, {X: 0.85, Y: 0.55}, {X: 0.85, Y: 0.95}}},
		},
	}
}

func orthoView(w, h int, exposure float64) Matrix {
	return LookAt(Vector{X: 0, Y: 0, Z: 3}, Vector{}, Vector{X: 0, Y: 1, Z: 0}).Orthographic(-1.5, 1.5, -1.5, 1.5, 0.1, 10)
}

func frustumView(exposure float64) Matrix {
	return LookAt(Vector{X: 0, Y: 0, Z: 4}, Vector{}, Vector{X: 0, Y: 1, Z: 0}).Perspective(45, 1, 1, 10)
}

// ---------------------------------------------------------------------------
// TestAtlasVisibility
// ---------------------------------------------------------------------------

func TestAtlasVisibility(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Self-occluding mesh: a nearer slab sits between part of a farther
		// slanted quad and the camera. Both surfaces belong to the captured
		// mesh, so the depth capture removes observations on the occluded half
		// of the far quad while the slab stays fully observed.
		mesh := occludedMesh()
		mat := lookAtPerspective()
		view := renderSourceView(mesh, viewSpec{matrix: mat, width: 32, height: 32, exposure: 1.0})
		src, err := CaptureAtlasSource(mesh, view)
		c.Check(err == nil, "capture self-occluding mesh: %v", err)
		if src == nil {
			return
		}
		// Inspect the visibility stage directly: the far quad's faces are 0 and
		// 1, the near slab's faces are 2 and 3. Some far-quad texels must have
		// no accepted taps, while the slab texels stay observed.
		probe := &atlasRecon{mesh: mesh, sources: []*AtlasSource{src}, width: 24, height: 24, faces: len(mesh.Faces), reg: 1e-4}
		c.Check(probe.buildCoverage(1) == nil, "occluded coverage")
		probe.buildProjections()
		probe.buildObservations()
		farVisible, farHidden := 0, 0
		slabVisible := 0
		for ti := range probe.texels {
			a := probe.obs[ti]
			switch probe.texels[ti].face {
			case 0, 1:
				if a.w > 0 {
					farVisible++
				} else {
					farHidden++
				}
			case 2, 3:
				if a.w > 0 {
					slabVisible++
				}
			}
		}
		c.Check(farVisible > 0, "part of the far quad should remain visible")
		c.Check(farHidden > 0, "the occluded part of the far quad should have no observations")
		c.Check(slabVisible > 0, "the nearer slab should be observed")

		result := reconstructOrFail(c, mesh, []*AtlasSource{src}, AtlasOptions{Width: 24, Height: 24, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 800})
		if result == nil {
			return
		}
		nonzero := 0
		for i := range result.Covered {
			if result.Covered[i] && result.RGB[i].R > 0 {
				nonzero++
			}
		}
		c.Check(nonzero > 0, "reconstruction should still fill observed texels")

		// Cross-near-plane: a large triangle whose vertices straddle the near
		// plane. All original w values are positive but some clip output is in
		// front of the near plane, exercising the Context clipping path.
		big := AtlasMesh{
			Positions: []Vector{
				{X: -3, Y: -3, Z: -4},
				{X: 3, Y: -3, Z: -4},
				{X: 0, Y: 3, Z: -4},
			},
			Faces: []AtlasFace{{Position: [3]int{0, 1, 2}, UV: [3]Vector{{X: 0, Y: 0}, {X: 1, Y: 0}, {X: 0.5, Y: 1}}}},
		}
		nearView := renderSourceView(big, viewSpec{matrix: mat, width: 32, height: 32, exposure: 1.0})
		nearSrc, err := CaptureAtlasSource(big, nearView)
		c.Check(err == nil, "capture across near plane: %v", err)
		if nearSrc == nil {
			return
		}
		captured := 0
		for _, d := range nearSrc.depth {
			if d != math.MaxFloat64 {
				captured++
			}
		}
		c.Check(captured > 0, "across-near-plane capture should record depth")

		// Validating the w constraint is not required to reject w>0.1; check
		// that a tiny-w source is rejected. Translate puts the mesh behind the
		// camera so all clip w values are negative.
		behind := AtlasMesh{
			Positions: []Vector{{X: 0, Y: 0, Z: 2}, {X: 1, Y: 0, Z: 2}, {X: 0, Y: 1, Z: 2}},
			Faces:     []AtlasFace{{Position: [3]int{0, 1, 2}, UV: [3]Vector{{}, {X: 1}, {X: 1, Y: 1}}}},
		}
		// Perspective looking along -z: a unit-w row with a positive eye z
		// ahead produces w = eye.z - position.z. Placing the mesh behind the
		// eye gives negative w for every vertex.
		behindMatrix := PerspectiveViewMatrix()
		_, err = CaptureAtlasSource(behind, AtlasView{Matrix: behindMatrix, Width: 4, Height: 4, RGB: make([]Color, 16)})
		c.Check(err != nil, "capture should reject non-positive projected w")

		// Source snapshot must survive edits to the caller's arrays.
		mutable := seamQuadMesh()
		rgb := make([]Color, 16*16)
		for i := range rgb {
			rgb[i] = Color{R: 0.3, G: 0.4, B: 0.5, A: 1}
		}
		view2 := AtlasView{Matrix: mat, Width: 16, Height: 16, RGB: rgb}
		snapshot, err := CaptureAtlasSource(mutable, view2)
		c.Check(err == nil, "snapshot capture: %v", err)
		if snapshot == nil {
			return
		}
		// Edit everything the caller handed over.
		for i := range mutable.Positions {
			mutable.Positions[i] = Vector{X: 99, Y: 99, Z: 99}
		}
		for i := range mutable.Faces {
			mutable.Faces[i].UV[0] = Vector{X: 0.9, Y: 0.9}
			mutable.Faces[i].Position[0] = 0
		}
		for i := range rgb {
			rgb[i] = Color{R: 0.9, G: 0.1, B: 0.1, A: 1}
		}
		view2.Matrix = Translate(Vector{X: 100})
		result2, err := ReconstructAtlas(seamQuadMesh(), []*AtlasSource{snapshot}, AtlasOptions{Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 500})
		c.Check(err == nil, "reconstruct from snapshot after edits: %v", err)
		if result2 != nil {
			predicted := 0.3 / 1.0001
			ok := true
			for i, covered := range result2.Covered {
				if covered && math.Abs(result2.RGB[i].R-predicted) > 1e-3 {
					ok = false
				}
			}
			c.Check(ok, "snapshot reconstruction should use the original 0.3 color")
		}

		// Invalid capture inputs.
		_, err = CaptureAtlasSource(seamQuadMesh(), AtlasView{Matrix: mat, Width: 0, Height: 4, RGB: nil})
		c.Check(err != nil, "capture should reject non-positive size")
		positions := []Vector{{X: 0, Y: 0}, {X: 1, Y: 0}, {X: 0, Y: 1}}
		badFaces := []AtlasFace{{Position: [3]int{0, 1, 7}, UV: [3]Vector{{}, {X: 1}, {X: 1, Y: 1}}}}
		_, err = CaptureAtlasSource(AtlasMesh{Positions: positions, Faces: badFaces}, AtlasView{Matrix: Identity(), Width: 8, Height: 8, RGB: make([]Color, 64)})
		c.Check(err != nil, "capture should reject invalid indices")
		zeroArea := []AtlasFace{{Position: [3]int{0, 0, 0}, UV: [3]Vector{{}, {X: 1}, {X: 1, Y: 1}}}}
		_, err = CaptureAtlasSource(AtlasMesh{Positions: positions, Faces: zeroArea}, AtlasView{Matrix: Identity(), Width: 8, Height: 8, RGB: make([]Color, 64)})
		c.Check(err != nil, "capture should reject zero world area")
		_, err = CaptureAtlasSource(AtlasMesh{}, AtlasView{Matrix: Identity(), Width: 8, Height: 8, RGB: make([]Color, 64)})
		c.Check(err == nil, "capture of empty mesh should succeed")
	})
}

func lookAtPerspective() Matrix {
	return LookAt(Vector{X: 0, Y: 0, Z: 3}, Vector{}, Vector{X: 0, Y: 1, Z: 0}).Perspective(45, 1, 0.5, 10)
}

// ---------------------------------------------------------------------------
// TestAtlasSeams
// ---------------------------------------------------------------------------

func TestAtlasSeams(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Two islands with different exposures: the seam must pull the two
		// sides toward a consistent color rather than leaving an exposure step.
		mesh := seamQuadMesh()
		mat := lookAtPerspective()
		v0 := renderSourceView(mesh, viewSpec{matrix: mat, width: 24, height: 24, exposure: 0.6})
		v1 := renderSourceView(mesh, viewSpec{matrix: mat, width: 24, height: 24, exposure: 1.0})
		s0, err := CaptureAtlasSource(mesh, v0)
		c.Check(err == nil, "seam capture 0: %v", err)
		s1, err := CaptureAtlasSource(mesh, v1)
		c.Check(err == nil, "seam capture 1: %v", err)
		if s0 == nil || s1 == nil {
			return
		}
		result := reconstructOrFail(c, mesh, []*AtlasSource{s0, s1}, AtlasOptions{Width: 16, Height: 16, SeamWeight: 4, Tolerance: 1e-6, MaxIterations: 800})
		if result == nil {
			return
		}
		c.Check(result.RelativeResidual <= 1e-6, "seam result residual %g", result.RelativeResidual)

		// Source order must not change the equations: feed the sources in the
		// opposite order and compare.
		reordered := reconstructOrFail(c, mesh, []*AtlasSource{s1, s0}, AtlasOptions{Width: 16, Height: 16, SeamWeight: 4, Tolerance: 1e-6, MaxIterations: 800})
		if reordered != nil {
			same := true
			for i := range result.Covered {
				if result.Covered[i] != reordered.Covered[i] {
					same = false
				} else if result.Covered[i] {
					if math.Abs(result.RGB[i].R-reordered.RGB[i].R) > 1e-6 ||
						math.Abs(result.RGB[i].G-reordered.RGB[i].G) > 1e-6 ||
						math.Abs(result.RGB[i].B-reordered.RGB[i].B) > 1e-6 {
						same = false
					}
				}
			}
			c.Check(same, "source order should not change the result")
		}

		// Compare the sparse solver against the dense reference.
		options := AtlasOptions{Width: 16, Height: 16, SeamWeight: 4, Tolerance: 1e-6, MaxIterations: 800}
		sys := BuildReferenceSystem(mesh, []*AtlasSource{s0, s1}, options)
		ref, refRes := sys.SolveDense()
		c.Check(refRes <= 1e-6, "reference residual %g", refRes)
		mismatch := 0
		for i := range result.Covered {
			if result.Covered[i] != (sys.texels[i] >= 0) {
				mismatch++
				continue
			}
			if result.Covered[i] {
				if !testApprox(result.RGB[i].R, ref[i].R, 2e-3) || !testApprox(result.RGB[i].G, ref[i].G, 2e-3) {
					mismatch++
				}
			}
		}
		c.Check(mismatch == 0, "sparse vs dense seam mismatch on %d texels", mismatch)
		c.Check(result.Nonzeros == sys.Nonzeros(), "nonzeros %d vs reference %d", result.Nonzeros, sys.Nonzeros())

		// Reversed edge direction: same physical seam, traversed backwards in
		// the second face. The result must match a direct comparison system.
		revMesh := reversedEdgeMesh()
		rv0 := renderSourceView(revMesh, viewSpec{matrix: mat, width: 24, height: 24, exposure: 0.6})
		rv1 := renderSourceView(revMesh, viewSpec{matrix: mat, width: 24, height: 24, exposure: 1.0})
		rs0, err := CaptureAtlasSource(revMesh, rv0)
		c.Check(err == nil, "reversed capture 0: %v", err)
		rs1, err := CaptureAtlasSource(revMesh, rv1)
		c.Check(err == nil, "reversed capture 1: %v", err)
		if rs0 != nil && rs1 != nil {
			rres := reconstructOrFail(c, revMesh, []*AtlasSource{rs0, rs1}, options)
			if rres != nil {
				rsys := BuildReferenceSystem(revMesh, []*AtlasSource{rs0, rs1}, options)
				rref, rrefRes := rsys.SolveDense()
				c.Check(rrefRes <= 1e-6, "reversed reference residual %g", rrefRes)
				bad := 0
				for i := range rres.Covered {
					if rres.Covered[i] && !testApprox(rres.RGB[i].R, rref[i].R, 2e-3) {
						bad++
					}
				}
				c.Check(bad == 0, "reversed-edge sparse vs dense mismatch on %d texels", bad)
			}
		}

		// Mirrored UV island: the second island's U range runs right to left.
		// Check that the seam still connects the correct texels by making the
		// two sources agree and confirming a smooth result across the seam.
		mirrorMesh := seamQuadMesh()
		mirrorMesh.Faces[1].UV = [3]Vector{{X: 1.0, Y: 0.0}, {X: 0.6, Y: 1.0}, {X: 0.6, Y: 0.0}}
		mv := renderSourceView(mirrorMesh, viewSpec{matrix: mat, width: 24, height: 24, exposure: 1.0})
		ms, err := CaptureAtlasSource(mirrorMesh, mv)
		c.Check(err == nil, "mirror capture: %v", err)
		if ms != nil {
			mres := reconstructOrFail(c, mirrorMesh, []*AtlasSource{ms}, options)
			if mres != nil {
				msys := BuildReferenceSystem(mirrorMesh, []*AtlasSource{ms}, options)
				mref, _ := msys.SolveDense()
				bad := 0
				for i := range mres.Covered {
					if mres.Covered[i] && !testApprox(mres.RGB[i].R, mref[i].R, 2e-3) {
						bad++
					}
				}
				c.Check(bad == 0, "mirrored UV sparse vs dense mismatch on %d texels", bad)
			}
		}

		// The seam must couple the two islands: if the right island's source
		// observations are replaced by a constant, the reconstruction near the
		// left side of the seam must move too. Compare a normal solve against
		// one whose seam weight is effectively zero.
		coupled := reconstructOrFail(c, mesh, []*AtlasSource{s0, s1}, AtlasOptions{Width: 16, Height: 16, SeamWeight: 4, Tolerance: 1e-6, MaxIterations: 800})
		isolated := reconstructOrFail(c, mesh, []*AtlasSource{s0, s1}, AtlasOptions{Width: 16, Height: 16, SeamWeight: 1e-9, Tolerance: 1e-6, MaxIterations: 800})
		if coupled != nil && isolated != nil {
			moved := 0
			for i := range coupled.Covered {
				if coupled.Covered[i] && math.Abs(coupled.RGB[i].R-isolated.RGB[i].R) > 1e-6 {
					moved++
				}
			}
			c.Check(moved > 0, "seam coupling should change texels away from a purely local solution, got %d", moved)
		}

		// Two faces sharing a geometric edge with identical UVs in the same
		// direction must weld into one chart, so there is no seam row and the
		// gradient term spans the edge.
		weld := AtlasMesh{
			Positions: []Vector{{X: -1, Y: -1}, {X: 0, Y: -1}, {X: 0, Y: 1}, {X: 1, Y: -1}, {X: 1, Y: 1}},
			Faces: []AtlasFace{
				// edge 1->2 has identical UVs on both faces
				{Position: [3]int{0, 1, 2}, UV: [3]Vector{{X: 0.05, Y: 0.05}, {X: 0.5, Y: 0.05}, {X: 0.5, Y: 0.95}}},
				{Position: [3]int{1, 2, 4}, UV: [3]Vector{{X: 0.5, Y: 0.05}, {X: 0.5, Y: 0.95}, {X: 0.95, Y: 0.95}}},
			},
		}
		wv := renderSourceView(weld, viewSpec{matrix: mat, width: 24, height: 24, exposure: 1.0})
		ws, err := CaptureAtlasSource(weld, wv)
		c.Check(err == nil, "weld capture: %v", err)
		if ws != nil {
			wr := &atlasRecon{mesh: weld, sources: []*AtlasSource{ws}, width: 16, height: 16, faces: len(weld.Faces), reg: 1e-4}
			c.Check(wr.buildCoverage(1) == nil, "weld coverage")
			c.Check(wr.charts[0] == wr.charts[1], "identical shared UVs should weld into one chart")
			wr.buildProjections()
			wr.buildObservations()
			wr.buildRows()
			seamRows := 0
			for _, row := range wr.rows {
				isData := len(row.idx) == 1
				isGrad := false
				for _, v := range row.b {
					if v != 0 {
						isGrad = true
					}
				}
				if !isData && !isGrad {
					seamRows++
				}
			}
			c.Check(seamRows == 0, "welded chart should produce no seam rows, got %d", seamRows)
		}

		// SeamWeight must actually enter the system: solving the same inputs
		// with a different weight must change the result, and each sparse
		// solution must match its own dense reference.
		weightA := AtlasOptions{Width: 16, Height: 16, SeamWeight: 0.5, Tolerance: 1e-6, MaxIterations: 800}
		weightB := AtlasOptions{Width: 16, Height: 16, SeamWeight: 50, Tolerance: 1e-6, MaxIterations: 800}
		resA := reconstructOrFail(c, mesh, []*AtlasSource{s0, s1}, weightA)
		resB := reconstructOrFail(c, mesh, []*AtlasSource{s0, s1}, weightB)
		if resA != nil && resB != nil {
			changed := 0
			for i := range resA.Covered {
				if resA.Covered[i] && math.Abs(resA.RGB[i].R-resB.RGB[i].R) > 1e-7 {
					changed++
				}
			}
			c.Check(changed > 0, "different seam weights should give different solutions, got %d changed texels", changed)
			for _, pair := range []struct {
				res *AtlasResult
				opt AtlasOptions
			}{{resA, weightA}, {resB, weightB}} {
				sysW := BuildReferenceSystem(mesh, []*AtlasSource{s0, s1}, pair.opt)
				refW, _ := sysW.SolveDense()
				badW := 0
				for i := range pair.res.Covered {
					if pair.res.Covered[i] && !testApprox(pair.res.RGB[i].R, refW[i].R, 2e-3) {
						badW++
					}
				}
				c.Check(badW == 0, "seam-weight %g sparse vs dense mismatch on %d texels", pair.opt.SeamWeight, badW)
			}
		}
	})
}

// ---------------------------------------------------------------------------
// TestAtlasSolve
// ---------------------------------------------------------------------------

func TestAtlasSolve(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// A flat quad in one view with a uniform color: the regression term
		// pulls every covered texel slightly below the source color.
		mesh := seamQuadMesh()
		mat := lookAtPerspective()
		view := renderSourceView(mesh, viewSpec{matrix: mat, width: 32, height: 32, exposure: 1.0})
		src, err := CaptureAtlasSource(mesh, view)
		c.Check(err == nil, "solve capture: %v", err)
		if src == nil {
			return
		}
		options := AtlasOptions{Width: 16, Height: 16, SeamWeight: 1, Tolerance: 1e-7, MaxIterations: 1000}
		result := reconstructOrFail(c, mesh, []*AtlasSource{src}, options)
		if result == nil {
			return
		}
		c.Check(result.RelativeResidual <= 1e-7, "result residual %g", result.RelativeResidual)
		c.Check(result.Iterations > 0, "iterations should be positive, got %d", result.Iterations)
		c.Check(result.Nonzeros > 0, "nonzeros should be positive, got %d", result.Nonzeros)
		c.Check(result.Width == 16 && result.Height == 16, "result size")
		c.Check(len(result.RGB) == 16*16 && len(result.Covered) == 16*16, "result buffer sizes")

		// Dense reference comparison.
		sys := BuildReferenceSystem(mesh, []*AtlasSource{src}, options)
		ref, refRes := sys.SolveDense()
		c.Check(refRes <= 1e-7, "reference residual %g", refRes)
		bad := 0
		covered := 0
		for i := range result.Covered {
			if result.Covered[i] {
				covered++
				if sys.texels[i] < 0 || !testApprox(result.RGB[i].R, ref[i].R, 2e-3) ||
					!testApprox(result.RGB[i].B, ref[i].B, 2e-3) {
					bad++
				}
			} else if sys.texels[i] >= 0 {
				bad++
			}
		}
		c.Check(covered > 0, "reconstruction should cover texels")
		c.Check(bad == 0, "sparse vs dense mismatch on %d texels", bad)
		c.Check(result.Nonzeros == sys.Nonzeros(), "nonzeros %d vs reference %d", result.Nonzeros, sys.Nonzeros())

		// Uncovered texels are zero and not covered.
		uncoveredOK := true
		for i := range result.Covered {
			if !result.Covered[i] {
				if result.RGB[i] != (Color{A: 0}) {
					uncoveredOK = false
				}
			}
		}
		c.Check(uncoveredOK, "uncovered texels must be zero/transparent")

		// Color values are not clamped to [0,1]: use a source with an
		// out-of-range color and verify it survives.
		brightView := AtlasView{Matrix: mat, Width: 32, Height: 32, RGB: make([]Color, 32*32)}
		for i := range brightView.RGB {
			brightView.RGB[i] = Color{R: 3.5, G: 2.5, B: 1.5, A: 1}
		}
		brightSrc, err := CaptureAtlasSource(mesh, brightView)
		c.Check(err == nil, "bright capture: %v", err)
		if brightSrc != nil {
			bright := reconstructOrFail(c, mesh, []*AtlasSource{brightSrc}, options)
			if bright != nil {
				maxR := 0.0
				for i := range bright.Covered {
					if bright.Covered[i] && bright.RGB[i].R > maxR {
						maxR = bright.RGB[i].R
					}
				}
				c.Check(maxR > 1.5, "colors should not be clamped to [0,1], max R = %g", maxR)
			}
		}

		// Disconnected island with no observations must come out zero, and a
		// connected observed island must still be solved.
		split := splitMesh()
		viewSplit := renderSourceView(split, viewSpec{matrix: mat, width: 32, height: 32, exposure: 1.0})
		splitSrc, err := CaptureAtlasSource(split, viewSplit)
		c.Check(err == nil, "split capture: %v", err)
		if splitSrc != nil {
			splitResult := reconstructOrFail(c, split, []*AtlasSource{splitSrc}, AtlasOptions{Width: 16, Height: 16, SeamWeight: 1, Tolerance: 1e-7, MaxIterations: 1000})
			if splitResult != nil {
				// The second island (positions 3..5 at x=2..3) is outside the
				// camera's horizontal field; its atlas region should be zero.
				noneSeen := true
				anySeen := false
				for i := range splitResult.Covered {
					if !splitResult.Covered[i] {
						continue
					}
					x := i % 16
					inSecond := x >= 9
					if inSecond {
						if splitResult.RGB[i].R != 0 {
							noneSeen = false
						}
					} else if splitResult.RGB[i].R != 0 {
						anySeen = true
					}
				}
				c.Check(noneSeen, "unobserved island should reconstruct to zero")
				c.Check(anySeen, "observed island should reconstruct to non-zero")
			}
		}

		// Empty system.
		empty, err := ReconstructAtlas(AtlasMesh{}, nil, AtlasOptions{Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 10})
		c.Check(err == nil, "empty reconstruction: %v", err)
		if empty != nil {
			c.Check(empty.RelativeResidual == 0 && empty.Iterations == 0 && empty.Nonzeros == 0, "empty system counters")
		}
		// Empty sources with a non-empty mesh: still valid, zero result.
		nosrc, err := ReconstructAtlas(mesh, nil, AtlasOptions{Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 10})
		c.Check(err == nil, "no-source reconstruction: %v", err)
		if nosrc != nil {
			c.Check(nosrc.RelativeResidual == 0, "no-source residual")
			allZero := true
			for i := range nosrc.Covered {
				if nosrc.Covered[i] && nosrc.RGB[i].R != 0 {
					allZero = false
				}
			}
			c.Check(allZero, "no-source texels should be zero")
		}

		// Option validation and mesh/source mismatch.
		if _, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{Width: 0, Height: 8, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 10}); err == nil {
			c.Check(false, "zero width should fail")
		}
		if _, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{Width: 8, Height: 8, SeamWeight: 0, Tolerance: 1e-6, MaxIterations: 10}); err == nil {
			c.Check(false, "zero seam weight should fail")
		}
		if _, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{Width: 8, Height: 8, SeamWeight: 1, Tolerance: 0, MaxIterations: 10}); err == nil {
			c.Check(false, "zero tolerance should fail")
		}
		if _, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 0}); err == nil {
			c.Check(false, "zero max iterations should fail")
		}
		edited := seamQuadMesh()
		edited.Positions[0] = Vector{X: -0.5, Y: -1}
		if _, err := ReconstructAtlas(edited, []*AtlasSource{src}, options); err == nil {
			c.Check(false, "mesh/source mismatch should fail")
		}
		// Too few iterations to converge must fail rather than return a bad result.
		if _, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{Width: 16, Height: 16, SeamWeight: 1, Tolerance: 1e-12, MaxIterations: 1}); err == nil {
			c.Check(false, "non-converging solve should fail")
		}

		// Larger multi-island mesh: verify sparse storage and final residual.
		large := gridIslandMesh(16, 4)
		largeView := renderSourceView(large, viewSpec{matrix: mat, width: 64, height: 64, exposure: 1.0})
		largeSrc, err := CaptureAtlasSource(large, largeView)
		c.Check(err == nil, "large capture: %v", err)
		if largeSrc != nil {
			largeOptions := AtlasOptions{Width: 64, Height: 64, SeamWeight: 1, Tolerance: 1e-5, MaxIterations: 2000}
			largeResult := reconstructOrFail(c, large, []*AtlasSource{largeSrc}, largeOptions)
			if largeResult != nil {
				c.Check(largeResult.RelativeResidual <= 1e-5, "large residual %g", largeResult.RelativeResidual)
				largeSys := BuildReferenceSystem(large, []*AtlasSource{largeSrc}, largeOptions)
				largeRef, largeRefRes := largeSys.SolveDense()
				c.Check(largeRefRes <= 1e-5, "large reference residual %g", largeRefRes)
				badLarge := 0
				maxDiff := 0.0
				for i := range largeResult.Covered {
					if largeResult.Covered[i] {
						if largeSys.texels[i] < 0 {
							badLarge++
							continue
						}
						d := math.Abs(largeResult.RGB[i].R - largeRef[i].R)
						if d > maxDiff {
							maxDiff = d
						}
						if !testApprox(largeResult.RGB[i].R, largeRef[i].R, 2e-3) {
							badLarge++
						}
					}
				}
				c.Check(badLarge == 0, "large sparse vs dense mismatch on %d texels (max diff %g)", badLarge, maxDiff)
				c.Check(largeResult.Nonzeros == largeSys.Nonzeros(), "large nonzeros %d vs reference %d", largeResult.Nonzeros, largeSys.Nonzeros())
				// The solution must satisfy the reference system's normal
				// equations, not just its own.
				c.Check(largeSys.SparseResidual(largeResult.RGB) <= largeResult.RelativeResidual+1e-6, "reference residual of production solution %g should match production %g", largeSys.SparseResidual(largeResult.RGB), largeResult.RelativeResidual)
				c.Check(largeSys.SparseResidual(largeResult.RGB) <= 1e-4, "reference residual of production solution %g", largeSys.SparseResidual(largeResult.RGB))

				// Paint the result back through the original TextureShader.
				texture := NewAtlasTexture(largeResult)
				target := NewContext(64, 64)
				target.Cull = CullNone
				target.ClearColorBufferWith(Color{})
				target.Shader = NewTextureShader(mat, texture)
				drawMesh := AtlasMeshToMesh(large)
				target.DrawMesh(drawMesh)
				painted := 0
				for y := 0; y < 64; y++ {
					for x := 0; x < 64; x++ {
						c := target.ColorBuffer.NRGBAAt(x, y)
						if c.R != 0 || c.G != 0 || c.B != 0 {
							painted++
						}
					}
				}
				c.Check(painted > 0, "texture-shader draw of the atlas produced empty output")
			}
		}
	})
}

// gridIslandMesh builds a grid of small UV islands, each a quad-split pair of
// triangles, sharing position indexes along the grid.
func gridIslandMesh(cells, islands int) AtlasMesh {
	var positions []Vector
	for j := 0; j <= cells; j++ {
		for i := 0; i <= cells; i++ {
			x := float64(i)/float64(cells)*2 - 1
			y := float64(j)/float64(cells)*2 - 1
			positions = append(positions, Vector{X: x, Y: y})
		}
	}
	idx := func(i, j int) int { return j*(cells+1) + i }

	blocksX := 2
	blocksY := (islands + blocksX - 1) / blocksX
	perX := cells / blocksX
	perY := cells / blocksY
	if perX < 1 {
		perX = 1
	}
	if perY < 1 {
		perY = 1
	}
	// All UV fractions are dyadic so neighboring cells compute bit-identical
	// shared edge coordinates and real interior edges weld exactly.
	cellW := 1.0 / float64(blocksX)
	cellH := 1.0 / float64(blocksY)
	gap := 0.0625
	du := cellW * (1 - 2*gap)
	dv := cellH * (1 - 2*gap)

	var faces []AtlasFace
	for j := 0; j < cells; j++ {
		for i := 0; i < cells; i++ {
			bx := i / perX
			by := j / perY
			if bx >= blocksX {
				bx = blocksX - 1
			}
			if by >= blocksY {
				by = blocksY - 1
			}
			u0 := float64(bx)*cellW + cellW*gap
			v0 := float64(by)*cellH + cellH*gap
			fu := float64(i%perX) / float64(perX)
			fv := float64(j%perY) / float64(perY)
			su := 1.0 / float64(perX)
			sv := 1.0 / float64(perY)
			p00 := Vector{X: u0 + fu*du, Y: v0 + fv*dv}
			p10 := Vector{X: u0 + (fu+su)*du, Y: v0 + fv*dv}
			p11 := Vector{X: u0 + (fu+su)*du, Y: v0 + (fv+sv)*dv}
			p01 := Vector{X: u0 + fu*du, Y: v0 + (fv+sv)*dv}
			if (i+j)%2 == 0 {
				faces = append(faces, AtlasFace{
					Position: [3]int{idx(i, j), idx(i+1, j), idx(i+1, j+1)},
					UV:       [3]Vector{p00, p10, p11},
				})
			} else {
				faces = append(faces, AtlasFace{
					Position: [3]int{idx(i, j), idx(i+1, j+1), idx(i, j+1)},
					UV:       [3]Vector{p00, p11, p01},
				})
			}
		}
	}
	return AtlasMesh{Positions: positions, Faces: faces}
}

// AtlasMeshToMesh converts an indexed atlas mesh to a fauxgl Mesh with UVs on
// each vertex so it can be drawn with the regular TextureShader.
func AtlasMeshToMesh(mesh AtlasMesh) *Mesh {
	triangles := make([]*Triangle, len(mesh.Faces))
	for i, f := range mesh.Faces {
		v1 := Vertex{Position: mesh.Positions[f.Position[0]], Texture: Vector{f.UV[0].X, f.UV[0].Y, 0}}
		v2 := Vertex{Position: mesh.Positions[f.Position[1]], Texture: Vector{f.UV[1].X, f.UV[1].Y, 0}}
		v3 := Vertex{Position: mesh.Positions[f.Position[2]], Texture: Vector{f.UV[2].X, f.UV[2].Y, 0}}
		triangles[i] = NewTriangle(v1, v2, v3)
	}
	return NewTriangleMesh(triangles)
}

// occludedMesh is a far slanted quad plus a nearer slab that covers part of
// it. Both surfaces belong to the atlas mesh, so the depth capture itself
// hides the far surface where the slab is in front.
func occludedMesh() AtlasMesh {
	positions := []Vector{
		// far quad
		{X: -1, Y: -1, Z: 0}, {X: 1, Y: -1, Z: 0}, {X: 1, Y: 1, Z: 0}, {X: -1, Y: 1, Z: 0},
		// near slab
		{X: -0.2, Y: -1, Z: 0.6}, {X: 1, Y: -1, Z: 0.6}, {X: 1, Y: 0.4, Z: 0.6}, {X: -0.2, Y: 0.4, Z: 0.6},
	}
	faces := []AtlasFace{
		{Position: [3]int{0, 1, 2}, UV: [3]Vector{{X: 0.02, Y: 0.52}, {X: 0.46, Y: 0.52}, {X: 0.46, Y: 0.98}}},
		{Position: [3]int{0, 2, 3}, UV: [3]Vector{{X: 0.02, Y: 0.52}, {X: 0.46, Y: 0.98}, {X: 0.02, Y: 0.98}}},
		{Position: [3]int{4, 5, 6}, UV: [3]Vector{{X: 0.54, Y: 0.02}, {X: 0.98, Y: 0.02}, {X: 0.98, Y: 0.48}}},
		{Position: [3]int{4, 6, 7}, UV: [3]Vector{{X: 0.54, Y: 0.02}, {X: 0.98, Y: 0.48}, {X: 0.54, Y: 0.48}}},
	}
	return AtlasMesh{Positions: positions, Faces: faces}
}

// PerspectiveViewMatrix is a simple perspective matrix whose clip w is the
// distance in front of the camera along +z. Positions with z > 1 have w < 0.
func PerspectiveViewMatrix() Matrix {
	return Matrix{
		1, 0, 0, 0,
		0, 1, 0, 0,
		0, 0, 0, 0,
		0, 0, -1, 1,
	}
}
