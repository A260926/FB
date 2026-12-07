package app

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"reflect"
	"strings"
	"testing"
	"time"

	"github.com/teambition/rrule-go/task_support/taskcheck"
)

// ---- test builders -------------------------------------------------------

func sugReq(people []string, place, from, to string, minutes, step int, zone string) SuggestionRequest {
	return SuggestionRequest{
		People: people, Place: place, From: from, To: to,
		Minutes: minutes, StepMinutes: step, OrganizerZone: zone,
	}
}

func tp(id, zone string, windows ...WorkWindow) Person {
	return Person{ID: id, Zone: zone, Work: windows}
}

func tw(day int, start, end string) WorkWindow {
	return WorkWindow{Day: day, Start: start, End: end}
}

func sugCatalog(people []Person, meetings []Meeting, transfers map[string]map[string]int) *Catalog {
	return &Catalog{People: people, Meetings: meetings, Transfers: transfers}
}

func rowStarts(rows []Suggestion) []string {
	out := make([]string, 0, len(rows))
	for _, r := range rows {
		out = append(out, r.Start)
	}
	return out
}

func loadFixtureCatalog(c *taskcheck.C) *Catalog {
	f, err := os.Open("../fixtures/catalog.json")
	c.Check(err == nil, "open fixtures/catalog.json: %v", err)
	if err != nil {
		return nil
	}
	defer f.Close()
	cat, err := Load(f)
	c.Check(err == nil, "Load fixture catalog: %v", err)
	return cat
}

const docRequestBody = `{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}`

