package app

// Calendar mode merges the out-of-order ICS deliveries of one UID into the
// arrangements that are currently still effective, together with each
// participant's reply clock.
//
// Identity is the pair (UID, original RECURRENCE-ID). The rescheduled DTSTART
// never participates in identity. Organizer versions are compared by
// (SEQUENCE, DTSTAMP); a RECURRENCE-ID-less CANCEL additionally advances the
// per-UID series floor, which every identity version must be strictly above to
// be shown.

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"

	ical "github.com/emersion/go-ical"
)

const (
	calendarStateVersion = 1

	methodRequest = "REQUEST"
	methodCancel  = "CANCEL"
	methodReply   = "REPLY"

	partstatNeedsAction = "NEEDS-ACTION"
	partstatAccepted    = "ACCEPTED"
	partstatDeclined    = "DECLINED"
	partstatTentative   = "TENTATIVE"

	utcCompactLayout = "20060102T150405Z"
	stateTimeLayout  = "2006-01-02T15:04:05Z"
	mailtoPrefix     = "mailto:"
	sequenceMax      = 2147483647
)

var (
	utcCompactRE = regexp.MustCompile(`^[0-9]{8}T[0-9]{6}Z$`)
	stateTimeRE  = regexp.MustCompile(`^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$`)
	sequenceRE   = regexp.MustCompile(`^[0-9]+$`)

	validPartstats = map[string]bool{
		partstatAccepted:    true,
		partstatDeclined:    true,
		partstatTentative:   true,
		partstatNeedsAction: true,
	}
)

// orgVersion is the organizer-controlled version tuple. Sequence wins over
// DTSTAMP; equal tuples are the same version regardless of delivery order.
type orgVersion struct {
	seq   int
	stamp time.Time
}

func (v orgVersion) compare(o orgVersion) int {
	if v.seq != o.seq {
		if v.seq < o.seq {
			return -1
		}
		return 1
	}
	return v.stamp.Compare(o.stamp)
}

type eventKey struct {
	uid          string
	recurrenceID string // raw RECURRENCE-ID string; "" is the master identity
}

// replyState is one participant's answer inside the current arrangement
// sequence. replyStamp is zero until the first matching REPLY.
type replyState struct {
	address    string
	partstat   string
	replyStamp time.Time
}

// identity is the version record for one (UID, RECURRENCE-ID) identity. A
// single-instance CANCEL leaves a canceled tombstone; a RECURRENCE-ID-less
// series CANCEL never overwrites the master record, it only moves the floor.
type identity struct {
	version   orgVersion
	canceled  bool
	summary   string
	start     time.Time
	end       time.Time
	attendees []replyState
}

// calendarState is the complete decision state and the unit exported to and
// restored from GET/PUT /state.
type calendarState struct {
	organizers map[string]string      // UID -> fixed canonical organizer
	floors     map[string]orgVersion  // UID -> max series CANCEL version
	identities map[eventKey]*identity // identity -> latest accepted record
}

func newCalendarState() *calendarState {
	return &calendarState{
		organizers: map[string]string{},
		floors:     map[string]orgVersion{},
		identities: map[eventKey]*identity{},
	}
}

// parsedEvent is one fully validated VEVENT of a message.
type parsedEvent struct {
	method       string
	uid          string
	recurrenceID string
	version      orgVersion
	organizer    string

	// REQUEST content (and optional legal times on CANCEL/REPLY).
	hasTimes bool
	start    time.Time
	end      time.Time
	summary  string
	addrs    []string // normalized attendee addresses, text order, unique

	// REPLY content.
	replyAddr     string
	replyPartstat string
}

// normalizeMailto canonicalizes a non-empty mailto address: the prefix is
// matched case-insensitively, the local part is compared lower-cased and the
// canonical output always uses lower-case "mailto:".
func normalizeMailto(raw string) (string, bool) {
	if len(raw) < len(mailtoPrefix) || !strings.EqualFold(raw[:len(mailtoPrefix)], mailtoPrefix) {
		return "", false
	}
	addr := raw[len(mailtoPrefix):]
	if addr == "" {
		return "", false
	}
	return mailtoPrefix + strings.ToLower(addr), true
}

