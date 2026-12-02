// Copyright 2026 Richard Lehane. All rights reserved.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

package msoleps

import (
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"time"

	"github.com/richardlehane/msoleps/types"
)

// This file implements the read-only forensic review entry point. Whereas
// NewFrom/Reader expose decoded Property values for ordinary reading, Inspect
// attaches provenance to every record: the caller-supplied input label, the
// property set identity (FMTID and stream slot), the absolute location of the
// 8-byte property table entry, the reliable byte interval of the property's
// encoded data, and the code page actually used for string decoding. Records
// are never keyed or merged by display name, so two property sets that share
// a field name (e.g. both define "Title") keep distinct identities.

// Input is one labeled OLE Property Set stream supplied to Inspect. Label is
// the investigator's tag for the source (an OLE stream name, an exhibit id,
// ...). Data is the complete raw stream bytes; every offset in a Record is an
// absolute offset into this slice. Inspect never modifies Data.
type Input struct {
	Label string
	Data  []byte
}

// ByteRange is a half-open interval [Start, End) of byte offsets into the
// original input stream.
type ByteRange struct {
	Start int
	End   int
}

// Len returns the interval length.
func (r ByteRange) Len() int { return r.End - r.Start }

// Bytes returns the interval's bytes from b, or nil if the interval is not
// wholly contained in b.
func (r ByteRange) Bytes(b []byte) []byte {
	if r.Start < 0 || r.End < r.Start || r.End > len(b) {
		return nil
	}
	return b[r.Start:r.End]
}

// NameSource records the basis on which a record's display name was resolved.
type NameSource uint8

const (
	// NameUnresolved means no name could be established for the property id.
	NameUnresolved NameSource = iota
	// NameBuiltIn means the name came from the well-known FMTID tables
	// (SummaryInformation / DocumentSummaryInformation).
	NameBuiltIn
	// NameDictionary means the name came from the stream's own property
	// set dictionary (property id 0).
	NameDictionary
	// NameDefault means the id is one of the reserved ids (0 Dictionary,
	// 1 CodePage, 0x80000000 Locale, 0x80000003 Behaviour) given a default.
	NameDefault
)

// String returns a stable, human-readable label for the name source.
func (s NameSource) String() string {
	switch s {
	case NameBuiltIn:
		return "built-in FMTID table"
	case NameDictionary:
		return "stream dictionary"
	case NameDefault:
		return "reserved default name"
	default:
		return "unresolved"
	}
}

// CodePageInfo describes the code page actually used while decoding a set's
// CodeString/LPSTR values.
type CodePageInfo struct {
	// ID is the CodePageID read from property id 1 (0 if absent/unreadable,
	// matching the legacy Reader's zero value).
	ID types.CodePageID
	// Name is the human-readable code page name from types.CodePageIDs;
	// empty when the id is not in the known map.
	Name string
	// Found reports whether a property id 1 table entry was present and
	// its 2-byte value could be read.
	Found bool
}

// TimeState classifies a FILETIME value for forensic review.
type TimeState uint8

const (
	// TimeNotFileTime means the record is not a VT_FILETIME property.
	TimeNotFileTime TimeState = iota
	// TimeUndefined means the raw FILETIME was the all-zero value, which is
	// recorded as undefined rather than as 1601-01-01.
	TimeUndefined
	// TimeUTC means the non-zero raw count decodes to an instant within the
	// 1601..9999 display range and UTC is populated.
	TimeUTC
	// TimeOutOfRange means the non-zero raw count is at or beyond the year
	// 10000 boundary; Raw/Ticks are retained and Err carries the range error.
	TimeOutOfRange
)

// String returns the state name.
func (s TimeState) String() string {
	switch s {
	case TimeUndefined:
		return "undefined (all-zero FILETIME)"
	case TimeUTC:
		return "utc"
	case TimeOutOfRange:
		return "out-of-range"
	default:
		return "not-filetime"
	}
}

// ErrFileTimeRange is returned (wrapped in FileTimeEvidence.Err and
// Record.Err) when a non-zero FILETIME cannot be represented in the 1601..9999
// UTC display range required by the forensic rules.
var ErrFileTimeRange = errors.New("msoleps: FILETIME value outside the 1601..9999 UTC display range")

const (
	fileTimeTicksPerSecond    uint64 = 10_000_000     // 100 ns ticks per second
	fileTimeUnixOffsetSeconds int64  = 11_644_473_600 // seconds from 1601-01-01 UTC to 1970-01-01 UTC
)

