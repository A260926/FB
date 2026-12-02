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
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"reflect"
	"strings"
	"testing"
	"time"
	"unicode/utf16"

	"github.com/richardlehane/msoleps/types"
)

// ---------------------------------------------------------------------------
// Small builders for synthetic property streams
// ---------------------------------------------------------------------------

func leU16(v uint16) []byte {
	b := make([]byte, 2)
	binary.LittleEndian.PutUint16(b, v)
	return b
}

func leU32(v uint32) []byte {
	b := make([]byte, 4)
	binary.LittleEndian.PutUint32(b, v)
	return b
}

func leU64(v uint64) []byte {
	b := make([]byte, 8)
	binary.LittleEndian.PutUint64(b, v)
	return b
}

func guidRaw(g types.Guid) []byte {
	out := make([]byte, 16)
	binary.LittleEndian.PutUint32(out[0:4], g.DataA)
	binary.LittleEndian.PutUint16(out[4:6], g.DataB)
	binary.LittleEndian.PutUint16(out[6:8], g.DataC)
	copy(out[8:], g.DataD[:])
	return out
}

// propValue wraps a scalar payload with the 4-byte type/indicator word.
func propValue(typeID types.TypeID, payload []byte) []byte {
	return append(append(leU16(uint16(typeID)), 0x00, 0x00), payload...)
}

func cpString(s string) []byte {
	// CodePageString: uint32 byte count (including NUL and any pad) + bytes.
	raw := append([]byte(s), 0)
	if len(raw)%4 != 0 {
		raw = append(raw, make([]byte, 4-len(raw)%4)...)
	}
	return propValue(types.VT_LPSTR, append(leU32(uint32(len(raw))), raw...))
}

func unicodeString(s string) []byte {
	units := utf16.Encode([]rune(s))
	units = append(units, 0)
	payload := make([]byte, 0, 4+2*len(units))
	payload = append(payload, leU32(uint32(len(units)))...)
	for _, u := range units {
		payload = append(payload, leU16(u)...)
	}
	return propValue(types.VT_LPWSTR, payload)
}

func i4Value(v int32) []byte { return propValue(types.VT_I4, leU32(uint32(v))) }

func codePageValue(cp uint16) []byte {
	// VT_I2 code page followed by 2 alignment bytes (the real layout).
	return append(propValue(types.VT_I2, leU16(cp)), 0, 0)
}

func fileTimeValue(raw uint64) []byte { return propValue(types.VT_FILETIME, leU64(raw)) }

// dictionaryBlob builds a PropertySetDictionary with the given id/name pairs
// encoded as CP1252 CodePageStrings.
func dictionaryBlob(names map[uint32]string, order []uint32) []byte {
	var b bytes.Buffer
	b.Write(leU32(uint32(len(order))))
	for _, id := range order {
		raw := append([]byte(names[id]), 0)
		if len(raw)%4 != 0 {
			raw = append(raw, make([]byte, 4-len(raw)%4)...)
		}
		b.Write(leU32(id))
		b.Write(leU32(uint32(len(raw))))
		b.Write(raw)
	}
	return b.Bytes()
}

type setEntry struct {
	id    uint32
	value []byte // full encoded property value, or a dictionary blob for id 0
}

func align4(n int) int { return (n + 3) &^ 3 }

// buildPropertySet lays out one PropertySet: 8-byte header, the id/offset
// table, then values placed at 4-byte-aligned offsets.
func buildPropertySet(entries []setEntry) []byte {
	n := len(entries)
	tableLen := 8 + 8*n
	offsets := make([]uint32, n)
	pos := align4(tableLen)
	for i, e := range entries {
		offsets[i] = uint32(pos)
		pos = align4(pos + len(e.value))
	}
	out := make([]byte, 0, pos)
	out = append(out, leU32(uint32(pos))...) // cbSize patched below
	out = append(out, leU32(uint32(n))...)   // cProperties
	for i, e := range entries {
		out = append(out, leU32(e.id)...)
		out = append(out, leU32(offsets[i])...)
	}
	for i, e := range entries {
		for len(out) < int(offsets[i]) {
			out = append(out, 0)
		}
		out = append(out, e.value...)
		end := align4(int(offsets[i]) + len(e.value))
		for len(out) < end {
			out = append(out, 0)
		}
	}
	binary.LittleEndian.PutUint32(out[0:4], uint32(len(out)))
	return out
}

// buildPropertyStream wraps one or more PropertySets in a PropertySetStream
// header with the given FMTIDs.
func buildPropertyStream(fmtids []types.Guid, bodies [][]byte) []byte {
	k := len(bodies)
	headerLen := 48 + 20*(k-1)
	var h bytes.Buffer
	h.Write(leU16(0xFFFE))     // byte order
	h.Write(leU16(0x0000))     // version
	h.Write(leU32(0x00020105)) // system id
	h.Write(make([]byte, 16))  // CLSID (zero)
	h.Write(leU32(uint32(k)))  // numPropertySets
	off := uint32(headerLen)
	for i := 0; i < k; i++ {
		h.Write(guidRaw(fmtids[i]))
		h.Write(leU32(off))
		off += uint32(len(bodies[i]))
	}
	var out bytes.Buffer
	out.Write(h.Bytes())
	for _, body := range bodies {
		out.Write(body)
	}
	return out.Bytes()
}

