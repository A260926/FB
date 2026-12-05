package project

import (
	"encoding/json"
	"math"
	"os"
	"path/filepath"
	"testing"

	"teachpoint/internal/transform"
)

// fixtureSample mirrors fixtures/sample.json, the public reference values
// for the two recalibration semantics.
type fixtureSample struct {
	FrameTranslation           [3]float64 `json:"frameTranslation"`
	LocalPoint                 [3]float64 `json:"localPoint"`
	NewFrameTranslation        [3]float64 `json:"newFrameTranslation"`
	KeepWorldExpectedLocal     [3]float64 `json:"keepWorldExpectedLocal"`
	MoveWithFrameExpectedWorld [3]float64 `json:"moveWithFrameExpectedWorld"`
}

func loadFixture(t *testing.T) fixtureSample {
	t.Helper()
	path := filepath.Join("..", "..", "fixtures", "sample.json")
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	var s fixtureSample
	if err := json.Unmarshal(data, &s); err != nil {
		t.Fatal(err)
	}
	return s
}

func vecFrom(a [3]float64) transform.Vec3 { return transform.Vec3{X: a[0], Y: a[1], Z: a[2]} }

func testProject(t *testing.T, frameP, localP transform.Vec3) *Project {
	t.Helper()
	return &Project{
		SchemaVersion: SchemaVersion,
		ID:            "test", Title: "test", Units: UnitMillimeters,
		Frames: []Frame{{ID: "w", Name: "workpiece", Base: transform.Transform{P: frameP, Q: transform.Quat{W: 1}}}},
		Tools:  []Tool{{ID: "tool", Name: "tool", Tip: transform.Identity()}},
		Points: []Point{{ID: "pt", Name: "pt", FrameID: "w", ToolID: "tool",
			Pose: transform.Transform{P: localP, Q: transform.Quat{W: 1}}}},
	}
}

// The two recalibration modes must reproduce the published fixture values
// and must never be interchangeable.
func TestRecalibrationMatchesFixture(t *testing.T) {
	fx := loadFixture(t)

	// Mode 1: keep world pose fixed, re-interpret local coordinates.
	keep := testProject(t, vecFrom(fx.FrameTranslation), vecFrom(fx.LocalPoint))
	worldBefore, err := keep.TipWorldPose(keep.Points[0])
	if err != nil {
		t.Fatal(err)
	}
	res, err := keep.RecalibrateKeepWorld("w", transform.Transform{P: vecFrom(fx.NewFrameTranslation), Q: transform.Quat{W: 1}})
	if err != nil {
		t.Fatal(err)
	}
	if res.Mode != ModeKeepWorld {
		t.Fatalf("mode = %q, want %q", res.Mode, ModeKeepWorld)
	}
	assertVec(t, "keep_world local", keep.Points[0].Pose.P, vecFrom(fx.KeepWorldExpectedLocal))
	worldAfter, err := keep.TipWorldPose(keep.Points[0])
	if err != nil {
		t.Fatal(err)
	}
	assertVec(t, "keep_world world unchanged", worldAfter.P, worldBefore.P)

	// Mode 2: ride along with the frame; local coordinates stay untouched.
	move := testProject(t, vecFrom(fx.FrameTranslation), vecFrom(fx.LocalPoint))
	res, err = move.RecalibrateMoveWithFrame("w", transform.Transform{P: vecFrom(fx.NewFrameTranslation), Q: transform.Quat{W: 1}})
	if err != nil {
		t.Fatal(err)
	}
	if res.Mode != ModeMoveWithFrame {
		t.Fatalf("mode = %q, want %q", res.Mode, ModeMoveWithFrame)
	}
	assertVec(t, "move_with_frame local unchanged", move.Points[0].Pose.P, vecFrom(fx.LocalPoint))
	movedWorld, err := move.TipWorldPose(move.Points[0])
	if err != nil {
		t.Fatal(err)
	}
	assertVec(t, "move_with_frame world", movedWorld.P, vecFrom(fx.MoveWithFrameExpectedWorld))

	// The two saves produce different stored local coordinates: they are
	// not two names for the same operation.
	if keep.Points[0].Pose.P == move.Points[0].Pose.P {
		t.Fatal("recalibration modes collapsed into the same saved pose")
	}
}

