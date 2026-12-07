// Package app implements the pin-route planning web application.
//
// It is a software planning/demonstration tool only: it never sends any
// hardware control command. Every node, directed edge, voltage interval and
// exclusive-relay group is taken verbatim from the supplied fixture; the
// solver adds no inferred electrical rules.
package app

import (
	"encoding/json"
	"fmt"
	"math"
	"strings"
)

// Limits stated by the task envelope.
const (
	MaxNodes  = 12
	MaxEdges  = 20
	MaxPhases = 6
)

// Node is a fixture vertex. Kind is an input-given label (drive/sense/
// terminal/junction/...); the planner only relies on the role fields of
// phases and on the kind labels for "other channels/terminals" exclusion.
type Node struct {
	ID   string `json:"id"`
	Kind string `json:"kind"`
}

// Edge is one independent switch: a directed closed voltage interval.
type Edge struct {
	ID   string  `json:"id"`
	From string  `json:"from"`
	To   string  `json:"to"`
	MinV float64 `json:"minV"`
	MaxV float64 `json:"maxV"`
}

// Phase is one test phase: a drive channel and a sense channel must each
// reach the same target terminal with a mutually disjoint directed path.
type Phase struct {
	ID       string   `json:"id"`
	Drive    string   `json:"drive"`
	Sense    string   `json:"sense"`
	Terminal string   `json:"terminal"`
	Voltage  *float64 `json:"voltage,omitempty"`
}

// Group is one exclusive relay group: at most one of its edge IDs may be
// closed within a single phase.
type Group []string

// UnmarshalJSON accepts both ["r1","r2"] and object forms
// {"edges":["r1","r2"]} / {"members":[...]} / {"ids":[...]}.
func (g *Group) UnmarshalJSON(data []byte) error {
	var ids []string
	if err := json.Unmarshal(data, &ids); err == nil {
		*g = Group(ids)
		return nil
	}
	var obj struct {
		Edges   []string `json:"edges"`
		Members []string `json:"members"`
		IDs     []string `json:"ids"`
	}
	if err := json.Unmarshal(data, &obj); err != nil {
		return fmt.Errorf("exclusive group must be an array of edge ids: %w", err)
	}
	switch {
	case len(obj.Edges) > 0:
		*g = Group(obj.Edges)
	case len(obj.Members) > 0:
		*g = Group(obj.Members)
	case len(obj.IDs) > 0:
		*g = Group(obj.IDs)
	default:
		*g = Group{}
	}
	return nil
}

// Fixture is the complete editable graph input.
type Fixture struct {
	Provenance      string   `json:"provenance"`
	Voltage         *float64 `json:"voltage,omitempty"`
	Nodes           []Node   `json:"nodes"`
	Edges           []Edge   `json:"edges"`
	ExclusiveGroups []Group  `json:"exclusiveGroups"`
	Phases          []Phase  `json:"phases"`
}

// parseFixture decodes and validates a complete fixture document.
func parseFixture(input []byte) (*Fixture, error) {
	var f Fixture
	if err := json.Unmarshal(input, &f); err != nil {
		return nil, fmt.Errorf("invalid JSON fixture: %w", err)
	}
	if err := f.validate(); err != nil {
		return nil, err
	}
	return &f, nil
}

func finiteNumber(v float64) bool { return !math.IsNaN(v) && !math.IsInf(v, 0) }