var (
	sumFMTID     = types.MustGuidFromString("{F29F85E0-4FF9-1068-AB91-08002B27B3D9}")
	docSumFMTID  = types.MustGuidFromString("{D5CDD502-2E9C-101B-9397-08002B2CF9AE}")
	customFMTID  = types.MustGuidFromString("{11223344-5566-4788-99AA-BBCCDDDDEEFF}")
	customFMTID2 = types.MustGuidFromString("{AAAAAAAA-BBBB-4CCC-9DDD-EEEEEEEEEEEE}")
)

// fixed forensic time raw values (see forensic time rules).
const (
	rawPreEpoch1969 = uint64(116302906200000000) // 1969-07-20T20:17:00Z
	rawPrecise2024  = uint64(133594528891234567) // 2024-05-06T07:08:09.1234567Z
)

// buildCustomForensicStream is the hand-constructed small property set used by
// the tests and the library example: a custom FMTID with its own dictionary
// reusing the display names "Title"/"Author", all three FILETIME evidence
// cases, and a corrupted field followed by a reliable field.
func buildCustomForensicStream() []byte {
	dict := dictionaryBlob(
		map[uint32]string{2: "Title", 3: "Author"},
		[]uint32{2, 3},
	)
	badString := propValue(types.VT_LPSTR, append(leU32(4096), []byte("broken\x00")...)) // declared length escapes the set
	entries := []setEntry{
		{id: 0x00000000, value: dict},
		{id: 0x00000001, value: codePageValue(1252)},
		{id: 0x00000002, value: cpString("Forensic Title")},
		{id: 0x00000003, value: unicodeString("复核作者")},
		{id: 0x00000020, value: fileTimeValue(0)},                // undefined
		{id: 0x00000021, value: fileTimeValue(rawPreEpoch1969)},  // legal pre-Unix
		{id: 0x00000022, value: fileTimeValue(rawPrecise2024)},   // 100 ns precision
		{id: 0x00000023, value: fileTimeValue(fileTimeMaxTicks)}, // exactly year 10000 -> range error
		{id: 0x00000030, value: badString},                       // corrupted boundary
		{id: 0x00000031, value: i4Value(42)},                     // reliable follower
	}
	body := buildPropertySet(entries)
	return buildPropertyStream([]types.Guid{customFMTID}, [][]byte{body})
}

func readFixture(t *testing.T, path string) []byte {
	t.Helper()
	b, err := os.ReadFile(path)
	if err != nil {
		t.Fatalf("read %s: %v", path, err)
	}
	return b
}

// ---------------------------------------------------------------------------
// FILETIME rule unit tests
// ---------------------------------------------------------------------------

func TestDecodeFileTimeRules(t *testing.T) {
	preEpoch := time.Date(1969, 7, 20, 20, 17, 0, 0, time.UTC)
	precise := time.Date(2024, 5, 6, 7, 8, 9, 123456700, time.UTC)
	year9999Last := time.Date(9999, 12, 31, 23, 59, 59, 999999900, time.UTC)

	cases := []struct {
		name  string
		raw   uint64
		state TimeState
		want  time.Time
		errIs error
	}{
		{"zero is undefined", 0, TimeUndefined, time.Time{}, nil},
		{"1601 origin + 300s", 3_000_000_000, TimeUTC, time.Date(1601, 1, 1, 0, 5, 0, 0, time.UTC), nil},
		{"before unix epoch stays 1969", rawPreEpoch1969, TimeUTC, preEpoch, nil},
		{"100ns precision", rawPrecise2024, TimeUTC, precise, nil},
		{"last tick of year 9999", fileTimeMaxTicks - 1, TimeUTC, year9999Last, nil},
		{"exact year 10000 boundary out of range", fileTimeMaxTicks, TimeOutOfRange, time.Time{}, ErrFileTimeRange},
		{"max uint64 out of range", ^uint64(0), TimeOutOfRange, time.Time{}, ErrFileTimeRange},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			ev := DecodeFileTime(tc.raw)
			if ev.State != tc.state {
				t.Fatalf("state = %v, want %v (basis: %s)", ev.State, tc.state, ev.Basis)
			}
			if ev.Raw != tc.raw || ev.Ticks != tc.raw || ev.Low != uint32(tc.raw) || ev.High != uint32(tc.raw>>32) {
				t.Fatalf("raw halves not retained: raw=%d low=%#x high=%#x", ev.Raw, ev.Low, ev.High)
			}
			if tc.state == TimeUTC {
				if !ev.UTC.Equal(tc.want) {
					t.Fatalf("utc = %s, want %s", ev.UTC.UTC().Format(time.RFC3339Nano), tc.want.Format(time.RFC3339Nano))
				}
				if ev.UTC.Location() != time.UTC {
					t.Fatalf("utc location = %v, want UTC", ev.UTC.Location())
				}
				if got := ev.UTC.Nanosecond(); got%100 != 0 {
					t.Fatalf("precision not 100ns aligned: nanos=%d", got)
				}
				if got := ev.Display(); got == "" || (tc.want.Year() == 1601 && !strings.HasPrefix(got, "1601")) {
					t.Fatalf("display did not render 1601 time: %q", ev.Display())
				}
			}
			if tc.state == TimeUndefined {
				if !ev.UTC.IsZero() {
					t.Fatalf("undefined must not carry a UTC time, got %s", ev.UTC)
				}
				if ev.Display() != "undefined (all-zero FILETIME)" {
					t.Fatalf("display = %q", ev.Display())
				}
			}
			if tc.errIs != nil {
				if ev.Err == nil || !errors.Is(ev.Err, tc.errIs) {
					t.Fatalf("err = %v, want errors.Is %v", ev.Err, tc.errIs)
				}
				if ev.UTC != (time.Time{}) {
					t.Fatalf("out-of-range must not return a time, got %s", ev.UTC)
				}
				if ev.Display() == "" || !strings.HasPrefix(ev.Display(), "out-of-range raw") {
					t.Fatalf("display should retain raw integer: %q", ev.Display())
				}
			}
		})
	}
}