// fileTimeMaxTicks is the exclusive upper bound of the supported display
// range: the number of 100 ns ticks from 1601-01-01T00:00:00Z to
// 10000-01-01T00:00:00Z. The last representable tick is fileTimeMaxTicks-1
// (9999-12-31T23:59:59.9999999Z).
var fileTimeMaxTicks = func() uint64 {
	days := civilDays(10000, 1, 1) - civilDays(1601, 1, 1)
	return uint64(days) * 86400 * fileTimeTicksPerSecond
}()

// civilDays returns the number of days from the proleptic Gregorian epoch
// 1970-01-01 to the given civil date (Howard Hinnant's civil-date algorithm).
func civilDays(y, m, d int64) int64 {
	y -= boolToInt(m <= 2)
	era := y / 400
	yoe := y - era*400
	doy := (153*(m+ternary(m > 2, -3, 9))+2)/5 + d - 1
	doe := yoe*365 + yoe/4 - yoe/100 + doy
	return era*146097 + doe - 719468
}

func boolToInt(b bool) int64 {
	if b {
		return 1
	}
	return 0
}

func ternary(cond bool, a, b int64) int64 {
	if cond {
		return a
	}
	return b
}

// FileTimeEvidence is the forensic interpretation of one VT_FILETIME value,
// including the raw integer and the basis for its classification.
type FileTimeEvidence struct {
	// State is the classification of the raw value.
	State TimeState
	// Raw is the original 64-bit little-endian FILETIME integer
	// (Low | High<<32), i.e. the count of 100 ns intervals since
	// 1601-01-01T00:00:00Z.
	Raw uint64
	// Low and High are the two Windows FILETIME uint32 halves.
	Low  uint32
	High uint32
	// Ticks is Raw, named for its unit.
	Ticks uint64
	// UTC is the decoded UTC instant with 100 ns precision when State is
	// TimeUTC; the zero Time otherwise.
	UTC time.Time
	// Err is non-nil for TimeOutOfRange (and wraps ErrFileTimeRange).
	Err error
	// Basis is a human-readable statement of the decoding rule and the
	// concrete values that lead to the classification.
	Basis string
}

// Display returns the review-facing rendering of the time evidence: the UTC
// instant with full 100 ns precision, the undefined marker, or the retained
// raw integer plus the range error. It never renders a zero or out-of-range
// value as an ordinary calendar time.
func (e FileTimeEvidence) Display() string {
	switch e.State {
	case TimeUTC:
		return e.UTC.UTC().Format("2006-01-02T15:04:05.000000000Z")
	case TimeUndefined:
		return "undefined (all-zero FILETIME)"
	case TimeOutOfRange:
		return fmt.Sprintf("out-of-range raw=%d (0x%016X): %v", e.Raw, e.Raw, e.Err)
	default:
		return ""
	}
}

// DecodeFileTime applies the forensic FILETIME rules:
//
//   - raw == 0 is TimeUndefined (the all-zero value is not a time);
//   - 0 < raw < fileTimeMaxTicks is decoded as 100 ns ticks since
//     1601-01-01 UTC and returned as a UTC time preserving 100 ns
//     precision. Legal instants before the Unix epoch decode correctly
//     (they are negative Unix seconds, never clamped to 1970);
//   - raw >= fileTimeMaxTicks is TimeOutOfRange: the original integer is
//     retained and Err wraps ErrFileTimeRange.
func DecodeFileTime(raw uint64) FileTimeEvidence {
	ev := FileTimeEvidence{
		Raw:   raw,
		Ticks: raw,
		Low:   uint32(raw),
		High:  uint32(raw >> 32),
	}
	if raw == 0 {
		ev.State = TimeUndefined
		ev.Basis = fmt.Sprintf(
			"FILETIME raw=0x%016X (Low=0x%08X, High=0x%08X) is the all-zero value; the forensic rule records it as undefined rather than converting it to 1601-01-01",
			raw, ev.Low, ev.High)
		return ev
	}
	if raw >= fileTimeMaxTicks {
		ev.State = TimeOutOfRange
		ev.Err = fmt.Errorf("%w: %d ticks is not within the 1601..9999 UTC display range (upper bound %d ticks = 10000-01-01T00:00:00Z); the original integer is retained",
			ErrFileTimeRange, raw, fileTimeMaxTicks)
		ev.Basis = ev.Err.Error()
		return ev
	}
	seconds := int64(raw / fileTimeTicksPerSecond)
	nanos := int64(raw%fileTimeTicksPerSecond) * 100 // one tick = 100 ns
	ev.UTC = time.Unix(seconds-fileTimeUnixOffsetSeconds, nanos).UTC()
	ev.State = TimeUTC
	ev.Basis = fmt.Sprintf(
		"non-zero FILETIME raw=%d (0x%016X) is %d counts of 100 ns since 1601-01-01T00:00:00Z; decoded at 100 ns precision to %s UTC, inside the 1601..9999 range",
		raw, raw, raw, ev.UTC.Format("2006-01-02T15:04:05.000000000Z"))
	return ev
}

