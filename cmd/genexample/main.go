// Command genexample writes the bundled example project: an eccentric
// tool on a tilted workpiece, including a near-half-turn orientation
// pair and a quaternion stored with the opposite (equivalent) sign.
package main

import (
	"fmt"
	"math"
	"os"
	"path/filepath"

	"teachpoint/internal/project"
	"teachpoint/internal/transform"
)

func quatAxisAngle(axis transform.Vec3, deg float64) transform.Quat {
	q, err := transform.FromAxisAngle(axis, deg*math.Pi/180)
	if err != nil {
		panic(err)
	}
	return q
}

func main() {
	out := filepath.Join("examples", "eccentric-tilted.json")
	if len(os.Args) > 1 {
		out = os.Args[1]
	}

	// Tilted workpiece frame: translated and rotated 25° about base Y.
	workpiece := project.Frame{
		ID:   "frame-workpiece",
		Name: "倾斜工件坐标",
		Base: transform.Transform{
			P: transform.Vec3{X: 300, Z: 50},
			Q: quatAxisAngle(transform.Vec3{Y: 1}, 25),
		},
	}

	// Eccentric tool: TCP offset sideways from the flange plus a 10°
	// tip tilt, so position and orientation both differ from the flange.
	tool := project.Tool{
		ID:   "tool-eccentric",
		Name: "偏心工具",
		Tip: transform.Transform{
			P: transform.Vec3{Y: 35, Z: 120},
			Q: quatAxisAngle(transform.Vec3{X: 1}, 10),
		},
	}

	// Near-half-turn pair: identity → 178° about Z. P3 stores the same
	// orientation as P2 under the opposite quaternion sign.
	qHalf := quatAxisAngle(transform.Vec3{Z: 1}, 178)
	qHalfOpposite := transform.Quat{W: -qHalf.W, X: -qHalf.X, Y: -qHalf.Y, Z: -qHalf.Z}

	points := []project.Point{
		{
			ID: "p-approach", Name: "接近点", FrameID: workpiece.ID, ToolID: tool.ID,
			Pose: transform.Transform{P: transform.Vec3{Z: 150}, Q: transform.Quat{W: 1}},
		},
		{
			ID: "p-dip", Name: "下探点", FrameID: workpiece.ID, ToolID: tool.ID,
			Pose: transform.Transform{P: transform.Vec3{X: 80, Z: 120}, Q: qHalf},
			Note: "相对接近点绕 Z 转 178°，接近半周，验证最短旋转插值",
		},
		{
			ID: "p-across", Name: "横移点", FrameID: workpiece.ID, ToolID: tool.ID,
			Pose: transform.Transform{P: transform.Vec3{X: 80, Y: 60, Z: 120}, Q: qHalfOpposite},
			Note: "与下探点同姿态，四元数取相反符号",
		},
		{
			ID: "p-retreat", Name: "退回点", FrameID: workpiece.ID, ToolID: tool.ID,
			Pose: transform.Transform{P: transform.Vec3{Y: 60, Z: 150}, Q: transform.Quat{W: 1}},
		},
	}

	p := &project.Project{
		SchemaVersion: project.SchemaVersion,
		ID:            "example-eccentric-tilted",
		Title:         "偏心工具与倾斜工件示例",
		Units:         project.UnitMillimeters,
		Frames:        []project.Frame{workpiece},
		Tools:         []project.Tool{tool},
		Points:        points,
		Paths: []project.Path{{
			ID: "path-1", Name: "演示路径",
			PointIDs:          []string{"p-approach", "p-dip", "p-across", "p-retreat"},
			SegmentsPerSample: 12,
		}},
	}

	if err := project.Save(p, out); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	fmt.Println("wrote", out)
}
