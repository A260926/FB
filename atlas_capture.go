package fauxgl

import (
	"fmt"
	"math"
)

// AtlasFace is one triangle of an atlas mesh. Position holds indexes into
// AtlasMesh.Positions so that neighboring faces share position indexes, while
// UV is stored per face corner and may differ across a geometric edge.
type AtlasFace struct {
	Position [3]int
	UV       [3]Vector
}

// AtlasMesh is a position-indexed triangle soup with per-corner UVs. The Z
// component of UVs is ignored.
type AtlasMesh struct {
	Positions []Vector
	Faces     []AtlasFace
}

// AtlasView describes one source photograph: a camera matrix, an image size
// and linear floating point RGB pixels in row-major order (alpha is ignored).
type AtlasView struct {
	Matrix        Matrix
	Width, Height int
	RGB           []Color
}

// AtlasOptions controls atlas reconstruction.
type AtlasOptions struct {
	Width, Height int
	SeamWeight    float64
	Tolerance     float64
	MaxIterations int
}

// AtlasResult is a reconstructed texture atlas. RGB is row-major with v
// increasing downward and has no component clamping. Covered marks the texels
// owned by a UV triangle. RelativeResidual is recomputed from the final
// solution against the normal equations, Iterations is the largest number of
// iterations used by any color channel and Nonzeros counts the actual
// non-zero entries of the (symmetric) normal matrix including both halves.
type AtlasResult struct {
	Width, Height    int
	RGB              []Color
	Covered          []bool
	RelativeResidual float64
	Iterations       int
	Nonzeros         int
}

// AtlasSource is an owned snapshot of one source view: geometry, camera,
// pixels and the double-sided depth captured through the regular rendering
// pipeline. Snapshots are immutable from the caller's point of view and are
// not affected by later edits to the arrays that were passed to
// CaptureAtlasSource.
type AtlasSource struct {
	positions []Vector
	faces     []AtlasFace
	matrix    Matrix
	width     int
	height    int
	rgb       []Color
	depth     []float64
}

func atlasFinite(x float64) bool {
	return !math.IsNaN(x) && !math.IsInf(x, 0)
}

func atlasFiniteVector(v Vector) bool {
	return atlasFinite(v.X) && atlasFinite(v.Y) && atlasFinite(v.Z)
}

func atlasFiniteColorRGB(c Color) bool {
	return atlasFinite(c.R) && atlasFinite(c.G) && atlasFinite(c.B)
}

func atlasFiniteMatrix(m Matrix) bool {
	return atlasFinite(m.X00) && atlasFinite(m.X01) && atlasFinite(m.X02) && atlasFinite(m.X03) &&
		atlasFinite(m.X10) && atlasFinite(m.X11) && atlasFinite(m.X12) && atlasFinite(m.X13) &&
		atlasFinite(m.X20) && atlasFinite(m.X21) && atlasFinite(m.X22) && atlasFinite(m.X23) &&
		atlasFinite(m.X30) && atlasFinite(m.X31) && atlasFinite(m.X32) && atlasFinite(m.X33)
}

// validateAtlasGeometry checks the parts of an atlas mesh that both capture
// and reconstruction insist on: finite positions, valid indexes, in-range
// finite UVs and non-zero world-space face area.
func validateAtlasGeometry(mesh AtlasMesh) error {
	for i, p := range mesh.Positions {
		if !atlasFiniteVector(p) {
			return fmt.Errorf("atlas mesh position %d is not finite", i)
		}
	}
	for fi, f := range mesh.Faces {
		for k := 0; k < 3; k++ {
			idx := f.Position[k]
			if idx < 0 || idx >= len(mesh.Positions) {
				return fmt.Errorf("atlas face %d has invalid position index %d", fi, idx)
			}
			uv := f.UV[k]
			if !atlasFinite(uv.X) || !atlasFinite(uv.Y) {
				return fmt.Errorf("atlas face %d has non-finite UV", fi)
			}
			if uv.X < 0 || uv.X > 1 || uv.Y < 0 || uv.Y > 1 {
				return fmt.Errorf("atlas face %d UV is outside [0,1]", fi)
			}
		}
		p0 := mesh.Positions[f.Position[0]]
		p1 := mesh.Positions[f.Position[1]]
		p2 := mesh.Positions[f.Position[2]]
		if p1.Sub(p0).Cross(p2.Sub(p0)).LengthSquared() == 0 {
			return fmt.Errorf("atlas face %d has zero world-space area", fi)
		}
	}
	return nil
}