// Record is one forensic observation: a single property table entry together
// with its provenance, its reliable byte interval, the code page in force,
// and the same type/value the ordinary Reader would decode.
type Record struct {
	// Label is the caller-supplied input label (Input.Label).
	Label string
	// InputIndex is the position of the source Input in the Inspect call.
	InputIndex int
	// Slot is the property-set slot within the stream: 0 for fmtidA/offsetA
	// and 1 for fmtidB/offsetB (a stream may carry two property sets).
	Slot int

	// SetFMTID is the property set identity (the FMTID GUID from the
	// stream's PropertySetInfo).
	SetFMTID types.Guid
	// SetOffset is the absolute offset of the PropertySet structure in the
	// input stream.
	SetOffset int
	// SetSize is the declared cbSize of the PropertySet.
	SetSize uint32

	// PropertyID is the property identifier from the table entry.
	PropertyID uint32

	// EntryOffset is the absolute offset of the 8-byte table entry (its id
	// field). EntryRange covers the full id+offset pair.
	EntryOffset int
	EntryRange  ByteRange
	// TableOffset is the relative offset stored in the table entry; the
	// property value starts at SetOffset + TableOffset.
	TableOffset uint32
	// ValueOffset is the absolute start of the property value (its 4-byte
	// type/indicator word).
	ValueOffset int
	// ValueRange is the reliable half-open interval of the property's
	// encoded bytes (type word plus self-delimited value payload) in the
	// original input. When RangeTrusted is false the field boundary could
	// not be reliably delimited and ValueRange is only the known prefix.
	ValueRange ByteRange
	// RangeTrusted reports whether ValueRange was derived from the field's
	// own type/length fields and validated inside the trusted set extent.
	RangeTrusted bool

	// CodePage is the code page actually applied to this set's strings.
	CodePage CodePageInfo

	// Name is the resolved display name (empty when unresolved); it is
	// never used as an identity key.
	Name string
	// NameSource and NameBasis give the evidence for the name resolution,
	// including the unresolved-dictionary case.
	NameSource NameSource
	NameBasis  string

	// TypeName is the existing decoded type name (Property.Type()).
	TypeName string
	// Value is the existing decoded value, exactly as Reader.Property[i].T
	// would produce it for the same stream (including the library's
	// historical behavior for unsupported types).
	Value types.Type
	// Text is Value.String(), retained for convenience.
	Text string

	// Time is the FILETIME evidence for VT_FILETIME records, nil otherwise.
	Time *FileTimeEvidence

	// Err carries a per-field decode or boundary problem. The record is
	// still emitted and later table entries are still processed; a set is
	// only rejected wholesale when its table or overall boundary is
	// untrusted (see RejectedSet).
	Err error
}

// Key returns the stable identity of the record's source field. Display names
// are deliberately not part of the key, so same-named fields in different
// property sets never collide.
func (r *Record) Key() RecordKey {
	return RecordKey{Label: r.Label, InputIndex: r.InputIndex, Slot: r.Slot, FMTID: r.SetFMTID, PropertyID: r.PropertyID}
}

// RecordKey identifies one property across labeled inputs and set slots.
type RecordKey struct {
	Label      string
	InputIndex int
	Slot       int
	FMTID      types.Guid
	PropertyID uint32
}

// AsProperty adapts the record to the ordinary read API's Property shape,
// preserving the existing name and decoded type.
func (r *Record) AsProperty() *Property {
	return &Property{Name: r.Name, T: r.Value}
}

// SetReport is the forensic view of one accepted property set.
type SetReport struct {
	Label           string
	InputIndex      int
	Slot            int
	FMTID           types.Guid
	Offset          int
	Size            uint32
	NumProperties   int
	CodePage        CodePageInfo
	DictionaryCount int
	Records         []*Record
}