// ---- TestSuggestionWindows ----------------------------------------------
// Covers local-grid alignment, cross-midnight work windows attributed to the
// start day, the New York fall-back double wall hour, the spring-forward gap
// (no fabricated wall time), union of overlapping windows, multi-zone
// participants and RDATE/EXDATE recurrence exclusions.
func TestSuggestionWindows(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		ny, err := time.LoadLocation("America/New_York")
		c.Check(err == nil && ny != nil, "load New York zone: %v", err)
		onePerson := []Person{tp("p", "UTC", tw(1, "08:00", "18:00"))}
		placeA := map[string]map[string]int{"A": {}}

		// W1: the documented fixture request yields exactly the two slots.
		fixture := loadFixtureCatalog(c)
		if fixture != nil {
			rows, err := fixture.Suggestions(sugReq(
				[]string{"alice", "bob"}, "A",
				"2025-03-10T13:30:00Z", "2025-03-10T14:30:00Z", 30, 30,
				"America/New_York"))
			c.Check(err == nil, "fixture suggestions error: %v", err)
			c.Check(len(rows) == 2, "fixture wants 2 candidates, got %d: %+v", len(rows), rows)
			if len(rows) == 2 {
				c.Check(rows[0] == (Suggestion{Start: "2025-03-10T13:30:00Z", End: "2025-03-10T14:00:00Z", Place: "A"}),
					"first fixture row %+v", rows[0])
				c.Check(rows[1] == (Suggestion{Start: "2025-03-10T14:00:00Z", End: "2025-03-10T14:30:00Z", Place: "A"}),
					"second fixture row %+v", rows[1])
				c.Check(rows[0].Start < rows[1].Start, "candidates must be time-ordered")
			}
		}

		// W2: New York fall back 2025-11-02, Sunday 00:00-04:00 work window.
		// 05:00/05:30Z are the first 01:00/01:30 (EDT), 06:00/06:30Z are the
		// repeated 01:00/01:30 (EST); all four real starts must be returned.
		fold := sugCatalog(
			[]Person{tp("p", "America/New_York", tw(0, "00:00", "04:00"))},
			nil, map[string]map[string]int{"A": {}})
		rows, err := fold.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-11-02T05:00:00Z", "2025-11-02T07:00:00Z", 30, 30,
			"America/New_York"))
		c.Check(err == nil, "fold suggestions error: %v", err)
		wantFold := []string{
			"2025-11-02T05:00:00Z", "2025-11-02T05:30:00Z",
			"2025-11-02T06:00:00Z", "2025-11-02T06:30:00Z",
		}
		c.Check(reflect.DeepEqual(rowStarts(rows), wantFold), "fold starts = %v, want %v", rowStarts(rows), wantFold)
		wantFoldEnds := []string{
			"2025-11-02T05:30:00Z", "2025-11-02T06:00:00Z",
			"2025-11-02T06:30:00Z", "2025-11-02T07:00:00Z",
		}
		for i, want := range wantFoldEnds {
			if i < len(rows) {
				c.Check(rows[i].End == want, "fold row %d end = %s want %s", i, rows[i].End, want)
			}
		}
		if len(rows) == 4 && ny != nil {
			t0, _ := time.Parse(time.RFC3339, rows[0].Start)
			t2, _ := time.Parse(time.RFC3339, rows[2].Start)
			w0 := t0.In(ny)
			w2 := t2.In(ny)
			c.Check(w0.Format("15:04") == "01:00" && w2.Format("15:04") == "01:00",
				"both fold starts must read wall 01:00, got %s / %s", w0.Format("15:04"), w2.Format("15:04"))
			_, off0 := w0.Zone()
			_, off2 := w2.Zone()
			c.Check(off0 == -4*3600 && off2 == -5*3600, "fold offsets must be EDT -4 then EST -5, got %d/%d", off0, off2)
		}

		// W3: spring forward 2025-03-09 in New York: wall 02:00-02:59 does
		// not exist and must never be invented as a grid candidate.
		spring := sugCatalog(
			[]Person{tp("p", "America/New_York", tw(0, "00:00", "06:00"))},
			nil, map[string]map[string]int{"A": {}})
		rows, err = spring.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-09T05:00:00Z", "2025-03-09T08:00:00Z", 30, 30,
			"America/New_York"))
		c.Check(err == nil, "spring suggestions error: %v", err)
		wantSpring := []string{
			"2025-03-09T05:00:00Z", "2025-03-09T05:30:00Z",
			"2025-03-09T06:00:00Z", "2025-03-09T06:30:00Z",
			"2025-03-09T07:00:00Z", "2025-03-09T07:30:00Z",
		}
		c.Check(reflect.DeepEqual(rowStarts(rows), wantSpring), "spring starts = %v, want %v", rowStarts(rows), wantSpring)
		for _, r := range rows {
			st, perr := time.Parse(time.RFC3339, r.Start)
			c.Check(perr == nil, "parse %s: %v", r.Start, perr)
			if perr == nil && ny != nil {
				wall := st.In(ny)
				c.Check(wall.Hour() != 2, "nonexistent spring wall 02:%02d fabricated from %s", wall.Minute(), r.Start)
			}
		}

		// W4: overnight window Monday 22:00 -> Tuesday 06:00 is attributed to
		// Monday (day 1); Tuesday early-morning minutes belong to it.
		overnight := sugCatalog(
			[]Person{tp("p", "UTC", tw(1, "22:00", "06:00"))},
			nil, map[string]map[string]int{"A": {}})
		rows, err = overnight.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-10T21:00:00Z", "2025-03-11T07:00:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "overnight suggestions error: %v", err)
		wantOvernight := []string{
			"2025-03-10T22:00:00Z", "2025-03-10T22:30:00Z",
			"2025-03-10T23:00:00Z", "2025-03-10T23:30:00Z",
			"2025-03-11T00:00:00Z", "2025-03-11T00:30:00Z",
			"2025-03-11T01:00:00Z", "2025-03-11T01:30:00Z",
			"2025-03-11T02:00:00Z", "2025-03-11T02:30:00Z",
			"2025-03-11T03:00:00Z", "2025-03-11T03:30:00Z",
			"2025-03-11T04:00:00Z", "2025-03-11T04:30:00Z",
			"2025-03-11T05:00:00Z", "2025-03-11T05:30:00Z",
		}
		c.Check(reflect.DeepEqual(rowStarts(rows), wantOvernight),
			"overnight starts count=%d list=%v", len(rows), rowStarts(rows))
		gotSet := map[string]bool{}
		for _, s := range rowStarts(rows) {
			gotSet[s] = true
		}
		c.Check(!gotSet["2025-03-10T21:00:00Z"] && !gotSet["2025-03-10T21:30:00Z"], "minutes before 22:00 must be outside the window")
		c.Check(!gotSet["2025-03-11T06:00:00Z"] && !gotSet["2025-03-11T06:30:00Z"], "minutes at/after 06:00 must be outside the overnight window")

		// W4b: a same-day window ends at 18:00; the candidate starting exactly
		// at 18:00 is not fully inside (its first minute is outside).
		dayWindow := sugCatalog(onePerson, nil, placeA)
		rows, err = dayWindow.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-10T17:30:00Z", "2025-03-10T18:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "day-window error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T17:30:00Z"}),
			"window-end boundary: %v", rowStarts(rows))

		// W4c: "00:00" is a legal endpoint. A Monday 22:00 -> 00:00 window
		// covers only Monday evening minutes; the Tuesday 00:00 grid start is
		// outside and the 21:30 start is before the window opens.
		midnightEnd := sugCatalog(
			[]Person{tp("p", "UTC", tw(1, "22:00", "00:00"))},
			nil, placeA)
		rows, err = midnightEnd.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-10T21:30:00Z", "2025-03-11T00:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "midnight-end window must be accepted: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{
			"2025-03-10T22:00:00Z", "2025-03-10T22:30:00Z",
			"2025-03-10T23:00:00Z", "2025-03-10T23:30:00Z",
		}), "22:00-00:00 overnight endpoint semantics: %v", rowStarts(rows))

		// W5: overlapping work windows are a union covering the gap between
		// them; disjoint windows do not.
		union := sugCatalog(
			[]Person{tp("p", "UTC", tw(1, "08:00", "12:00"), tw(1, "11:00", "13:00"))},
			nil, placeA)
		rows, err = union.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-10T11:30:00Z", "2025-03-10T13:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "union windows error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{
			"2025-03-10T11:30:00Z", "2025-03-10T12:00:00Z", "2025-03-10T12:30:00Z",
		}), "overlapping union: %v", rowStarts(rows))
		disjoint := sugCatalog(
			[]Person{tp("p", "UTC", tw(1, "08:00", "10:00"), tw(1, "14:00", "16:00"))},
			nil, placeA)
		rows, err = disjoint.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-10T09:30:00Z", "2025-03-10T11:00:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "disjoint windows error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T09:30:00Z"}),
			"disjoint windows gap must reject: %v", rowStarts(rows))

		// W7: the grid is checked in organizer wall time, not by stepping the
		// UTC range. from 13:15Z is wall 09:15 (off-grid); the first local grid
		// point is 09:30 == 13:30Z and 10:00 == 14:00Z falls outside the
		// end bound once the 30-minute duration is accounted for.
		localGrid := sugCatalog(
			[]Person{tp("p", "America/New_York", tw(1, "00:00", "23:59"))},
			nil, placeA)
		rows, err = localGrid.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-10T13:15:00Z", "2025-03-10T14:15:00Z", 30, 30,
			"America/New_York"))
		c.Check(err == nil, "local grid error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T13:30:00Z"}),
			"local wall grid alignment: %v", rowStarts(rows))

		// W8: every participant's own-zone work window is enforced. Alice in
		// New York (EDT) works 08-18 local; Bob in London (GMT on this date)
		// works 12-23 local; the 12:30Z slot is valid until Bob's window moves
		// to start at 13:00 local.
		multi := sugCatalog([]Person{
			tp("alice", "America/New_York", tw(1, "08:00", "18:00")),
			tp("bob", "Europe/London", tw(1, "12:00", "23:00")),
		}, nil, placeA)
		multiReq := sugReq([]string{"alice", "bob"}, "A",
			"2025-03-10T12:30:00Z", "2025-03-10T13:30:00Z", 30, 30, "UTC")
		rows, err = multi.Suggestions(multiReq)
		c.Check(err == nil, "multi-zone error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{
			"2025-03-10T12:30:00Z", "2025-03-10T13:00:00Z",
		}), "multi-zone windows: %v", rowStarts(rows))
		multi.People[1].Work = []WorkWindow{tw(1, "13:00", "23:00")}
		rows, err = multi.Suggestions(multiReq)
		c.Check(err == nil, "multi-zone tightened error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T13:00:00Z"}),
			"Bob's 13:00 local start rejects 12:30Z: %v", rowStarts(rows))

		// W6: RDATE adds a busy interval that excludes the 13:00 grid slot;
		// EXDATE cancels it (whether the date came from RDATE or an RRULE
		// DTSTART expansion).
		windowReq := sugReq([]string{"p"}, "A",
			"2025-03-10T12:30:00Z", "2025-03-10T14:00:00Z", 30, 30, "UTC")
		workAllDay := []Person{tp("p", "UTC", tw(1, "00:00", "23:59"))}

		rdateOnly := sugCatalog(workAllDay, []Meeting{{
			ID: "r", People: []string{"p"}, Place: "A", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T130000Z"},
		}}, placeA)
		rows, err = rdateOnly.Suggestions(windowReq)
		c.Check(err == nil, "RDATE catalog error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{
			"2025-03-10T12:30:00Z", "2025-03-10T13:30:00Z",
		}), "RDATE busy interval must reject only overlapping 13:00 slot: %v", rowStarts(rows))

		exdateRDate := sugCatalog(workAllDay, []Meeting{{
			ID: "x", People: []string{"p"}, Place: "A", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T130000Z", "EXDATE:20250310T130000Z"},
		}}, placeA)
		rows, err = exdateRDate.Suggestions(windowReq)
		c.Check(err == nil, "RDATE+EXDATE catalog error: %v", err)
		c.Check(len(rows) == 3, "EXDATE of RDATE restores all 3 slots, got %v", rowStarts(rows))

		exdateRule := sugCatalog(workAllDay, []Meeting{{
			ID: "d", People: []string{"p"}, Place: "A", Minutes: 30,
			Recurrence: []string{
				"DTSTART:20250310T130000Z",
				"RRULE:FREQ=DAILY;COUNT=1",
				"EXDATE:20250310T130000Z",
			},
		}}, placeA)
		rows, err = exdateRule.Suggestions(windowReq)
		c.Check(err == nil, "RRULE+EXDATE catalog error: %v", err)
		c.Check(len(rows) == 3, "EXDATE of RRULE occurrence restores all 3 slots, got %v", rowStarts(rows))

		// A recurring meeting whose occurrence sits exactly on a candidate
		// boundary only touches it and must not reject it.
		boundary := sugCatalog(workAllDay, []Meeting{{
			ID: "b", People: []string{"p"}, Place: "A", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T133000Z"}, // [13:30,14:00)
		}}, placeA)
		rows, err = boundary.Suggestions(sugReq(
			[]string{"p"}, "A",
			"2025-03-10T13:00:00Z", "2025-03-10T14:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "boundary catalog error: %v", err)
		// Grid starts 13:00,13:30,14:00 (hi=14:00). The 13:30 candidate is
		// exactly the busy interval and overlaps; 14:00 touches its end.
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{
			"2025-03-10T13:00:00Z", "2025-03-10T14:00:00Z",
		}), "endpoint touch is not overlap: %v", rowStarts(rows))
	})
}

