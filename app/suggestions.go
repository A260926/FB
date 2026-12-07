package app

import (
	"encoding/json"
	"fmt"
	"net/http"
	"sort"
	"time"
)

// SuggestionRequest is the POST /api/suggestions wire payload. Time fields are
// minute-precision RFC3339 instants; the grid is expressed in organizerZone
// wall-clock minutes.
type SuggestionRequest struct {
	People        []string `json:"people"`
	Place         string   `json:"place"`
	From          string   `json:"from"`
	To            string   `json:"to"`
	Minutes       int      `json:"minutes"`
	StepMinutes   int      `json:"stepMinutes"`
	OrganizerZone string   `json:"organizerZone"`
}

// Suggestion is one candidate meeting that every participant can attend in the
// requested venue. Start/End are real UTC instants formatted as RFC3339 Z.
type Suggestion struct {
	Start string `json:"start"`
	End   string `json:"end"`
	Place string `json:"place"`
}

const (
	// maxSuggestionSpan is the largest half-open query window accepted.
	maxSuggestionSpan = 7 * 24 * time.Hour
	// Catalog load limits (see Load): meeting durations and transfer minutes
	// are bounded, so a padded expansion window never needs infinite growth.
	maxMeetingMinutes  = 1440
	maxTransferMinutes = 180
)

type workSpan struct {
	day       int // Sunday = 0 ... Saturday = 6 (the day the window starts on)
	start     int // wall minutes from midnight
	end       int // wall minutes from midnight; end < start means it runs past midnight
	overnight bool
}

type participant struct {
	person *Person
	zone   *time.Location
	work   []workSpan
}

type parsedSuggestion struct {
	people  []participant
	place   string
	from    time.Time
	to      time.Time
	minutes time.Duration
	step    int
	zone    *time.Location
}

// Suggestions validates the request against the immutable Catalog and returns
// every usable candidate sorted by real start instant.
func (c *Catalog) Suggestions(req SuggestionRequest) ([]Suggestion, error) {
	q, err := c.parseSuggestionRequest(req)
	if err != nil {
		return nil, err
	}
	// Pad both edges by the largest possible meeting length plus the largest
	// transfer time: meetings that start just outside the query window but
	// touch a candidate boundary must participate in overlap/travel checks.
	pad := time.Duration(maxMeetingMinutes+maxTransferMinutes) * time.Minute
	busy := make(map[string][]Occurrence, len(q.people))
	for _, p := range q.people {
		rows, err := c.busyOccurrences(p.person.ID, q.from.Add(-pad), q.to.Add(pad))
		if err != nil {
			return nil, err
		}
		busy[p.person.ID] = rows
	}

	out := []Suggestion{}
	// The last admissible start is to-minutes because the whole meeting must
	// lie inside the half-open [from,to) query range.
	lastStart := q.to.Add(-q.minutes)
	// Sweep every real minute of the start range and keep the instants whose
	// organizer-local wall clock sits on the step grid. This naturally keeps
	// both fall-back repeats of a wall hour and never invents a spring-forward
	// wall time that does not correspond to a real instant.
	for s := q.from; !s.After(lastStart); s = s.Add(time.Minute) {
		wall := s.In(q.zone)
		if (wall.Hour()*60+wall.Minute())%q.step != 0 {
			continue
		}
		e := s.Add(q.minutes)
		if !wholeIntervalInWork(q.people, s, e) {
			continue
		}
		if candidateOverlapsBusy(busy, q.people, s, e) {
			continue
		}
		if !travelAllows(c.Transfers, q.place, q.people, busy, s, e) {
			continue
		}
		out = append(out, Suggestion{Start: formatUTC(s), End: formatUTC(e), Place: q.place})
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Start < out[j].Start })
	return out, nil
}