// RejectedSet describes a property set (or whole stream header) that could
// not be trusted enough to parse. No records are produced for a rejected set;
// the parser never guesses the next field's start.
type RejectedSet struct {
	Label      string
	InputIndex int
	Slot       int // -1 for a stream-level header rejection
	FMTID      types.Guid
	Offset     uint32
	Stage      string // "stream-header", "set-header", "set-size", or "property-table"
	Err        error
}

// Report is the result of an Inspect call: accepted sets with their records
// in deterministic input/slot/table order, plus rejected sets.
type Report struct {
	Inputs   []Input
	Sets     []*SetReport
	Records  []*Record
	Rejected []RejectedSet
}

// OK reports whether every supplied input yielded at least one accepted set
// and no set/stream was rejected.
func (r *Report) OK() bool {
	return r != nil && len(r.Rejected) == 0 && len(r.Sets) > 0
}

// Bytes returns the original input bytes backing a record's ValueRange.
func (r *Report) Bytes(rec *Record) []byte {
	if rec == nil || rec.InputIndex < 0 || rec.InputIndex >= len(r.Inputs) {
		return nil
	}
	return rec.ValueRange.Bytes(r.Inputs[rec.InputIndex].Data)
}

// EntryBytes returns the original 8 table-entry bytes for a record.
func (r *Report) EntryBytes(rec *Record) []byte {
	if rec == nil || rec.InputIndex < 0 || rec.InputIndex >= len(r.Inputs) {
		return nil
	}
	return rec.EntryRange.Bytes(r.Inputs[rec.InputIndex].Data)
}

// Find returns the first record matching a label, FMTID and property id. It
// never matches on display name.
func (r *Report) Find(label string, fmtid types.Guid, propertyID uint32) *Record {
	for _, rec := range r.Records {
		if rec.Label == label && rec.SetFMTID == fmtid && rec.PropertyID == propertyID {
			return rec
		}
	}
	return nil
}

// FindAll returns all records matching a label, FMTID and property id across
// slots (a stream with two sets can repeat an id in both slots).
func (r *Report) FindAll(label string, fmtid types.Guid, propertyID uint32) []*Record {
	var out []*Record
	for _, rec := range r.Records {
		if rec.Label == label && rec.SetFMTID == fmtid && rec.PropertyID == propertyID {
			out = append(out, rec)
		}
	}
	return out
}

// Inspect runs the read-only forensic analysis over the supplied labeled
// streams. Inputs are processed in argument order; within each stream the A
// set is processed before the B set and records follow the property table
// order. The returned Report owns no mutable parser state, so inspecting the
// same inputs repeatedly yields identical records.
func Inspect(inputs ...Input) *Report {
	rep := &Report{Inputs: append([]Input(nil), inputs...)}
	for i := range inputs {
		inspectInput(rep, inputs[i], i)
	}
	return rep
}

// InspectLabeled is the single-stream convenience wrapper for Inspect.
func InspectLabeled(label string, data []byte) *Report {
	return Inspect(Input{Label: label, Data: data})
}

// InspectReader reads a complete stream from r and inspects it under label.
// A read failure returns ErrRead; malformed but fully readable streams are
// reported through Report.Rejected rather than as a Go error.
func InspectReader(label string, rdr io.Reader) (*Report, error) {
	data, err := io.ReadAll(rdr)
	if err != nil {
		return nil, ErrRead
	}
	return Inspect(Input{Label: label, Data: data}), nil
}

// ForensicReport exposes the forensic entry point from an existing Reader,
// using the bytes buffered by its last NewFrom/Reset call. Labels are empty;
// use Inspect with labeled Inputs when source tags are required.
func (r *Reader) ForensicReport() *Report {
	if r == nil || r.buf == nil {
		return Inspect()
	}
	return Inspect(Input{Label: "", Data: r.buf})
}

// ForensicRecords is a convenience for ForensicReport().Records.
func (r *Reader) ForensicRecords() []*Record {
	return r.ForensicReport().Records
}