func parseSequence(raw string) (int, error) {
	if !sequenceRE.MatchString(raw) {
		return 0, fmt.Errorf("calendar: invalid SEQUENCE %q", raw)
	}
	n, err := strconv.ParseInt(raw, 10, 32)
	if err != nil || n < 0 || n > sequenceMax {
		return 0, fmt.Errorf("calendar: SEQUENCE %q out of range", raw)
	}
	return int(n), nil
}

// parseUTCProperty strictly accepts the compact UTC form required by the
// calendar subset and rejects TZID/VALUE=DATE/RANGE parameters.
func parseUTCProperty(p *ical.Prop) (time.Time, error) {
	if v := p.Params.Get("TZID"); v != "" {
		return time.Time{}, fmt.Errorf("calendar: TZID date properties are not supported")
	}
	if v := p.Params.Get("RANGE"); v != "" {
		return time.Time{}, fmt.Errorf("calendar: RANGE on date property is not supported")
	}
	if v := p.Params.Get("VALUE"); strings.EqualFold(v, "DATE") {
		return time.Time{}, fmt.Errorf("calendar: VALUE=DATE properties are not supported")
	}
	if !utcCompactRE.MatchString(p.Value) {
		return time.Time{}, fmt.Errorf("calendar: %s must be valid UTC %s, got %q", p.Name, utcCompactLayout, p.Value)
	}
	t, err := time.Parse(utcCompactLayout, p.Value)
	if err != nil {
		return time.Time{}, fmt.Errorf("calendar: invalid UTC timestamp %q: %w", p.Value, err)
	}
	return t.UTC(), nil
}

func singleProperty(comp *ical.Component, name string) (*ical.Prop, error) {
	ps := comp.Props.Values(name)
	if len(ps) == 0 {
		return nil, fmt.Errorf("calendar: missing required %s", name)
	}
	if len(ps) > 1 {
		return nil, fmt.Errorf("calendar: %s must appear exactly once", name)
	}
	return &ps[0], nil
}

func optionalSingleProperty(comp *ical.Component, name string) (*ical.Prop, error) {
	ps := comp.Props.Values(name)
	if len(ps) == 0 {
		return nil, nil
	}
	if len(ps) > 1 {
		return nil, fmt.Errorf("calendar: %s must appear at most once", name)
	}
	return &ps[0], nil
}

// parseCalendarMessage runs the real go-ical Decoder chain and then applies
// the subset's strict validation to every component. It returns the
// validated VEVENTs in textual order; the message METHOD is carried on each
// parsed event.
func parseCalendarMessage(body []byte) ([]*parsedEvent, error) {
	dec := ical.NewDecoder(bytes.NewReader(body))
	cal, err := dec.Decode()
	if err != nil {
		return nil, err
	}
	// Reject empty trailing content aside from EOF and any second calendar
	// (including an extra VCALENDAR document).
	if extra, derr := dec.Decode(); derr != io.EOF {
		if derr == nil {
			return nil, fmt.Errorf("calendar: unexpected extra component %q", extra.Name)
		}
		return nil, fmt.Errorf("calendar: expected exactly one VCALENDAR: %w", derr)
	}

	if vp := cal.Props.Values(ical.PropVersion); len(vp) != 1 || vp[0].Value != "2.0" {
		return nil, fmt.Errorf("calendar: VERSION must be exactly 2.0")
	}
	if pp := cal.Props.Values(ical.PropProductID); len(pp) != 1 || pp[0].Value == "" {
		return nil, fmt.Errorf("calendar: PRODID is required")
	}
	mp := cal.Props.Values(ical.PropMethod)
	if len(mp) != 1 {
		return nil, fmt.Errorf("calendar: exactly one METHOD is required")
	}
	method := strings.ToUpper(strings.TrimSpace(mp[0].Value))
	switch method {
	case methodRequest, methodCancel, methodReply:
	default:
		return nil, fmt.Errorf("calendar: unsupported METHOD %q", mp[0].Value)
	}
	if len(cal.Children) == 0 {
		return nil, fmt.Errorf("calendar: at least one VEVENT is required")
	}

	events := make([]*parsedEvent, 0, len(cal.Children))
	for _, child := range cal.Children {
		if child.Name != ical.CompEvent {
			return nil, fmt.Errorf("calendar: only VEVENT subcomponents are allowed, got %q", child.Name)
		}
		if len(child.Children) != 0 {
			return nil, fmt.Errorf("calendar: nested subcomponents inside VEVENT are not allowed")
		}
		ev, err := parseEvent(method, child)
		if err != nil {
			return nil, err
		}
		events = append(events, ev)
	}
	return events, nil
}