// ---------------------------------------------------------------------------
// Existing shipped streams: records must match the old NewFrom reading and
// every interval must map back to the original bytes.
// ---------------------------------------------------------------------------

func TestForensicFixturesMatchNewFrom(t *testing.T) {
	fixtures := []struct {
		path  string
		label string
		want  int
	}{
		{"test/SummaryInformation", "SummaryInformation", 17},
		{"test/DocumentSummaryInformation", "DocumentSummaryInformation", 12},
		{"test/SummaryInformation1", "SummaryInformation1", 3},
	}
	for _, fx := range fixtures {
		t.Run(fx.label, func(t *testing.T) {
			data := readFixture(t, fx.path)
			rep := InspectLabeled(fx.label, data)
			if len(rep.Rejected) != 0 {
				t.Fatalf("unexpected rejections: %+v", rep.Rejected)
			}
			if len(rep.Records) != fx.want {
				t.Fatalf("records = %d, want %d", len(rep.Records), fx.want)
			}
			if len(rep.Sets) != 1 {
				t.Fatalf("sets = %d, want 1", len(rep.Sets))
			}

			old, err := NewFrom(bytes.NewReader(data))
			if err != nil {
				t.Fatalf("NewFrom error: %v", err)
			}
			if len(old.Property) != fx.want {
				t.Fatalf("NewFrom properties = %d, want %d", len(old.Property), fx.want)
			}

			for i, rec := range rep.Records {
				prop := old.Property[i]
				if rec.TypeName != prop.Type() {
					t.Errorf("[%d %s id=%#x] TypeName = %q, old Property.Type() = %q", i, fx.label, rec.PropertyID, rec.TypeName, prop.Type())
				}
				if rec.Text != prop.String() {
					t.Errorf("[%d %s id=%#x] Text = %q, old String() = %q", i, fx.label, rec.PropertyID, rec.Text, prop.String())
				}
				if reflect.TypeOf(rec.Value) != reflect.TypeOf(prop.T) {
					t.Errorf("[%d %s id=%#x] Value type %T != old %T", i, fx.label, rec.PropertyID, rec.Value, prop.T)
				}
				// The table entry interval must contain exactly id + offset.
				entry := rec.EntryRange.Bytes(data)
				if len(entry) != 8 {
					t.Fatalf("[%d] entry range %v does not yield 8 bytes", i, rec.EntryRange)
				}
				if got := binary.LittleEndian.Uint32(entry[0:4]); got != rec.PropertyID {
					t.Errorf("[%d] entry id bytes = %#x, record id = %#x", i, got, rec.PropertyID)
				}
				if got := binary.LittleEndian.Uint32(entry[4:8]); got != rec.TableOffset {
					t.Errorf("[%d] entry offset bytes = %#x, record table offset = %#x", i, got, rec.TableOffset)
				}
				// Every data interval stays inside the declared set and stream.
				setEnd := rec.SetOffset + int(rec.SetSize)
				if rec.ValueRange.Start < rec.SetOffset || rec.ValueRange.End > setEnd || rec.ValueRange.End > len(data) {
					t.Errorf("[%d id=%#x] ValueRange %v outside set [%d,%d) / stream %d", i, rec.PropertyID, rec.ValueRange, rec.SetOffset, setEnd, len(data))
				}
				if b := rep.Bytes(rec); b == nil || len(b) != rec.ValueRange.Len() {
					t.Errorf("[%d id=%#x] Report.Bytes did not map interval to original bytes", i, rec.PropertyID)
				}
				// Clean legacy decodes must round-trip from the recorded interval.
				if rec.Err == nil && rec.RangeTrusted {
					span := rec.ValueRange.Bytes(data)
					rt, rerr := types.Evaluate(span)
					if rerr != nil {
						t.Errorf("[%d id=%#x] re-decode of recorded interval failed: %v", i, rec.PropertyID, rerr)
						continue
					}
					if rt.Type() == "CodeString" {
						if cs, ok := rt.(*types.CodeString); ok {
							cs.SetId(rec.CodePage.ID)
						}
					}
					if rt.String() != rec.Text {
						t.Errorf("[%d id=%#x] interval round-trip text = %q, record text = %q", i, rec.PropertyID, rt.String(), rec.Text)
					}
				}
			}
		})
	}
}

