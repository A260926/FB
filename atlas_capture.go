package fauxgl

import (
	"fmt"
	"math"
)

// AtlasFace is a triangle in an atlas mesh. Position holds three indices into
// AtlasMesh.Positions (so geometric edges are shared by index, not by float
// equality). UV holds one texture coordinate per corner, which makes it
// possible for a shared geometric edge to land on two different UV islands.
type AtlasFace struct {
	Position [3]int
	UV       [3]Vector
}

// AtlasMesh is a position-indexed triangle mesh with per-corner UVs.
type AtlasMesh struct {
	Positions []Vector
	Faces     []AtlasFace
}

// AtlasView is a captured view: the matrix that maps world positions to clip
// space, the viewport size, and the linear floating point RGB image. The alpha
// channel is ignored.
type AtlasView struct {
	Matrix        Matrix
	Width, Height int
	RGB           []Color
}

// AtlasSource is an owned snapshot of a captured view. It stores copies of the
// geometry, matrix, image and rasterized depth so that later edits to the
// caller's arrays cannot mutate the snapshot.
type AtlasSource struct {
	positions []Vector
	faces     []AtlasFace
	matrix    Matrix
	width     int
	height    int
	rgb       []Color
	depth     []float64
}

func matrixFinite(m Matrix) bool {
	for _, v := range []float64{
		m.X00, m.X01, m.X02, m.X03,
		m.X10, m.X11, m.X12, m.X13,
		m.X20, m.X21, m.X22, m.X23,
		m.X30, m.X31, m.X32, m.X33,
	} {
		if math.IsNaN(v) || math.IsInf(v, 0) {
			return false
		}
	}
	return true
}

func colorRGBFinite(c Color) bool {
	return !math.IsNaN(c.R) && !math.IsInf(c.R, 0) &&
		!math.IsNaN(c.G) && !math.IsInf(c.G, 0) &&
		!math.IsNaN(c.B) && !math.IsInf(c.B, 0)
}

// validateAtlasMesh applies the input rules shared by capture and
// reconstruction: finite positions, valid indices, finite UVs inside [0,1]
// (the UV z component is ignored), and no face with zero world area.
func validateAtlasMesh(mesh AtlasMesh) error {
	for i, p := range mesh.Positions {
		if p.IsDegenerate() {
			return fmt.Errorf("atlas: position %d is not finite", i)
		}
	}
	for fi, f := range mesh.Faces {
		for c := 0; c < 3; c++ {
			idx := f.Position[c]
			if idx < 0 || idx >= len(mesh.Positions) {
				return fmt.Errorf("atlas: face %d has invalid position index %d", fi, idx)
			}
			uv := f.UV[c]
			if math.IsNaN(uv.X) || math.IsInf(uv.X, 0) ||
				math.IsNaN(uv.Y) || math.IsInf(uv.Y, 0) {
				return fmt.Errorf("atlas: face %d has non-finite uv", fi)
			}
			if uv.X < 0 || uv.X > 1 || uv.Y < 0 || uv.Y > 1 {
				return fmt.Errorf("atlas: face %d uv outside [0,1]", fi)
			}
		}
		p0 := mesh.Positions[f.Position[0]]
		p1 := mesh.Positions[f.Position[1]]
		p2 := mesh.Positions[f.Position[2]]
		n := p1.Sub(p0).Cross(p2.Sub(p0))
		if n.Length() == 0 {
			return fmt.Errorf("atlas: face %d has zero world area", fi)
		}
	}
	return nil
}

// CaptureAtlasSource copies the mesh, view matrix and image into an owned
// snapshot and rasterizes the double sided depth of every face through the
// regular Context clipping and triangle rasterization path.
func CaptureAtlasSource(mesh AtlasMesh, view AtlasView) (*AtlasSource, error) {
	if err := validateAtlasMesh(mesh); err != nil {
		return nil, err
	}
	if view.Width <= 0 || view.Height <= 0 {
		return nil, fmt.Errorf("atlas: view size must be positive")
	}
	if view.Width*view.Height != len(view.RGB) {
		return nil, fmt.Errorf("atlas: RGB length does not match view size")
	}
	if !matrixFinite(view.Matrix) {
		return nil, fmt.Errorf("atlas: non-finite view matrix")
	}
	for _, c := range view.RGB {
		if !colorRGBFinite(c) {
			return nil, fmt.Errorf("atlas: non-finite view rgb")
		}
	}

	// Every original vertex must project with a positive, non-tiny w. This is
	// a property of the input mesh in the source view; triangles may still
	// cross the near clipping plane because clipping happens after this test.
	for i, p := range mesh.Positions {
		out := view.Matrix.MulPositionW(p)
		if math.IsNaN(out.W) || math.IsInf(out.W, 0) || out.W < 0.1 {
			return nil, fmt.Errorf("atlas: vertex %d has invalid projected w", i)
		}
	}

	dc := NewContext(view.Width, view.Height)
	dc.Cull = CullNone
	dc.AlphaBlend = false
	dc.WriteColor = false
	dc.WriteDepth = true
	dc.ReadDepth = true
	dc.Wireframe = false
	dc.DepthBias = 0
	dc.Shader = NewSolidColorShader(view.Matrix, White)

	triangles := make([]*Triangle, len(mesh.Faces))
	for i, f := range mesh.Faces {
		v1 := Vertex{Position: mesh.Positions[f.Position[0]], Texture: f.UV[0]}
		v2 := Vertex{Position: mesh.Positions[f.Position[1]], Texture: f.UV[1]}
		v3 := Vertex{Position: mesh.Positions[f.Position[2]], Texture: f.UV[2]}
		triangles[i] = NewTriangle(v1, v2, v3)
	}
	dc.DrawTriangles(triangles)

	positions := make([]Vector, len(mesh.Positions))
	copy(positions, mesh.Positions)
	faces := make([]AtlasFace, len(mesh.Faces))
	copy(faces, mesh.Faces)
	rgb := make([]Color, len(view.RGB))
	copy(rgb, view.RGB)
	depth := make([]float64, len(dc.DepthBuffer))
	copy(depth, dc.DepthBuffer)

	return &AtlasSource{
		positions: positions,
		faces:     faces,
		matrix:    view.Matrix,
		width:     view.Width,
		height:    view.Height,
		rgb:       rgb,
		depth:     depth,
	}, nil
}