func parseEvent(method string, comp *ical.Component) (*parsedEvent, error) {
	ev := &parsedEvent{method: method}

	uidProp, err := singleProperty(comp, ical.PropUID)
	if err != nil {
		return nil, err
	}
	if uidProp.Value == "" {
		return nil, fmt.Errorf("calendar: UID must be non-empty")
	}
	ev.uid = uidProp.Value // UID is case-sensitive and kept verbatim

	orgProp, err := singleProperty(comp, ical.PropOrganizer)
	if err != nil {
		return nil, err
	}
	organizer, ok := normalizeMailto(orgProp.Value)
	if !ok {
		return nil, fmt.Errorf("calendar: ORGANIZER must be a non-empty mailto address")
	}
	ev.organizer = organizer

	seqProp, err := singleProperty(comp, ical.PropSequence)
	if err != nil {
		return nil, err
	}
	seq, err := parseSequence(seqProp.Value)
	if err != nil {
		return nil, err
	}

	stampProp, err := singleProperty(comp, ical.PropDateTimeStamp)
	if err != nil {
		return nil, err
	}
	stamp, err := parseUTCProperty(stampProp)
	if err != nil {
		return nil, err
	}
	ev.version = orgVersion{seq: seq, stamp: stamp}

	ridProp, err := optionalSingleProperty(comp, ical.PropRecurrenceID)
	if err != nil {
		return nil, err
	}
	if ridProp != nil {
		if _, perr := parseUTCProperty(ridProp); perr != nil {
			return nil, perr
		}
		ev.recurrenceID = ridProp.Value // the original identity string, never DTSTART
	}

	for _, unsupported := range []string{ical.PropRecurrenceRule, ical.PropRecurrenceDates, ical.PropExceptionDates, ical.PropDuration} {
		if len(comp.Props.Values(unsupported)) > 0 {
			return nil, fmt.Errorf("calendar: %s is not supported in this subset", unsupported)
		}
	}

	summaryProp, err := optionalSingleProperty(comp, ical.PropSummary)
	if err != nil {
		return nil, err
	}
	if summaryProp != nil {
		text, terr := summaryProp.Text() // go-ical TEXT decoding (escapes etc.)
		if terr != nil {
			return nil, fmt.Errorf("calendar: invalid SUMMARY: %w", terr)
		}
		ev.summary = text
	}

	startProp, err := optionalSingleProperty(comp, ical.PropDateTimeStart)
	if err != nil {
		return nil, err
	}
	endProp, err := optionalSingleProperty(comp, ical.PropDateTimeEnd)
	if err != nil {
		return nil, err
	}
	if (startProp == nil) != (endProp == nil) {
		return nil, fmt.Errorf("calendar: DTSTART and DTEND must appear as a pair")
	}
	if startProp != nil {
		start, err := parseUTCProperty(startProp)
		if err != nil {
			return nil, err
		}
		end, err := parseUTCProperty(endProp)
		if err != nil {
			return nil, err
		}
		if !end.After(start) {
			return nil, fmt.Errorf("calendar: DTEND must be later than DTSTART")
		}
		ev.hasTimes = true
		ev.start = start
		ev.end = end
	}

	attendeeProps := comp.Props.Values(ical.PropAttendee)
	switch method {
	case methodRequest:
		if startProp == nil {
			return nil, fmt.Errorf("calendar: REQUEST requires DTSTART and DTEND")
		}
		seen := map[string]bool{}
		for i := range attendeeProps {
			addr, ok := normalizeMailto(attendeeProps[i].Value)
			if !ok {
				return nil, fmt.Errorf("calendar: ATTENDEE must be a non-empty mailto address")
			}
			if seen[addr] {
				return nil, fmt.Errorf("calendar: duplicate normalized ATTENDEE %s", addr)
			}
			seen[addr] = true
			ev.addrs = append(ev.addrs, addr)
		}
	case methodCancel:
		// ATTENDEE is optional and ignored on CANCEL; no extra constraints.
	case methodReply:
		if len(attendeeProps) != 1 {
			return nil, fmt.Errorf("calendar: REPLY must contain exactly one ATTENDEE")
		}
		addr, ok := normalizeMailto(attendeeProps[0].Value)
		if !ok {
			return nil, fmt.Errorf("calendar: REPLY ATTENDEE must be a non-empty mailto address")
		}
		ev.replyAddr = addr
		stats := attendeeProps[0].Params["PARTSTAT"]
		if len(stats) != 1 {
			return nil, fmt.Errorf("calendar: REPLY ATTENDEE must carry exactly one PARTSTAT")
		}
		partstat := strings.ToUpper(strings.TrimSpace(stats[0]))
		if !validPartstats[partstat] {
			return nil, fmt.Errorf("calendar: invalid PARTSTAT %q", stats[0])
		}
		ev.replyPartstat = partstat
	}

	return ev, nil
}