func TestForensicSummaryTimeEvidence(t *testing.T) {
	data := readFixture(t, "test/SummaryInformation")
	rep := InspectLabeled("SummaryInformation", data)

	edit := rep.Find("SummaryInformation", sumFMTID, 0x0000000A)
	if edit == nil || edit.Time == nil {
		t.Fatal("EditTime record/time evidence missing")
	}
	if edit.Time.State != TimeUTC {
		t.Fatalf("EditTime state = %v: %s", edit.Time.State, edit.Time.Basis)
	}
	wantEdit := time.Date(1601, 1, 1, 0, 5, 0, 0, time.UTC)
	if !edit.Time.UTC.Equal(wantEdit) {
		t.Fatalf("EditTime = %s, want %s (must not clamp to 1970)", edit.Time.UTC, wantEdit)
	}
	if edit.Time.UTC.Year() != 1601 {
		t.Fatalf("EditTime year = %d", edit.Time.UTC.Year())
	}

	printed := rep.Find("SummaryInformation", sumFMTID, 0x0000000B)
	if printed == nil || printed.Time == nil {
		t.Fatal("LastPrinted record/time evidence missing")
	}
	if printed.Time.State != TimeUndefined || printed.Time.Raw != 0 {
		t.Fatalf("LastPrinted = %+v, want undefined zero", printed.Time)
	}
	if printed.Time.UTC.Year() != 1 { // zero time.Time, not 1601
		t.Fatalf("undefined evidence must not carry a decoded calendar time: %s", printed.Time.UTC)
	}

	create := rep.Find("SummaryInformation", sumFMTID, 0x0000000C)
	if create == nil || create.Time == nil || create.Time.State != TimeUTC {
		t.Fatalf("CreateTime evidence missing/invalid: %+v", create)
	}
	if want := time.Date(2013, 1, 18, 4, 31, 0, 0, time.UTC); !create.Time.UTC.Equal(want) {
		t.Fatalf("CreateTime = %s, want %s", create.Time.UTC, want)
	}

	save := rep.Find("SummaryInformation", sumFMTID, 0x0000000D)
	if save == nil || save.Time == nil || save.Time.State != TimeUTC {
		t.Fatalf("LastSaveTime evidence missing/invalid: %+v", save)
	}
	if want := time.Date(2013, 1, 18, 4, 33, 0, 0, time.UTC); !save.Time.UTC.Equal(want) {
		t.Fatalf("LastSaveTime = %s, want %s", save.Time.UTC, want)
	}

	// The legacy value is still retained unchanged as types.FileTime.
	if _, ok := edit.Value.(types.FileTime); !ok {
		t.Fatalf("EditTime retained value type = %T, want types.FileTime", edit.Value)
	}
}

// ---------------------------------------------------------------------------
// Hand-built custom property set
// ---------------------------------------------------------------------------