func (c *Catalog) parseSuggestionRequest(req SuggestionRequest) (parsedSuggestion, error) {
	q := parsedSuggestion{place: req.Place, step: req.StepMinutes}
	if req.Minutes < 1 || req.Minutes > 240 {
		return q, fmt.Errorf("minutes must be an integer from 1 to 240")
	}
	q.minutes = time.Duration(req.Minutes) * time.Minute
	switch req.StepMinutes {
	case 15, 30, 60:
	default:
		return q, fmt.Errorf("stepMinutes must be one of 15, 30, 60")
	}
	if len(req.People) == 0 {
		return q, fmt.Errorf("people must be non-empty")
	}
	seen := map[string]bool{}
	for _, id := range req.People {
		if id == "" {
			return q, fmt.Errorf("person id must not be empty")
		}
		if seen[id] {
			return q, fmt.Errorf("duplicate person %q", id)
		}
		seen[id] = true
		var person *Person
		for i := range c.People {
			if c.People[i].ID == id {
				person = &c.People[i]
				break
			}
		}
		if person == nil {
			return q, fmt.Errorf("unknown person %q", id)
		}
		zone, err := time.LoadLocation(person.Zone)
		if err != nil {
			return q, fmt.Errorf("person %q has invalid zone %q: %w", id, person.Zone, err)
		}
		spans := make([]workSpan, 0, len(person.Work))
		for _, w := range person.Work {
			start, err1 := parseWallMinutes(w.Start)
			end, err2 := parseWallMinutes(w.End)
			if err1 != nil || err2 != nil || w.Day < 0 || w.Day > 6 || start == end {
				return q, fmt.Errorf("invalid work window for %q", id)
			}
			spans = append(spans, workSpan{day: w.Day, start: start, end: end, overnight: end < start})
		}
		q.people = append(q.people, participant{person: person, zone: zone, work: spans})
	}
	from, err := parseMinuteTimestamp(req.From)
	if err != nil {
		return q, fmt.Errorf("invalid from: %w", err)
	}
	to, err := parseMinuteTimestamp(req.To)
	if err != nil {
		return q, fmt.Errorf("invalid to: %w", err)
	}
	if !from.Before(to) {
		return q, fmt.Errorf("from must be strictly before to")
	}
	if to.Sub(from) > maxSuggestionSpan {
		return q, fmt.Errorf("query range must be at most 7 real days (168 hours)")
	}
	q.from, q.to = from, to
	zone, err := time.LoadLocation(req.OrganizerZone)
	if err != nil {
		return q, fmt.Errorf("invalid organizerZone %q: %w", req.OrganizerZone, err)
	}
	q.zone = zone
	if !c.validPlace(req.Place) {
		return q, fmt.Errorf("place %q is not a catalog venue or transfer endpoint", req.Place)
	}
	return q, nil
}

// parseMinuteTimestamp accepts RFC3339 instants at whole-minute precision.
// Non-zero seconds (or fractional seconds) are rejected because the API works
// at minute precision.
func parseMinuteTimestamp(s string) (time.Time, error) {
	t, err := time.Parse(time.RFC3339, s)
	if err != nil {
		return time.Time{}, err
	}
	if t.Second() != 0 || t.Nanosecond() != 0 {
		return time.Time{}, fmt.Errorf("timestamp %q must have zero seconds", s)
	}
	return t.UTC(), nil
}

func parseWallMinutes(s string) (int, error) {
	t, err := time.Parse("15:04", s)
	if err != nil {
		return 0, err
	}
	return t.Hour()*60 + t.Minute(), nil
}

func formatUTC(t time.Time) string {
	return t.UTC().Format(time.RFC3339)
}

func (c *Catalog) validPlace(place string) bool {
	if place == "" {
		return false
	}
	for _, m := range c.Meetings {
		if m.Place == place {
			return true
		}
	}
	for from, routes := range c.Transfers {
		if from == place {
			return true
		}
		for to := range routes {
			if to == place {
				return true
			}
		}
	}
	return false
}

// busyOccurrences expands one person's recurring meetings through the same
// Set/RDATE/EXDATE chain as Catalog.Agenda and returns complete intervals whose
// start falls in the padded expansion window.
func (c *Catalog) busyOccurrences(personID string, winStart, winEnd time.Time) ([]Occurrence, error) {
	var out []Occurrence
	for _, m := range c.Meetings {
		member := false
		for _, id := range m.People {
			if id == personID {
				member = true
				break
			}
		}
		if !member {
			continue
		}
		set, err := meetingSet(m)
		if err != nil {
			return nil, err
		}
		duration := time.Duration(m.Minutes) * time.Minute
		for _, start := range set.Between(winStart, winEnd, true) {
			start = start.UTC()
			out = append(out, Occurrence{
				ID:     m.ID,
				Person: personID,
				Place:  m.Place,
				Start:  start,
				End:    start.Add(duration),
			})
		}
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].Start.Equal(out[j].Start) {
			return out[i].ID < out[j].ID
		}
		return out[i].Start.Before(out[j].Start)
	})
	return out, nil
}

