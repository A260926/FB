package fauxgl

import (
	"math"
	"testing"

	"github.com/fogleman/fauxgl/task_support/taskcheck"
)

// TestAtlasVisibility exercises per-tap depth acceptance: oblique partial
// occlusion, near-plane crossing, source order independence, and snapshot reuse
// after the caller edits its original arrays.
func TestAtlasVisibility(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		visibilityPlain(c)
		visibilityOcclusion(t, c)
		visibilityNearPlane(t, c)
		visibilitySourceOrder(t, c)
		visibilitySnapshotReuse(t, c)
	})
}

// TestAtlasSeams checks that seam rows connect two chart sides by the same 3D
// edge parameter, including mirrored UVs and reversed edge direction, and that
// a disconnected island with no observations solves to zero.
func TestAtlasSeams(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		seamSharedEdge(t, c, false)
		seamMirrorUV(t, c)
		seamReversedEdge(t, c)
		seamDisconnectedIsland(t, c)
	})
}

// TestAtlasSolve checks sparse storage and the final residual on a larger
// multi-island mesh, compares a small case to a dense reference, and renders
// the result back through the original TextureShader.
func TestAtlasSolve(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		solveDenseEquivalence(t, c)
		solveLargeMultiIsland(t, c)
		solveTextureDrawBack(t, c)
	})
}

func visibilityPlain(c *taskcheck.C) {
	mesh := atlasTwoQuad()
	src := captureHelper(c, mesh, AtlasView{
		Matrix: Identity(), Width: 8, Height: 8,
		RGB: flatSourceRGB(8, 8, Color{R: 0.35, G: 0.55, B: 0.7, A: 1}),
	})
	if src == nil {
		return
	}
	res, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{
		Width: 4, Height: 4, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 200,
	})
	c.Check(err == nil, "plain: error %v", err)
	if err == nil {
		n := coveredCount(res)
		c.Check(n == 16, "plain: covered %d want 16", n)
		want := 0.35 / (1 + 1e-4)
		c.Check(math.Abs(res.RGB[0].R-want) < 1e-6, "plain: R got %v want %v", res.RGB[0].R, want)
		c.Check(res.RelativeResidual <= 1e-8, "plain: residual %v", res.RelativeResidual)
	}
}

// visibilityOcclusion builds a plane with a raised occluding slab in front of
// its left half. Both surfaces are part of the captured mesh, so the captured
// depth buffer contains the slab. The plane texels behind the slab must reject
// their taps while the visible half keeps the source colour.
func visibilityOcclusion(t *testing.T, c *taskcheck.C) {
	mesh := AtlasMesh{
		Positions: []Vector{
			// receiver plane z=0, atlas left half (u in [0,0.5])
			{X: -2, Y: -2, Z: 0}, {X: 0, Y: -2, Z: 0}, {X: 0, Y: 2, Z: 0}, {X: -2, Y: 2, Z: 0},
			// receiver plane z=0, atlas right half (u in [0.5,1])
			{X: 0, Y: -2, Z: 0}, {X: 2, Y: -2, Z: 0}, {X: 2, Y: 2, Z: 0}, {X: 0, Y: 2, Z: 0},
			// occluding slab z=0.6 (nearer than the z=0 plane from the +Z camera)
			{X: -2, Y: -2, Z: 0.6}, {X: 0, Y: -2, Z: 0.6}, {X: 0, Y: 2, Z: 0.6}, {X: -2, Y: 2, Z: 0.6},
		},
		Faces: []AtlasFace{
			// left receiver: u in [0,0.5], v in [0,0.7]
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{}, {X: 0.5}, {X: 0.5, Y: 0.7}}},
			{Position: [3]int{0, 2, 3}, UV: [3]Vector{{}, {X: 0.5, Y: 0.7}, {Y: 0.7}}},
			// right receiver: u in [0.5,1], v in [0,0.7]
			{Position: [3]int{4, 5, 6}, UV: [3]Vector{{X: 0.5}, {X: 1}, {X: 1, Y: 0.7}}},
			{Position: [3]int{4, 6, 7}, UV: [3]Vector{{X: 0.5}, {X: 1, Y: 0.7}, {X: 0.5, Y: 0.7}}},
			// occluding slab, its own island u in [0,1], v in [0.75,1]
			{Position: [3]int{8, 9, 10}, UV: [3]Vector{{X: 0, Y: 0.75}, {X: 1, Y: 0.75}, {X: 1, Y: 1}}},
			{Position: [3]int{8, 10, 11}, UV: [3]Vector{{X: 0, Y: 0.75}, {X: 1, Y: 1}, {X: 0, Y: 1}}},
		},
	}
	// Camera at +Z looking at the origin; the slab at z=0.6 sits in front of
	// the z=0 plane and occludes its left half.
	eye := Vector{X: 0, Y: 0, Z: 6}
	camera := LookAt(eye, Vector{}, Vector{Y: 1, Z: 0}).Perspective(45, 1, 1, 20)
	view := AtlasView{
		Matrix: camera, Width: 32, Height: 32,
		RGB: flatSourceRGB(32, 32, Color{R: 0.8, G: 0.15, B: 0.15, A: 1}),
	}
	src := captureHelper(c, mesh, view)
	if src == nil {
		return
	}
	res, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{
		Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 400,
	})
	c.Check(err == nil, "occlusion: error %v", err)
	if err != nil {
		return
	}
	// The occluder island (v in [0,0.2]) is covered and takes the source colour.
	occ := 0
	for i := range res.Covered {
		if res.Covered[i] && res.RGB[i].R > 0.5 {
			occ++
		}
	}
	c.Check(occ > 0, "occlusion: occluder island should reconstruct bright colour")
	// Compare against the independent dense reference, which applies the same
	// per-tap depth rejection.
	compareToReference(t, c, "occlusion", mesh, []*AtlasSource{src}, AtlasOptions{
		Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 400,
	}, true)
}