func TestForensicHandBuiltCustomSet(t *testing.T) {
	data := buildCustomForensicStream()
	rep := Inspect(Input{Label: "custom-case", Data: data})
	if len(rep.Rejected) != 0 {
		t.Fatalf("rejections: %+v", rep.Rejected)
	}
	if len(rep.Sets) != 1 || len(rep.Records) != 10 {
		t.Fatalf("sets=%d records=%d", len(rep.Sets), len(rep.Records))
	}
	set := rep.Sets[0]
	if set.FMTID != customFMTID || set.Slot != 0 {
		t.Fatalf("set identity = %s slot %d", set.FMTID, set.Slot)
	}
	if set.CodePage.ID != 1252 || !set.CodePage.Found {
		t.Fatalf("codepage = %+v", set.CodePage)
	}
	if set.DictionaryCount != 2 {
		t.Fatalf("dictionary count = %d, want 2", set.DictionaryCount)
	}

	title := rep.Find("custom-case", customFMTID, 2)
	if title == nil {
		t.Fatal("custom Title record missing")
	}
	if title.Name != "Title" || title.NameSource != NameDictionary {
		t.Fatalf("title name=%q source=%v basis=%s", title.Name, title.NameSource, title.NameBasis)
	}
	if title.TypeName != "CodeString" || title.Text != "Forensic Title" {
		t.Fatalf("title type=%s text=%q", title.TypeName, title.Text)
	}
	if title.CodePage.ID != 1252 {
		t.Fatalf("title codepage = %d", title.CodePage.ID)
	}
	if !title.RangeTrusted || !bytes.Contains(rep.Bytes(title), []byte("Forensic Title")) {
		t.Fatalf("title interval not mapped to bytes: trusted=%v range=%v", title.RangeTrusted, title.ValueRange)
	}

	author := rep.Find("custom-case", customFMTID, 3)
	if author == nil || author.Name != "Author" || author.NameSource != NameDictionary {
		t.Fatalf("author record: %+v", author)
	}
	if author.TypeName != "UnicodeString" || author.Text != "复核作者" {
		t.Fatalf("author type=%s text=%q", author.TypeName, author.Text)
	}

	zero := rep.Find("custom-case", customFMTID, 0x20)
	if zero.Time == nil || zero.Time.State != TimeUndefined {
		t.Fatalf("zero FT evidence: %+v", zero.Time)
	}
	// The time ids are not in the custom dictionary and the FMTID is not a
	// built-in set: the unresolved name must carry its basis, not a guess.
	if zero.Name != "" || zero.NameSource != NameUnresolved {
		t.Fatalf("zero FT name = %q source=%v", zero.Name, zero.NameSource)
	}
	if !strings.Contains(zero.NameBasis, "0x00000020") || !strings.Contains(zero.NameBasis, "dictionary") {
		t.Fatalf("unresolved name basis missing evidence: %q", zero.NameBasis)
	}
	old := rep.Find("custom-case", customFMTID, 0x21)
	if old.Time == nil || old.Time.State != TimeUTC || !old.Time.UTC.Equal(time.Date(1969, 7, 20, 20, 17, 0, 0, time.UTC)) {
		t.Fatalf("pre-epoch FT: %+v", old.Time)
	}
	precise := rep.Find("custom-case", customFMTID, 0x22)
	if precise.Time == nil || precise.Time.State != TimeUTC {
		t.Fatalf("precise FT: %+v", precise.Time)
	}
	if got := precise.Time.UTC; got.Nanosecond() != 123456700 || got.Format(time.RFC3339Nano) != "2024-05-06T07:08:09.1234567Z" {
		t.Fatalf("precision lost: %s", got.Format(time.RFC3339Nano))
	}
	big := rep.Find("custom-case", customFMTID, 0x23)
	if big.Time == nil || big.Time.State != TimeOutOfRange {
		t.Fatalf("range FT: %+v", big.Time)
	}
	if big.Time.Raw != fileTimeMaxTicks || !errors.Is(big.Time.Err, ErrFileTimeRange) {
		t.Fatalf("range evidence raw/err wrong: %+v", big.Time)
	}
	if !errors.Is(big.Err, ErrFileTimeRange) {
		t.Fatalf("record Err should wrap range error, got %v", big.Err)
	}

	// Corrupted field: recorded with an error, boundary not trusted...
	bad := rep.Find("custom-case", customFMTID, 0x30)
	if bad == nil || bad.Err == nil {
		t.Fatalf("bad field should carry an error: %+v", bad)
	}
	if bad.RangeTrusted {
		t.Fatalf("bad field range must not be trusted: %v", bad.ValueRange)
	}
	// ...and the reliable field after it in the same table is still read.
	good := rep.Find("custom-case", customFMTID, 0x31)
	if good == nil {
		t.Fatal("follower field missing")
	}
	if good.Err != nil {
		t.Fatalf("follower field should be clean, got %v", good.Err)
	}
	if good.TypeName != "Int32" || good.Text != "42" || !good.RangeTrusted {
		t.Fatalf("follower decode wrong: type=%s text=%q trusted=%v", good.TypeName, good.Text, good.RangeTrusted)
	}
	if got := rep.Bytes(good); !bytes.Equal(got, []byte{0x03, 0x00, 0x00, 0x00, 0x2a, 0x00, 0x00, 0x00}) {
		t.Fatalf("follower interval bytes = % x", got)
	}
}

// ---------------------------------------------------------------------------
// Same display names across the standard and custom sets must not collide.
// ---------------------------------------------------------------------------