// checkOrganizerConflict validates organizer ownership against committed
// state and against every component of the same message. REQUEST/CANCEL
// components bind a UID; all binding components for one UID must agree with
// each other and with the committed owner. Afterwards every component
// (including a REPLY) must match the fixed owner whenever the UID is known
// from state or from a binding component in this message. A REPLY for a
// wholly unknown UID neither binds nor is checked. Any conflict rejects the
// whole message before state is touched.
func (st *calendarState) checkOrganizerConflict(events []*parsedEvent) error {
	owner := make(map[string]string, len(st.organizers)+len(events))
	for uid, org := range st.organizers {
		owner[uid] = org
	}
	for _, ev := range events {
		if ev.method == methodReply {
			continue
		}
		if existing, ok := owner[ev.uid]; ok && existing != ev.organizer {
			return fmt.Errorf("calendar: organizer conflict for UID %s", ev.uid)
		}
		owner[ev.uid] = ev.organizer
	}
	for _, ev := range events {
		if existing, ok := owner[ev.uid]; ok && existing != ev.organizer {
			return fmt.Errorf("calendar: organizer conflict for UID %s", ev.uid)
		}
	}
	return nil
}

// applyMessage validates the whole message first and only then applies the
// components in textual order, so an invalid component can never leave an
// earlier component's effect.
func (st *calendarState) applyMessage(body []byte) error {
	events, err := parseCalendarMessage(body)
	if err != nil {
		return err
	}
	if err := st.checkOrganizerConflict(events); err != nil {
		return err
	}
	for _, ev := range events {
		switch ev.method {
		case methodRequest:
			st.applyRequest(ev)
		case methodCancel:
			st.applyCancel(ev)
		case methodReply:
			st.applyReply(ev)
		}
	}
	return nil
}

func (st *calendarState) bindOrganizer(ev *parsedEvent) {
	if _, ok := st.organizers[ev.uid]; !ok {
		st.organizers[ev.uid] = ev.organizer
	}
}

func (st *calendarState) applyRequest(ev *parsedEvent) {
	st.bindOrganizer(ev)
	key := eventKey{uid: ev.uid, recurrenceID: ev.recurrenceID}
	cur := st.identities[key]
	if cur != nil && ev.version.compare(cur.version) <= 0 {
		// Equal or older organizer version: never replace, regardless of
		// delivery order or METHOD.
		return
	}

	next := &identity{
		version: ev.version,
		summary: ev.summary,
		start:   ev.start,
		end:     ev.end,
	}

	// Replies survive only for a same-SEQUENCE content revision whose prior
	// record was a live arrangement (not a cancel tombstone and not hidden
	// by a series cancellation). Every other replacement starts from
	// NEEDS-ACTION with empty clocks: a SEQUENCE bump, a cancellation recovery
	// (even at unchanged SEQUENCE), or the first sight of the identity.
	preserve := false
	if cur != nil && !cur.canceled && ev.version.seq == cur.version.seq {
		if floor, ok := st.floors[ev.uid]; !ok || cur.version.compare(floor) > 0 {
			preserve = true
		}
	}
	previous := map[string]replyState{}
	if preserve {
		for _, a := range cur.attendees {
			previous[a.address] = a
		}
	}
	for _, addr := range ev.addrs {
		rs := replyState{address: addr, partstat: partstatNeedsAction}
		if old, ok := previous[addr]; ok {
			rs.partstat = old.partstat
			rs.replyStamp = old.replyStamp
		}
		next.attendees = append(next.attendees, rs)
	}
	st.identities[key] = next
}

