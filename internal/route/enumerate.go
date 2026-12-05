// Package route enumerates every legal simple route from a leg's start to its
// finish.  A route is legal when every segment it uses allows the requested
// direction and it contains no forbidden consecutive pair of segments.
//
// Route identity is derived from the leg number, the segment IDs and the
// traversal directions.  It is stable across calls and is the value a coach
// locks.  Two segments with the same geometry but different IDs therefore
// produce different route IDs and are never interchangeable.  Segment IDs are
// query-escaped inside the ID so IDs containing ">" or ":" cannot make two
// different routes collide.
package route

import (
	"fmt"
	"net/url"
	"strings"

	"forkrelay/internal/model"
)

// Step is one directed traversal inside a route.
type Step struct {
	EdgeID    string  `json:"edgeId"`
	Direction string  `json:"direction"`
	From      string  `json:"from"`
	To        string  `json:"to"`
	Length    float64 `json:"length"`
}

// Route is one legal start-to-finish path for one leg.
type Route struct {
	ID        string   `json:"id"`
	Leg       int      `json:"leg"`
	Steps     []Step   `json:"steps"`
	EdgeIDs   []string `json:"edgeIds"`
	EdgeIndex []int    `json:"-"` // indexes into Course.Edges
	Length    float64  `json:"length"`
}

// String renders a compact human-readable description for diagnostics.
func (r Route) String() string {
	parts := make([]string, len(r.Steps))
	for i, s := range r.Steps {
		tag := "顺"
		if s.Direction == "reverse" {
			tag = "反"
		}
		parts[i] = s.EdgeID + "(" + tag + ")"
	}
	return r.ID + " = " + strings.Join(parts, "→")
}

// EnumError reports a hard enumeration problem.
type EnumError struct {
	Leg     int
	Code    string
	Message string
}

func (e *EnumError) Error() string { return e.Message }

const (
	// MaxRoutesPerLeg bounds the route list; MaxSearchSteps bounds the DFS
	// itself so a dense course cannot stall the offline server.
	MaxRoutesPerLeg = 4096
	MaxSearchSteps  = 2000000
)

type arc struct {
	edgeIndex int
	edgeID    string
	direction string
	from, to  string
	length    float64
}

// EnumerateAll enumerates legal routes for every leg.  Legs are keyed by their
// Number (1..len(legs)), which validation has already made contiguous.
func EnumerateAll(c *model.Course) (map[int][]Route, *EnumError) {
	edgeIndex := make(map[string]int, len(c.Edges))
	for i := range c.Edges {
		edgeIndex[c.Edges[i].ID] = i
	}

	forbidden := map[[2]string]bool{}
	for _, p := range c.ForbiddenPairs {
		forbidden[[2]string{p.Before, p.After}] = true
	}

	out := make(map[int][]Route, len(c.Legs))
	for _, leg := range c.Legs {
		routes, err := enumerateLeg(c, leg, edgeIndex, forbidden)
		if err != nil {
			return nil, err
		}
		out[leg.Number] = routes
	}
	return out, nil
}

func enumerateLeg(c *model.Course, leg model.Leg, edgeIndex map[string]int, forbidden map[[2]string]bool) ([]Route, *EnumError) {
	arcsByFrom := map[string][]arc{}
	for i, e := range c.Edges {
		forward, reverse := model.DirectionSet(e)
		if forward {
			arcsByFrom[e.From] = append(arcsByFrom[e.From], arc{i, e.ID, "forward", e.From, e.To, e.Length})
		}
		if reverse {
			arcsByFrom[e.To] = append(arcsByFrom[e.To], arc{i, e.ID, "reverse", e.To, e.From, e.Length})
		}
	}
	for _, arcs := range arcsByFrom {
		// Deterministic enumeration order: course order, then forward before
		// reverse.
		sortArcs(arcs)
	}

	visited := map[string]bool{leg.Start: true}
	var routes []Route
	var steps []Step
	searchSteps := 0

	var walk func(node, lastEdge string) *EnumError
	walk = func(node, lastEdge string) *EnumError {
		searchSteps++
		if searchSteps > MaxSearchSteps {
			return &EnumError{Leg: leg.Number, Code: "route-search-limit",
				Message: fmt.Sprintf("第 %d 棒的路线搜索超过 %d 步；请减少并行/交叉训练段", leg.Number, MaxSearchSteps)}
		}
		if node == leg.Finish && len(steps) > 0 {
			if len(routes) >= MaxRoutesPerLeg {
				return &EnumError{Leg: leg.Number, Code: "route-limit", Message: fmt.Sprintf("第 %d 棒的合法路线超过 %d 条；请减少平行训练段或检查点组合", leg.Number, MaxRoutesPerLeg)}
			}
			r := makeRoute(leg.Number, steps, edgeIndex, c)
			routes = append(routes, r)
			return nil
		}
		for _, a := range arcsByFrom[node] {
			if len(steps) > 0 && forbidden[[2]string{lastEdge, a.edgeID}] {
				continue
			}
			if a.to == leg.Finish {
				steps = append(steps, Step{a.edgeID, a.direction, a.from, a.to, a.length})
				if err := walk(a.to, a.edgeID); err != nil {
					return err
				}
				steps = steps[:len(steps)-1]
				continue
			}
			if visited[a.to] {
				continue
			}
			visited[a.to] = true
			steps = append(steps, Step{a.edgeID, a.direction, a.from, a.to, a.length})
			if err := walk(a.to, a.edgeID); err != nil {
				return err
			}
			steps = steps[:len(steps)-1]
			delete(visited, a.to)
		}
		return nil
	}

	if leg.Start == leg.Finish {
		return nil, &EnumError{Leg: leg.Number, Code: "leg-same-end", Message: fmt.Sprintf("第 %d 棒起点终点相同", leg.Number)}
	}
	if err := walk(leg.Start, ""); err != nil {
		return nil, err
	}
	return routes, nil
}

func sortArcs(arcs []arc) {
	for i := 1; i < len(arcs); i++ {
		for j := i; j > 0; j-- {
			if arcs[j].edgeIndex < arcs[j-1].edgeIndex || (arcs[j].edgeIndex == arcs[j-1].edgeIndex && arcs[j].direction < arcs[j-1].direction) {
				arcs[j], arcs[j-1] = arcs[j-1], arcs[j]
				continue
			}
			break
		}
	}
}

func makeRoute(leg int, steps []Step, edgeIndex map[string]int, c *model.Course) Route {
	parts := make([]string, len(steps))
	ids := make([]string, len(steps))
	idx := make([]int, len(steps))
	total := 0.0
	for i, s := range steps {
		marker := "f"
		if s.Direction == "reverse" {
			marker = "r"
		}
		parts[i] = url.QueryEscape(s.EdgeID) + marker
		ids[i] = s.EdgeID
		idx[i] = edgeIndex[s.EdgeID]
		total += s.Length
	}
	return Route{
		ID:        fmt.Sprintf("L%d:%s", leg, strings.Join(parts, ">")),
		Leg:       leg,
		Steps:     append([]Step(nil), steps...),
		EdgeIDs:   ids,
		EdgeIndex: idx,
		Length:    total,
	}
}