func TestSameDisplayNamesStayDistinct(t *testing.T) {
	sumData := readFixture(t, "test/SummaryInformation")
	customData := buildCustomForensicStream()

	rep := Inspect(
		Input{Label: "main", Data: sumData},
		Input{Label: "custom", Data: customData},
	)
	mainTitle := rep.Find("main", sumFMTID, 2)
	customTitle := rep.Find("custom", customFMTID, 2)
	if mainTitle == nil || customTitle == nil {
		t.Fatal("both Title records must exist")
	}
	if mainTitle.Name != "Title" || customTitle.Name != "Title" {
		t.Fatalf("names: main=%q custom=%q", mainTitle.Name, customTitle.Name)
	}
	if mainTitle.Key() == customTitle.Key() {
		t.Fatal("records with same display name collapsed into one key")
	}
	if mainTitle.ValueRange.Start == customTitle.ValueRange.Start && mainTitle.Label == customTitle.Label {
		t.Fatal("sources not distinguished")
	}

	// A single stream carrying two property sets (slots A and B) with the
	// same property id and display name must likewise stay separate.
	bodyA := buildPropertySet([]setEntry{
		{id: 1, value: codePageValue(1252)},
		{id: 2, value: cpString("Main Set Title")},
	})
	dictB := dictionaryBlob(map[uint32]string{2: "Title"}, []uint32{2})
	bodyB := buildPropertySet([]setEntry{
		{id: 0, value: dictB},
		{id: 1, value: codePageValue(1252)},
		{id: 2, value: cpString("Custom Set Title")},
	})
	two := buildPropertyStream([]types.Guid{sumFMTID, customFMTID2}, [][]byte{bodyA, bodyB})
	rep2 := InspectLabeled("two-set", two)
	if len(rep2.Rejected) != 0 || len(rep2.Sets) != 2 {
		t.Fatalf("rejected=%+v sets=%d", rep2.Rejected, len(rep2.Sets))
	}
	aTitles := rep2.FindAll("two-set", sumFMTID, 2)
	bTitles := rep2.FindAll("two-set", customFMTID2, 2)
	if len(aTitles) != 1 || len(bTitles) != 1 {
		t.Fatalf("slot titles: A=%d B=%d", len(aTitles), len(bTitles))
	}
	if aTitles[0].Slot != 0 || aTitles[0].Text != "Main Set Title" {
		t.Fatalf("slot A title: %+v", aTitles[0])
	}
	if bTitles[0].Slot != 1 || bTitles[0].Text != "Custom Set Title" || bTitles[0].NameSource != NameDictionary {
		t.Fatalf("slot B title: %+v", bTitles[0])
	}
}

// ---------------------------------------------------------------------------
// Determinism on repeat reads and order independence of provenance
// ---------------------------------------------------------------------------

// sourceKey identifies a record by its source identity without the
// position-dependent InputIndex, so batches with swapped input order can be
// compared.
type sourceKey struct {
	label      string
	slot       int
	fmtid      types.Guid
	propertyID uint32
}

func srcKey(r *Record) sourceKey {
	return sourceKey{r.Label, r.Slot, r.SetFMTID, r.PropertyID}
}

func fingerprint(r *Record) string {
	tm := ""
	if r.Time != nil {
		tm = fmt.Sprintf("%d:%d:%s:%v", r.Time.State, r.Time.Raw, r.Time.UTC.UTC().Format(time.RFC3339Nano), r.Time.Err)
	}
	return fmt.Sprintf("slot%d|%s|id%#x|entry%d-%d|range%d-%d|trusted%v|cp%d|name=%s(%v)|type=%s|text=%q|time[%s]|err[%v]",
		r.Slot, r.SetFMTID.String(), r.PropertyID,
		r.EntryRange.Start, r.EntryRange.End, r.ValueRange.Start, r.ValueRange.End, r.RangeTrusted,
		r.CodePage.ID, r.Name, r.NameSource, r.TypeName, r.Text, tm, r.Err)
}

func provenanceMap(rep *Report) map[sourceKey]string {
	m := make(map[sourceKey]string, len(rep.Records))
	for _, r := range rep.Records {
		m[srcKey(r)] = fingerprint(r)
	}
	return m
}

func TestForensicRepeatAndSwapOrder(t *testing.T) {
	sumData := readFixture(t, "test/SummaryInformation")
	dsumData := readFixture(t, "test/DocumentSummaryInformation")
	customData := buildCustomForensicStream()

	inputs := []Input{
		{Label: "sum", Data: sumData},
		{Label: "dsum", Data: dsumData},
		{Label: "custom", Data: customData},
	}

	first := Inspect(inputs...)
	second := Inspect(inputs...)
	if len(first.Records) != len(second.Records) {
		t.Fatalf("repeat record count differs: %d vs %d", len(first.Records), len(second.Records))
	}
	for i := range first.Records {
		if fingerprint(first.Records[i]) != fingerprint(second.Records[i]) {
			t.Fatalf("repeat read differs at record %d:\n first: %s\nsecond: %s", i, fingerprint(first.Records[i]), fingerprint(second.Records[i]))
		}
	}
	// Flat order follows input order.
	if first.Records[0].Label != "sum" || first.Records[len(first.Records)-1].Label != "custom" {
		t.Fatalf("records not grouped in input order: first=%s last=%s", first.Records[0].Label, first.Records[len(first.Records)-1].Label)
	}

	swapped := Inspect(Input{Label: "custom", Data: customData}, Input{Label: "sum", Data: sumData}, Input{Label: "dsum", Data: dsumData})
	if swapped.Records[0].Label != "custom" {
		t.Fatalf("swapped batch should start with custom, got %s", swapped.Records[0].Label)
	}
	want := provenanceMap(first)
	got := provenanceMap(swapped)
	if len(got) != len(want) {
		t.Fatalf("swapped record key count %d vs %d", len(got), len(want))
	}
	for key, fp := range want {
		gotFP, ok := got[key]
		if !ok {
			t.Errorf("record %+v missing after order swap", key)
			continue
		}
		if fp != gotFP {
			t.Errorf("record %+v changed with input order:\nwant %s\ngot  %s", key, fp, gotFP)
		}
	}
	// Every swapped record still carries its own label/source.
	for _, r := range swapped.Records {
		switch r.Label {
		case "sum":
			if r.SetFMTID != sumFMTID {
				t.Errorf("sum-labeled record has FMTID %s", r.SetFMTID)
			}
		case "dsum":
			if r.SetFMTID != docSumFMTID {
				t.Errorf("dsum-labeled record has FMTID %s", r.SetFMTID)
			}
		case "custom":
			if r.SetFMTID != customFMTID {
				t.Errorf("custom-labeled record has FMTID %s", r.SetFMTID)
			}
		default:
			t.Errorf("unexpected label %q", r.Label)
		}
	}
}

