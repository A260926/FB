// Command verify prints the headline numeric checks against the public
// fixture and the shipped example, without starting any server or
// touching a robot. The same assertions exist as repeatable tests; this
// command makes the numbers visible during training.
package main

import (
	"fmt"
	"math"
	"os"

	"teachpoint/internal/project"
	"teachpoint/internal/transform"
)

func main() {
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, "verify failed:", err)
		os.Exit(1)
	}
}

func run() error {
	// 1. Recalibration semantics on a pure-translation frame, matching
	//    fixtures/sample.json numerically.
	oldBase := transform.Transform{P: transform.Vec3{X: 100}, Q: transform.Quat{W: 1}}
	newBase := transform.Transform{P: transform.Vec3{X: 120}, Q: transform.Quat{W: 1}}
	local := transform.Transform{P: transform.Vec3{X: 10}, Q: transform.Quat{W: 1}}

	keep := &project.Project{
		SchemaVersion: project.SchemaVersion, ID: "v", Title: "v", Units: project.UnitMillimeters,
		Frames: []project.Frame{{ID: "w", Base: oldBase}},
		Tools:  []project.Tool{{ID: "t", Tip: transform.Identity()}},
		Points: []project.Point{{ID: "p", FrameID: "w", ToolID: "t", Pose: local}},
	}
	worldBefore, _ := keep.TipWorldPose(keep.Points[0])
	if _, err := keep.RecalibrateKeepWorld("w", newBase); err != nil {
		return err
	}
	worldAfter, _ := keep.TipWorldPose(keep.Points[0])
	fmt.Printf("keep_world:        new local x=%v (want -10), world x=%v (want 110, unchanged=%v)\n",
		keep.Points[0].Pose.P.X, worldAfter.P.X, worldAfter.P.Sub(worldBefore.P).Norm() < 1e-12)

	move := &project.Project{
		SchemaVersion: project.SchemaVersion, ID: "v", Title: "v", Units: project.UnitMillimeters,
		Frames: []project.Frame{{ID: "w", Base: oldBase}},
		Tools:  []project.Tool{{ID: "t", Tip: transform.Identity()}},
		Points: []project.Point{{ID: "p", FrameID: "w", ToolID: "t", Pose: local}},
	}
	if _, err := move.RecalibrateMoveWithFrame("w", newBase); err != nil {
		return err
	}
	movedWorld, _ := move.TipWorldPose(move.Points[0])
	fmt.Printf("move_with_frame:   local x=%v (want 10, untouched), world x=%v (want 130)\n",
		move.Points[0].Pose.P.X, movedWorld.P.X)

	// 2. Shortest-rotation slerp near a half turn, both quaternion signs.
	q0 := transform.Quat{W: 1}
	q1, err := transform.FromAxisAngle(transform.Vec3{Z: 1}, 178*math.Pi/180)
	if err != nil {
		return err
	}
	q1Opp := transform.Quat{W: -q1.W, X: -q1.X, Y: -q1.Y, Z: -q1.Z}
	qm := transform.Slerp(q0, q1, 0.5)
	qmOpp := transform.Slerp(q0, q1Opp, 0.5)
	_, mid := qm.AxisAngle()
	_, midOpp := qmOpp.AxisAngle()
	fmt.Printf("slerp 178° mid:    angle=%.4f° (want 89°), opposite-sign equal=%v\n",
		mid*180/math.Pi, math.Abs(mid-midOpp) < 1e-12)

	// 3. Shipped example: dual trajectories and flange reconstruction.
	p, err := project.Load("examples/eccentric-tilted.json")
	if err != nil {
		return err
	}
	samples, err := p.ResolvePath("path-1")
	if err != nil {
		return err
	}
	maxErr := 0.0
	for _, s := range samples {
		rebuilt := transform.Compose(s.Flange, p.Tools[0].Tip)
		if d := rebuilt.P.Sub(s.Tip.P).Norm(); d > maxErr {
			maxErr = d
		}
	}
	fmt.Printf("example:           samples=%d, max |flange∘tip − tip| position error=%.3g mm\n",
		len(samples), maxErr)
	return nil
}
