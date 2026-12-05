package project

import (
	"math"
	"path/filepath"
	"testing"

	"teachpoint/internal/transform"
)

// The shipped example must always load and must exercise every headline
// feature: tilted frame, eccentric tool, opposite-sign quaternion and a
// near-half-turn shortest-rotation segment.
func TestShippedExample(t *testing.T) {
	p, err := Load(filepath.Join("..", "..", "examples", "eccentric-tilted.json"))
	if err != nil {
		t.Fatal(err)
	}
	if len(p.Frames) != 1 || len(p.Tools) != 1 || len(p.Points) != 4 {
		t.Fatalf("unexpected example contents: %+v", p)
	}

	// Tilted workpiece and eccentric tool are genuinely non-trivial.
	if _, angle := p.Frames[0].Base.Q.AxisAngle(); angle < 0.4 {
		t.Fatal("workpiece frame is not tilted as expected")
	}
	if p.Tools[0].Tip.P.Norm() == 0 {
		t.Fatal("tool offset is zero, expected an eccentric TCP")
	}

	// p-dip and p-across store the same orientation with opposite signs.
	dip, _ := p.FindPoint("p-dip")
	across, _ := p.FindPoint("p-across")
	dot := dip.Pose.Q.W*across.Pose.Q.W + dip.Pose.Q.X*across.Pose.Q.X +
		dip.Pose.Q.Y*across.Pose.Q.Y + dip.Pose.Q.Z*across.Pose.Q.Z
	if math.Abs(dot+1) > 1e-10 {
		t.Fatalf("opposite-sign pair dot = %v, want -1", dot)
	}

	samples, err := p.ResolvePath("path-1")
	if err != nil {
		t.Fatal(err)
	}
	if len(samples) != 3*12+1 {
		t.Fatalf("sample count = %d, want %d", len(samples), 3*12+1)
	}
	for _, s := range samples {
		rebuilt := transform.Compose(s.Flange, p.Tools[0].Tip)
		if rebuilt.P.Sub(s.Tip.P).Norm() > 1e-9 {
			t.Fatal("flange ∘ tipOffset != tip on sample")
		}
	}

	// Shortest-arc property is about the rotation between segment
	// endpoints, not the absolute AxisAngle of an intermediate pose
	// (which may exceed π after composition with a tilted frame). For
	// each segment the midpoint must sit half a shortest arc from the
	// start: relative angle ≈ half the endpoint-to-endpoint angle, and
	// the endpoint angle itself must never exceed π.
	relAngle := func(a, b transform.Quat) float64 {
		_, ang := a.Conj().Mul(b).AxisAngle()
		return ang
	}
	const steps = 12
	for seg := 0; seg < 3; seg++ {
		start := samples[seg*steps].Tip.Q
		end := samples[(seg+1)*steps].Tip.Q
		mid := samples[seg*steps+steps/2].Tip.Q
		endAngle := relAngle(start, end)
		midAngle := relAngle(start, mid)
		if endAngle > math.Pi+1e-12 {
			t.Fatalf("segment %d takes the long way: %.4f rad", seg, endAngle)
		}
		if math.Abs(midAngle-endAngle/2) > 1e-9 {
			t.Fatalf("segment %d midpoint angle %.6f != half endpoint %.6f", seg, midAngle, endAngle/2)
		}
	}
}
