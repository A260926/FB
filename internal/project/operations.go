package project

import (
	"fmt"

	"teachpoint/internal/transform"
)

// TipWorldPose resolves a taught point to the tool-tip pose in the base
// (world) frame: frameBase ∘ localPose.
func (p *Project) TipWorldPose(pt Point) (transform.Transform, error) {
	frame, err := p.FindFrame(pt.FrameID)
	if err != nil {
		return transform.Transform{}, err
	}
	return transform.Compose(frame.Base, pt.Pose), nil
}

// FlangeWorldPose resolves the flange pose belonging to a taught point.
// The tip carries the tool offset, so flange = tipWorld ∘ tipOffset⁻¹.
// Changing the tool offset moves the flange while the taught tip pose
// stays put; both trajectories are shown together to make that visible.
func (p *Project) FlangeWorldPose(pt Point) (transform.Transform, error) {
	tool, err := p.FindTool(pt.ToolID)
	if err != nil {
		return transform.Transform{}, err
	}
	tipWorld, err := p.TipWorldPose(pt)
	if err != nil {
		return transform.Transform{}, err
	}
	return transform.Compose(tipWorld, tool.Tip.Inverse()), nil
}

// PoseInFrame expresses an arbitrary world pose in the named frame.
// Passing the base frame id "base" returns the pose unchanged. Used to
// display one and the same pose under workpiece/base/tool coordinates.
func (p *Project) PoseInFrame(world transform.Transform, frameID string) (transform.Transform, error) {
	if frameID == "base" {
		return world, nil
	}
	if f, err := p.FindFrame(frameID); err == nil {
		return transform.Compose(f.Base.Inverse(), world), nil
	}
	if t, err := p.FindTool(frameID); err == nil {
		// A tool frame is attached to the flange; express the world pose
		// relative to a flange placed at the world origin with the tool's
		// own orientation, which is the standard "tool coordinates" view.
		toolFrame := transform.Transform{Q: t.Tip.Q}
		return transform.Compose(toolFrame.Inverse(), world), nil
	}
	return transform.Transform{}, fmt.Errorf("project: unknown frame or tool %q", frameID)
}

// RecalibrationResult records one explicitly chosen recalibration action.
// Mode names the semantics; the two modes are never merged into one save.
type RecalibrationResult struct {
	FrameID    string              `json:"frameId"`
	Mode       string              `json:"mode"`
	OldBase    transform.Transform `json:"oldBase"`
	NewBase    transform.Transform `json:"newBase"`
	PointsKept int                 `json:"pointsKept"`
}

// RecalibrateKeepWorld re-defines a workpiece frame while keeping every
// taught pose fixed in world space. Local coordinates are re-interpreted:
// pose' = newBase⁻¹ ∘ oldBase ∘ pose. The path preview does not move.
func (p *Project) RecalibrateKeepWorld(frameID string, newBase transform.Transform) (RecalibrationResult, error) {
	old, err := p.FindFrame(frameID)
	if err != nil {
		return RecalibrationResult{}, err
	}
	q, err := newBase.Q.Normalized()
	if err != nil {
		return RecalibrationResult{}, err
	}
	newBase.Q = q
	reinterpret := transform.Compose(newBase.Inverse(), old.Base)
	kept := 0
	for i := range p.Points {
		if p.Points[i].FrameID == frameID {
			p.Points[i].Pose = transform.Compose(reinterpret, p.Points[i].Pose)
			kept++
		}
	}
	for i := range p.Frames {
		if p.Frames[i].ID == frameID {
			p.Frames[i].Base = newBase
		}
	}
	return RecalibrationResult{
		FrameID: frameID, Mode: ModeKeepWorld,
		OldBase: old.Base, NewBase: newBase, PointsKept: kept,
	}, nil
}

// RecalibrateMoveWithFrame re-defines a workpiece frame while leaving the
// stored local coordinates untouched, so the whole path rides along with
// the workpiece. World poses change by newBase ∘ oldBase⁻¹.
func (p *Project) RecalibrateMoveWithFrame(frameID string, newBase transform.Transform) (RecalibrationResult, error) {
	old, err := p.FindFrame(frameID)
	if err != nil {
		return RecalibrationResult{}, err
	}
	q, err := newBase.Q.Normalized()
	if err != nil {
		return RecalibrationResult{}, err
	}
	newBase.Q = q
	kept := 0
	for i := range p.Points {
		if p.Points[i].FrameID == frameID {
			kept++ // poses intentionally unchanged
		}
	}
	for i := range p.Frames {
		if p.Frames[i].ID == frameID {
			p.Frames[i].Base = newBase
		}
	}
	return RecalibrationResult{
		FrameID: frameID, Mode: ModeMoveWithFrame,
		OldBase: old.Base, NewBase: newBase, PointsKept: kept,
	}, nil
}

// Sample is one interpolated Cartesian pose along a path.
type Sample struct {
	T      float64             `json:"t"`
	Tip    transform.Transform `json:"tip"`
	Flange transform.Transform `json:"flange"`
}

// ResolvePath samples a path into parallel tip and flange trajectories.
// Positions use linear interpolation, orientations use shortest-rotation
// quaternion slerp (opposite quaternion signs are the same orientation).
//
// The tool is a rigid extension of the flange, so flange poses are not
// interpolated independently: each tip sample is converted to its flange
// through the tool of the segment's starting point. The identity
// flange ∘ tipOffset == tip therefore holds at every sample, and a tool
// offset change moves the flange in both position and orientation while
// the taught tip trajectory stays fixed.
func (p *Project) ResolvePath(pathID string) ([]Sample, error) {
	var path *Path
	for i := range p.Paths {
		if p.Paths[i].ID == pathID {
			path = &p.Paths[i]
			break
		}
	}
	if path == nil {
		return nil, fmt.Errorf("project: unknown path %q", pathID)
	}
	if len(path.PointIDs) < 2 {
		return nil, fmt.Errorf("project: path %q needs at least two points", pathID)
	}

	segments := path.SegmentsPerSample
	if segments < 1 {
		segments = 10
	}

	tipPoses := make([]transform.Transform, len(path.PointIDs))
	tools := make([]Tool, len(path.PointIDs))
	for i, id := range path.PointIDs {
		pt, err := p.FindPoint(id)
		if err != nil {
			return nil, err
		}
		tipPoses[i], err = p.TipWorldPose(pt)
		if err != nil {
			return nil, err
		}
		tools[i], err = p.FindTool(pt.ToolID)
		if err != nil {
			return nil, err
		}
	}

	out := make([]Sample, 0, (len(tipPoses)-1)*segments+1)
	for i := 0; i+1 < len(tipPoses); i++ {
		// Within a segment the flange is derived with the starting
		// point's tool, so the rigid link is exact at every sample.
		offsetInv := tools[i].Tip.Inverse()
		for k := 0; k < segments; k++ {
			t := float64(k) / float64(segments)
			tip := interpolate(tipPoses[i], tipPoses[i+1], t)
			out = append(out, Sample{
				T:      (float64(i) + t) / float64(len(tipPoses)-1),
				Tip:    tip,
				Flange: transform.Compose(tip, offsetInv),
			})
		}
	}
	last := len(tipPoses) - 1
	tip := tipPoses[last]
	out = append(out, Sample{
		T: 1, Tip: tip,
		Flange: transform.Compose(tip, tools[last].Tip.Inverse()),
	})
	return out, nil
}

func interpolate(a, b transform.Transform, t float64) transform.Transform {
	return transform.Transform{
		P: transform.LerpPoint(a.P, b.P, t),
		Q: transform.Slerp(a.Q, b.Q, t),
	}
}