func inspectInput(rep *Report, in Input, idx int) {
	b := in.Data
	pss, err := makePropertySetStream(b)
	if err != nil {
		rep.Rejected = append(rep.Rejected, RejectedSet{
			Label: in.Label, InputIndex: idx, Slot: -1, Stage: "stream-header", Err: err,
		})
		return
	}
	if pss.byteOrder != 0xFFFE || pss.version > 0x0001 || pss.numPropertySets < 1 || pss.numPropertySets > 2 {
		rep.Rejected = append(rep.Rejected, RejectedSet{
			Label: in.Label, InputIndex: idx, Slot: -1,
			Stage: "stream-header",
			Err:   fmt.Errorf("%w: unexpected stream header (byteOrder=%#04x version=%d numPropertySets=%d)", ErrFormat, pss.byteOrder, pss.version, pss.numPropertySets),
		})
		return
	}
	rep.processSet(in, idx, 0, pss.fmtidA, pss.offsetA)
	if pss.numPropertySets == 2 {
		rep.processSet(in, idx, 1, pss.fmtidB, pss.offsetB)
	}
}

func (rep *Report) reject(in Input, idx, slot int, fmtid types.Guid, off uint32, stage string, err error) {
	rep.Rejected = append(rep.Rejected, RejectedSet{
		Label: in.Label, InputIndex: idx, Slot: slot, FMTID: fmtid, Offset: off, Stage: stage, Err: err,
	})
}

