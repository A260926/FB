package fauxgl

import (
	"image"
	"math"
)

type Texture interface {
	Sample(u, v float64) Color
	BilinearSample(u, v float64) Color
}

func LoadTexture(path string) (Texture, error) {
	im, err := LoadImage(path)
	if err != nil {
		return nil, err
	}
	return NewImageTexture(im), nil
}

type ImageTexture struct {
	Width  int
	Height int
	Image  image.Image
}

func NewImageTexture(im image.Image) Texture {
	size := im.Bounds().Max
	return &ImageTexture{size.X, size.Y, im}
}

// NewAtlasTexture wraps an atlas result so its texel centers can be sampled
// with UV coordinates and drawn through the regular TextureShader. Bilinear
// sampling uses texel indices x = u*Width-0.5, y = v*Height-0.5, matching the
// reconstruction atlas layout, and clamps at the image border instead of
// wrapping. Texels that are not covered sample as transparent black.
func NewAtlasTexture(result *AtlasResult) Texture {
	return &atlasTexture{result: result}
}

type atlasTexture struct {
	result *AtlasResult
}

func (t *atlasTexture) atlasColor(x, y int) Color {
	if t.result == nil || x < 0 || y < 0 || x >= t.result.Width || y >= t.result.Height {
		return Color{}
	}
	k := y*t.result.Width + x
	if k < 0 || k >= len(t.result.Covered) || !t.result.Covered[k] {
		return Color{}
	}
	return t.result.RGB[k]
}

func (t *atlasTexture) Sample(u, v float64) Color {
	if t.result == nil {
		return Color{}
	}
	x := int(math.Floor(u * float64(t.result.Width)))
	y := int(math.Floor(v * float64(t.result.Height)))
	if x < 0 || y < 0 || x >= t.result.Width || y >= t.result.Height {
		return Color{}
	}
	return t.atlasColor(x, y)
}

func (t *atlasTexture) BilinearSample(u, v float64) Color {
	if t.result == nil {
		return Color{}
	}
	x := u*float64(t.result.Width) - 0.5
	y := v*float64(t.result.Height) - 0.5
	x0 := int(math.Floor(x))
	y0 := int(math.Floor(y))
	fx := x - float64(x0)
	fy := y - float64(y0)
	c00 := t.atlasColor(x0, y0)
	c10 := t.atlasColor(x0+1, y0)
	c01 := t.atlasColor(x0, y0+1)
	c11 := t.atlasColor(x0+1, y0+1)
	c := Color{}
	c = c.Add(c00.MulScalar((1 - fx) * (1 - fy)))
	c = c.Add(c10.MulScalar(fx * (1 - fy)))
	c = c.Add(c01.MulScalar((1 - fx) * fy))
	c = c.Add(c11.MulScalar(fx * fy))
	return c
}

func (t *ImageTexture) Sample(u, v float64) Color {
	v = 1 - v
	u -= math.Floor(u)
	v -= math.Floor(v)
	x := int(u * float64(t.Width))
	y := int(v * float64(t.Height))
	return MakeColor(t.Image.At(x, y))
}

func (t *ImageTexture) BilinearSample(u, v float64) Color {
	v = 1 - v
	u -= math.Floor(u)
	v -= math.Floor(v)
	x := u * float64(t.Width-1)
	y := v * float64(t.Height-1)
	x0 := int(x)
	y0 := int(y)
	x1 := x0 + 1
	y1 := y0 + 1
	x -= float64(x0)
	y -= float64(y0)
	c00 := MakeColor(t.Image.At(x0, y0))
	c01 := MakeColor(t.Image.At(x0, y1))
	c10 := MakeColor(t.Image.At(x1, y0))
	c11 := MakeColor(t.Image.At(x1, y1))
	c := Color{}
	c = c.Add(c00.MulScalar((1 - x) * (1 - y)))
	c = c.Add(c10.MulScalar(x * (1 - y)))
	c = c.Add(c01.MulScalar((1 - x) * y))
	c = c.Add(c11.MulScalar(x * y))
	return c
}
