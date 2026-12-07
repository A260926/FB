//go:build tasktarget

package consumer

import (
	"bytes"
	"encoding/json"
	"fmt"
	"github.com/emersion/go-ical/app"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"testing"
)

func calendar(method string, events ...string) string {
	return "BEGIN:VCALENDAR\nVERSION:2.0\nPRODID:-//Inbox Consumer//EN\nMETHOD:" + method + "\n" + strings.Join(events, "") + "END:VCALENDAR\n"
}
func component(uid, rid string, seq int, stamp, extra string) string {
	if rid != "" {
		rid = "RECURRENCE-ID:" + rid + "\n"
	}
	return fmt.Sprintf("BEGIN:VEVENT\nUID:%s\n%sSEQUENCE:%d\nDTSTAMP:%s\nORGANIZER:mailto:host@example.test\n%sEND:VEVENT\n", uid, rid, seq, stamp, extra)
}
func details(summary string) string {
	return "DTSTART:20270310T090000Z\nDTEND:20270310T100000Z\nSUMMARY:" + summary + "\nATTENDEE:mailto:ada@example.test\n"
}

func TestFixedCalendarConsumer(t *testing.T) {
	checks := 0
	check := func(ok bool, msg string) {
		t.Helper()
		checks++
		if !ok {
			t.Fatal(msg)
		}
	}
	newInbox := func() http.Handler {
		h, e := app.NewHandler("calendar")
		if e != nil {
			t.Fatal(e)
		}
		return h
	}
	call := func(h http.Handler, method, url, body string, want int) []byte {
		r := httptest.NewRecorder()
		h.ServeHTTP(r, httptest.NewRequest(method, url, strings.NewReader(body)))
		check(r.Code == want, fmt.Sprintf("%s %s: got %d want %d: %s", method, url, r.Code, want, r.Body.String()))
		return r.Body.Bytes()
	}
	post := func(h http.Handler, s string) {
		b := call(h, "POST", "/receive", s, 200)
		var ok struct {
			OK bool `json:"ok"`
		}
		check(json.Unmarshal(b, &ok) == nil && ok.OK, "receive acknowledgment")
	}
	events := func(h http.Handler) []app.EventView {
		b := call(h, "GET", "/events", "", 200)
		var v []app.EventView
		check(json.Unmarshal(b, &v) == nil && v != nil, "events array")
		return v
	}
	get := func(h http.Handler, uid, rid string) app.EventView {
		for _, v := range events(h) {
			if v.UID == uid && v.RecurrenceID == rid {
				return v
			}
		}
		t.Fatalf("missing %s/%s", uid, rid)
		return app.EventView{}
	}
	state := func(h http.Handler) string {
		b := call(h, "GET", "/state", "", 200)
		var v map[string]interface{}
		check(json.Unmarshal(b, &v) == nil && v["version"] == float64(1), "state version")
		return string(b)
	}
	restore := func(h http.Handler) http.Handler {
		out := newInbox()
		call(out, "PUT", "/state", state(h), 200)
		check(bytes.Equal(mustJSON(t, events(h)), mustJSON(t, events(out))), "restored visible events")
		return out
	}
	tie := newInbox()
	post(tie, calendar("REQUEST", component("tie@example.test", "", 2, "20270301T100000Z", details("master"))))
	check(len(events(tie)) == 1, "tie fixture begins visible")
	post(tie, calendar("CANCEL", component("tie@example.test", "", 2, "20270301T100000Z", "")))
	check(len(events(tie)) == 0, "equal-version series cancel advances independent floor")
	tie = restore(tie)
	post(tie, calendar("REQUEST", component("tie@example.test", "", 2, "20270301T100000Z", details("equal replay"))))
	check(len(events(tie)) == 0, "equal request cannot cross series floor after restore")
	post(tie, calendar("REQUEST", component("tie@example.test", "", 3, "20270301T100000Z", details("new version"))))
	check(len(events(tie)) == 1, "higher request restores only its identity")
	h := newInbox()
	for _, f := range []string{"request.ics", "reply.ics"} {
		b, e := os.ReadFile("../fixtures/" + f)
		if e != nil {
			t.Fatal(e)
		}
		post(h, string(b))
	}
	v := get(h, "design@example.test", "")
	check(v.Attendees[0].Address == "mailto:ada@example.test" && v.Attendees[0].Partstat == "ACCEPTED", "initial reply")
	check(v.Sequence == 2 && v.Stamp == "2027-03-01T10:00:00Z" && v.Summary == "Design, review", "reply cannot own organizer fields")
	check(get(h, "design@example.test", "20270311T090000Z").Start == "2027-03-11T11:00:00Z", "original identity is not moved start")
	post(h, calendar("REQUEST", component("design@example.test", "", 2, "20270301T130000Z", details("revision"))))
	check(get(h, "design@example.test", "").Attendees[0].Partstat == "ACCEPTED", "same sequence keeps reply")
	post(h, calendar("REPLY", component("design@example.test", "", 2, "20270301T110000Z", "ATTENDEE;PARTSTAT=DECLINED:mailto:ada@example.test\n")))
	check(get(h, "design@example.test", "").Attendees[0].Partstat == "ACCEPTED", "older participant clock")
	h = restore(h)
	post(h, calendar("REPLY", component("design@example.test", "", 2, "20270301T110000Z", "ATTENDEE;PARTSTAT=DECLINED:mailto:ada@example.test\n")))
	check(get(h, "design@example.test", "").Attendees[0].Partstat == "ACCEPTED", "reply clock survives restore")
	post(h, calendar("REQUEST", component("design@example.test", "", 3, "20270302T100000Z", details("new sequence"))))
	post(h, calendar("REPLY", component("design@example.test", "", 2, "20270330T120000Z", "ATTENDEE;PARTSTAT=ACCEPTED:mailto:ada@example.test\n")))
	check(get(h, "design@example.test", "").Attendees[0].Partstat == "NEEDS-ACTION", "old sequence cannot answer new invitation")
	// A series cancellation may be older than the master but still dominate exceptions.
	post(h, calendar("REQUEST", component("series@example.test", "", 5, "20270301T100000Z", details("master")), component("series@example.test", "20270311T090000Z", 3, "20270301T100000Z", details("old instance")), component("series@example.test", "20270312T090000Z", 6, "20270301T100000Z", details("new instance"))))
	post(h, calendar("CANCEL", component("series@example.test", "", 4, "20270302T100000Z", "")))
	check(get(h, "series@example.test", "").Sequence == 5, "lower cancel preserves newer master")
	check(get(h, "series@example.test", "20270312T090000Z").Sequence == 6, "lower cancel preserves newer instance")
	for _, row := range events(h) {
		check(row.UID != "series@example.test" || row.RecurrenceID != "20270311T090000Z", "series floor hides older instance")
	}
	h = restore(h)
	before := mustJSON(t, events(h))
	post(h, calendar("REQUEST", component("series@example.test", "20270313T090000Z", 4, "20270302T100000Z", details("late unknown")), component("series@example.test", "20270311T090000Z", 3, "20270320T100000Z", details("late old"))))
	check(bytes.Equal(before, mustJSON(t, events(h))), "series floor survives restore and applies to unseen identity")
	post(h, calendar("CANCEL", component("never@example.test", "20270314T090000Z", 8, "20270301T100000Z", "")))
	h = restore(h)
	before = mustJSON(t, events(h))
	post(h, calendar("REQUEST", component("never@example.test", "20270314T090000Z", 7, "20270320T100000Z", details("older"))))
	check(bytes.Equal(before, mustJSON(t, events(h))), "single cancellation tombstone survives restore")
	post(h, calendar("REQUEST", component("never@example.test", "20270314T090000Z", 9, "20270301T100000Z", details("recovered"))))
	check(get(h, "never@example.test", "20270314T090000Z").Sequence == 9, "higher request restores cancelled identity")
	post(h, calendar("REPLY", component("unknown@example.test", "", 1, "20270301T100000Z", "ATTENDEE;PARTSTAT=ACCEPTED:mailto:ada@example.test\n")))
	post(h, calendar("REQUEST", component("unknown@example.test", "", 1, "20270301T100000Z", details("first invitation"))))
	check(get(h, "unknown@example.test", "").Attendees[0].Partstat == "NEEDS-ACTION", "unknown reply is not cached")
	before = mustJSON(t, events(h))
	bad := strings.Replace(component("atomic@example.test", "", 1, "20270301T100000Z", details("second")), "UID:atomic@example.test\n", "", 1)
	call(h, "POST", "/receive", calendar("REQUEST", component("atomic@example.test", "", 1, "20270301T100000Z", details("first")), bad), 400)
	check(bytes.Equal(before, mustJSON(t, events(h))), "invalid later component leaves no partial result")
	conflict := strings.Replace(component("design@example.test", "", 9, "20270301T100000Z", details("conflict")), "mailto:host@example.test", "mailto:other@example.test", 1)
	call(h, "POST", "/receive", calendar("REQUEST", component("atomic@example.test", "", 1, "20270301T100000Z", details("first")), conflict), 400)
	check(bytes.Equal(before, mustJSON(t, events(h))), "organizer conflict rolls back whole message")
	call(h, "PUT", "/state", `{"version":999}`, 400)
	check(bytes.Equal(before, mustJSON(t, events(h))), "invalid restore is atomic")
	check(len(events(newInbox())) == 0, "independent handlers")
	t.Logf("FIXED_CALENDAR_CONSUMER checks=%d", checks)
}

func mustJSON(t *testing.T, v interface{}) []byte {
	t.Helper()
	b, e := json.Marshal(v)
	if e != nil {
		t.Fatal(e)
	}
	return b
}