func (st *calendarState) applyCancel(ev *parsedEvent) {
	st.bindOrganizer(ev)
	if ev.recurrenceID == "" {
		// Series cancellation: advance the UID floor by the max historical
		// series CANCEL version. This is independent of the master identity
		// record, which is deliberately not overwritten here.
		if floor, ok := st.floors[ev.uid]; !ok || ev.version.compare(floor) > 0 {
			st.floors[ev.uid] = ev.version
		}
		return
	}
	// Single-instance cancellation: keep a versioned tombstone for exactly
	// this identity key, even if no REQUEST was ever received.
	key := eventKey{uid: ev.uid, recurrenceID: ev.recurrenceID}
	cur := st.identities[key]
	if cur == nil || ev.version.compare(cur.version) > 0 {
		st.identities[key] = &identity{version: ev.version, canceled: true}
	}
}

func (st *calendarState) applyReply(ev *parsedEvent) {
	key := eventKey{uid: ev.uid, recurrenceID: ev.recurrenceID}
	rec := st.identities[key]
	if rec == nil || rec.canceled {
		return // no current arrangement
	}
	if rec.version.seq != ev.version.seq {
		return // REPLY answers a different arrangement SEQUENCE
	}
	if floor, ok := st.floors[ev.uid]; ok && rec.version.compare(floor) <= 0 {
		return // arrangement is hidden by the series floor: not current
	}
	for i := range rec.attendees {
		a := &rec.attendees[i]
		if a.address != ev.replyAddr {
			continue
		}
		if !a.replyStamp.IsZero() && !ev.version.stamp.After(a.replyStamp) {
			return // same participant clock only advances on strictly newer DTSTAMP
		}
		a.partstat = ev.replyPartstat
		a.replyStamp = ev.version.stamp
		return
	}
	// The answering participant is not on the current REQUEST roster.
}

// eventViews builds the sorted public representation of the currently
// effective arrangements.
func (st *calendarState) eventViews() []EventView {
	keys := make([]eventKey, 0, len(st.identities))
	for key := range st.identities {
		keys = append(keys, key)
	}
	sort.Slice(keys, func(i, j int) bool {
		if keys[i].uid != keys[j].uid {
			return keys[i].uid < keys[j].uid
		}
		return keys[i].recurrenceID < keys[j].recurrenceID
	})

	views := make([]EventView, 0, len(keys))
	for _, key := range keys {
		rec := st.identities[key]
		if rec.canceled {
			continue
		}
		if floor, ok := st.floors[key.uid]; ok && rec.version.compare(floor) <= 0 {
			continue // organizer version must be strictly above the series floor
		}
		attendees := make([]Attendee, 0, len(rec.attendees))
		ordered := make([]replyState, len(rec.attendees))
		copy(ordered, rec.attendees)
		sort.Slice(ordered, func(i, j int) bool { return ordered[i].address < ordered[j].address })
		for _, a := range ordered {
			attendees = append(attendees, Attendee{Address: a.address, Partstat: a.partstat})
		}
		views = append(views, EventView{
			UID:          key.uid,
			RecurrenceID: key.recurrenceID,
			Sequence:     rec.version.seq,
			Stamp:        rec.version.stamp.UTC().Format(time.RFC3339),
			Organizer:    st.organizers[key.uid],
			Summary:      rec.summary,
			Start:        rec.start.UTC().Format(time.RFC3339),
			End:          rec.end.UTC().Format(time.RFC3339),
			Attendees:    attendees,
		})
	}
	return views
}

// ---- state export / import -------------------------------------------------

type stateFile struct {
	Version      int                 `json:"version"`
	Organizers   []stateOrganizerDTO `json:"organizers"`
	SeriesFloors []stateFloorDTO     `json:"seriesFloors"`
	Identities   []stateIdentityDTO  `json:"identities"`
}