func TestCoordinateRoundTrip(t *testing.T) {
	q, err := transform.FromAxisAngle(transform.Vec3{Y: 1}, 0.6)
	if err != nil {
		t.Fatal(err)
	}
	p := &Project{
		SchemaVersion: SchemaVersion, ID: "rt", Title: "rt", Units: UnitMillimeters,
		Frames: []Frame{{ID: "w", Name: "w", Base: transform.Transform{P: transform.Vec3{X: 12, Y: -8, Z: 4}, Q: q}}},
		Tools:  []Tool{{ID: "tool", Name: "tool", Tip: transform.Identity()}},
		Points: []Point{{ID: "pt", FrameID: "w", ToolID: "tool",
			Pose: transform.Transform{P: transform.Vec3{X: 3, Y: 5, Z: -2}, Q: transform.Quat{W: 1}}}},
	}
	world, err := p.TipWorldPose(p.Points[0])
	if err != nil {
		t.Fatal(err)
	}

	// View the same world pose from base and workpiece coordinates, then
	// convert back: every hop must be lossless.
	inBase, err := p.PoseInFrame(world, "base")
	if err != nil {
		t.Fatal(err)
	}
	assertTransform(t, "base view", inBase, world)

	inWork, err := p.PoseInFrame(world, "w")
	if err != nil {
		t.Fatal(err)
	}
	frame, _ := p.FindFrame("w")
	roundTripped := transform.Compose(frame.Base, inWork)
	assertTransform(t, "workpiece round trip", roundTripped, world)
}

func TestToolOffsetShowsFlangeAndTip(t *testing.T) {
	// Eccentric, tilted tool.
	qTip, err := transform.FromAxisAngle(transform.Vec3{X: 1}, 0.3)
	if err != nil {
		t.Fatal(err)
	}
	p := &Project{
		SchemaVersion: SchemaVersion, ID: "tool", Title: "tool", Units: UnitMillimeters,
		Frames: []Frame{{ID: "w", Name: "w", Base: transform.Identity()}},
		Tools:  []Tool{{ID: "ecc", Name: "ecc", Tip: transform.Transform{P: transform.Vec3{Y: 40, Z: 100}, Q: qTip}}},
		Points: []Point{
			{ID: "a", FrameID: "w", ToolID: "ecc", Pose: transform.Transform{P: transform.Vec3{Z: 200}, Q: transform.Quat{W: 1}}},
			{ID: "b", FrameID: "w", ToolID: "ecc", Pose: transform.Transform{P: transform.Vec3{X: 50, Z: 200}, Q: transform.Quat{W: 1}}},
		},
		Paths: []Path{{ID: "path", PointIDs: []string{"a", "b"}, SegmentsPerSample: 4}},
	}

	samples, err := p.ResolvePath("path")
	if err != nil {
		t.Fatal(err)
	}
	if len(samples) != 5 {
		t.Fatalf("samples = %d, want 5", len(samples))
	}
	for _, s := range samples {
		// flange ∘ tipOffset must reconstruct the tip pose at every step.
		rebuilt := transform.Compose(s.Flange, p.Tools[0].Tip)
		assertTransform(t, "flange+offset=tip", rebuilt, s.Tip)
		if s.Flange.P == s.Tip.P && s.Flange.Q == s.Tip.Q {
			t.Fatal("eccentric tool produced identical flange and tip trajectories")
		}
	}

	tipBefore := samples[2].Tip
	flangeBefore := samples[2].Flange

	// Change the tool offset: taught tip poses stay fixed, the flange
	// trajectory must move in both position and orientation.
	p.Tools[0].Tip = transform.Transform{P: transform.Vec3{Y: 55, Z: 110}, Q: transform.Quat{W: 1}}
	samples2, err := p.ResolvePath("path")
	if err != nil {
		t.Fatal(err)
	}
	assertTransform(t, "tip fixed after tool change", samples2[2].Tip, tipBefore)
	if samples2[2].Flange.P == flangeBefore.P {
		t.Fatal("flange position did not react to the tool offset change")
	}
	if samples2[2].Flange.Q == flangeBefore.Q {
		t.Fatal("flange orientation did not react to the tool tilt change")
	}
}

func TestUnitSwitchDoesNotRescale(t *testing.T) {
	p := testProject(t, transform.Vec3{X: 25.4}, transform.Vec3{X: 25.4})
	before := p.Points[0].Pose.P
	if err := p.SwitchUnits(UnitInches); err != nil {
		t.Fatal(err)
	}
	if p.Units != UnitInches {
		t.Fatal("unit label did not switch")
	}
	assertVec(t, "stored point after mm->in", p.Points[0].Pose.P, before)
	if err := p.SwitchUnits(UnitMillimeters); err != nil {
		t.Fatal(err)
	}
	assertVec(t, "stored point after in->mm", p.Points[0].Pose.P, before)

	mm, err := ToMillimeters(1, UnitInches)
	if err != nil {
		t.Fatal(err)
	}
	assertScalar(t, "1in in mm", mm, 25.4)
	in, err := FromMillimeters(25.4, UnitInches)
	if err != nil {
		t.Fatal(err)
	}
	assertScalar(t, "25.4mm in in", in, 1)
}