func (rep *Report) processSet(in Input, idx, slot int, fmtid types.Guid, off32 uint32) {
	b := in.Data
	so := int(off32)
	if so < 0 || uint64(so)+8 > uint64(len(b)) {
		rep.reject(in, idx, slot, fmtid, off32, "set-header",
			fmt.Errorf("%w: property set offset %d is outside the %d-byte stream", ErrFormat, so, len(b)))
		return
	}
	size := binary.LittleEndian.Uint32(b[so : so+4])
	num := binary.LittleEndian.Uint32(b[so+4 : so+8])

	if num > numPropLimit {
		rep.reject(in, idx, slot, fmtid, off32, "property-table", ErrLimit)
		return
	}
	// The declared set extent must be internally consistent and fully backed
	// by the input bytes; otherwise the set boundary is untrusted and the
	// whole set is rejected (no speculative field walking).
	if uint64(size) < uint64(8)+uint64(num)*8 {
		rep.reject(in, idx, slot, fmtid, off32, "set-size",
			fmt.Errorf("%w: declared size %d cannot hold the 8-byte header and %d table entries (%d bytes minimum)", ErrFormat, size, num, 8+num*8))
		return
	}
	if uint64(so)+uint64(size) > uint64(len(b)) {
		rep.reject(in, idx, slot, fmtid, off32, "set-size",
			fmt.Errorf("%w: declared property set extent [%d,%d) exceeds stream length %d", ErrFormat, so, so+int(size), len(b)))
		return
	}
	setEnd := so + int(size)
	tableStart := so + 8
	tableEnd := tableStart + int(num)*8
	if tableEnd > setEnd {
		rep.reject(in, idx, slot, fmtid, off32, "property-table",
			fmt.Errorf("%w: property table [%d,%d) exceeds set boundary %d", ErrFormat, tableStart, tableEnd, setEnd))
		return
	}

	entries := make([]propertyIDandOffset, int(num))
	for i := range entries {
		e := tableStart + i*8
		entries[i].id = binary.LittleEndian.Uint32(b[e : e+4])
		entries[i].offset = binary.LittleEndian.Uint32(b[e+4 : e+8])
	}

	// The code page is carried by reserved property id 1; scan the complete
	// table first (the dictionary parse below depends on it), exactly as the
	// legacy reader does.
	cp := CodePageInfo{ID: 0}
	for _, e := range entries {
		if e.id == 0x00000001 {
			vo := so + int(e.offset)
			if vo >= 0 && vo+6 <= setEnd && vo+6 <= len(b) {
				cp.ID = types.CodePageID(binary.LittleEndian.Uint16(b[vo+4 : vo+6]))
				cp.Found = true
				cp.Name = types.CodePageIDs[cp.ID]
			}
			break
		}
	}

	// Best-effort dictionary parse. A broken dictionary only affects name
	// evidence and the id-0 record; it must not abort the other fields.
	var dict map[uint32]string
	var dictRange ByteRange
	var dictErr error
	dictCount := 0
	if de, ok := findEntry(entries, 0x00000000); ok {
		dstart := so + int(de.offset)
		dict, dictRange, dictCount, dictErr = parseForensicDictionary(b, dstart, setEnd, cp.ID)
	}

	names := make(map[uint32]string)
	nameSource := NameUnresolved
	if builtin, ok := propertySets[fmtid]; ok {
		for k, v := range builtin {
			names[k] = v
		}
		nameSource = NameBuiltIn
	} else if dict != nil {
		for k, v := range dict {
			names[k] = v
		}
		nameSource = NameDictionary
	}
	names = addDefaults(names)

	setRep := &SetReport{
		Label: in.Label, InputIndex: idx, Slot: slot, FMTID: fmtid,
		Offset: so, Size: size, NumProperties: int(num), CodePage: cp, DictionaryCount: dictCount,
	}

	for i, e := range entries {
		entryOff := tableStart + i*8
		rec := &Record{
			Label:       in.Label,
			InputIndex:  idx,
			Slot:        slot,
			SetFMTID:    fmtid,
			SetOffset:   so,
			SetSize:     size,
			PropertyID:  e.id,
			EntryOffset: entryOff,
			EntryRange:  ByteRange{Start: entryOff, End: entryOff + 8},
			TableOffset: e.offset,
			ValueOffset: so + int(e.offset),
			CodePage:    cp,
		}

		switch e.id {
		case 0x00000000:
			rec.Name = names[e.id]
			rec.NameSource = NameDefault
			rec.NameBasis = fmt.Sprintf("reserved property id 0 is named %q by the default name table; the table offset locates the PropertySetDictionary", rec.Name)
			rec.Value = types.Null{}
			rec.TypeName = rec.Value.Type()
			rec.Text = rec.Value.String()
			rec.ValueRange = dictRange
			rec.RangeTrusted = dictErr == nil && dictRange.Len() > 0
			if dictErr != nil {
				rec.Err = fmt.Errorf("property id 0 dictionary: %w", dictErr)
			}
			setRep.Records = append(setRep.Records, rec)
			rep.Records = append(rep.Records, rec)
			continue
		case 0x00000001, 0x80000000, 0x80000003:
			rec.Name = names[e.id]
			rec.NameSource = NameDefault
			rec.NameBasis = fmt.Sprintf("reserved property id 0x%08X uses the default name %q", e.id, rec.Name)
		default:
			rec.Name = names[e.id]
			switch nameSource {
			case NameBuiltIn:
				if rec.Name != "" {
					rec.NameSource = NameBuiltIn
					rec.NameBasis = fmt.Sprintf("built-in table for FMTID %s maps property id 0x%08X to %q", fmtid.String(), e.id, rec.Name)
				} else {
					rec.NameSource = NameUnresolved
					rec.NameBasis = fmt.Sprintf("built-in table for FMTID %s has no entry for property id 0x%08X; display name unresolved", fmtid.String(), e.id)
				}
			case NameDictionary:
				if rec.Name != "" {
					rec.NameSource = NameDictionary
					rec.NameBasis = fmt.Sprintf("stream dictionary for FMTID %s maps property id 0x%08X to %q", fmtid.String(), e.id, rec.Name)
				} else {
					rec.NameSource = NameUnresolved
					rec.NameBasis = fmt.Sprintf("stream dictionary for FMTID %s has %d entries but no name for property id 0x%08X; display name unresolved", fmtid.String(), dictCount, e.id)
				}
			default:
				rec.NameSource = NameUnresolved
				rec.NameBasis = fmt.Sprintf("FMTID %s has no built-in name table and no readable dictionary; property id 0x%08X display name unresolved", fmtid.String(), e.id)
			}
		}

		if rec.ValueOffset < so || rec.ValueOffset >= setEnd {
			rec.RangeTrusted = false
			rec.ValueRange = ByteRange{Start: rec.ValueOffset, End: rec.ValueOffset}
			rec.Err = fmt.Errorf("property id 0x%08X value offset %d is outside the trusted set extent [%d,%d)", e.id, rec.ValueOffset, so, setEnd)
			setRep.Records = append(setRep.Records, rec)
			rep.Records = append(rep.Records, rec)
			continue
		}

		// Preserve the exact legacy decode path (including its ignored
		// errors and historical behavior) so Record.Value matches the
		// ordinary Reader for the same bytes.
		t, decodeErr := types.Evaluate(b[rec.ValueOffset:])
		if t != nil && t.Type() == "CodeString" {
			if cs, ok := t.(*types.CodeString); ok {
				cs.SetId(cp.ID)
			}
		}
		rec.Value = t
		if t != nil {
			rec.TypeName = t.Type()
			rec.Text = t.String()
		}

		// Independently delimit the field from its own type/length fields
		// inside the trusted set boundary. This never uses the next table
		// entry's offset to infer an end.
		vr, trusted, rangeErr := walkValueRange(b, rec.ValueOffset, setEnd)
		rec.ValueRange = vr
		rec.RangeTrusted = trusted

		if baseTypeWord(b, rec.ValueOffset) == types.VT_FILETIME && rec.ValueOffset+12 <= setEnd {
			raw := binary.LittleEndian.Uint64(b[rec.ValueOffset+4 : rec.ValueOffset+12])
			ev := DecodeFileTime(raw)
			rec.Time = &ev
		}

		var problems []error
		if decodeErr != nil {
			problems = append(problems, fmt.Errorf("type decode: %w", decodeErr))
		}
		if rangeErr != nil {
			problems = append(problems, fmt.Errorf("data interval: %w", rangeErr))
		}
		if rec.Time != nil && rec.Time.State == TimeOutOfRange && rec.Time.Err != nil {
			problems = append(problems, rec.Time.Err)
		}
		if len(problems) > 0 {
			rec.Err = errors.Join(problems...)
		}

		setRep.Records = append(setRep.Records, rec)
		rep.Records = append(rep.Records, rec)
	}

	rep.Sets = append(rep.Sets, setRep)
}

