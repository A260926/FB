package app

import (
	"fmt"
	ical "github.com/emersion/go-ical"
	"io"
	"time"
)

// Receipt is one delivery, rather than the current state of a meeting.
type Receipt struct {
	Method string      `json:"method"`
	Events []EventView `json:"events"`
}
type Attendee struct {
	Address  string `json:"address"`
	Partstat string `json:"partstat"`
}
type EventView struct {
	UID          string     `json:"uid"`
	RecurrenceID string     `json:"recurrenceId"`
	Sequence     int        `json:"sequence"`
	Stamp        string     `json:"stamp"`
	Organizer    string     `json:"organizer"`
	Summary      string     `json:"summary"`
	Start        string     `json:"start"`
	End          string     `json:"end"`
	Attendees    []Attendee `json:"attendees"`
}

func DecodeReceipt(r io.Reader) (Receipt, error) {
	dec := ical.NewDecoder(r)
	cal, err := dec.Decode()
	if err != nil {
		return Receipt{}, err
	}
	if _, err = dec.Decode(); err != io.EOF {
		return Receipt{}, fmt.Errorf("expected one calendar")
	}
	out := Receipt{Events: []EventView{}}
	if p := cal.Props.Get(ical.PropMethod); p != nil {
		out.Method = p.Value
	}
	for _, event := range cal.Events() {
		v := EventView{Attendees: []Attendee{}}
		if p := event.Props.Get(ical.PropUID); p != nil {
			v.UID = p.Value
		}
		if p := event.Props.Get(ical.PropRecurrenceID); p != nil {
			v.RecurrenceID = p.Value
		}
		if p := event.Props.Get(ical.PropSequence); p != nil {
			v.Sequence, err = p.Int()
			if err != nil {
				return Receipt{}, err
			}
		}
		if p := event.Props.Get(ical.PropDateTimeStamp); p != nil {
			stamp, e := p.DateTime(time.UTC)
			if e != nil {
				return Receipt{}, e
			}
			v.Stamp = stamp.UTC().Format(time.RFC3339)
		}
		if p := event.Props.Get(ical.PropOrganizer); p != nil {
			v.Organizer = p.Value
		}
		v.Summary, err = event.Props.Text(ical.PropSummary)
		if err != nil {
			return Receipt{}, err
		}
		if p := event.Props.Get(ical.PropDateTimeStart); p != nil {
			start, e := event.DateTimeStart(time.UTC)
			if e != nil {
				return Receipt{}, e
			}
			v.Start = start.UTC().Format(time.RFC3339)
			end, e := event.DateTimeEnd(time.UTC)
			if e != nil {
				return Receipt{}, e
			}
			v.End = end.UTC().Format(time.RFC3339)
		}
		for _, p := range event.Props.Values(ical.PropAttendee) {
			v.Attendees = append(v.Attendees, Attendee{Address: p.Value, Partstat: p.Params.Get("PARTSTAT")})
		}
		out.Events = append(out.Events, v)
	}
	return out, nil
}