func TestSaveLoadRoundTrip(t *testing.T) {
	p := testProject(t, transform.Vec3{X: 1, Y: 2}, transform.Vec3{X: 3})
	path := filepath.Join(t.TempDir(), "project.json")
	if err := Save(p, path); err != nil {
		t.Fatal(err)
	}
	got, err := Load(path)
	if err != nil {
		t.Fatal(err)
	}
	if got.Title != p.Title || len(got.Points) != 1 {
		t.Fatalf("loaded project mismatch: %+v", got)
	}
	assertVec(t, "loaded point", got.Points[0].Pose.P, p.Points[0].Pose.P)
}

func TestValidateRejects(t *testing.T) {
	good := testProject(t, transform.Vec3{}, transform.Vec3{})
	if err := good.Validate(); err != nil {
		t.Fatalf("good project rejected: %v", err)
	}

	bad := *good
	bad.SchemaVersion = 99
	if err := bad.Validate(); err == nil {
		t.Fatal("accepted unsupported schema version")
	}

	bad = *good
	bad.Points[0].FrameID = "missing"
	if err := bad.Validate(); err == nil {
		t.Fatal("accepted dangling frame reference")
	}

	bad = *good
	bad.Units = "furlong"
	if err := bad.Validate(); err == nil {
		t.Fatal("accepted unsupported unit")
	}
}

func TestNearHalfTurnPathAngles(t *testing.T) {
	qHalf, err := transform.FromAxisAngle(transform.Vec3{Z: 1}, 178*math.Pi/180)
	if err != nil {
		t.Fatal(err)
	}
	p := &Project{
		SchemaVersion: SchemaVersion, ID: "half", Title: "half", Units: UnitMillimeters,
		Frames: []Frame{{ID: "w", Base: transform.Identity()}},
		Tools:  []Tool{{ID: "tool", Tip: transform.Identity()}},
		Points: []Point{
			{ID: "a", FrameID: "w", ToolID: "tool", Pose: transform.Transform{P: transform.Vec3{}, Q: transform.Quat{W: 1}}},
			{ID: "b", FrameID: "w", ToolID: "tool", Pose: transform.Transform{P: transform.Vec3{X: 10}, Q: qHalf}},
		},
		Paths: []Path{{ID: "path", PointIDs: []string{"a", "b"}, SegmentsPerSample: 10}},
	}
	samples, err := p.ResolvePath("path")
	if err != nil {
		t.Fatal(err)
	}
	prev := 0.0
	for _, s := range samples {
		_, angle := s.Tip.Q.AxisAngle()
		if angle < prev-1e-12 || angle > math.Pi+1e-12 {
			t.Fatalf("non-shortest interpolation: prev=%v angle=%v", prev, angle)
		}
		prev = angle
	}
	if math.Abs(prev-178*math.Pi/180) > 1e-10 {
		t.Fatalf("end angle = %v", prev)
	}
}

func TestCloneHasNoSharedBackingArrays(t *testing.T) {
	p := testProject(t, transform.Vec3{X: 1}, transform.Vec3{X: 2})
	c := p.Clone()
	c.Points[0].Pose.P.X = 999
	c.Frames[0].Base.P.X = 888
	c.Paths = append(c.Paths, Path{ID: "extra", PointIDs: []string{"pt"}})
	if p.Points[0].Pose.P.X != 2 || p.Frames[0].Base.P.X != 1 {
		t.Fatal("clone aliased the original project's slices")
	}
	if len(p.Paths) != 0 {
		t.Fatal("clone path append mutated the original")
	}
}

func assertVec(t *testing.T, name string, got, want transform.Vec3) {
	t.Helper()
	if d := got.Sub(want).Norm(); d > 1e-10 {
		t.Errorf("%s = %+v, want %+v (dist %g)", name, got, want, d)
	}
}

func assertScalar(t *testing.T, name string, got, want float64) {
	t.Helper()
	if math.Abs(got-want) > 1e-12 {
		t.Errorf("%s = %v, want %v", name, got, want)
	}
}

func assertTransform(t *testing.T, name string, got, want transform.Transform) {
	t.Helper()
	assertVec(t, name+".p", got.P, want.P)
	// Quaternions may differ by sign; compare orientations via the
	// absolute dot product and a rotated reference vector.
	dot := got.Q.W*want.Q.W + got.Q.X*want.Q.X + got.Q.Y*want.Q.Y + got.Q.Z*want.Q.Z
	if math.Abs(math.Abs(dot)-1) > 1e-10 {
		t.Errorf("%s: quaternion dot %v not ±1 (got %+v want %+v)", name, dot, got.Q, want.Q)
	}
	v := transform.Vec3{X: 0.37, Y: -0.91, Z: 0.62}
	assertVec(t, name+".rot", got.Q.Rotate(v), want.Q.Rotate(v))
}
