package fauxgl

import (
	"math"
	"testing"

	"github.com/fogleman/fauxgl/task_support/taskcheck"
)

// Seam test helpers used by TestAtlasSeams (declared in atlas_target_test.go).

// seamMesh returns a two-triangle mesh that share the geometric edge 1-2 but
// map it to two different UV islands. When mirror is true the second island
// has a flipped UV winding (negative area), exercising the mirror path.
func seamMesh(mirror bool) AtlasMesh {
	uvB := [3]Vector{{X: 0.55}, {X: 1}, {X: 1, Y: 0.5}}
	if mirror {
		uvB = [3]Vector{{X: 1}, {X: 0.55}, {X: 1, Y: 0.5}}
	}
	return AtlasMesh{
		Positions: []Vector{
			{X: -1, Y: -1, Z: 0}, {X: 1, Y: -1, Z: 0}, {X: 1, Y: 1, Z: 0}, {X: -1, Y: 1, Z: 0},
		},
		Faces: []AtlasFace{
			// island A: u in [0,0.45], edge 1-2 at u=0.45
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{}, {X: 0.45}, {X: 0.45, Y: 0.5}}},
			// island B: u in [0.55,1], shares positions 1 and 2 but different UVs
			{Position: [3]int{1, 2, 3}, UV: uvB},
		},
	}
}

// seamSharedEdge reconstructs a shared-edge seam and compares the sparse solve
// to an independent dense solve of the same documented equations.
func seamSharedEdge(t *testing.T, c *taskcheck.C, mirror bool) {
	mesh := seamMesh(mirror)
	view := AtlasView{Matrix: Identity(), Width: 16, Height: 16,
		RGB: flatSourceRGB(16, 16, Color{R: 0.4, G: 0.5, B: 0.6, A: 1})}
	src := mustCaptureAtlas(c, mesh, view)
	if src == nil {
		return
	}
	opts := AtlasOptions{Width: 8, Height: 8, SeamWeight: 10, Tolerance: 1e-8, MaxIterations: 500}
	compareToReference(t, c, "shared-edge", mesh, []*AtlasSource{src}, opts, true)
}

// seamMirrorUV verifies mirrored UVs on one side of the seam still connect.
func seamMirrorUV(t *testing.T, c *taskcheck.C) {
	seamSharedEdge(t, c, true)
}

// seamReversedEdge uses the same seam but with the second face wound so the
// shared geometric edge is traversed in the opposite direction. The seam
// direction is defined by position index, so the result must match the dense
// reference.
func seamReversedEdge(t *testing.T, c *taskcheck.C) {
	mesh := AtlasMesh{
		Positions: []Vector{
			{X: -1, Y: -1, Z: 0}, {X: 1, Y: -1, Z: 0}, {X: 1, Y: 1, Z: 0}, {X: -1, Y: 1, Z: 0},
		},
		Faces: []AtlasFace{
			// island A, edge traversed 1 -> 2
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{}, {X: 0.45}, {X: 0.45, Y: 0.5}}},
			// island B, shared edge traversed 2 -> 1 (reversed)
			{Position: [3]int{2, 1, 3}, UV: [3]Vector{{X: 1, Y: 0.5}, {X: 1}, {X: 0.55, Y: 0.5}}},
		},
	}
	view := AtlasView{Matrix: Identity(), Width: 16, Height: 16,
		RGB: flatSourceRGB(16, 16, Color{R: 0.2, G: 0.7, B: 0.35, A: 1})}
	src := mustCaptureAtlas(c, mesh, view)
	if src == nil {
		return
	}
	opts := AtlasOptions{Width: 8, Height: 8, SeamWeight: 10, Tolerance: 1e-8, MaxIterations: 500}
	compareToReference(t, c, "reversed", mesh, []*AtlasSource{src}, opts, true)
}

// seamDisconnectedIsland has one observed island and one island whose geometry
// lies entirely outside the source frustum. The fixed prior must drive the
// unobserved component to zero.
func seamDisconnectedIsland(t *testing.T, c *taskcheck.C) {
	mesh := AtlasMesh{
		Positions: []Vector{
			{X: -0.5, Y: -0.5, Z: 0}, {X: 0.5, Y: -0.5, Z: 0}, {X: 0.5, Y: 0.5, Z: 0}, {X: -0.5, Y: 0.5, Z: 0},
			{X: 20, Y: 20, Z: 0}, {X: 25, Y: 20, Z: 0}, {X: 25, Y: 25, Z: 0},
		},
		Faces: []AtlasFace{
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{}, {X: 0.45}, {X: 0.45, Y: 0.45}}},
			{Position: [3]int{0, 2, 3}, UV: [3]Vector{{}, {X: 0.45, Y: 0.45}, {Y: 0.45}}},
			{Position: [3]int{4, 5, 6}, UV: [3]Vector{{X: 0.6, Y: 0.6}, {X: 1, Y: 0.6}, {X: 1, Y: 1}}},
		},
	}
	view := AtlasView{Matrix: Identity(), Width: 16, Height: 16,
		RGB: flatSourceRGB(16, 16, Color{R: 0.3, G: 0.5, B: 0.2, A: 1})}
	src := mustCaptureAtlas(c, mesh, view)
	if src == nil {
		return
	}
	opts := AtlasOptions{Width: 8, Height: 8, SeamWeight: 1, Tolerance: 1e-8, MaxIterations: 500}
	res, err := ReconstructAtlas(mesh, []*AtlasSource{src}, opts)
	c.Check(err == nil, "island: error %v", err)
	if err != nil {
		return
	}
	zero, nonzero := 0, 0
	for y := 0; y < 8; y++ {
		for x := 0; x < 8; x++ {
			i := y*8 + x
			if !res.Covered[i] {
				continue
			}
			u := (float64(x) + 0.5) / 8
			v := (float64(y) + 0.5) / 8
			if u > 0.58 && v > 0.58 {
				if math.Abs(res.RGB[i].R)+math.Abs(res.RGB[i].G)+math.Abs(res.RGB[i].B) < 1e-12 {
					zero++
				} else {
					nonzero++
				}
			}
		}
	}
	c.Check(zero > 0, "island: expected covered zero texels in the unobserved island")
	c.Check(nonzero == 0, "island: unobserved texels nonzero: %d", nonzero)
	compareToReference(t, c, "island", mesh, []*AtlasSource{src}, opts, true)
}

func mustCaptureAtlas(c *taskcheck.C, mesh AtlasMesh, view AtlasView) *AtlasSource {
	s, err := CaptureAtlasSource(mesh, view)
	c.Check(err == nil, "CaptureAtlasSource error: %v", err)
	return s
}