// ---------------------------------------------------------------------------
// Boundary trust: table/set failures reject the set; field failures continue
// ---------------------------------------------------------------------------

func TestForensicRejectsUntrustedBoundaries(t *testing.T) {
	good := buildCustomForensicStream()

	// Huge property count -> table untrusted -> reject at property-table.
	badCount := make([]byte, 8)
	binary.LittleEndian.PutUint32(badCount[0:4], 64) // size
	binary.LittleEndian.PutUint32(badCount[4:8], 1_000_000)
	badTableStream := buildPropertyStream([]types.Guid{customFMTID}, [][]byte{badCount})

	// Declared size too small for the table -> set boundary untrusted.
	badSize := make([]byte, 48)
	binary.LittleEndian.PutUint32(badSize[0:4], 12) // size < 8 + 8*5
	binary.LittleEndian.PutUint32(badSize[4:8], 5)
	badSizeStream := buildPropertyStream([]types.Guid{customFMTID}, [][]byte{badSize})

	// Garbage stream header -> stream-level rejection.
	garbage := []byte("this is definitely not an OLE property set stream")

	rep := Inspect(
		Input{Label: "good", Data: good},
		Input{Label: "bad-table", Data: badTableStream},
		Input{Label: "bad-size", Data: badSizeStream},
		Input{Label: "garbage", Data: garbage},
	)
	if len(rep.Records) != 10 {
		t.Fatalf("only the good set's 10 records should survive, got %d", len(rep.Records))
	}
	if rep.Records[0].Label != "good" {
		t.Fatalf("surviving records should come from good input, got %q", rep.Records[0].Label)
	}
	stageByLabel := map[string]string{}
	for _, rj := range rep.Rejected {
		stageByLabel[rj.Label] = rj.Stage
	}
	if stageByLabel["bad-table"] != "property-table" {
		t.Errorf("bad-table stage = %q, want property-table (rejections: %+v)", stageByLabel["bad-table"], rep.Rejected)
	}
	if stageByLabel["bad-size"] != "set-size" {
		t.Errorf("bad-size stage = %q, want set-size", stageByLabel["bad-size"])
	}
	if stageByLabel["garbage"] != "stream-header" {
		t.Errorf("garbage stage = %q, want stream-header", stageByLabel["garbage"])
	}
	for _, rj := range rep.Rejected {
		if rj.Err == nil {
			t.Errorf("rejection %s/%s missing error", rj.Label, rj.Stage)
		}
	}

	// A rejected slot A must not suppress an independently valid slot B in
	// the same stream.
	badA := badCount
	goodB := buildPropertySet([]setEntry{{id: 2, value: cpString("Slot B survives")}})
	two := buildPropertyStream([]types.Guid{customFMTID, customFMTID2}, [][]byte{badA, goodB})
	rep2 := InspectLabeled("mixed-two", two)
	if len(rep2.Sets) != 1 || len(rep2.Records) != 1 {
		t.Fatalf("expected only slot B records, sets=%d records=%d rejected=%+v", len(rep2.Sets), len(rep2.Records), rep2.Rejected)
	}
	if rep2.Records[0].Slot != 1 || rep2.Records[0].Text != "Slot B survives" {
		t.Fatalf("slot B record wrong: %+v", rep2.Records[0])
	}
}

// ---------------------------------------------------------------------------
// Reader bridge and the unchanged NewFrom entry point
// ---------------------------------------------------------------------------

func TestReaderForensicBridgeAndNewFrom(t *testing.T) {
	data := readFixture(t, "test/SummaryInformation")
	rdr, err := NewFrom(bytes.NewReader(data))
	if err != nil {
		t.Fatal(err)
	}
	recs := rdr.ForensicRecords()
	if len(recs) != 17 {
		t.Fatalf("Reader.ForensicRecords = %d, want 17", len(recs))
	}
	for _, rec := range recs {
		if rec.Label != "" {
			t.Fatalf("bridge records carry empty label, got %q", rec.Label)
		}
		if rec.Value == nil {
			t.Fatalf("record id=%#x has nil value", rec.PropertyID)
		}
	}

	// The classic API still reads the shipped fixtures unchanged.
	if doc := testFile(t, testDocSum); len(doc.Property) != 12 || doc.Property[1].String() != "Australian Broadcasting Corporation" {
		t.Fatalf("NewFrom DocumentSummaryInformation regressed: %d props", len(doc.Property))
	}
	if doc := testFile(t, testSum); len(doc.Property) != 17 || doc.Property[5].String() != "Normal" {
		t.Fatalf("NewFrom SummaryInformation regressed: %d props", len(doc.Property))
	}
	if doc := testFile(t, testSum1); len(doc.Property) != 3 || doc.Property[0].String() != "Mail" {
		t.Fatalf("NewFrom SummaryInformation1 regressed: %d props", len(doc.Property))
	}
}