type stateOrganizerDTO struct {
	UID       string `json:"uid"`
	Organizer string `json:"organizer"`
}

type stateFloorDTO struct {
	UID      string `json:"uid"`
	Sequence int    `json:"sequence"`
	Stamp    string `json:"stamp"`
}

type stateIdentityDTO struct {
	UID          string             `json:"uid"`
	RecurrenceID string             `json:"recurrenceId"`
	Sequence     int                `json:"sequence"`
	Stamp        string             `json:"stamp"`
	Canceled     bool               `json:"canceled"`
	Summary      string             `json:"summary,omitempty"`
	Start        string             `json:"start,omitempty"`
	End          string             `json:"end,omitempty"`
	Attendees    []stateAttendeeDTO `json:"attendees,omitempty"`
}

type stateAttendeeDTO struct {
	Address    string `json:"address"`
	Partstat   string `json:"partstat"`
	ReplyStamp string `json:"replyStamp,omitempty"`
}

func (st *calendarState) exportState() []byte {
	doc := stateFile{
		Version:      calendarStateVersion,
		Organizers:   []stateOrganizerDTO{},
		SeriesFloors: []stateFloorDTO{},
		Identities:   []stateIdentityDTO{},
	}
	uids := make([]string, 0, len(st.organizers))
	for uid := range st.organizers {
		uids = append(uids, uid)
	}
	sort.Strings(uids)
	for _, uid := range uids {
		doc.Organizers = append(doc.Organizers, stateOrganizerDTO{UID: uid, Organizer: st.organizers[uid]})
	}
	floorUIDs := make([]string, 0, len(st.floors))
	for uid := range st.floors {
		floorUIDs = append(floorUIDs, uid)
	}
	sort.Strings(floorUIDs)
	for _, uid := range floorUIDs {
		f := st.floors[uid]
		doc.SeriesFloors = append(doc.SeriesFloors, stateFloorDTO{
			UID: uid, Sequence: f.seq, Stamp: f.stamp.UTC().Format(stateTimeLayout),
		})
	}
	keys := make([]eventKey, 0, len(st.identities))
	for key := range st.identities {
		keys = append(keys, key)
	}
	sort.Slice(keys, func(i, j int) bool {
		if keys[i].uid != keys[j].uid {
			return keys[i].uid < keys[j].uid
		}
		return keys[i].recurrenceID < keys[j].recurrenceID
	})
	for _, key := range keys {
		rec := st.identities[key]
		dto := stateIdentityDTO{
			UID:          key.uid,
			RecurrenceID: key.recurrenceID,
			Sequence:     rec.version.seq,
			Stamp:        rec.version.stamp.UTC().Format(stateTimeLayout),
			Canceled:     rec.canceled,
		}
		if !rec.canceled {
			dto.Summary = rec.summary
			dto.Start = rec.start.UTC().Format(stateTimeLayout)
			dto.End = rec.end.UTC().Format(stateTimeLayout)
			dto.Attendees = make([]stateAttendeeDTO, 0, len(rec.attendees))
			for _, a := range rec.attendees {
				ad := stateAttendeeDTO{Address: a.address, Partstat: a.partstat}
				if !a.replyStamp.IsZero() {
					ad.ReplyStamp = a.replyStamp.UTC().Format(stateTimeLayout)
				}
				dto.Attendees = append(dto.Attendees, ad)
			}
		}
		doc.Identities = append(doc.Identities, dto)
	}
	body, err := json.Marshal(doc)
	if err != nil {
		// All exported values are controlled and marshalable.
		panic(err)
	}
	return body
}

func parseStateTime(raw, what string) (time.Time, error) {
	if !stateTimeRE.MatchString(raw) {
		return time.Time{}, fmt.Errorf("calendar state: invalid %s %q", what, raw)
	}
	t, err := time.Parse(stateTimeLayout, raw)
	if err != nil {
		return time.Time{}, fmt.Errorf("calendar state: invalid %s %q: %w", what, raw, err)
	}
	return t.UTC(), nil
}