func findEntry(entries []propertyIDandOffset, id uint32) (propertyIDandOffset, bool) {
	for _, e := range entries {
		if e.id == id {
			return e, true
		}
	}
	return propertyIDandOffset{}, false
}

// parseForensicDictionary parses a PropertySetDictionary bounded by setEnd.
// It returns the name map, the consumed interval [start,end), the entry count
// and the first parse error (with the interval consumed up to the failure).
func parseForensicDictionary(b []byte, start, setEnd int, code types.CodePageID) (map[uint32]string, ByteRange, int, error) {
	if start < 0 || start+4 > setEnd || start+4 > len(b) {
		return nil, ByteRange{Start: start, End: minInt(start+4, setEnd, len(b))}, 0, ErrFormat
	}
	num := int(binary.LittleEndian.Uint32(b[start : start+4]))
	if num == 0 {
		return map[uint32]string{}, ByteRange{Start: start, End: start + 4}, 0, nil
	}
	if uint32(num) > numPropLimit {
		return nil, ByteRange{Start: start, End: start + 4}, num, ErrLimit
	}
	dict := make(map[uint32]string, num)
	e := start + 4
	for i := 0; i < num; i++ {
		if e+8 > setEnd || e+8 > len(b) {
			return dict, ByteRange{Start: start, End: e}, i, fmt.Errorf("dictionary entry %d header truncated at %d", i, e)
		}
		id := binary.LittleEndian.Uint32(b[e : e+4])
		l := binary.LittleEndian.Uint32(b[e+4 : e+8])
		var s types.Type
		var err error
		if code == 0x04B0 { // 1200 = UTF-16LE
			pad := 0
			if l%2 != 0 {
				pad = 2
			}
			end := e + 8 + pad + int(l)*2
			if end > setEnd || end > len(b) {
				return dict, ByteRange{Start: start, End: e}, i, fmt.Errorf("dictionary entry %d name truncated", i)
			}
			s, err = types.MakeUnicode(b[e+4:])
			if err != nil {
				return dict, ByteRange{Start: start, End: e}, i, fmt.Errorf("dictionary entry %d unicode: %w", i, err)
			}
			e = end
		} else {
			if e+8+int(l) > setEnd || e+8+int(l) > len(b) {
				return dict, ByteRange{Start: start, End: e}, i, fmt.Errorf("dictionary entry %d name truncated (length %d)", i, l)
			}
			s, err = types.MakeCodeString(b[e+4:])
			if err != nil {
				return dict, ByteRange{Start: start, End: e}, i, fmt.Errorf("dictionary entry %d string: %w", i, err)
			}
			if cs, ok := s.(*types.CodeString); ok {
				cs.SetId(code)
			}
			e = e + 8 + int(l)
		}
		dict[id] = s.String()
	}
	return dict, ByteRange{Start: start, End: e}, num, nil
}

func minInt(a, b, c int) int {
	m := a
	if b < m {
		m = b
	}
	if c < m {
		m = c
	}
	return m
}