func (f *Fixture) validate() error {
	if len(f.Nodes) == 0 {
		return fmt.Errorf("nodes must not be empty")
	}
	if len(f.Nodes) > MaxNodes {
		return fmt.Errorf("nodes exceed limit %d (got %d)", MaxNodes, len(f.Nodes))
	}
	if len(f.Edges) > MaxEdges {
		return fmt.Errorf("edges exceed limit %d (got %d)", MaxEdges, len(f.Edges))
	}
	if len(f.Phases) == 0 {
		return fmt.Errorf("phases must not be empty")
	}
	if len(f.Phases) > MaxPhases {
		return fmt.Errorf("phases exceed limit %d (got %d)", MaxPhases, len(f.Phases))
	}
	if f.Voltage != nil && !finiteNumber(*f.Voltage) {
		return fmt.Errorf("root voltage must be a finite number")
	}

	nodeIDs := make(map[string]int, len(f.Nodes))
	for i, n := range f.Nodes {
		if strings.TrimSpace(n.ID) == "" {
			return fmt.Errorf("nodes[%d]: id is empty", i)
		}
		if _, dup := nodeIDs[n.ID]; dup {
			return fmt.Errorf("duplicate node id %q", n.ID)
		}
		nodeIDs[n.ID] = i
	}

	edgeIDs := make(map[string]int, len(f.Edges))
	for i, e := range f.Edges {
		if strings.TrimSpace(e.ID) == "" {
			return fmt.Errorf("edges[%d]: id is empty", i)
		}
		if _, dup := edgeIDs[e.ID]; dup {
			return fmt.Errorf("duplicate edge id %q", e.ID)
		}
		edgeIDs[e.ID] = i
		if _, ok := nodeIDs[e.From]; !ok {
			return fmt.Errorf("edge %q: from node %q does not exist", e.ID, e.From)
		}
		if _, ok := nodeIDs[e.To]; !ok {
			return fmt.Errorf("edge %q: to node %q does not exist", e.ID, e.To)
		}
		if !finiteNumber(e.MinV) || !finiteNumber(e.MaxV) {
			return fmt.Errorf("edge %q: voltage bounds must be finite numbers", e.ID)
		}
		if e.MinV > e.MaxV {
			return fmt.Errorf("edge %q: minV %.3g > maxV %.3g", e.ID, e.MinV, e.MaxV)
		}
	}

	phaseIDs := make(map[string]bool, len(f.Phases))
	for i, p := range f.Phases {
		if strings.TrimSpace(p.ID) == "" {
			return fmt.Errorf("phases[%d]: id is empty", i)
		}
		if phaseIDs[p.ID] {
			return fmt.Errorf("duplicate phase id %q", p.ID)
		}
		phaseIDs[p.ID] = true
		if _, ok := nodeIDs[p.Drive]; !ok {
			return fmt.Errorf("phase %q: drive node %q does not exist", p.ID, p.Drive)
		}
		if _, ok := nodeIDs[p.Sense]; !ok {
			return fmt.Errorf("phase %q: sense node %q does not exist", p.ID, p.Sense)
		}
		if _, ok := nodeIDs[p.Terminal]; !ok {
			return fmt.Errorf("phase %q: terminal node %q does not exist", p.ID, p.Terminal)
		}
		if p.Voltage != nil && !finiteNumber(*p.Voltage) {
			return fmt.Errorf("phase %q: voltage must be a finite number", p.ID)
		}
		if f.effectiveVoltage(p) == nil {
			return fmt.Errorf("phase %q: no voltage (set root voltage or phase voltage)", p.ID)
		}
	}

	for gi, g := range f.ExclusiveGroups {
		seen := make(map[string]bool, len(g))
		for _, id := range g {
			if _, ok := edgeIDs[id]; !ok {
				return fmt.Errorf("exclusiveGroups[%d]: edge %q does not exist", gi, id)
			}
			seen[id] = true
		}
		_ = seen
	}
	return nil
}

// effectiveVoltage returns the phase override when present, else the root
// fixture voltage. The caller has validated that at least one exists.
func (f *Fixture) effectiveVoltage(p Phase) *float64 {
	if p.Voltage != nil {
		return p.Voltage
	}
	return f.Voltage
}

// voltageContains reports whether the closed interval [minV,maxV] contains v.
func voltageContains(e Edge, v float64) bool {
	return e.MinV <= v && v <= e.MaxV
}
