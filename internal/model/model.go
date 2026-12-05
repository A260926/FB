// Package model contains the JSON data model shared by the HTTP API, the
// route enumerator and the fairness solver.  The model deliberately keeps
// segment identity (the ID) separate from geometry (the endpoints): two
// segments may connect the same pair of checkpoints and still be different
// training resources.
package model

// Course is a complete forked-relay training course.
//
// Directions is an explicit, mandatory field on every segment.  A missing or
// empty value is a validation error; the solver never silently guesses that a
// segment may be used backwards.
type Course struct {
	SchemaVersion  int             `json:"schemaVersion"`
	Name           string          `json:"name"`
	Teams          int             `json:"teams"`
	Legs           []Leg           `json:"legs"`
	Checkpoints    []Checkpoint    `json:"checkpoints"`
	Edges          []Segment       `json:"edges"`
	ForbiddenPairs []ForbiddenPair `json:"forbiddenPairs,omitempty"`
}

// Leg describes one relay leg.  Every team runs all legs.
type Leg struct {
	Number int    `json:"number"`
	Name   string `json:"name"`
	Start  string `json:"start"`
	Finish string `json:"finish"`
}

type Checkpoint struct {
	ID   string  `json:"id"`
	Name string  `json:"name"`
	X    float64 `json:"x"`
	Y    float64 `json:"y"`
}

// Segment is one training segment.  Directions must contain "forward" and/or
// "reverse" (not both empty, no duplicates, no other values).  Length is in
// metres and is used only for display / total-length comparison; fairness is
// computed from the per-segment usage counts.
type Segment struct {
	ID         string   `json:"id"`
	From       string   `json:"from"`
	To         string   `json:"to"`
	Length     float64  `json:"length"`
	Directions []string `json:"directions"`
}

// ForbiddenPair says that traversing Before and then After as two consecutive
// segments is illegal inside one leg.  The pair is ordered and one-directional
// (add the reverse ordering separately if it should also be forbidden).
type ForbiddenPair struct {
	Before string `json:"before"`
	After  string `json:"after"`
}

// Lock pins one team's one leg to one legal route ID.
type Lock struct {
	Team    int    `json:"team"`
	Leg     int    `json:"leg"`
	RouteID string `json:"routeId"`
}

// Scenario is what the editor loads and posts.  Keeping locks with the course
// makes it possible to reproduce a "no solution because of these locks"
// report exactly.
type Scenario struct {
	Name        string   `json:"name,omitempty"`
	Description string   `json:"description,omitempty"`
	Course      Course   `json:"course"`
	Locks       []Lock   `json:"locks,omitempty"`
	Notes       []string `json:"notes,omitempty"`
	// Expectations let fixtures self-describe their intended outcome so the
	// fixture test suite can verify the domain semantics instead of only
	// checking that files parse.
	Expectations *Expectations `json:"expectations,omitempty"`
}

// Expectations is optional metadata used by tests and by the fixture loader.
type Expectations struct {
	Status              string   `json:"status,omitempty"` // fair | unsat
	Code                string   `json:"code,omitempty"`
	EqualTotals         *bool    `json:"equalTotals,omitempty"`
	CountsEqual         *bool    `json:"countsEqual,omitempty"`
	AllDistinct         *bool    `json:"allDistinct,omitempty"`
	MinUnbalancedEdges  *int     `json:"minUnbalancedEdges,omitempty"`
	HasInvalidLock      *bool    `json:"hasInvalidLock,omitempty"`
	MinimalReleaseCount *int     `json:"minimalReleaseCount,omitempty"`
	ForbiddenPairs      []string `json:"forbiddenPairs,omitempty"`
}

const (
	MaxTeams = 8
	MaxLegs  = 4
	MaxEdges = 30
)

func (c *Course) LegByNumber(n int) *Leg {
	for i := range c.Legs {
		if c.Legs[i].Number == n {
			return &c.Legs[i]
		}
	}
	return nil
}

func (c *Course) CheckpointByID(id string) *Checkpoint {
	for i := range c.Checkpoints {
		if c.Checkpoints[i].ID == id {
			return &c.Checkpoints[i]
		}
	}
	return nil
}

func (c *Course) EdgeByID(id string) *Segment {
	for i := range c.Edges {
		if c.Edges[i].ID == id {
			return &c.Edges[i]
		}
	}
	return nil
}
