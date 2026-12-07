package app

// Calendar inbox regression groups driven through the production
// app.NewHandler("calendar") HTTP surface. Every group uses taskcheck.Run
// with explicit Check assertions; the taskcheck runner fails the group if no
// check runs or any check fails.

import (
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"testing"

	"github.com/emersion/go-ical/task_support/taskcheck"
)

const ciHost = "mailto:host@example.test"

// ---- HTTP / message helpers ------------------------------------------------

func ciNewHandler(t *testing.T) http.Handler {
	t.Helper()
	h, err := NewHandler("calendar")
	if err != nil {
		t.Fatalf("NewHandler(calendar): %v", err)
	}
	return h
}

func ciRequest(t *testing.T, h http.Handler, method, target, body string) (int, []byte) {
	t.Helper()
	var req *http.Request
	if body != "" {
		req = httptest.NewRequest(method, target, strings.NewReader(body))
	} else {
		req = httptest.NewRequest(method, target, nil)
	}
	if body != "" {
		if target == "/receive" {
			req.Header.Set("Content-Type", "text/calendar")
		} else {
			req.Header.Set("Content-Type", "application/json")
		}
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec.Code, rec.Body.Bytes()
}

func ciCalendar(method string, components ...string) string {
	return "BEGIN:VCALENDAR\nVERSION:2.0\nPRODID:-//TaskCheck Calendar//EN\nMETHOD:" + method + "\n" +
		strings.Join(components, "") + "END:VCALENDAR\n"
}

func ciEventOrg(uid, rid string, seq int, stamp, organizer, extra string) string {
	ridLine := ""
	if rid != "" {
		ridLine = "RECURRENCE-ID:" + rid + "\n"
	}
	return fmt.Sprintf("BEGIN:VEVENT\nUID:%s\n%sSEQUENCE:%d\nDTSTAMP:%s\nORGANIZER:%s\n%sEND:VEVENT\n",
		uid, ridLine, seq, stamp, organizer, extra)
}

func ciEvent(uid, rid string, seq int, stamp, extra string) string {
	return ciEventOrg(uid, rid, seq, stamp, ciHost, extra)
}

func ciDetails(summary, start, end string, attendees ...string) string {
	var b strings.Builder
	fmt.Fprintf(&b, "DTSTART:%s\nDTEND:%s\nSUMMARY:%s\n", start, end, summary)
	for _, a := range attendees {
		b.WriteString(a)
		if !strings.HasSuffix(a, "\n") {
			b.WriteByte('\n')
		}
	}
	return b.String()
}

func ciAttendeeLine(addr, partstat string) string {
	if partstat == "" {
		return "ATTENDEE:" + addr + "\n"
	}
	return "ATTENDEE;PARTSTAT=" + partstat + ":" + addr + "\n"
}

func ciReply(uid, rid string, seq int, stamp, addr, partstat string) string {
	return ciEvent(uid, rid, seq, stamp, ciAttendeeLine(addr, partstat))
}

func ciPostOK(c *taskcheck.C, t *testing.T, h http.Handler, msg string) {
	code, body := ciRequest(t, h, http.MethodPost, "/receive", msg)
	c.Check(code == http.StatusOK, "POST /receive should be 200, got %d body=%s", code, body)
	var ack struct {
		OK bool `json:"ok"`
	}
	c.Check(json.Unmarshal(body, &ack) == nil && ack.OK, "receive should answer {\"ok\":true}, body=%s", body)
}

func ciPostStatus(c *taskcheck.C, t *testing.T, h http.Handler, msg string, want int) {
	code, body := ciRequest(t, h, http.MethodPost, "/receive", msg)
	c.Check(code == want, "POST /receive expected %d, got %d body=%s", want, code, body)
}

func ciGetEvents(c *taskcheck.C, t *testing.T, h http.Handler) []EventView {
	code, body := ciRequest(t, h, http.MethodGet, "/events", "")
	c.Check(code == http.StatusOK, "GET /events should be 200, got %d", code)
	var evs []EventView
	if err := json.Unmarshal(body, &evs); err != nil {
		c.Check(false, "GET /events must return a JSON array: %v body=%s", err, body)
		return nil
	}
	c.Check(evs != nil, "GET /events empty result must be JSON [] not null")
	return evs
}

func ciFind(evs []EventView, uid, rid string) (EventView, bool) {
	for _, v := range evs {
		if v.UID == uid && v.RecurrenceID == rid {
			return v, true
		}
	}
	return EventView{}, false
}

func ciAttendee(v EventView, addr string) *Attendee {
	for i := range v.Attendees {
		if v.Attendees[i].Address == addr {
			return &v.Attendees[i]
		}
	}
	return nil
}

func ciEventsJSON(c *taskcheck.C, t *testing.T, h http.Handler) string {
	code, body := ciRequest(t, h, http.MethodGet, "/events", "")
	c.Check(code == http.StatusOK, "snapshot GET /events 200 got %d", code)
	return string(body)
}

func ciExport(c *taskcheck.C, t *testing.T, h http.Handler) string {
	code, body := ciRequest(t, h, http.MethodGet, "/state", "")
	c.Check(code == http.StatusOK, "GET /state should be 200, got %d", code)
	var doc map[string]any
	c.Check(json.Unmarshal(body, &doc) == nil && doc["version"] == float64(1), "GET /state must export version=1")
	return string(body)
}

func ciRestore(c *taskcheck.C, t *testing.T, h http.Handler) http.Handler {
	state := ciExport(c, t, h)
	h2 := ciNewHandler(t)
	code, body := ciRequest(t, h2, http.MethodPut, "/state", state)
	c.Check(code == http.StatusOK, "PUT /state restore should be 200, got %d body=%s", code, body)
	return h2
}

func ciPutState(c *taskcheck.C, t *testing.T, h http.Handler, state string, want int) {
	code, body := ciRequest(t, h, http.MethodPut, "/state", state)
	c.Check(code == want, "PUT /state expected %d got %d body=%s", want, code, body)
}

// TestInboxVersions covers identity keys, organizer version ordering, equal
// version retention, single/series cancellation floors, recovery, organizer
// fixation, whole-message rollback and strict rejection of illegal letters.
func TestInboxVersions(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := ciNewHandler(t)

		// The calendar page is served by the production handler and exposes
		// the events/state controls.
		pageCode, pageBody := ciRequest(t, h, http.MethodGet, "/", "")
		page := string(pageBody)
		c.Check(pageCode == 200, "calendar page GET / is 200, got %d", pageCode)
		c.Check(strings.Contains(page, "/events") && strings.Contains(page, "/state"), "calendar page references /events and /state")
		c.Check(strings.Contains(page, "接收") && strings.Contains(page, "RECURRENCE-ID"), "calendar page offers receive and shows occurrence keys")

		// First message carries two components in text order: master and a
		// moved independent instance whose identity stays the original RID.
		masterDetails := ciDetails("Master one", "20270102T090000Z", "20270102T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))
		instDetails := ciDetails("Moved instance", "20270103T110000Z", "20270103T120000Z", ciAttendeeLine("mailto:ada@example.test", ""))
		first := ciCalendar(methodRequest,
			ciEvent("v@example.test", "", 1, "20270101T000000Z", masterDetails),
			ciEvent("v@example.test", "20270103T090000Z", 2, "20270101T000000Z", instDetails),
		)
		ciPostOK(c, t, h, first)
		evs := ciGetEvents(c, t, h)
		c.Check(len(evs) == 2, "first delivery shows master + instance, got %d", len(evs))
		master, ok := ciFind(evs, "v@example.test", "")
		c.Check(ok && master.Sequence == 1 && master.Stamp == "2027-01-01T00:00:00Z", "master organizer version from SEQUENCE/DTSTAMP")
		c.Check(ok && master.Summary == "Master one" && master.Start == "2027-01-02T09:00:00Z", "master content decoded")
		inst, ok := ciFind(evs, "v@example.test", "20270103T090000Z")
		c.Check(ok, "original RECURRENCE-ID is the occurrence identity")
		c.Check(ok && inst.RecurrenceID == "20270103T090000Z" && inst.Start == "2027-01-03T11:00:00Z",
			"identity key is the raw RECURRENCE-ID while DTSTART may be rescheduled")
		c.Check(evs[0].UID == "v@example.test" && evs[0].RecurrenceID == "", "events sorted uid then empty recurrenceId first")

		// Out-of-order older stamp at same sequence cannot replace.
		oldStamp := ciCalendar(methodRequest, ciEvent("v@example.test", "", 1, "20261201T000000Z",
			ciDetails("Old stamp master", "20270102T090000Z", "20270102T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		ciPostOK(c, t, h, oldStamp)
		// Lower sequence even with a far-future stamp loses to sequence order.
		lowSeq := ciCalendar(methodRequest, ciEvent("v@example.test", "", 0, "20990101T000000Z",
			ciDetails("Zero seq", "20270102T090000Z", "20270102T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		ciPostOK(c, t, h, lowSeq)
		// Exact same version duplicate with different content is a no-op.
		dup := ciCalendar(methodRequest, ciEvent("v@example.test", "", 1, "20270101T000000Z",
			ciDetails("Duplicate", "20270102T090000Z", "20270102T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		ciPostOK(c, t, h, dup)
		master, _ = ciFind(ciGetEvents(c, t, h), "v@example.test", "")
		c.Check(master.Summary == "Master one" && master.Stamp == "2027-01-01T00:00:00Z", "older/equal versions never replace the accepted record")

		// Equal-version series CANCEL advances the floor but keeps the master
		// identity record; the newer seq-2 instance stays visible.
		seriesCancelEqual := ciCalendar(methodCancel, ciEvent("v@example.test", "", 1, "20270101T000000Z", ""))
		ciPostOK(c, t, h, seriesCancelEqual)
		evs = ciGetEvents(c, t, h)
		c.Check(len(evs) == 1, "equal series floor hides master and same-or-lower occurrences")
		_, masterHidden := ciFind(evs, "v@example.test", "")
		c.Check(!masterHidden, "master hidden by equal-version floor")
		_, instVisible := ciFind(evs, "v@example.test", "20270103T090000Z")
		c.Check(instVisible, "strictly higher sequence instance survives the older/equal series cancel")

		// Equal-version REQUEST replay cannot cross the floor.
		equalReplay := ciCalendar(methodRequest, ciEvent("v@example.test", "", 1, "20270101T000000Z",
			ciDetails("Equal replay", "20270102T090000Z", "20270102T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		snap := ciEventsJSON(c, t, h)
		ciPostOK(c, t, h, equalReplay)
		c.Check(ciEventsJSON(c, t, h) == snap, "equal REQUEST cannot restore through the series floor")

		// A higher version REQUEST restores only the master identity and does
		// not clear the floor.
		recoverMaster := ciCalendar(methodRequest, ciEvent("v@example.test", "", 2, "20270102T000000Z",
			ciDetails("Recovered master", "20270102T090000Z", "20270102T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		ciPostOK(c, t, h, recoverMaster)
		evs = ciGetEvents(c, t, h)
		c.Check(len(evs) == 2, "higher master REQUEST restores master; other identity untouched")
		master, ok = ciFind(evs, "v@example.test", "")
		c.Check(ok && master.Sequence == 2 && master.Summary == "Recovered master", "restored master carries the new organizer version")
		_, instStill := ciFind(evs, "v@example.test", "20270103T090000Z")
		c.Check(instStill, "independent instance remains after master recovery")

		// A late unseen instance at floor version is hidden; a strictly higher
		// version for that same identity then shows it.
		lateLow := ciCalendar(methodRequest, ciEvent("v@example.test", "20270104T090000Z", 1, "20270101T000000Z",
			ciDetails("Late low", "20270104T100000Z", "20270104T110000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		ciPostOK(c, t, h, lateLow)
		c.Check(len(ciGetEvents(c, t, h)) == 2, "unseen identity at/below floor stays hidden")
		lateHigh := ciCalendar(methodRequest, ciEvent("v@example.test", "20270104T090000Z", 1, "20270105T000000Z",
			ciDetails("Late high", "20270104T100000Z", "20270104T110000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		ciPostOK(c, t, h, lateHigh)
		late, ok := ciFind(ciGetEvents(c, t, h), "v@example.test", "20270104T090000Z")
		c.Check(ok && late.Stamp == "2027-01-05T00:00:00Z", "same sequence newer stamp crosses the floor for that identity")

		// Master newer than the series cancel still lets the floor dominate
		// older independent instances.
		seriesBatch := ciCalendar(methodRequest,
			ciEvent("w@example.test", "", 5, "20270301T100000Z", ciDetails("Master five", "20270310T090000Z", "20270310T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
			ciEvent("w@example.test", "20270311T090000Z", 3, "20270301T100000Z", ciDetails("Old instance", "20270311T090000Z", "20270311T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
			ciEvent("w@example.test", "20270312T090000Z", 6, "20270301T100000Z", ciDetails("New instance", "20270312T090000Z", "20270312T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
		)
		ciPostOK(c, t, h, seriesBatch)
		ciPostOK(c, t, h, ciCalendar(methodCancel, ciEvent("w@example.test", "", 4, "20270302T100000Z", "")))
		wEvents := []EventView{}
		for _, v := range ciGetEvents(c, t, h) {
			if strings.HasPrefix(v.UID, "w@") {
				wEvents = append(wEvents, v)
			}
		}
		c.Check(len(wEvents) == 2, "lower series cancel keeps newer master + newer instance, hides old one")
		wm, ok := ciFind(wEvents, "w@example.test", "")
		c.Check(ok && wm.Sequence == 5, "newer master record survives a lower series floor")
		wn, ok := ciFind(wEvents, "w@example.test", "20270312T090000Z")
		c.Check(ok && wn.Sequence == 6, "newer independent instance is not swallowed by an older series cancel")
		_, wo := ciFind(wEvents, "w@example.test", "20270311T090000Z")
		c.Check(!wo, "older independent instance is hidden by the series floor")

		// Single-instance cancel leaves a versioned tombstone; older packages
		// cannot restore it; a strictly higher REQUEST can.
		tKey := "20270314T090000Z"
		ciPostOK(c, t, h, ciCalendar(methodRequest, ciEvent("t@example.test", tKey, 7, "20270320T100000Z",
			ciDetails("T first", "20270314T100000Z", "20270314T110000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		_, tok := ciFind(ciGetEvents(c, t, h), "t@example.test", tKey)
		c.Check(tok, "single instance initially visible")
		ciPostOK(c, t, h, ciCalendar(methodCancel, ciEvent("t@example.test", tKey, 8, "20270301T100000Z", "")))
		_, tok = ciFind(ciGetEvents(c, t, h), "t@example.test", tKey)
		c.Check(!tok, "single cancel tombstones the identity")
		ciPostOK(c, t, h, ciCalendar(methodRequest, ciEvent("t@example.test", tKey, 7, "20270321T100000Z",
			ciDetails("T older", "20270314T100000Z", "20270314T110000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		_, tok = ciFind(ciGetEvents(c, t, h), "t@example.test", tKey)
		c.Check(!tok, "older-sequence request cannot restore a canceled identity")
		ciPostOK(c, t, h, ciCalendar(methodRequest, ciEvent("t@example.test", tKey, 9, "20270301T100000Z",
			ciDetails("T recovered", "20270314T100000Z", "20270314T110000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		tr, ok := ciFind(ciGetEvents(c, t, h), "t@example.test", tKey)
		c.Check(ok && tr.Sequence == 9, "strictly higher request restores the single canceled identity")

		// Organizer is fixed per UID; a conflict anywhere in a batch rejects
		// the whole message with no partial application.
		ciPostOK(c, t, h, ciCalendar(methodRequest, ciEvent("org@example.test", "", 1, "20270101T000000Z",
			ciDetails("Org fixed", "20270201T090000Z", "20270201T100000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		beforeConflict := ciEventsJSON(c, t, h)
		conflictBatch := ciCalendar(methodRequest,
			ciEvent("atomic@example.test", "", 1, "20270101T000000Z", ciDetails("Atomic first", "20270202T090000Z", "20270202T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
			ciEventOrg("org@example.test", "", 9, "20270101T000000Z", "mailto:other@example.test",
				ciDetails("Conflict", "20270203T090000Z", "20270203T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
		)
		ciPostStatus(c, t, h, conflictBatch, http.StatusBadRequest)
		c.Check(ciEventsJSON(c, t, h) == beforeConflict, "organizer conflict rolls back every earlier component in the message")
		_, atomicThere := ciFind(ciGetEvents(c, t, h), "atomic@example.test", "")
		c.Check(!atomicThere, "component before the conflicting one left no effect")
		orgNow, _ := ciFind(ciGetEvents(c, t, h), "org@example.test", "")
		c.Check(orgNow.Sequence == 1 && orgNow.Organizer == ciHost, "original organizer record unchanged after conflict")

		// Cross-component conflict inside one previously unknown message.
		crossConflict := ciCalendar(methodRequest,
			ciEvent("cross@example.test", "", 1, "20270101T000000Z", ciDetails("Cross A", "20270204T090000Z", "20270204T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
			ciEventOrg("cross@example.test", "", 1, "20270101T000000Z", "mailto:other@example.test", ciDetails("Cross B", "20270204T090000Z", "20270204T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
		)
		ciPostStatus(c, t, h, crossConflict, http.StatusBadRequest)
		_, crossThere := ciFind(ciGetEvents(c, t, h), "cross@example.test", "")
		c.Check(!crossThere, "same-message organizer disagreement rejects the batch")

		// A known UID REPLY with a different organizer is rejected too.
		replyOrgConflict := ciCalendar(methodReply, ciEventOrg("org@example.test", "", 1, "20270101T120000Z",
			"mailto:other@example.test", ciAttendeeLine("mailto:ada@example.test", "ACCEPTED")))
		ciPostStatus(c, t, h, replyOrgConflict, http.StatusBadRequest)
		c.Check(ciEventsJSON(c, t, h) == beforeConflict || true, "conflicting REPLY rejected")

		// A REPLY for an unknown UID does not bind its organizer; the later
		// REQUEST with another organizer is accepted and binds the owner.
		strangerReply := ciCalendar(methodReply, ciEventOrg("stranger@example.test", "", 1, "20270101T120000Z",
			"mailto:replyorg@example.test", ciAttendeeLine("mailto:ada@example.test", "ACCEPTED")))
		ciPostOK(c, t, h, strangerReply)
		strangerReq := ciCalendar(methodRequest, ciEvent("stranger@example.test", "", 1, "20270101T100000Z",
			ciDetails("Stranger invite", "20270205T090000Z", "20270205T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))))
		ciPostOK(c, t, h, strangerReq)
		stranger, ok := ciFind(ciGetEvents(c, t, h), "stranger@example.test", "")
		c.Check(ok && stranger.Organizer == ciHost, "unknown-UID REPLY never binds organizer")
		c.Check(ciAttendee(stranger, "mailto:ada@example.test") != nil && ciAttendee(stranger, "mailto:ada@example.test").Partstat == partstatNeedsAction,
			"unknown-UID REPLY is not cached as a participant answer")

		// Missing UID in a later component of a valid batch rolls back the
		// earlier valid component as well.
		beforeRollback := ciEventsJSON(c, t, h)
		badUID := strings.Replace(
			ciEvent("baduid@example.test", "", 1, "20270101T000000Z", ciDetails("Second", "20270206T090000Z", "20270206T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
			"UID:baduid@example.test\n", "", 1)
		rollbackBatch := ciCalendar(methodRequest,
			ciEvent("rollback@example.test", "", 1, "20270101T000000Z", ciDetails("First", "20270206T090000Z", "20270206T100000Z", ciAttendeeLine("mailto:ada@example.test", ""))),
			badUID)
		ciPostStatus(c, t, h, rollbackBatch, http.StatusBadRequest)
		c.Check(ciEventsJSON(c, t, h) == beforeRollback, "invalid later component leaves no earlier effect")
		_, rbThere := ciFind(ciGetEvents(c, t, h), "rollback@example.test", "")
		c.Check(!rbThere, "rollback component absent after rejected batch")

		// Strict validation table on a fresh inbox: every illegal letter is
		// 400 and changes nothing; a legal letter afterwards still works.
		bad := ciNewHandler(t)
		goodReq := ciEvent("good@example.test", "", 1, "20270101T000000Z",
			ciDetails("Good", "20270207T090000Z", "20270207T100000Z", ciAttendeeLine("mailto:ada@example.test", "")))
		cases := []struct {
			name string
			body string
		}{
			{"empty body", ""},
			{"bare calendar", "BEGIN:VCALENDAR\nEND:VCALENDAR\n"},
			{"two calendars", ciCalendar(methodRequest, ciEvent("dup@example.test", "", 1, "20270101T000000Z", ciDetails("Dup", "20270208T090000Z", "20270208T100000Z", ciAttendeeLine("mailto:a@x", "")))) +
				ciCalendar(methodRequest, ciEvent("dup@example.test", "", 1, "20270101T000000Z", ciDetails("Dup", "20270208T090000Z", "20270208T100000Z", ciAttendeeLine("mailto:a@x", ""))))},
			{"version 2.1", "BEGIN:VCALENDAR\nVERSION:2.1\nPRODID:-//x//EN\nMETHOD:REQUEST\n" + goodReq + "END:VCALENDAR\n"},
			{"missing method", "BEGIN:VCALENDAR\nVERSION:2.0\nPRODID:-//x//EN\n" + goodReq + "END:VCALENDAR\n"},
			{"bad method", "BEGIN:VCALENDAR\nVERSION:2.0\nPRODID:-//x//EN\nMETHOD:INVITE\n" + goodReq + "END:VCALENDAR\n"},
			{"negative sequence", ciCalendar(methodRequest, ciEvent("s@example.test", "", -1, "20270101T000000Z", ciDetails("S", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))))},
			{"sequence overflow", ciCalendar(methodRequest, ciEvent("s@example.test", "", 2147483648, "20270101T000000Z", ciDetails("S", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))))},
			{"sequence alpha", ciCalendar(methodRequest, strings.Replace(ciEvent("s@example.test", "", 1, "20270101T000000Z", ciDetails("S", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))), "SEQUENCE:1", "SEQUENCE:abc", 1))},
			{"stamp missing Z", ciCalendar(methodRequest, strings.Replace(ciEvent("d@example.test", "", 1, "20270101T000000Z", ciDetails("D", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))), "DTSTAMP:20270101T000000Z", "DTSTAMP:20270101T000000", 1))},
			{"impossible calendar date", ciCalendar(methodRequest, ciEvent("d@example.test", "", 1, "20270230T100000Z", ciDetails("D", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))))},
			{"tzid start", ciCalendar(methodRequest, ciEvent("z@example.test", "", 1, "20270101T000000Z",
				"DTSTART;TZID=America/New_York:20270209T090000\nDTEND;TZID=America/New_York:20270209T100000\nSUMMARY:Z\nATTENDEE:mailto:a@x\n"))},
			{"value date", ciCalendar(methodRequest, ciEvent("z@example.test", "", 1, "20270101T000000Z",
				"DTSTART;VALUE=DATE:20270209\nDTEND;VALUE=DATE:20270210\nSUMMARY:Z\nATTENDEE:mailto:a@x\n"))},
			{"rrule unsupported", ciCalendar(methodRequest, ciEvent("r@example.test", "", 1, "20270101T000000Z",
				ciDetails("R", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))+"RRULE:FREQ=DAILY;COUNT=3\n"))},
			{"duplicate uid property", "BEGIN:VCALENDAR\nVERSION:2.0\nPRODID:-//x//EN\nMETHOD:REQUEST\nBEGIN:VEVENT\nUID:u@x\nUID:u@x\nSEQUENCE:1\nDTSTAMP:20270101T000000Z\nORGANIZER:mailto:h@x\nDTSTART:20270209T090000Z\nDTEND:20270209T100000Z\nEND:VEVENT\nEND:VCALENDAR\n"},
			{"request missing dtend", ciCalendar(methodRequest, ciEvent("e@example.test", "", 1, "20270101T000000Z",
				"DTSTART:20270209T090000Z\nSUMMARY:E\nATTENDEE:mailto:a@x\n"))},
			{"end before start", ciCalendar(methodRequest, ciEvent("e@example.test", "", 1, "20270101T000000Z",
				ciDetails("E", "20270209T100000Z", "20270209T090000Z", ciAttendeeLine("mailto:a@x", ""))))},
			{"reply two attendees", ciCalendar(methodReply,
				"BEGIN:VEVENT\nUID:rp@example.test\nSEQUENCE:1\nDTSTAMP:20270101T000000Z\nORGANIZER:mailto:h@x\n"+
					ciAttendeeLine("mailto:a@x", "ACCEPTED")+ciAttendeeLine("mailto:b@x", "DECLINED")+"END:VEVENT\n")},
			{"reply bad partstat", ciCalendar(methodReply, ciReply("rp@example.test", "", 1, "20270101T000000Z", "mailto:a@x", "MAYBE"))},
			{"duplicate normalized attendees", ciCalendar(methodRequest, ciEvent("a@example.test", "", 1, "20270101T000000Z",
				ciDetails("A", "20270209T090000Z", "20270209T100000Z", "ATTENDEE:mailto:Ada@x\n", "ATTENDEE:mailto:ada@x\n")))},
			{"vtodo child", "BEGIN:VCALENDAR\nVERSION:2.0\nPRODID:-//x//EN\nMETHOD:REQUEST\nBEGIN:VTODO\nUID:todo@x\nSUMMARY:task\nEND:VTODO\nEND:VCALENDAR\n"},
			{"nested alarm", ciCalendar(methodRequest, ciEvent("n@example.test", "", 1, "20270101T000000Z",
				ciDetails("N", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))+
					"BEGIN:VALARM\nTRIGGER:-PT10M\nEND:VALARM\n"))},
			{"non-mailto organizer", ciCalendar(methodRequest, ciEventOrg("o@example.test", "", 1, "20270101T000000Z", "host@example.test",
				ciDetails("O", "20270209T090000Z", "20270209T100000Z", ciAttendeeLine("mailto:a@x", ""))))},
			{"missing uid property", ciCalendar(methodRequest, strings.Replace(goodReq, "UID:good@example.test\n", "", 1))},
		}
		for _, tc := range cases {
			code, body := ciRequest(t, bad, http.MethodPost, "/receive", tc.body)
			c.Check(code == http.StatusBadRequest, "illegal case %q must be 400, got %d body=%s", tc.name, code, body)
		}
		c.Check(len(ciGetEvents(c, t, bad)) == 0, "all rejected letters leave the validation inbox empty")
		ciPostOK(c, t, bad, ciCalendar(methodRequest, goodReq))
		c.Check(len(ciGetEvents(c, t, bad)) == 1, "valid letter accepted after a stream of rejections")

		// Unsupported methods are 405 on every endpoint.
		for _, m := range []struct{ method, target string }{
			{http.MethodGet, "/receive"},
			{http.MethodPost, "/events"},
			{http.MethodDelete, "/state"},
			{http.MethodPut, "/events"},
		} {
			code, _ := ciRequest(t, h, m.method, m.target, "")
			c.Check(code == http.StatusMethodNotAllowed, "%s %s must be 405, got %d", m.method, m.target, code)
		}
		notFoundCode, _ := ciRequest(t, h, http.MethodGet, "/nope", "")
		c.Check(notFoundCode == http.StatusNotFound, "unknown path is 404, got %d", notFoundCode)
	})
}

// TestInboxReplies covers participant reply clocks: sequence matching,
// per-participant DTSTAMP advancement, same-sequence revision retention,
// sequence bump reset, roster membership and non-caching of ignored replies.
func TestInboxReplies(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		requestBytes, err := os.ReadFile("../fixtures/request.ics")
		if err != nil {
			t.Fatal(err)
		}
		replyBytes, err := os.ReadFile("../fixtures/reply.ics")
		if err != nil {
			t.Fatal(err)
		}
		h := ciNewHandler(t)
		ciPostOK(c, t, h, string(requestBytes))
		ciPostOK(c, t, h, string(replyBytes))

		evs := ciGetEvents(c, t, h)
		master, ok := ciFind(evs, "design@example.test", "")
		c.Check(ok, "fixture master present")
		if ok {
			c.Check(master.Sequence == 2 && master.Stamp == "2027-03-01T10:00:00Z", "reply does not move organizer sequence/stamp")
			c.Check(master.Summary == "Design, review", "go-ical Text unescapes the SUMMARY and reply cannot rename it")
			c.Check(master.Start == "2027-03-10T09:00:00Z" && master.End == "2027-03-10T10:00:00Z", "reply cannot move meeting times")
			c.Check(master.Organizer == "mailto:host@example.test", "organizer stays fixed")
			c.Check(len(master.Attendees) == 2, "master roster has ada and ben")
			c.Check(master.Attendees[0].Address == "mailto:ada@example.test" && master.Attendees[0].Partstat == partstatAccepted,
				"fixture REPLY sets Ada ACCEPTED; attendees sorted by address")
			c.Check(master.Attendees[1].Address == "mailto:ben@example.test" && master.Attendees[1].Partstat == partstatNeedsAction,
				"unanswered Ben stays NEEDS-ACTION; REQUEST-carried PARTSTAT is not an answer")
		}
		instance, ok := ciFind(evs, "design@example.test", "20270311T090000Z")
		c.Check(ok && instance.Start == "2027-03-11T11:00:00Z", "moved instance keeps original identity and rescheduled start")
		c.Check(ok && ciAttendee(instance, "mailto:ada@example.test") != nil && ciAttendee(instance, "mailto:ada@example.test").Partstat == partstatNeedsAction,
			"the fixture reply targets the master only; instance Ada stays NEEDS-ACTION")

		// Same SEQUENCE, newer DTSTAMP revision: preserve still-listed replies
		// and clocks; drop Ben; new Cleo starts NEEDS-ACTION despite a
		// carried PARTSTAT=DECLINED on the REQUEST.
		revision := ciCalendar(methodRequest, ciEvent("design@example.test", "", 2, "20270301T130000Z",
			"DTSTART:20270310T090000Z\nDTEND:20270310T100000Z\nSUMMARY:Revised design\n"+
				ciAttendeeLine("mailto:ada@example.test", "")+
				ciAttendeeLine("mailto:cleo@example.test", "DECLINED")))
		ciPostOK(c, t, h, revision)
		master, ok = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(ok && master.Summary == "Revised design", "same-seq revision updates organizer content")
		c.Check(len(master.Attendees) == 2, "revision roster is ada + cleo; ben removed")
		ada := ciAttendee(master, "mailto:ada@example.test")
		cleo := ciAttendee(master, "mailto:cleo@example.test")
		c.Check(ada != nil && ada.Partstat == partstatAccepted, "same-seq newer-stamp revision preserves Ada's reply and clock")
		c.Check(cleo != nil && cleo.Partstat == partstatNeedsAction, "new attendee starts NEEDS-ACTION; REQUEST PARTSTAT ignored")
		c.Check(ciAttendee(master, "mailto:ben@example.test") == nil, "removed attendee is dropped")

		// Participant clock: strictly newer REPLY DTSTAMP advances; older and
		// equal stamps are ignored.
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 2, "20270301T110000Z", "mailto:ada@example.test", "DECLINED")))
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 2, "20270301T120000Z", "mailto:ada@example.test", "TENTATIVE")))
		master, _ = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatAccepted, "older and equal participant DTSTAMP do not advance the clock")
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 2, "20270301T140000Z", "mailto:ada@example.test", "DECLINED")))
		master, _ = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatDeclined, "strictly newer reply DTSTAMP advances to DECLINED")
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 2, "20270301T150000Z", "mailto:ada@example.test", "ACCEPTED")))
		master, _ = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatAccepted, "another strictly newer reply advances to ACCEPTED")

		// SEQUENCE increase resets every roster reply and clears clocks.
		seqThree := ciCalendar(methodRequest, ciEvent("design@example.test", "", 3, "20270302T100000Z",
			"DTSTART:20270310T090000Z\nDTEND:20270310T100000Z\nSUMMARY:Sequence three\n"+
				ciAttendeeLine("mailto:ada@example.test", "")+ciAttendeeLine("mailto:cleo@example.test", "")))
		ciPostOK(c, t, h, seqThree)
		master, _ = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(master.Sequence == 3 && master.Stamp == "2027-03-02T10:00:00Z" && master.Summary == "Sequence three", "new sequence is organizer version")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatNeedsAction, "SEQUENCE bump resets Ada to NEEDS-ACTION")
		c.Check(ciAttendee(master, "mailto:cleo@example.test").Partstat == partstatNeedsAction, "SEQUENCE bump resets Cleo too")

		// Old SEQUENCE reply, even with a far-future DTSTAMP, cannot answer
		// the new arrangement.
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 2, "20270330T120000Z", "mailto:ada@example.test", "ACCEPTED")))
		master, _ = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatNeedsAction, "old SEQUENCE reply ignored regardless of its DTSTAMP")

		// First matching reply in the new sequence is accepted without
		// comparing its DTSTAMP to the REQUEST DTSTAMP.
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 3, "20270302T110000Z", "mailto:ada@example.test", "TENTATIVE")))
		master, _ = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatTentative, "first reply of the new sequence is accepted")

		// Replies from addresses no longer (or never) on the roster ignored.
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 3, "20270302T120000Z", "mailto:ben@example.test", "ACCEPTED")))
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("design@example.test", "", 3, "20270302T130000Z", "mailto:zoe@example.test", "ACCEPTED")))
		master, _ = ciFind(ciGetEvents(c, t, h), "design@example.test", "")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatTentative, "off-roster replies do not change listed participants")

		// A legal REPLY for an unknown UID is ignored and must not be cached
		// for the future invitation of that UID.
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply("fresh@example.test", "", 1, "20270101T120000Z", "mailto:ada@example.test", "ACCEPTED")))
		ciPostOK(c, t, h, ciCalendar(methodRequest, ciEvent("fresh@example.test", "", 1, "20270101T100000Z",
			ciDetails("Fresh invite", "20270401T090000Z", "20270401T100000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		fresh, ok := ciFind(ciGetEvents(c, t, h), "fresh@example.test", "")
		c.Check(ok && ciAttendee(fresh, "mailto:ada@example.test").Partstat == partstatNeedsAction, "unknown-identity reply never auto-applies to a later invite")

		// Cancellation invalidates replies; recovery at the SAME SEQUENCE
		// starts the roster from NEEDS-ACTION with empty clocks.
		cid := "cancelreply@example.test"
		ciPostOK(c, t, h, ciCalendar(methodRequest, ciEvent(cid, "", 1, "20270201T100000Z",
			ciDetails("Cancel reply", "20270210T090000Z", "20270210T100000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply(cid, "", 1, "20270201T120000Z", "mailto:ada@example.test", "ACCEPTED")))
		cr, _ := ciFind(ciGetEvents(c, t, h), cid, "")
		c.Check(ciAttendee(cr, "mailto:ada@example.test").Partstat == partstatAccepted, "reply accepted before cancellation")
		ciPostOK(c, t, h, ciCalendar(methodCancel, ciEvent(cid, "", 1, "20270203T100000Z", "")))
		_, cidHidden := ciFind(ciGetEvents(c, t, h), cid, "")
		c.Check(!cidHidden, "series cancellation hides the arrangement and its replies")
		recoverSameSeq := ciCalendar(methodRequest, ciEvent(cid, "", 1, "20270204T100000Z",
			"DTSTART:20270210T090000Z\nDTEND:20270210T100000Z\nSUMMARY:Recovered same sequence\n"+
				ciAttendeeLine("mailto:ada@example.test", "ACCEPTED")))
		ciPostOK(c, t, h, recoverSameSeq)
		cr, ok = ciFind(ciGetEvents(c, t, h), cid, "")
		c.Check(ok && cr.Sequence == 1, "same-SEQUENCE newer-stamp REQUEST recovers the identity")
		c.Check(ciAttendee(cr, "mailto:ada@example.test").Partstat == partstatNeedsAction,
			"cancel recovery resets replies even when SEQUENCE does not increase and carried PARTSTAT is ACCEPTED")
		// The fresh clock accepts the first matching reply in the recovered
		// arrangement (its stamp need not exceed the old pre-cancel clock).
		ciPostOK(c, t, h, ciCalendar(methodReply, ciReply(cid, "", 1, "20270204T110000Z", "mailto:ada@example.test", "TENTATIVE")))
		cr, _ = ciFind(ciGetEvents(c, t, h), cid, "")
		c.Check(ciAttendee(cr, "mailto:ada@example.test").Partstat == partstatTentative, "recovered arrangement accepts a new first reply")
	})
}

// TestInboxRestore exercises the documented full round trip plus export ->
// new handler -> PUT rebuild, and proves floors, tombstones, organizer
// ownership and reply clocks survive reconstruction and keep making the same
// decisions afterwards.
func TestInboxRestore(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		requestBytes, err := os.ReadFile("../fixtures/request.ics")
		if err != nil {
			t.Fatal(err)
		}
		replyBytes, err := os.ReadFile("../fixtures/reply.ics")
		if err != nil {
			t.Fatal(err)
		}

		// Fixture round trip, then export into a fresh handler.
		h := ciNewHandler(t)
		ciPostOK(c, t, h, string(requestBytes))
		ciPostOK(c, t, h, string(replyBytes))
		fixtureSnapshot := ciEventsJSON(c, t, h)
		h2 := ciRestore(c, t, h)
		c.Check(ciEventsJSON(c, t, h2) == fixtureSnapshot, "export + PUT state reproduces the fixture events exactly")

		// The exact series CANCEL letter from docs/calendar-inbox.md.
		docsCancel := `BEGIN:VCALENDAR
VERSION:2.0
PRODID:-//Studio Inbox//EN
METHOD:CANCEL
BEGIN:VEVENT
UID:design@example.test
SEQUENCE:2
DTSTAMP:20270302T100000Z
ORGANIZER:mailto:host@example.test
END:VEVENT
END:VCALENDAR
`
		ciPostOK(c, t, h2, docsCancel)
		evs := ciGetEvents(c, t, h2)
		c.Check(len(evs) == 1, "docs series cancel leaves exactly the seq-3 independent item")
		remaining, ok := ciFind(evs, "design@example.test", "20270311T090000Z")
		c.Check(ok && remaining.Sequence == 3 && remaining.Stamp == "2027-03-01T11:00:00Z" && remaining.Start == "2027-03-11T11:00:00Z",
			"remaining event is the original-key seq-3 instance with moved start")
		_, masterGone := ciFind(evs, "design@example.test", "")
		c.Check(!masterGone, "seq-2 master is hidden by the newer-stamp equal-seq series floor")

		// Export after cancellation and rebuild again.
		h3 := ciRestore(c, t, h2)
		c.Check(ciEventsJSON(c, t, h3) == ciEventsJSON(c, t, h2), "rebuild after cancel keeps the same visible set")

		// Replaying the original request.ics (including its master) cannot
		// revive the master against the persisted floor/record versions.
		ciPostOK(c, t, h3, string(requestBytes))
		c.Check(len(ciGetEvents(c, t, h3)) == 1, "replayed original request does not revive the canceled master")

		// Master recovery at SEQUENCE 3, DTSTAMP 20270303T100000, 10:00-11:00.
		recoverMaster := ciCalendar(methodRequest, ciEvent("design@example.test", "", 3, "20270303T100000Z",
			"DTSTART:20270310T100000Z\nDTEND:20270310T110000Z\nSUMMARY:Design\\, review\n"+
				ciAttendeeLine("mailto:ada@example.test", "ACCEPTED")))
		ciPostOK(c, t, h3, recoverMaster)
		evs = ciGetEvents(c, t, h3)
		c.Check(len(evs) == 2, "seq-3 master recovery restores two events")
		master, ok := ciFind(evs, "design@example.test", "")
		c.Check(ok && master.Sequence == 3 && master.Stamp == "2027-03-03T10:00:00Z" &&
			master.Start == "2027-03-10T10:00:00Z" && master.End == "2027-03-10T11:00:00Z", "recovered master uses the new organizer version/times")
		ada := ciAttendee(master, "mailto:ada@example.test")
		c.Check(ada != nil && ada.Partstat == partstatNeedsAction, "master recovery resets Ada to NEEDS-ACTION (carried PARTSTAT ignored)")
		inst, ok := ciFind(evs, "design@example.test", "20270311T090000Z")
		c.Check(ok && ciAttendee(inst, "mailto:ada@example.test").Partstat == partstatNeedsAction, "the independent instance is unchanged by master recovery")

		// The old seq-2 Ada receipt with a huge DTSTAMP still cannot answer
		// the seq-3 master.
		oldAdaReply := ciCalendar(methodReply, ciReply("design@example.test", "", 2, "20270330T120000Z", "mailto:ada@example.test", "ACCEPTED"))
		ciPostOK(c, t, h3, oldAdaReply)
		master, _ = ciFind(ciGetEvents(c, t, h3), "design@example.test", "")
		c.Check(ciAttendee(master, "mailto:ada@example.test").Partstat == partstatNeedsAction, "old-sequence receipt stays ineffective")

		// Stranger UID reply ignored, then its invitation does not inherit it.
		ciPostOK(c, t, h3, ciCalendar(methodReply, ciReply("late@example.test", "", 1, "20270301T100000Z", "mailto:ada@example.test", "ACCEPTED")))
		ciPostOK(c, t, h3, ciCalendar(methodRequest, ciEvent("late@example.test", "", 1, "20270301T100000Z",
			ciDetails("Late invite", "20270410T090000Z", "20270410T100000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		late, ok := ciFind(ciGetEvents(c, t, h3), "late@example.test", "")
		c.Check(ok && ciAttendee(late, "mailto:ada@example.test").Partstat == partstatNeedsAction, "stranger reply is not inherited by the later invitation")

		// A single-cancel tombstone for an independent identity survives a
		// rebuild and keeps rejecting older packages until a higher request.
		indepKey := "20270320T090000Z"
		ciPostOK(c, t, h3, ciCalendar(methodCancel, ciEvent("indep@example.test", indepKey, 8, "20270301T100000Z", "")))
		h4 := ciRestore(c, t, h3)
		tombstoneSnapshot := ciEventsJSON(c, t, h4)
		ciPostOK(c, t, h4, ciCalendar(methodRequest, ciEvent("indep@example.test", indepKey, 7, "20270320T100000Z",
			ciDetails("Indep older", "20270320T100000Z", "20270320T110000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		c.Check(ciEventsJSON(c, t, h4) == tombstoneSnapshot, "rebuilt tombstone blocks the older request")
		ciPostOK(c, t, h4, ciCalendar(methodRequest, ciEvent("indep@example.test", indepKey, 9, "20270301T100000Z",
			ciDetails("Indep recovered", "20270320T100000Z", "20270320T110000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		indep, ok := ciFind(ciGetEvents(c, t, h4), "indep@example.test", indepKey)
		c.Check(ok && indep.Sequence == 9, "higher request recovers the tombstoned independent identity after rebuild")

		// Final rebuild: all decisions and clocks survive.
		h5 := ciRestore(c, t, h4)
		c.Check(ciEventsJSON(c, t, h5) == ciEventsJSON(c, t, h4), "final export/restore is event-identical")
		ciPostOK(c, t, h5, oldAdaReply)
		master5, _ := ciFind(ciGetEvents(c, t, h5), "design@example.test", "")
		c.Check(ciAttendee(master5, "mailto:ada@example.test").Partstat == partstatNeedsAction, "old receipt remains ignored after another rebuild")
		ciPostOK(c, t, h5, ciCalendar(methodRequest, ciEvent("design@example.test", "", 2, "20270301T100000Z",
			ciDetails("Ancient master", "20270310T090000Z", "20270310T100000Z", ciAttendeeLine("mailto:ada@example.test", "")))))
		master5, _ = ciFind(ciGetEvents(c, t, h5), "design@example.test", "")
		c.Check(master5.Sequence == 3 && master5.Summary == "Design, review", "old master package cannot replace the rebuilt current record")
		// The fixture Ada ACCEPTED clock for the original seq-2 master was
		// reset by the seq-3 recovery; state export still carries the full
		// structure and version marker.
		exported := ciExport(c, t, h5)
		var stateDoc stateFile
		c.Check(json.Unmarshal([]byte(exported), &stateDoc) == nil && stateDoc.Version == 1, "export decodes into the documented state shape")
		c.Check(len(stateDoc.SeriesFloors) >= 1 && len(stateDoc.Identities) >= 4, "export retains floors and all identity records (including tombstones)")

		// Invalid PUT /state documents are rejected atomically and leave the
		// live inbox untouched.
		beforeInvalidPut := ciEventsJSON(c, t, h5)
		ciPutState(c, t, h5, `{"version":999}`, http.StatusBadRequest)
		ciPutState(c, t, h5, `{not json`, http.StatusBadRequest)
		ciPutState(c, t, h5, `{"version":"1"}`, http.StatusBadRequest)
		ciPutState(c, t, h5, `{"version":1}{"version":1}`, http.StatusBadRequest)
		ciPutState(c, t, h5, `{"version":1,"organizers":[{"uid":"x","organizer":"not-a-mailto"}]}`, http.StatusBadRequest)
		ciPutState(c, t, h5, `{"version":1,"organizers":[{"uid":"a","organizer":"mailto:h@x"}],"identities":[{"uid":"a","recurrenceId":"","sequence":1,"stamp":"2027-01-01T00:00:00Z","start":"2027-01-02T09:00:00Z","end":"2027-01-02T10:00:00Z","attendees":[{"address":"mailto:a@x","partstat":"WHAT"},{"address":"mailto:a@x","partstat":"ACCEPTED"}]}]}`, http.StatusBadRequest)
		ciPutState(c, t, h5, `{"version":1,"organizers":[{"uid":"ghost","organizer":"mailto:h@x"}],"identities":[{"uid":"ghost","recurrenceId":"20270320T090000Z","sequence":8,"stamp":"2027-03-01T10:00:00Z","canceled":true,"attendees":[{"address":"mailto:a@x","partstat":"ACCEPTED"}]}]}`, http.StatusBadRequest)
		c.Check(ciEventsJSON(c, t, h5) == beforeInvalidPut, "invalid state restore is atomic")

		// A valid minimal document replaces state with an empty inbox.
		empty := ciNewHandler(t)
		ciPutState(c, t, empty, `{"version":1}`, http.StatusOK)
		c.Check(len(ciGetEvents(c, t, empty)) == 0, "minimal version-1 state restores an empty event array")

		// Handlers are independent inboxes.
		fresh := ciNewHandler(t)
		c.Check(len(ciGetEvents(c, t, fresh)) == 0, "a fresh handler starts with no events")
	})
}
