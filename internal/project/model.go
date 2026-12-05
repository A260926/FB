// Package project holds the teach-point project model and its domain
// rules: coordinate-frame round trips, the two distinct workpiece
// recalibration semantics, flange/TCP trajectory resolution and unit
// handling. All stored distances are millimetres; the Units field only
// controls display and entry.
package project

import (
	"errors"
	"fmt"

	"teachpoint/internal/transform"
)

// SchemaVersion is the accepted project file version.
const SchemaVersion = 1

// Recalibration modes. They are deliberately separate: saving a
// recalibration always names one of the two semantics explicitly.
const (
	// ModeKeepWorld keeps every point fixed in base/world space; local
	// coordinates in the recalibrated frame are re-interpreted.
	ModeKeepWorld = "keep_world"
	// ModeMoveWithFrame keeps local coordinates untouched, so the whole
	// path moves together with the workpiece frame.
	ModeMoveWithFrame = "move_with_frame"
)

// Supported length units for display and entry.
const (
	UnitMillimeters = "mm"
	UnitInches      = "in"
)

// Frame is a named rigid frame whose transform is expressed in the base
// (world) frame. A typical workpiece frame is tilted and/or shifted
// relative to the base.
type Frame struct {
	ID   string              `json:"id"`
	Name string              `json:"name"`
	Base transform.Transform `json:"base"`
}

// Tool describes a TCP: the transform from the robot flange to the tool
// tip. An eccentric tool has a non-zero translation, a tilted tip adds a
// rotation.
type Tool struct {
	ID   string              `json:"id"`
	Name string              `json:"name"`
	Tip  transform.Transform `json:"tip"`
}

// Point is a taught Cartesian pose. The pose of the tool tip is stored
// relative to the named frame (normally the workpiece frame), never as a
// raw world pose.
type Point struct {
	ID      string              `json:"id"`
	Name    string              `json:"name"`
	FrameID string              `json:"frameId"`
	ToolID  string              `json:"toolId"`
	Pose    transform.Transform `json:"pose"`
	Note    string              `json:"note,omitempty"`
}

// Path is an ordered sequence of taught points previewed as a Cartesian
// path. SegmentsPerSample controls the interpolation density per segment.
type Path struct {
	ID                string   `json:"id"`
	Name              string   `json:"name"`
	PointIDs          []string `json:"pointIds"`
	SegmentsPerSample int      `json:"segmentsPerSample"`
}

// Project is the document saved to and loaded from disk.
type Project struct {
	SchemaVersion int     `json:"schemaVersion"`
	ID            string  `json:"id"`
	Title         string  `json:"title"`
	Units         string  `json:"units"`
	Frames        []Frame `json:"frames"`
	Tools         []Tool  `json:"tools"`
	Points        []Point `json:"points"`
	Paths         []Path  `json:"paths"`
}

// Clone returns an independent copy so in-place operations (e.g. a
// recalibration) cannot alias the caller's slice backing arrays.
func (p *Project) Clone() *Project {
	c := *p
	c.Frames = append([]Frame(nil), p.Frames...)
	c.Tools = append([]Tool(nil), p.Tools...)
	c.Points = append([]Point(nil), p.Points...)
	c.Paths = make([]Path, len(p.Paths))
	for i, pa := range p.Paths {
		c.Paths[i] = pa
		c.Paths[i].PointIDs = append([]string(nil), pa.PointIDs...)
	}
	return &c
}

// FindFrame returns the frame with the given id, or an error.
func (p *Project) FindFrame(id string) (Frame, error) {
	for _, f := range p.Frames {
		if f.ID == id {
			return f, nil
		}
	}
	return Frame{}, fmt.Errorf("project: unknown frame %q", id)
}

// FindTool returns the tool with the given id, or an error.
func (p *Project) FindTool(id string) (Tool, error) {
	for _, t := range p.Tools {
		if t.ID == id {
			return t, nil
		}
	}
	return Tool{}, fmt.Errorf("project: unknown tool %q", id)
}

// FindPoint returns the point with the given id, or an error.
func (p *Project) FindPoint(id string) (Point, error) {
	for _, pt := range p.Points {
		if pt.ID == id {
			return pt, nil
		}
	}
	return Point{}, fmt.Errorf("project: unknown point %q", id)
}

// Validate checks structural integrity and normalizes quaternions in
// place. It does not reach out to any robot: poses are Cartesian only.
func (p *Project) Validate() error {
	if p.SchemaVersion != SchemaVersion {
		return fmt.Errorf("project: unsupported schemaVersion %d", p.SchemaVersion)
	}
	if p.Units != UnitMillimeters && p.Units != UnitInches {
		return fmt.Errorf("project: unsupported units %q", p.Units)
	}
	frameIDs := map[string]bool{}
	for i := range p.Frames {
		f := &p.Frames[i]
		if f.ID == "" {
			return errors.New("project: frame without id")
		}
		if frameIDs[f.ID] {
			return fmt.Errorf("project: duplicate frame id %q", f.ID)
		}
		frameIDs[f.ID] = true
		q, err := f.Base.Q.Normalized()
		if err != nil {
			return fmt.Errorf("project: frame %q: %w", f.ID, err)
		}
		f.Base.Q = q
	}
	toolIDs := map[string]bool{}
	for i := range p.Tools {
		t := &p.Tools[i]
		if t.ID == "" {
			return errors.New("project: tool without id")
		}
		if toolIDs[t.ID] {
			return fmt.Errorf("project: duplicate tool id %q", t.ID)
		}
		toolIDs[t.ID] = true
		q, err := t.Tip.Q.Normalized()
		if err != nil {
			return fmt.Errorf("project: tool %q: %w", t.ID, err)
		}
		t.Tip.Q = q
	}
	pointIDs := map[string]bool{}
	for i := range p.Points {
		pt := &p.Points[i]
		if pt.ID == "" {
			return errors.New("project: point without id")
		}
		if pointIDs[pt.ID] {
			return fmt.Errorf("project: duplicate point id %q", pt.ID)
		}
		pointIDs[pt.ID] = true
		if !frameIDs[pt.FrameID] {
			return fmt.Errorf("project: point %q references missing frame %q", pt.ID, pt.FrameID)
		}
		if !toolIDs[pt.ToolID] {
			return fmt.Errorf("project: point %q references missing tool %q", pt.ID, pt.ToolID)
		}
		q, err := pt.Pose.Q.Normalized()
		if err != nil {
			return fmt.Errorf("project: point %q: %w", pt.ID, err)
		}
		pt.Pose.Q = q
	}
	for _, path := range p.Paths {
		seen := map[string]bool{}
		for _, id := range path.PointIDs {
			if !pointIDs[id] {
				return fmt.Errorf("project: path %q references missing point %q", path.ID, id)
			}
			if seen[id] {
				return fmt.Errorf("project: path %q repeats point %q", path.ID, id)
			}
			seen[id] = true
		}
	}
	return nil
}