// decodeState strictly parses and cross-checks an exported state document.
// It returns a fresh state and never touches the live inbox.
func decodeState(body []byte) (*calendarState, error) {
	dec := json.NewDecoder(bytes.NewReader(body))
	var doc stateFile
	if err := dec.Decode(&doc); err != nil {
		return nil, fmt.Errorf("calendar state: invalid JSON: %w", err)
	}
	var extra json.RawMessage
	if err := dec.Decode(&extra); err != io.EOF {
		if err == nil {
			return nil, fmt.Errorf("calendar state: extra JSON value after document")
		}
		return nil, fmt.Errorf("calendar state: trailing data: %w", err)
	}
	if doc.Version != calendarStateVersion {
		return nil, fmt.Errorf("calendar state: unsupported version %d", doc.Version)
	}

	st := newCalendarState()
	seenOrganizer := map[string]bool{}
	for _, o := range doc.Organizers {
		if o.UID == "" {
			return nil, fmt.Errorf("calendar state: empty organizer UID")
		}
		org, ok := normalizeMailto(o.Organizer)
		if !ok || org != o.Organizer {
			return nil, fmt.Errorf("calendar state: organizer %q must be canonical lower-case mailto", o.Organizer)
		}
		if seenOrganizer[o.UID] {
			return nil, fmt.Errorf("calendar state: duplicate organizer for UID %s", o.UID)
		}
		seenOrganizer[o.UID] = true
		st.organizers[o.UID] = org
	}

	seenFloor := map[string]bool{}
	for _, f := range doc.SeriesFloors {
		if f.UID == "" {
			return nil, fmt.Errorf("calendar state: empty floor UID")
		}
		if f.Sequence < 0 || f.Sequence > sequenceMax {
			return nil, fmt.Errorf("calendar state: floor SEQUENCE out of range for %s", f.UID)
		}
		stamp, err := parseStateTime(f.Stamp, "floor stamp")
		if err != nil {
			return nil, err
		}
		if seenFloor[f.UID] {
			return nil, fmt.Errorf("calendar state: duplicate series floor for UID %s", f.UID)
		}
		seenFloor[f.UID] = true
		if _, ok := st.organizers[f.UID]; !ok {
			return nil, fmt.Errorf("calendar state: floor for unknown UID %s", f.UID)
		}
		st.floors[f.UID] = orgVersion{seq: f.Sequence, stamp: stamp}
	}

	seenKey := map[eventKey]bool{}
	for _, d := range doc.Identities {
		if d.UID == "" {
			return nil, fmt.Errorf("calendar state: empty identity UID")
		}
		if d.Sequence < 0 || d.Sequence > sequenceMax {
			return nil, fmt.Errorf("calendar state: identity SEQUENCE out of range for %s/%s", d.UID, d.RecurrenceID)
		}
		stamp, err := parseStateTime(d.Stamp, "identity stamp")
		if err != nil {
			return nil, err
		}
		if d.RecurrenceID != "" {
			if !utcCompactRE.MatchString(d.RecurrenceID) {
				return nil, fmt.Errorf("calendar state: invalid recurrenceId %q", d.RecurrenceID)
			}
			if _, err := time.Parse(utcCompactLayout, d.RecurrenceID); err != nil {
				return nil, fmt.Errorf("calendar state: invalid recurrenceId %q: %w", d.RecurrenceID, err)
			}
		}
		key := eventKey{uid: d.UID, recurrenceID: d.RecurrenceID}
		if seenKey[key] {
			return nil, fmt.Errorf("calendar state: duplicate identity %s/%s", d.UID, d.RecurrenceID)
		}
		seenKey[key] = true
		if _, ok := st.organizers[d.UID]; !ok {
			return nil, fmt.Errorf("calendar state: identity for unknown organizer UID %s", d.UID)
		}

		rec := &identity{version: orgVersion{seq: d.Sequence, stamp: stamp}, canceled: d.Canceled}
		if d.Canceled {
			if d.Summary != "" || d.Start != "" || d.End != "" || len(d.Attendees) != 0 {
				return nil, fmt.Errorf("calendar state: canceled identity %s/%s carries event content", d.UID, d.RecurrenceID)
			}
		} else {
			start, err := parseStateTime(d.Start, "start")
			if err != nil {
				return nil, err
			}
			end, err := parseStateTime(d.End, "end")
			if err != nil {
				return nil, err
			}
			if !end.After(start) {
				return nil, fmt.Errorf("calendar state: identity %s/%s end not after start", d.UID, d.RecurrenceID)
			}
			rec.summary = d.Summary
			rec.start = start
			rec.end = end
			seenAddr := map[string]bool{}
			for _, a := range d.Attendees {
				addr, ok := normalizeMailto(a.Address)
				if !ok || addr != a.Address {
					return nil, fmt.Errorf("calendar state: attendee address %q must be canonical lower-case mailto", a.Address)
				}
				if !validPartstats[a.Partstat] {
					return nil, fmt.Errorf("calendar state: invalid partstat %q", a.Partstat)
				}
				if seenAddr[addr] {
					return nil, fmt.Errorf("calendar state: duplicate attendee %s", addr)
				}
				seenAddr[addr] = true
				rs := replyState{address: addr, partstat: a.Partstat}
				if a.ReplyStamp != "" {
					clock, err := parseStateTime(a.ReplyStamp, "reply stamp")
					if err != nil {
						return nil, err
					}
					rs.replyStamp = clock
				}
				rec.attendees = append(rec.attendees, rs)
			}
		}
		st.identities[key] = rec
	}
	return st, nil
}