// wholeIntervalInWork checks every real one-minute slice of [start,end) against
// the participant's own zone wall-clock work windows. Overnight windows are
// attributed to their start day.
func wholeIntervalInWork(people []participant, start, end time.Time) bool {
	for _, p := range people {
		for m := start; m.Before(end); m = m.Add(time.Minute) {
			if !wallMinuteCovered(p.work, m.In(p.zone)) {
				return false
			}
		}
	}
	return true
}

func wallMinuteCovered(spans []workSpan, wall time.Time) bool {
	weekday := int(wall.Weekday()) // Sunday = 0
	minute := wall.Hour()*60 + wall.Minute()
	for _, w := range spans {
		if w.overnight {
			// Window starts on w.day in the evening and continues after midnight.
			if weekday == w.day && minute >= w.start {
				return true
			}
			if weekday == (w.day+1)%7 && minute < w.end {
				return true
			}
		} else if weekday == w.day && minute >= w.start && minute < w.end {
			return true
		}
	}
	return false
}

// candidateOverlapsBusy reports whether the candidate has a positive-length
// intersection with any busy interval. Intervals that only touch at an endpoint
// are not an intersection.
func candidateOverlapsBusy(busy map[string][]Occurrence, people []participant, start, end time.Time) bool {
	for _, p := range people {
		for _, o := range busy[p.person.ID] {
			if o.Start.Before(end) && o.End.After(start) {
				return true
			}
		}
	}
	return false
}

// travelAllows checks, per participant, only the latest-ending previous meeting
// and the earliest-starting next meeting (including every meeting tied at the
// extremum). Each tied meeting must have a directed transfer route whose minutes
// fit the actual gap; same venue is always zero minutes.
func travelAllows(transfers map[string]map[string]int, place string, people []participant, busy map[string][]Occurrence, start, end time.Time) bool {
	for _, p := range people {
		rows := busy[p.person.ID]

		var previous []Occurrence
		var previousEnd time.Time
		havePrevious := false
		for _, o := range rows {
			if o.End.After(start) {
				continue
			}
			switch {
			case !havePrevious || o.End.After(previousEnd):
				havePrevious = true
				previousEnd = o.End
				previous = []Occurrence{o}
			case o.End.Equal(previousEnd):
				previous = append(previous, o)
			}
		}
		for _, o := range previous {
			need, ok := transferMinutes(transfers, o.Place, place)
			if !ok || start.Sub(o.End) < time.Duration(need)*time.Minute {
				return false
			}
		}

		var following []Occurrence
		var followingStart time.Time
		haveFollowing := false
		for _, o := range rows {
			if o.Start.Before(end) {
				continue
			}
			switch {
			case !haveFollowing || o.Start.Before(followingStart):
				haveFollowing = true
				followingStart = o.Start
				following = []Occurrence{o}
			case o.Start.Equal(followingStart):
				following = append(following, o)
			}
		}
		for _, o := range following {
			need, ok := transferMinutes(transfers, place, o.Place)
			if !ok || o.Start.Sub(end) < time.Duration(need)*time.Minute {
				return false
			}
		}
	}
	return true
}

// transferMinutes returns the directed travel minutes from->to. Same venue is
// always zero without consulting the table; a missing directed entry fails.
func transferMinutes(transfers map[string]map[string]int, from, to string) (int, bool) {
	if from == to {
		return 0, true
	}
	routes, ok := transfers[from]
	if !ok {
		return 0, false
	}
	minutes, ok := routes[to]
	if !ok {
		return 0, false
	}
	return minutes, true
}

// writeSuggestions encodes the candidate array as JSON, never null.
func writeSuggestions(w http.ResponseWriter, rows []Suggestion) {
	w.Header().Set("Content-Type", "application/json")
	if rows == nil {
		rows = []Suggestion{}
	}
	_ = json.NewEncoder(w).Encode(rows)
}