// atlasDepthShader writes the clip-space position and returns a non-discard
// color so the regular rasterizer still records depth.
type atlasDepthShader struct {
	matrix Matrix
}

func (s atlasDepthShader) Vertex(v Vertex) Vertex {
	v.Output = s.matrix.MulPositionW(v.Position)
	return v
}

func (s atlasDepthShader) Fragment(v Vertex) Color {
	return White
}

// CaptureAtlasSource validates the mesh and view, copies all inputs and
// captures the double-sided depth of every face through the existing Context
// clipping and triangle rasterization path.
func CaptureAtlasSource(mesh AtlasMesh, view AtlasView) (*AtlasSource, error) {
	if err := validateAtlasGeometry(mesh); err != nil {
		return nil, err
	}
	if view.Width <= 0 || view.Height <= 0 {
		return nil, fmt.Errorf("atlas view size must be positive")
	}
	if len(view.RGB) != view.Width*view.Height {
		return nil, fmt.Errorf("atlas view RGB length %d does not match %dx%d", len(view.RGB), view.Width, view.Height)
	}
	if !atlasFiniteMatrix(view.Matrix) {
		return nil, fmt.Errorf("atlas view matrix is not finite")
	}
	for i, c := range view.RGB {
		if !atlasFiniteColorRGB(c) {
			return nil, fmt.Errorf("atlas view pixel %d is not finite", i)
		}
	}

	// Original vertices must have positive (and not tiny) clip-space w.
	outputs := make([]VectorW, len(mesh.Positions))
	for i, p := range mesh.Positions {
		outputs[i] = view.Matrix.MulPositionW(p)
		if !atlasFinite(outputs[i].X) || !atlasFinite(outputs[i].Y) ||
			!atlasFinite(outputs[i].Z) || !atlasFinite(outputs[i].W) {
			return nil, fmt.Errorf("atlas view projection of position %d is not finite", i)
		}
		if outputs[i].W < 0.1 {
			return nil, fmt.Errorf("atlas view projection of position %d has w < 0.1", i)
		}
	}

	dc := NewContext(view.Width, view.Height)
	dc.Cull = CullNone
	dc.ReadDepth = true
	dc.WriteDepth = true
	dc.WriteColor = false
	dc.AlphaBlend = false
	dc.ClearDepthBuffer()
	// The regular rasterizer writes the screen-space z of Screen(w, h), which
	// is (z/w + 1) / 2, into the depth buffer. That value is the captured
	// depth compared against reconstructed receivers.
	dc.Shader = atlasDepthShader{matrix: view.Matrix}
	triangles := make([]*Triangle, 0, len(mesh.Faces))
	for _, f := range mesh.Faces {
		// A face seen exactly edge-on projects to zero screen area. It can
		// neither cover nor occlude a pixel, and feeding the degenerate
		// triangle to the rasterizer would produce a degenerate edge span, so
		// skip it here. Non-degenerate faces still go through clipping and
		// rasterization in the normal way.
		var s [3]Vector
		for k := 0; k < 3; k++ {
			out := outputs[f.Position[k]]
			s[k] = Vector{
				(out.X/out.W + 1) * float64(view.Width) / 2,
				(1 - out.Y/out.W) * float64(view.Height) / 2,
				0,
			}
		}
		if s[1].Sub(s[0]).X*s[2].Sub(s[0]).Y-s[1].Sub(s[0]).Y*s[2].Sub(s[0]).X == 0 {
			continue
		}
		p0 := mesh.Positions[f.Position[0]]
		p1 := mesh.Positions[f.Position[1]]
		p2 := mesh.Positions[f.Position[2]]
		v1 := Vertex{Position: p0, Texture: Vector{f.UV[0].X, f.UV[0].Y, 0}}
		v2 := Vertex{Position: p1, Texture: Vector{f.UV[1].X, f.UV[1].Y, 0}}
		v3 := Vertex{Position: p2, Texture: Vector{f.UV[2].X, f.UV[2].Y, 0}}
		triangles = append(triangles, &Triangle{V1: v1, V2: v2, V3: v3})
	}
	dc.DrawTriangles(triangles)

	depth := make([]float64, len(dc.DepthBuffer))
	copy(depth, dc.DepthBuffer)

	return &AtlasSource{
		positions: append([]Vector(nil), mesh.Positions...),
		faces:     append([]AtlasFace(nil), mesh.Faces...),
		matrix:    view.Matrix,
		width:     view.Width,
		height:    view.Height,
		rgb:       append([]Color(nil), view.RGB...),
		depth:     depth,
	}, nil
}