// visibilityNearPlane places geometry that straddles the near clipping plane
// (z close to 0 with a perspective matrix whose near plane is in front). Original
// vertices still have w > 0; clipping is done by the captured Context.
func visibilityNearPlane(t *testing.T, c *taskcheck.C) {
	const near, far = 0.5, 4.0
	proj := Perspective(60, 1, near, far)
	eye := Vector{X: 0, Y: 0, Z: 3}
	look := LookAt(eye, Vector{}, Vector{Y: 1, Z: 0})
	view := AtlasView{
		Matrix: proj.Mul(look),
		Width:  16, Height: 16,
		RGB: flatSourceRGB(16, 16, Color{R: 0.2, G: 0.7, B: 0.3, A: 1}),
	}
	// A quad whose bottom edge is close to the eye (z ~ 2.7 world, i.e. near
	// plane at z=2.5 in view space) but still w>0 at every original vertex.
	mesh := AtlasMesh{
		Positions: []Vector{
			{X: -1, Y: -1, Z: 2.55}, {X: 1, Y: -1, Z: 2.7},
			{X: 1, Y: 1, Z: -1.2}, {X: -1, Y: 1, Z: -1.2},
		},
		Faces: []AtlasFace{
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{}, {X: 1}, {X: 1, Y: 1}}},
			{Position: [3]int{0, 2, 3}, UV: [3]Vector{{}, {X: 1, Y: 1}, {Y: 1}}},
		},
	}
	src := captureHelper(c, mesh, view)
	if src == nil {
		return
	}
	res, err := ReconstructAtlas(mesh, []*AtlasSource{src}, AtlasOptions{
		Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 400,
	})
	c.Check(err == nil, "near: error %v", err)
	if err == nil {
		c.Check(coveredCount(res) > 0, "near: some texels should be covered")
		c.Check(res.RelativeResidual <= 1e-8, "near: residual %v", res.RelativeResidual)
	}
	compareToReference(t, c, "near", mesh, []*AtlasSource{src}, AtlasOptions{
		Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 400,
	}, true)
}