// ---- HTTP handler ----------------------------------------------------------

// CalendarInbox is one independent calendar-mode inbox. A handler owns its
// state; requests are serialized by mu so concurrent HTTP calls publish
// state decisions in a well-defined order.
type CalendarInbox struct {
	mu    sync.Mutex
	state *calendarState
}

// NewCalendarHandler builds the calendar mode HTTP handler using the same
// production routing and EventView representation as the rest of app.
func NewCalendarHandler() http.Handler {
	inbox := &CalendarInbox{state: newCalendarState()}
	mux := http.NewServeMux()
	mux.HandleFunc("/", inbox.handlePage)
	mux.HandleFunc("/receive", inbox.handleReceive)
	mux.HandleFunc("/events", inbox.handleEvents)
	mux.HandleFunc("/state", inbox.handleState)
	return mux
}

func writeJSON(w http.ResponseWriter, status int, v interface{}) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeOK(w http.ResponseWriter) {
	writeJSON(w, http.StatusOK, map[string]bool{"ok": true})
}

func (in *CalendarInbox) handlePage(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodGet {
		w.Header().Set("Allow", http.MethodGet)
		w.WriteHeader(http.StatusMethodNotAllowed)
		return
	}
	if r.URL.Path != "/" {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Write(calendarPage)
}

func (in *CalendarInbox) handleReceive(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		w.Header().Set("Allow", http.MethodPost)
		w.WriteHeader(http.StatusMethodNotAllowed)
		return
	}
	body, err := io.ReadAll(r.Body)
	if err != nil {
		http.Error(w, "invalid_calendar", http.StatusBadRequest)
		return
	}
	in.mu.Lock()
	err = in.state.applyMessage(body)
	in.mu.Unlock()
	if err != nil {
		http.Error(w, "invalid_calendar", http.StatusBadRequest)
		return
	}
	writeOK(w)
}

func (in *CalendarInbox) handleEvents(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodGet {
		w.Header().Set("Allow", http.MethodGet)
		w.WriteHeader(http.StatusMethodNotAllowed)
		return
	}
	in.mu.Lock()
	views := in.state.eventViews()
	in.mu.Unlock()
	if views == nil {
		views = []EventView{}
	}
	writeJSON(w, http.StatusOK, views)
}

func (in *CalendarInbox) handleState(w http.ResponseWriter, r *http.Request) {
	switch r.Method {
	case http.MethodGet:
		in.mu.Lock()
		body := in.state.exportState()
		in.mu.Unlock()
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write(body)
	case http.MethodPut:
		body, err := io.ReadAll(r.Body)
		if err != nil {
			http.Error(w, "invalid_state", http.StatusBadRequest)
			return
		}
		restored, err := decodeState(body)
		if err != nil {
			http.Error(w, "invalid_state", http.StatusBadRequest)
			return
		}
		in.mu.Lock()
		in.state = restored // atomic whole-state replacement
		in.mu.Unlock()
		writeOK(w)
	default:
		w.Header().Set("Allow", "GET, PUT")
		w.WriteHeader(http.StatusMethodNotAllowed)
	}
}