// ---- TestSuggestionTravel -----------------------------------------------
// Directional transfer math against the latest previous / earliest following
// meeting per participant, tied extremal meetings, missing routes, exact gaps
// and the documented same-venue tight back-to-back case.
func TestSuggestionTravel(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		work := []Person{tp("p", "UTC", tw(1, "08:00", "18:00"))}
		window := sugReq([]string{"p"}, "B",
			"2025-03-10T13:30:00Z", "2025-03-10T14:30:00Z", 30, 30, "UTC")
		prevA := Meeting{ID: "prevA", People: []string{"p"}, Place: "A", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T130000Z"}} // [13:00,13:30)
		afterA1430 := Meeting{ID: "afterA", People: []string{"p"}, Place: "A", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T143000Z"}} // [14:30,15:00)

		// T1: same venue, meeting ending exactly at the candidate start is a
		// zero-minute transfer and the 13:30 slot is usable back-to-back.
		samePlace := sugCatalog(work, []Meeting{prevA},
			map[string]map[string]int{"A": {"B": 20}, "B": {"A": 35}})
		rows, err := samePlace.Suggestions(sugReq([]string{"p"}, "A",
			"2025-03-10T13:30:00Z", "2025-03-10T14:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "T1 error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{
			"2025-03-10T13:30:00Z", "2025-03-10T14:00:00Z",
		}), "same-venue tight adjacency must be allowed: %v", rowStarts(rows))

		// T9: same venue never needs a table entry even when A->A is absent.
		samePlaceNoRoute := sugCatalog(work, []Meeting{prevA},
			map[string]map[string]int{"A": {}})
		rows, err = samePlaceNoRoute.Suggestions(sugReq([]string{"p"}, "A",
			"2025-03-10T13:30:00Z", "2025-03-10T14:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "T9 error: %v", err)
		c.Check(len(rows) == 2, "same venue needs zero minutes without a route entry: %v", rowStarts(rows))

		// T2: venue B with A->B=20: the 13:30 start has a 0-minute gap and
		// fails; 14:00 has exactly 30 minutes and passes.
		rows, err = samePlace.Suggestions(window)
		c.Check(err == nil, "T2 error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T14:00:00Z"}),
			"A->B=20 directional departure gap: %v", rowStarts(rows))

		// T3: a following A meeting starting exactly at 14:30 (the query edge)
		// and B->A=35 kills the 14:00-14:30 B candidate (gap 0).
		withAfterEdge := sugCatalog(work, []Meeting{prevA, afterA1430},
			map[string]map[string]int{"A": {"B": 20}, "B": {"A": 35}})
		rows, err = withAfterEdge.Suggestions(window)
		c.Check(err == nil, "T3 error: %v", err)
		c.Check(len(rows) == 0, "edge following meeting with B->A=35 must reject all: %v", rowStarts(rows))

		// T4: the following meeting at 15:05 leaves exactly 35 minutes after
		// the 14:00-14:30 candidate: exactly enough is allowed. At 15:04 (34) it
		// must fail.
		after1505 := afterA1430
		after1505.ID = "after1505"
		after1505.Recurrence = []string{"RDATE:20250310T150500Z"}
		exactGap := sugCatalog(work, []Meeting{prevA, after1505},
			map[string]map[string]int{"A": {"B": 20}, "B": {"A": 35}})
		rows, err = exactGap.Suggestions(window)
		c.Check(err == nil, "T4 exact-gap error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T14:00:00Z"}),
			"exact B->A=35 gap must allow 14:00: %v", rowStarts(rows))
		if len(rows) == 1 {
			c.Check(rows[0].End == "2025-03-10T14:30:00Z" && rows[0].Place == "B",
				"T4 row payload %+v", rows[0])
		}
		after1504 := after1505
		after1504.ID = "after1504"
		after1504.Recurrence = []string{"RDATE:20250310T150400Z"}
		shortGap := sugCatalog(work, []Meeting{prevA, after1504},
			map[string]map[string]int{"A": {"B": 20}, "B": {"A": 35}})
		rows, err = shortGap.Suggestions(window)
		c.Check(err == nil, "T4 short-gap error: %v", err)
		c.Check(len(rows) == 0, "34-minute gap against 35-minute route must reject: %v", rowStarts(rows))

		// T5: two previous meetings tie at end 13:30 in venues A and C; every
		// tied meeting must satisfy its directed route. The missing C->B route
		// blocks; adding C->B=30 makes the 14:00 slot (30-minute gap to both)
		// pass exactly; 31 blocks again.
		tiedPrev := &Catalog{
			People: work,
			Meetings: []Meeting{
				{ID: "prevA", People: []string{"p"}, Place: "A", Minutes: 30, Recurrence: []string{"RDATE:20250310T130000Z"}},
				{ID: "prevC", People: []string{"p"}, Place: "C", Minutes: 30, Recurrence: []string{"RDATE:20250310T130000Z"}},
			},
			Transfers: map[string]map[string]int{"A": {"B": 20}, "B": {"A": 35}, "C": {"A": 10}},
		}
		rows, err = tiedPrev.Suggestions(window)
		c.Check(err == nil, "T5 missing-route error: %v", err)
		c.Check(len(rows) == 0, "tied C meeting without C->B route must block: %v", rowStarts(rows))
		tiedPrev.Transfers["C"]["B"] = 30
		rows, err = tiedPrev.Suggestions(window)
		c.Check(err == nil, "T5 exact tie error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T14:00:00Z"}),
			"both tied prev routes exactly fit at 14:00: %v", rowStarts(rows))
		tiedPrev.Transfers["C"]["B"] = 31
		rows, err = tiedPrev.Suggestions(window)
		c.Check(err == nil, "T5 over-route error: %v", err)
		c.Check(len(rows) == 0, "C->B=31 with 30-minute gap must block tied candidate: %v", rowStarts(rows))

		// T6: two following meetings tie at start 15:00 in A and C. With
		// B->A=30 and no B->C route nothing passes; adding B->C=30 leaves the
		// 13:30 (60-minute gap) and 14:00 (exact 30) slots, while 14:30 has a
		// zero gap and fails.
		tiedNext := &Catalog{
			People: work,
			Meetings: []Meeting{
				{ID: "nextA", People: []string{"p"}, Place: "A", Minutes: 30, Recurrence: []string{"RDATE:20250310T150000Z"}},
				{ID: "nextC", People: []string{"p"}, Place: "C", Minutes: 30, Recurrence: []string{"RDATE:20250310T150000Z"}},
			},
			Transfers: map[string]map[string]int{"B": {"A": 30}},
		}
		nextWindow := sugReq([]string{"p"}, "B",
			"2025-03-10T13:30:00Z", "2025-03-10T15:00:00Z", 30, 30, "UTC")
		rows, err = tiedNext.Suggestions(nextWindow)
		c.Check(err == nil, "T6 missing-route error: %v", err)
		c.Check(len(rows) == 0, "tied next C without B->C route must block: %v", rowStarts(rows))
		tiedNext.Transfers["B"]["C"] = 30
		rows, err = tiedNext.Suggestions(nextWindow)
		c.Check(err == nil, "T6 exact tie error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{
			"2025-03-10T13:30:00Z", "2025-03-10T14:00:00Z",
		}), "both tied next routes checked with exact gaps: %v", rowStarts(rows))

		// T7: a single nearest previous meeting in venue X with no X->B entry
		// blocks; supplying X->B=20 rescues the 14:00 slot (gap 30) but not
		// the boundary-touching 13:30 slot (gap 0).
		noRoute := sugCatalog(work, []Meeting{{
			ID: "prevX", People: []string{"p"}, Place: "X", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T130000Z"},
		}}, map[string]map[string]int{"X": {"A": 5}, "B": {"A": 5}})
		rows, err = noRoute.Suggestions(window)
		c.Check(err == nil, "T7 no-route error: %v", err)
		c.Check(len(rows) == 0, "missing directed X->B route must not recommend: %v", rowStarts(rows))
		noRoute.Transfers["X"]["B"] = 20
		rows, err = noRoute.Suggestions(window)
		c.Check(err == nil, "T7 route added error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T14:00:00Z"}),
			"directed X->B=20: %v", rowStarts(rows))

		// T8: travel is evaluated per participant. p1's tight A meeting blocks
		// the B 13:30 slot but allows 14:00; adding a p2 meeting that forces a
		// zero-gap A->B transfer at 14:00 removes the last candidate.
		twoPeople := []Person{
			tp("p1", "UTC", tw(1, "08:00", "18:00")),
			tp("p2", "UTC", tw(1, "08:00", "18:00")),
		}
		perPerson := sugCatalog(twoPeople, []Meeting{
			{ID: "p1-prev", People: []string{"p1"}, Place: "A", Minutes: 30, Recurrence: []string{"RDATE:20250310T130000Z"}},
		}, map[string]map[string]int{"A": {"B": 20}, "B": {"A": 35}})
		rows, err = perPerson.Suggestions(sugReq([]string{"p1", "p2"}, "B",
			"2025-03-10T13:30:00Z", "2025-03-10T14:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "T8 per-person error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T14:00:00Z"}),
			"only p1 has the constraining previous meeting: %v", rowStarts(rows))
		perPerson.Meetings = append(perPerson.Meetings, Meeting{
			ID: "p2-prev", People: []string{"p2"}, Place: "A", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T133000Z"}, // [13:30,14:00)
		})
		rows, err = perPerson.Suggestions(sugReq([]string{"p1", "p2"}, "B",
			"2025-03-10T13:30:00Z", "2025-03-10T14:30:00Z", 30, 30, "UTC"))
		c.Check(err == nil, "T8 p2 constraint error: %v", err)
		c.Check(len(rows) == 0, "p2 zero-gap A->B at 14:00 must block: %v", rowStarts(rows))

		// T10: meetings outside the query window that adjoin a candidate are
		// expanded: a previous meeting ending 20 minutes before `from` still
		// constrains the first grid slot via the directed table.
		outsidePrev := sugCatalog(work, []Meeting{{
			ID: "old", People: []string{"p"}, Place: "A", Minutes: 30,
			Recurrence: []string{"RDATE:20250310T124000Z"}, // [12:40,13:10)
		}}, map[string]map[string]int{"A": {"B": 30}, "B": {}})
		// Query starts 13:30; first grid start 13:30; gap to old end 13:10 is
		// 20 < A->B 30 -> 13:30 rejected. Next grid 14:00 gap 50 passes.
		rows, err = outsidePrev.Suggestions(window)
		c.Check(err == nil, "T10 outside-prev error: %v", err)
		c.Check(reflect.DeepEqual(rowStarts(rows), []string{"2025-03-10T14:00:00Z"}),
			"window-outside adjoining meeting participates: %v", rowStarts(rows))
	})
}

