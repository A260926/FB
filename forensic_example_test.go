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

package msoleps_test

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"os"

	"github.com/richardlehane/msoleps"
	"github.com/richardlehane/msoleps/types"
)

// ExampleInspect is a library-call example (not a command): it reads the
// shipped SummaryInformation property stream and a small hand-constructed
// custom property set, runs the read-only forensic entry point, and shows how
// each record keeps its label, set identity, table/data intervals and time
// evidence.
func ExampleInspect() {
	sum, err := os.ReadFile("test/SummaryInformation")
	if err != nil {
		panic(err)
	}
	custom := buildExampleCustomSet()

	rep := msoleps.Inspect(
		msoleps.Input{Label: "SummaryInformation", Data: sum},
		msoleps.Input{Label: "custom-demo", Data: custom},
	)

	sumFMTID := types.MustGuidFromString("{F29F85E0-4FF9-1068-AB91-08002B27B3D9}")
	customFMTID := types.MustGuidFromString("{11223344-5566-4788-99AA-BBCCDDDDEEFF}")

	// The three FILETIME situations in the shipped stream: a legal time
	// before the Unix epoch (EditTime, 1601), the all-zero undefined
	// LastPrinted, and an ordinary convertible CreateTime.
	for _, id := range []uint32{0x0A, 0x0B, 0x0C} {
		rec := rep.Find("SummaryInformation", sumFMTID, id)
		fmt.Printf("SUM id=0x%02x %-12s %s\n", id, rec.Name, rec.Time.Display())
	}

	// The hand-built custom set carries its own dictionary; id 2 is also
	// called "Title" in the built-in SummaryInformation set, but the record
	// is keyed by label + FMTID + id, never by display name.
	title := rep.Find("custom-demo", customFMTID, 2)
	fmt.Printf("CUSTOM id=0x02 name=%q source=%s value=%q codepage=%d entry=[%d,%d) data=[%d,%d)\n",
		title.Name, title.NameSource, title.Text, title.CodePage.ID,
		title.EntryRange.Start, title.EntryRange.End, title.ValueRange.Start, title.ValueRange.End)

	for _, id := range []uint32{0x20, 0x21, 0x23} {
		rec := rep.Find("custom-demo", customFMTID, id)
		fmt.Printf("CUSTOM id=0x%02x %s\n", id, rec.Time.Display())
	}

	// Random access: the recorded table entry and data interval slice back
	// into the original bytes and reproduce the field.
	entry := rep.EntryBytes(title)
	data := rep.Bytes(title)
	fmt.Printf("ROUNDTRIP table-id=0x%08x data-type=0x%04x contains-value=%v\n",
		binary.LittleEndian.Uint32(entry[0:4]),
		binary.LittleEndian.Uint16(data[0:2]),
		bytes.Contains(data, []byte("Demo Title")))

	// Reading the same inputs again is deterministic ...
	again := msoleps.Inspect(
		msoleps.Input{Label: "SummaryInformation", Data: sum},
		msoleps.Input{Label: "custom-demo", Data: custom},
	)
	same := len(again.Records) == len(rep.Records)
	for i := range rep.Records {
		if rep.Records[i].Key() != again.Records[i].Key() || rep.Records[i].Text != again.Records[i].Text {
			same = false
		}
	}
	fmt.Printf("REPEAT records=%d identical=%v\n", len(again.Records), same)

	// ... and swapping the input order never moves a record off its source.
	swapped := msoleps.Inspect(
		msoleps.Input{Label: "custom-demo", Data: custom},
		msoleps.Input{Label: "SummaryInformation", Data: sum},
	)
	fmt.Printf("SWAP first-label=%s custom-title=%q sum-edittime=%s\n",
		swapped.Records[0].Label,
		swapped.Find("custom-demo", customFMTID, 2).Text,
		swapped.Find("SummaryInformation", sumFMTID, 0x0A).Time.UTC.Format("2006-01-02T15:04:05Z"))

	// The classic NewFrom read API remains available and unchanged.
	old, err := msoleps.NewFrom(bytes.NewReader(sum))
	if err != nil {
		panic(err)
	}
	fmt.Printf("OLD-API properties=%d template=%q\n", len(old.Property), old.Property[5].String())

	// Output:
	// SUM id=0x0a EditTime     1601-01-01T00:05:00.000000000Z
	// SUM id=0x0b LastPrinted  undefined (all-zero FILETIME)
	// SUM id=0x0c CreateTime   2013-01-18T04:31:00.000000000Z
	// CUSTOM id=0x02 name="Title" source=stream dictionary value="Demo Title" codepage=1252 entry=[72,80) data=[132,152)
	// CUSTOM id=0x20 undefined (all-zero FILETIME)
	// CUSTOM id=0x21 1969-07-20T20:17:00.000000000Z
	// CUSTOM id=0x23 out-of-range raw=2650467744000000000 (0x24C85A5ED1C04000): msoleps: FILETIME value outside the 1601..9999 UTC display range: 2650467744000000000 ticks is not within the 1601..9999 UTC display range (upper bound 2650467744000000000 ticks = 10000-01-01T00:00:00Z); the original integer is retained
	// ROUNDTRIP table-id=0x00000002 data-type=0x001e contains-value=true
	// REPEAT records=23 identical=true
	// SWAP first-label=custom-demo custom-title="Demo Title" sum-edittime=1601-01-01T00:05:00Z
	// OLD-API properties=17 template="Normal"
}

