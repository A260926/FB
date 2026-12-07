package app

import (
	"bytes"
	"encoding/json"
	ical "github.com/emersion/go-ical"
	"net/http/httptest"
	"os"
	"strings"
	"testing"
)

func TestReceiptBaseline(t *testing.T) {
	request, e := os.ReadFile("../fixtures/request.ics")
	if e != nil {
		t.Fatal(e)
	}
	reply, e := os.ReadFile("../fixtures/reply.ics")
	if e != nil {
		t.Fatal(e)
	}
	v, e := DecodeReceipt(bytes.NewReader(request))
	if e != nil {
		t.Fatal(e)
	}
	if v.Method != "REQUEST" || len(v.Events) != 2 {
		t.Fatal(v)
	}
	if v.Events[0].Summary != "Design, review" || v.Events[0].Sequence != 2 || v.Events[0].Start != "2027-03-10T09:00:00Z" {
		t.Fatal(v.Events[0])
	}
	if v.Events[1].RecurrenceID != "20270311T090000Z" || v.Events[1].Start != "2027-03-11T11:00:00Z" {
		t.Fatal("original identity", v.Events[1])
	}
	if len(v.Events[0].Attendees) != 2 || v.Events[0].Attendees[0].Partstat != "NEEDS-ACTION" {
		t.Fatal("attendee params")
	}
	cal, e := ical.NewDecoder(bytes.NewReader(request)).Decode()
	if e != nil {
		t.Fatal(e)
	}
	var encoded bytes.Buffer
	if e = ical.NewEncoder(&encoded).Encode(cal); e != nil {
		t.Fatal(e)
	}
	round, e := DecodeReceipt(&encoded)
	if e != nil || round.Events[1].RecurrenceID != v.Events[1].RecurrenceID {
		t.Fatal("codec roundtrip", e)
	}
	h, e := NewHandler("receipts")
	if e != nil {
		t.Fatal(e)
	}
	for _, body := range [][]byte{request, reply} {
		w := httptest.NewRecorder()
		h.ServeHTTP(w, httptest.NewRequest("POST", "/receive", bytes.NewReader(body)))
		if w.Code != 200 {
			t.Fatal(w.Code, w.Body.String())
		}
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, httptest.NewRequest("GET", "/receipts", nil))
	var rows []Receipt
	if e = json.Unmarshal(w.Body.Bytes(), &rows); e != nil || w.Code != 200 || len(rows) != 2 || rows[1].Method != "REPLY" || rows[1].Events[0].Attendees[0].Partstat != "ACCEPTED" {
		t.Fatal("receipt delivery", w.Body.String(), e)
	}
	bad := httptest.NewRecorder()
	h.ServeHTTP(bad, httptest.NewRequest("POST", "/receive", strings.NewReader("BEGIN:NOPE\nEND:NOPE\n")))
	if bad.Code != 400 {
		t.Fatal("invalid payload accepted")
	}
	page := httptest.NewRecorder()
	h.ServeHTTP(page, httptest.NewRequest("GET", "/", nil))
	if page.Code != 200 || !strings.Contains(page.Body.String(), "fetch('/receive'") {
		t.Fatal("production page")
	}
	if len(rows[0].Events) != 2 {
		t.Fatal("reply replaced delivery")
	}
	t.Log("INBOX_RECEIPT_BASELINE checks=10 deliveries=2 events=3")
}