// ---- TestSuggestionHTTP -------------------------------------------------
// The real app.Handler wiring: POST /api/suggestions success shape, method
// handling, strict JSON/validation 400s, empty arrays and continued availability
// of the original agenda page/API plus the options endpoint.
func TestSuggestionHTTP(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		catalog := loadFixtureCatalog(c)
		var h http.Handler
		if catalog != nil {
			h = Handler(catalog)
		}
		c.Check(h != nil, "Handler constructed")
		if h == nil {
			return
		}

		postBody := func(handler http.Handler, body string) *httptest.ResponseRecorder {
			req := httptest.NewRequest(http.MethodPost, "/api/suggestions", strings.NewReader(body))
			rec := httptest.NewRecorder()
			handler.ServeHTTP(rec, req)
			return rec
		}

		rec := postBody(h, docRequestBody)
		c.Check(rec.Code == http.StatusOK, "documented POST status=%d body=%s", rec.Code, rec.Body.String())
		mediaType, _, mediaErr := strings.Cut(rec.Header().Get("Content-Type"), ";")
		c.Check(mediaErr == false && strings.TrimSpace(mediaType) == "application/json",
			"Content-Type must be application/json, got %q", rec.Header().Get("Content-Type"))
		var rows []Suggestion
		c.Check(json.Unmarshal(rec.Body.Bytes(), &rows) == nil, "response is JSON array: %s", rec.Body.String())
		c.Check(len(rows) == 2, "HTTP fixture rows=%d", len(rows))
		if len(rows) == 2 {
			c.Check(rows[0].Start == "2025-03-10T13:30:00Z" && rows[0].End == "2025-03-10T14:00:00Z" && rows[0].Place == "A",
				"HTTP row0 %+v", rows[0])
			c.Check(rows[1].Start == "2025-03-10T14:00:00Z" && rows[1].End == "2025-03-10T14:30:00Z" && rows[1].Place == "A",
				"HTTP row1 %+v", rows[1])
		}

		// Non-POST -> 405 with Allow header.
		getRec := httptest.NewRecorder()
		h.ServeHTTP(getRec, httptest.NewRequest(http.MethodGet, "/api/suggestions", nil))
		c.Check(getRec.Code == http.StatusMethodNotAllowed, "GET /api/suggestions status=%d", getRec.Code)
		c.Check(getRec.Header().Get("Allow") == http.MethodPost, "Allow header=%q", getRec.Header().Get("Allow"))
		putRec := httptest.NewRecorder()
		h.ServeHTTP(putRec, httptest.NewRequest(http.MethodPut, "/api/suggestions", nil))
		c.Check(putRec.Code == http.StatusMethodNotAllowed, "PUT status=%d", putRec.Code)

		// Every malformed/invalid request must be a 400 with no partial body.
		badBodies := map[string]string{
			"empty body":            "",
			"malformed json":        `{not json`,
			"unknown field":         `{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York","surprise":1}`,
			"two json values":       docRequestBody + `{"people":[]}`,
			"trailing garbage":      docRequestBody + ` trailing`,
			"nonzero seconds":       `{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:30Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}`,
			"fractional seconds":    `{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:00.5Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}`,
			"empty people":          `{"people":[],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"UTC"}`,
			"duplicate people":      `{"people":["alice","alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"UTC"}`,
			"unknown person":        `{"people":["ghost"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"UTC"}`,
			"unknown place":         `{"people":["alice"],"place":"Z","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"UTC"}`,
			"bad organizer zone":    `{"people":["alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"Not/AZone"}`,
			"bad step":              `{"people":["alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":20,"organizerZone":"UTC"}`,
			"minutes zero":          `{"people":["alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":0,"stepMinutes":30,"organizerZone":"UTC"}`,
			"minutes too large":     `{"people":["alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":241,"stepMinutes":30,"organizerZone":"UTC"}`,
			"fractional minutes":    `{"people":["alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30.5,"stepMinutes":30,"organizerZone":"UTC"}`,
			"minutes wrong type":    `{"people":["alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":"30","stepMinutes":30,"organizerZone":"UTC"}`,
			"inverted range":        `{"people":["alice"],"place":"A","from":"2025-03-10T14:30:00Z","to":"2025-03-10T13:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"UTC"}`,
			"range over seven days": `{"people":["alice","bob"],"place":"A","from":"2025-03-01T00:00:00Z","to":"2025-03-10T00:00:00Z","minutes":30,"stepMinutes":30,"organizerZone":"UTC"}`,
			"missing minutes":       `{"people":["alice"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","stepMinutes":30,"organizerZone":"UTC"}`,
			"json null":             `null`,
		}
		for name, body := range badBodies {
			r := postBody(h, body)
			c.Check(r.Code == http.StatusBadRequest, "%s: want 400, got %d body=%s", name, r.Code, r.Body.String())
		}

		// A valid request with no candidates returns 200 and the literal [].
		emptyCatalog := sugCatalog(
			[]Person{tp("p", "UTC", tw(1, "08:00", "18:00"))}, nil,
			map[string]map[string]int{"A": {}})
		emptyRec := postBody(Handler(emptyCatalog),
			`{"people":["p"],"place":"A","from":"2025-03-10T20:00:00Z","to":"2025-03-10T21:00:00Z","minutes":30,"stepMinutes":30,"organizerZone":"UTC"}`)
		c.Check(emptyRec.Code == http.StatusOK, "empty-result status=%d body=%s", emptyRec.Code, emptyRec.Body.String())
		c.Check(strings.TrimSpace(emptyRec.Body.String()) == "[]", "empty result must be [], got %q", emptyRec.Body.String())

		// The original agenda API keeps working on the same Handler.
		agendaReq := httptest.NewRequest(http.MethodGet,
			"/api/agenda?person=alice&from=2025-03-07T00:00:00Z&to=2025-03-12T00:00:00Z", nil)
		agendaRec := httptest.NewRecorder()
		h.ServeHTTP(agendaRec, agendaReq)
		c.Check(agendaRec.Code == http.StatusOK, "agenda status=%d", agendaRec.Code)
		var agendaRows []Occurrence
		c.Check(json.Unmarshal(agendaRec.Body.Bytes(), &agendaRows) == nil && len(agendaRows) == 6,
			"agenda baseline rows=%d body=%s", len(agendaRows), agendaRec.Body.String())

		// The served page now contains the shared suggestion form wired to the
		// real endpoint.
		homeRec := httptest.NewRecorder()
		h.ServeHTTP(homeRec, httptest.NewRequest(http.MethodGet, "/", nil))
		home := homeRec.Body.String()
		c.Check(homeRec.Code == http.StatusOK && len(home) > 200, "home page status/len")
		c.Check(strings.Contains(home, "/api/suggestions"), "page must POST /api/suggestions")
		c.Check(strings.Contains(home, "organizerZone") || strings.Contains(home, "organizer-zone"),
			"page must expose organizer timezone choice")

		// The options endpoint feeds the page's pickers from the Catalog.
		optRec := httptest.NewRecorder()
		h.ServeHTTP(optRec, httptest.NewRequest(http.MethodGet, "/api/options", nil))
		c.Check(optRec.Code == http.StatusOK, "options status=%d", optRec.Code)
		var opts optionsResponse
		c.Check(json.Unmarshal(optRec.Body.Bytes(), &opts) == nil, "options decode: %s", optRec.Body.String())
		c.Check(len(opts.People) == 2, "options people=%+v", opts.People)
		c.Check(reflect.DeepEqual(opts.People, []personOption{
			{ID: "alice", Zone: "America/New_York"}, {ID: "bob", Zone: "Europe/London"},
		}), "options people order/content %+v", opts.People)
		placeSet := map[string]bool{}
		for _, p := range opts.Places {
			placeSet[p] = true
		}
		c.Check(placeSet["A"] && placeSet["B"], "options places=%v", opts.Places)
		zoneSet := map[string]bool{}
		for _, z := range opts.Zones {
			zoneSet[z] = true
		}
		c.Check(zoneSet["America/New_York"] && zoneSet["Europe/London"] && zoneSet["UTC"],
			"options zones must include catalog and UTC zones: %v", opts.Zones)

		// The fixed driver's first round temporarily adds an alice-only A
		// meeting at 2025-03-10T13:30Z for 30 minutes: the 13:30 candidate
		// overlaps it and only 14:00-14:30 at A must remain.
		occupied := loadFixtureCatalog(c)
		if occupied != nil {
			occupied.Meetings = append(occupied.Meetings, Meeting{
				ID: "example-observation-occupied", People: []string{"alice"}, Place: "A", Minutes: 30,
				Recurrence: []string{"RDATE:20250310T133000Z"},
			})
			occRec := postBody(Handler(occupied), docRequestBody)
			c.Check(occRec.Code == http.StatusOK, "occupied round status=%d body=%s", occRec.Code, occRec.Body.String())
			var occRows []Suggestion
			c.Check(json.Unmarshal(occRec.Body.Bytes(), &occRows) == nil, "occupied response decode")
			c.Check(reflect.DeepEqual(occRows, []Suggestion{
				{Start: "2025-03-10T14:00:00Z", End: "2025-03-10T14:30:00Z", Place: "A"},
			}), "occupied round must return only the 14:00 row, got %+v", occRows)
		}

		// Unknown paths still 404 through the same mux.
		missRec := httptest.NewRecorder()
		h.ServeHTTP(missRec, httptest.NewRequest(http.MethodGet, "/nope", nil))
		c.Check(missRec.Code == http.StatusNotFound, "unknown path status=%d", missRec.Code)
	})
}