func TestInspectReader(t *testing.T) {
	data := buildCustomForensicStream()
	rep, err := InspectReader("from-reader", bytes.NewReader(data))
	if err != nil {
		t.Fatal(err)
	}
	if len(rep.Records) != 10 || rep.Records[0].Label != "from-reader" {
		t.Fatalf("InspectReader wrong: records=%d", len(rep.Records))
	}
	if _, err := InspectReader("x", &failReader{}); !errors.Is(err, ErrRead) {
		t.Fatalf("read error = %v, want ErrRead", err)
	}
}

type failReader struct{}

func (failReader) Read([]byte) (int, error) { return 0, errors.New("boom") }

// TestForensicUnresolvedNameWithoutDictionary covers the "dictionary name
// unresolved" evidence when a custom FMTID has neither a built-in table nor a
// property dictionary.
func TestForensicUnresolvedNameWithoutDictionary(t *testing.T) {
	unknownFMTID := types.MustGuidFromString("{C0FFEE00-1234-5678-9ABC-DEF012345678}")
	body := buildPropertySet([]setEntry{
		{id: 0x00000001, value: codePageValue(1252)},
		{id: 0x00000050, value: cpString("Orphan Field")},
	})
	stream := buildPropertyStream([]types.Guid{unknownFMTID}, [][]byte{body})
	rep := InspectLabeled("custom-no-dict", stream)
	if len(rep.Rejected) != 0 {
		t.Fatalf("unexpected rejection: %+v", rep.Rejected)
	}
	rec := rep.Find("custom-no-dict", unknownFMTID, 0x00000050)
	if rec == nil {
		t.Fatal("orphan record missing")
	}
	if rec.Name != "" || rec.NameSource != NameUnresolved {
		t.Fatalf("name=%q source=%v, want unresolved", rec.Name, rec.NameSource)
	}
	if !strings.Contains(rec.NameBasis, unknownFMTID.String()) || !strings.Contains(rec.NameBasis, "0x00000050") {
		t.Fatalf("basis should cite FMTID and property id: %q", rec.NameBasis)
	}
	// The value itself is still reliably decoded and interval-mapped.
	if rec.Text != "Orphan Field" || !rec.RangeTrusted || rec.Err != nil {
		t.Fatalf("orphan field decode wrong: text=%q trusted=%v err=%v", rec.Text, rec.RangeTrusted, rec.Err)
	}
}

// TestForensicUnicodeDictionary exercises the CP1200 (UTF-16LE) dictionary
// parsing branch and its bounded interval accounting.
func TestForensicUnicodeDictionary(t *testing.T) {
	utf16FMTID := types.MustGuidFromString("{12345678-90AB-CDEF-1234-567890ABCDEF}")
	var dict bytes.Buffer
	dict.Write(leU32(1)) // cDict
	nameUnits := utf16.Encode([]rune("ABC"))
	nameUnits = append(nameUnits, 0) // 4 units, even -> no odd-length padding
	dict.Write(leU32(0x00000050))    // property id
	dict.Write(leU32(uint32(len(nameUnits))))
	for _, u := range nameUnits {
		dict.Write(leU16(u))
	}
	body := buildPropertySet([]setEntry{
		{id: 0x00000000, value: dict.Bytes()},
		{id: 0x00000001, value: codePageValue(1200)},
		{id: 0x00000050, value: unicodeString("ABC")},
	})
	stream := buildPropertyStream([]types.Guid{utf16FMTID}, [][]byte{body})
	rep := InspectLabeled("utf16-dict", stream)
	if len(rep.Rejected) != 0 {
		t.Fatalf("rejections: %+v", rep.Rejected)
	}
	dictRec := rep.Find("utf16-dict", utf16FMTID, 0)
	if dictRec == nil || dictRec.Err != nil {
		t.Fatalf("dictionary record: %+v err=%v", dictRec, dictRec.Err)
	}
	rec := rep.Find("utf16-dict", utf16FMTID, 0x50)
	if rec == nil {
		t.Fatal("utf16-named record missing")
	}
	if rec.Name != "ABC" || rec.NameSource != NameDictionary {
		t.Fatalf("name=%q source=%v basis=%s", rec.Name, rec.NameSource, rec.NameBasis)
	}
	if rec.CodePage.ID != 1200 {
		t.Fatalf("codepage = %d, want 1200", rec.CodePage.ID)
	}
}