// buildExampleCustomSet constructs the small custom property set used by
// ExampleInspect. It mirrors the on-disk layout described by [MS-OLEPS]:
// a 48-byte stream header, one PropertySet with an id/offset table, a
// property dictionary (id 0), a CP1252 code page (id 1), a dictionary-named
// string (id 2), and three FILETIME values covering undefined / pre-Unix /
// out-of-range cases.
func buildExampleCustomSet() []byte {
	customFMTID := types.MustGuidFromString("{11223344-5566-4788-99AA-BBCCDDDDEEFF}")

	// Dictionary: one entry id=2 -> "Title" (CP1252 CodePageString; the
	// byte count includes the NUL terminator and the 4-byte padding).
	dictName := []byte("Title\x00\x00") // 8 bytes
	var dict bytes.Buffer
	dict.Write(le32(1)) // cDict
	dict.Write(le32(2)) // property id
	dict.Write(le32(uint32(len(dictName))))
	dict.Write(dictName)

	entries := []exampleEntry{
		{id: 0x00000000, value: dict.Bytes()},
		{id: 0x00000001, value: exampleProp(types.VT_I2, append(le16(1252), 0, 0))},
		{id: 0x00000002, value: exampleCPString("Demo Title")},
		{id: 0x00000020, value: exampleProp(types.VT_FILETIME, le64(0))},
		{id: 0x00000021, value: exampleProp(types.VT_FILETIME, le64(116302906200000000))},
		{id: 0x00000023, value: exampleProp(types.VT_FILETIME, le64(2650467744000000000))},
	}
	body := buildExampleSet(entries)

	var hdr bytes.Buffer
	hdr.Write(le16(0xFFFE)) // byte order
	hdr.Write(le16(0x0000)) // version
	hdr.Write(le32(0x00020105))
	hdr.Write(make([]byte, 16)) // CLSID
	hdr.Write(le32(1))          // one property set
	hdr.Write(exampleGUID(customFMTID))
	hdr.Write(le32(48)) // offset of the PropertySet
	return append(hdr.Bytes(), body...)
}

type exampleEntry struct {
	id    uint32
	value []byte
}

func buildExampleSet(entries []exampleEntry) []byte {
	n := len(entries)
	tableLen := 8 + 8*n
	offsets := make([]uint32, n)
	pos := (tableLen + 3) &^ 3
	for i, e := range entries {
		offsets[i] = uint32(pos)
		pos = ((pos + len(e.value)) + 3) &^ 3
	}
	out := make([]byte, 0, pos)
	out = append(out, le32(uint32(pos))...) // cbSize
	out = append(out, le32(uint32(n))...)
	for i, e := range entries {
		out = append(out, le32(e.id)...)
		out = append(out, le32(offsets[i])...)
	}
	for i, e := range entries {
		for len(out) < int(offsets[i]) {
			out = append(out, 0)
		}
		out = append(out, e.value...)
		end := ((int(offsets[i]) + len(e.value)) + 3) &^ 3
		for len(out) < end {
			out = append(out, 0)
		}
	}
	binary.LittleEndian.PutUint32(out[0:4], uint32(len(out)))
	return out
}

func exampleProp(id types.TypeID, payload []byte) []byte {
	return append(append(le16(uint16(id)), 0, 0), payload...)
}

func exampleCPString(s string) []byte {
	raw := append([]byte(s), 0)
	if len(raw)%4 != 0 {
		raw = append(raw, make([]byte, 4-len(raw)%4)...)
	}
	return exampleProp(types.VT_LPSTR, append(le32(uint32(len(raw))), raw...))
}

func exampleGUID(g types.Guid) []byte {
	out := make([]byte, 16)
	binary.LittleEndian.PutUint32(out[0:4], g.DataA)
	binary.LittleEndian.PutUint16(out[4:6], g.DataB)
	binary.LittleEndian.PutUint16(out[6:8], g.DataC)
	copy(out[8:], g.DataD[:])
	return out
}

func le16(v uint16) []byte {
	b := make([]byte, 2)
	binary.LittleEndian.PutUint16(b, v)
	return b
}

func le32(v uint32) []byte {
	b := make([]byte, 4)
	binary.LittleEndian.PutUint32(b, v)
	return b
}

func le64(v uint64) []byte {
	b := make([]byte, 8)
	binary.LittleEndian.PutUint64(b, v)
	return b
}