// baseTypeWord returns the raw 16-bit type word at vStart.
func baseTypeWord(b []byte, vStart int) types.TypeID {
	if vStart < 0 || vStart+2 > len(b) {
		return 0
	}
	return types.TypeID(binary.LittleEndian.Uint16(b[vStart : vStart+2]))
}

const (
	modeScalar = iota
	modeVector
	modeArray
)

// walkValueRange delimits one PropertyValue at vStart using only its own type
// and length fields, constrained to [vStart, setEnd). It returns the exact
// encoded interval and trusted=true when the whole structure is self-
// consistent. On failure the returned range covers only the reliably known
// type header and trusted is false.
func walkValueRange(b []byte, vStart, setEnd int) (ByteRange, bool, error) {
	if vStart < 0 || vStart+4 > setEnd || vStart+4 > len(b) {
		end := vStart
		if vStart+4 <= len(b) {
			end = vStart + 4
		}
		return ByteRange{Start: vStart, End: end}, false, fmt.Errorf("%w: value header at %d is truncated", ErrFormat, vStart)
	}
	typeWord := binary.LittleEndian.Uint16(b[vStart : vStart+2])
	kindWord := binary.LittleEndian.Uint16(b[vStart+2 : vStart+4])

	var base types.TypeID
	mode := modeScalar
	switch {
	case typeWord&0x1000 != 0: // VT_VECTOR flag carried in the type word
		mode = modeVector
		base = types.TypeID(typeWord & 0x0FFF)
	case typeWord&0x2000 != 0: // VT_ARRAY flag
		mode = modeArray
		base = types.TypeID(typeWord & 0x0FFF)
	case kindWord == 1: // library convention: separate kind word
		mode = modeVector
		base = types.TypeID(typeWord)
	case kindWord == 2:
		mode = modeArray
		base = types.TypeID(typeWord)
	default:
		base = types.TypeID(typeWord)
	}

	end, err := walkPayload(b, vStart+4, setEnd, base, mode)
	if err != nil {
		return ByteRange{Start: vStart, End: vStart + 4}, false, err
	}
	return ByteRange{Start: vStart, End: end}, true, nil
}

// walkPayload walks the bytes after the 4-byte type/indicator word. p points
// at the payload start (the scalar value, or the vector count).
func walkPayload(b []byte, p, setEnd int, id types.TypeID, mode int) (int, error) {
	switch mode {
	case modeScalar:
		f, ok := types.MakeTypes[id]
		if !ok {
			return p, fmt.Errorf("unsupported property type 0x%04X for boundary delimitation", uint16(id))
		}
		t, err := f(b[p:setEnd])
		if err != nil {
			return p, fmt.Errorf("type 0x%04X length check failed: %w", uint16(id), err)
		}
		end := p + t.Length()
		if end > setEnd {
			return p, fmt.Errorf("type 0x%04X value runs past set boundary (end %d > %d)", uint16(id), end, setEnd)
		}
		return end, nil
	case modeArray:
		return p, fmt.Errorf("array type 0x%04X is not self-delimiting in this reader", uint16(id))
	case modeVector:
		if p+4 > setEnd {
			return p, fmt.Errorf("vector count truncated at %d", p)
		}
		count := int(binary.LittleEndian.Uint32(b[p : p+4]))
		if uint32(count) > numPropLimit {
			return p, ErrLimit
		}
		pos := p + 4
		for i := 0; i < count; i++ {
			if pos >= setEnd {
				return p, fmt.Errorf("vector element %d starts past set boundary", i)
			}
			if id == types.VT_VARIANT {
				// A VT_VARIANT vector element is itself a full PropertyValue
				// with its own type word.
				r, trusted, err := walkValueRange(b, pos, setEnd)
				if err != nil || !trusted {
					return p, fmt.Errorf("vector variant element %d: %w", i, err)
				}
				pos = r.End
				continue
			}
			f, ok := types.MakeTypes[id]
			if !ok {
				return p, fmt.Errorf("unsupported vector element type 0x%04X", uint16(id))
			}
			t, err := f(b[pos:setEnd])
			if err != nil {
				return p, fmt.Errorf("vector element %d (type 0x%04X): %w", i, uint16(id), err)
			}
			next := pos + t.Length()
			if next <= pos {
				return p, fmt.Errorf("vector element %d made no progress", i)
			}
			if next > setEnd {
				return p, fmt.Errorf("vector element %d runs past set boundary", i)
			}
			pos = next
		}
		return pos, nil
	}
	return p, fmt.Errorf("unknown value mode %d", mode)
}