// visibilitySourceOrder reconstructs from two sources in both orders and checks
// the equations, hence the result, are order independent.
func visibilitySourceOrder(t *testing.T, c *taskcheck.C) {
	mesh := atlasTwoQuad()
	// Use a perspective view slightly rotated for a nontrivial projection.
	m := Translate(Vector{X: 0.3, Y: -0.2, Z: 0}).Mul(Rotate(Vector{Y: 1, Z: 0}, 0.35))
	s1 := captureHelper(c, mesh, AtlasView{Matrix: m, Width: 12, Height: 12,
		RGB: flatSourceRGB(12, 12, Color{R: 0.1, G: 0.2, B: 0.9, A: 1})})
	s2 := captureHelper(c, mesh, AtlasView{Matrix: Identity(), Width: 12, Height: 12,
		RGB: flatSourceRGB(12, 12, Color{R: 0.9, G: 0.8, B: 0.1, A: 1})})
	if s1 == nil || s2 == nil {
		return
	}
	opts := AtlasOptions{Width: 32, Height: 32, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 400}
	ra, ea := ReconstructAtlas(mesh, []*AtlasSource{s1, s2}, opts)
	rb, eb := ReconstructAtlas(mesh, []*AtlasSource{s2, s1}, opts)
	c.Check(ea == nil && eb == nil, "order: errors %v %v", ea, eb)
	if ea != nil || eb != nil {
		return
	}
	maxDiff := 0.0
	for i := range ra.RGB {
		c.Check(ra.Covered[i] == rb.Covered[i], "order: coverage differs at %d", i)
		maxDiff = math.Max(maxDiff, maxChannelDiff(ra.RGB[i], rb.RGB[i]))
	}
	c.Check(maxDiff <= 1e-9, "order: max colour diff %v", maxDiff)
	c.Check(math.Abs(ra.RelativeResidual-rb.RelativeResidual) <= 1e-9, "order: residual differs")
}

// visibilitySnapshotReuse captures a source, mutates the caller's original
// mesh and RGB arrays, and checks the snapshot still reconstructs identically.
func visibilitySnapshotReuse(t *testing.T, c *taskcheck.C) {
	mesh := atlasTwoQuad()
	rgb := flatSourceRGB(16, 16, Color{R: 0.25, G: 0.5, B: 0.6, A: 1})
	view := AtlasView{Matrix: Identity(), Width: 16, Height: 16, RGB: rgb}
	src := captureHelper(c, mesh, view)
	if src == nil {
		return
	}
	// Take a baseline reconstruction before mutating the originals.
	opts := AtlasOptions{Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 300}
	before, err := ReconstructAtlas(mesh, []*AtlasSource{src}, opts)
	c.Check(err == nil, "reuse: baseline error %v", err)
	if err != nil {
		return
	}
	// Mutate the caller-owned arrays.
	for i := range mesh.Positions {
		mesh.Positions[i] = Vector{X: 5, Y: 5, Z: 5}
	}
	for i := range mesh.Faces {
		mesh.Faces[i].UV = [3]Vector{{X: 0.5}, {X: 0.5}, {X: 0.5}}
	}
	for i := range rgb {
		rgb[i] = Color{R: 0, G: 0, B: 0, A: 1}
	}
	// The source snapshot still matches the original mesh, so using the
	// original mesh again must reproduce the same result.
	original := atlasTwoQuad()
	after, err := ReconstructAtlas(original, []*AtlasSource{src}, opts)
	c.Check(err == nil, "reuse: after error %v", err)
	if err != nil {
		return
	}
	maxDiff := 0.0
	for i := range before.RGB {
		c.Check(before.Covered[i] == after.Covered[i], "reuse: coverage differs at %d", i)
		maxDiff = math.Max(maxDiff, maxChannelDiff(before.RGB[i], after.RGB[i]))
	}
	c.Check(maxDiff <= 1e-9, "reuse: snapshot changed, max diff %v", maxDiff)
	// Also verify the mutated mesh is rejected as a mismatch.
	_, err = ReconstructAtlas(mesh, []*AtlasSource{src}, opts)
	c.Check(err != nil, "reuse: edited mesh should not match snapshot")

	// Capture validation: alpha does not matter, non-finite input is rejected.
	_, err = CaptureAtlasSource(atlasTwoQuad(), AtlasView{Matrix: Identity(), Width: 4, Height: 4,
		RGB: flatSourceRGB(4, 4, Color{R: math.NaN(), G: 0, B: 0, A: 1})})
	c.Check(err != nil, "validation: NaN rgb should be rejected")
	_, err = CaptureAtlasSource(atlasTwoQuad(), AtlasView{Matrix: Identity(), Width: 0, Height: 4,
		RGB: nil})
	c.Check(err != nil, "validation: zero width should be rejected")
}

func coveredCount(r *AtlasResult) int {
	n := 0
	for _, v := range r.Covered {
		if v {
			n++
		}
	}
	return n
}

func captureHelper(c *taskcheck.C, mesh AtlasMesh, view AtlasView) *AtlasSource {
	s, err := CaptureAtlasSource(mesh, view)
	c.Check(err == nil, "CaptureAtlasSource error: %v", err)
	return s
}
