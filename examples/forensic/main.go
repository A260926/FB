// Command forensic is a library-call example for the msoleps forensic
// record API. It is not part of the library: it shows an external program
// reading the shipped OLE property streams plus a hand-built small property
// set, verifying that every recorded interval maps back to the original
// bytes, and checking repeat reads and swapped input order.
//
// Run from the repository root with:
//
//	go run ./examples/forensic
package main

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"unicode/utf16"

	"github.com/richardlehane/msoleps"
	"github.com/richardlehane/msoleps/types"
)

func main() {
	_, thisFile, _, _ := runtime.Caller(0)
	repoRoot := filepath.Clean(filepath.Join(filepath.Dir(thisFile), "..", ".."))

	sumPath := filepath.Join(repoRoot, "test", "SummaryInformation")
	dsumPath := filepath.Join(repoRoot, "test", "DocumentSummaryInformation")
	sum, err := os.ReadFile(sumPath)
	must(err)
	dsum, err := os.ReadFile(dsumPath)
	must(err)
	custom := buildCustomSet()

	inputs := []msoleps.Input{
		{Label: "SummaryInformation", Data: sum},
		{Label: "DocumentSummaryInformation", Data: dsum},
		{Label: "custom-case", Data: custom},
	}
	rep := msoleps.Inspect(inputs...)

	fmt.Println("== Forensic records ==")
	for _, set := range rep.Sets {
		fmt.Printf("\n[input %q slot %d] FMTID=%s setOffset=%d size=%d codepage=%d (%s) dictionary=%d entries=%d\n",
			set.Label, set.Slot, set.FMTID, set.Offset, set.Size, set.CodePage.ID, set.CodePage.Name, set.DictionaryCount, len(set.Records))
		for _, r := range set.Records {
			fmt.Printf("  id=%#010x %-22s name=%q (%s)\n", r.PropertyID, r.TypeName, r.Name, r.NameSource)
			fmt.Printf("      table-entry @%d..%d  data @%d..%d (trusted=%v)  value=%q\n",
				r.EntryRange.Start, r.EntryRange.End, r.ValueRange.Start, r.ValueRange.End, r.RangeTrusted, r.Text)
			if r.Time != nil {
				fmt.Printf("      FILETIME: %s\n        basis: %s\n", r.Time.Display(), r.Time.Basis)
			}
			if r.Err != nil {
				fmt.Printf("      FIELD ERROR: %v\n", r.Err)
			}
		}
	}
	for _, rej := range rep.Rejected {
		fmt.Printf("\n[REJECTED] input=%q slot=%d stage=%s: %v\n", rej.Label, rej.Slot, rej.Stage, rej.Err)
	}

	fmt.Println("\n== Random-access interval verification ==")
	bad := 0
	for _, r := range rep.Records {
		entry := rep.EntryBytes(r)
		data := rep.Bytes(r)
		if len(entry) != 8 || binary.LittleEndian.Uint32(entry[0:4]) != r.PropertyID {
			fmt.Printf("  FAIL entry interval for %s id=%#x\n", r.Label, r.PropertyID)
			bad++
		}
		if r.RangeTrusted {
			if len(data) != r.ValueRange.Len() || len(data) < 4 {
				fmt.Printf("  FAIL data interval for %s id=%#x\n", r.Label, r.PropertyID)
				bad++
				continue
			}
			// The interval's first word is the property type word the record reports.
			gotType := binary.LittleEndian.Uint16(data[0:2])
			wantType := uint16(0)
			switch r.TypeName {
			case "Int16":
				wantType = 0x0002
			case "Int32":
				wantType = 0x0003
			case "Boolean":
				wantType = 0x000B
			case "CodeString":
				wantType = 0x001e
			case "UnicodeString":
				wantType = 0x001f
			case "FileTime":
				wantType = 0x0040
			}
			// Vector-flagged fields retain the flag in the raw word; compare low nibble id.
			if wantType != 0 && gotType&0x0fff != wantType && gotType != wantType {
				fmt.Printf("  FAIL type word for %s id=%#x: got %#04x\n", r.Label, r.PropertyID, gotType)
				bad++
			}
		}
	}
	if bad == 0 {
		fmt.Printf("  all %d records' table/data intervals map back to the original bytes\n", len(rep.Records))
	} else {
		fmt.Printf("  %d interval problems\n", bad)
		os.Exit(1)
	}

	fmt.Println("\n== Repeat read determinism ==")
	again := msoleps.Inspect(inputs...)
	same := len(again.Records) == len(rep.Records)
	for i := range rep.Records {
		a, b := rep.Records[i], again.Records[i]
		if a.Key() != b.Key() || a.ValueRange != b.ValueRange || a.Text != b.Text || (a.Err == nil) != (b.Err == nil) {
			same = false
		}
	}
	fmt.Printf("  read twice: %d records each, identical provenance/ranges/values: %v\n", len(rep.Records), same)
	if !same {
		os.Exit(1)
	}

	fmt.Println("\n== Swapped input order ==")
	swapped := msoleps.Inspect(
		msoleps.Input{Label: "custom-case", Data: custom},
		msoleps.Input{Label: "SummaryInformation", Data: sum},
		msoleps.Input{Label: "DocumentSummaryInformation", Data: dsum},
	)
	sourceKey := func(r *msoleps.Record) msoleps.RecordKey {
		return msoleps.RecordKey{Label: r.Label, Slot: r.Slot, FMTID: r.SetFMTID, PropertyID: r.PropertyID}
	}
	keys := map[msoleps.RecordKey]bool{}
	for _, r := range rep.Records {
		keys[sourceKey(r)] = true
	}
	missing := 0
	for _, r := range swapped.Records {
		if !keys[sourceKey(r)] {
			missing++
			fmt.Printf("  record lost source after swap: %+v\n", sourceKey(r))
		}
	}
	fmt.Printf("  swapped order yields %d records; all follow their own source: %v\n", len(swapped.Records), missing == 0 && len(swapped.Records) == len(rep.Records))
	if missing != 0 || len(swapped.Records) != len(rep.Records) {
		os.Exit(1)
	}

	fmt.Println("\n== FILETIME evidence summary ==")
	sumFMTID := types.MustGuidFromString("{F29F85E0-4FF9-1068-AB91-08002B27B3D9}")
	customFMTID := types.MustGuidFromString("{11223344-5566-4788-99AA-BBCCDDDDEEFF}")
	for _, kv := range []struct {
		label string
		fmtid types.Guid
		id    uint32
		want  msoleps.TimeState
	}{
		{"SummaryInformation", sumFMTID, 0x0A, msoleps.TimeUTC},       // 1601 pre-epoch legal
		{"SummaryInformation", sumFMTID, 0x0B, msoleps.TimeUndefined}, // zero
		{"SummaryInformation", sumFMTID, 0x0C, msoleps.TimeUTC},       // 2013
		{"custom-case", customFMTID, 0x20, msoleps.TimeUndefined},     // zero
		{"custom-case", customFMTID, 0x21, msoleps.TimeUTC},           // 1969
		{"custom-case", customFMTID, 0x22, msoleps.TimeUTC},           // 100ns precision
		{"custom-case", customFMTID, 0x23, msoleps.TimeOutOfRange},    // range
	} {
		r := rep.Find(kv.label, kv.fmtid, kv.id)
		if r == nil || r.Time == nil || r.Time.State != kv.want {
			fmt.Printf("  FAIL time case %s id=%#x: %+v\n", kv.label, kv.id, r)
			os.Exit(1)
		}
		fmt.Printf("  %-22s id=%#04x -> %s\n", kv.label, kv.id, r.Time.Display())
	}

	fmt.Println("\n== Old NewFrom API still works ==")
	old, err := msoleps.NewFrom(bytes.NewReader(sum))
	must(err)
	fmt.Printf("  NewFrom(SummaryInformation): %d properties; Property[5] = %q (%s)\n",
		len(old.Property), old.Property[5].String(), old.Property[5].Type())

	// Demonstrate the sentinel range error is inspectable with errors.Is.
	big := rep.Find("custom-case", customFMTID, 0x23)
	if !errors.Is(big.Err, msoleps.ErrFileTimeRange) {
		fmt.Println("  FAIL: range record error does not wrap ErrFileTimeRange")
		os.Exit(1)
	}
	fmt.Println("\nOK: forensic example completed successfully")
}

func must(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "error:", err)
		os.Exit(1)
	}
}

// ---------------------------------------------------------------------------
// Hand-built small custom property set (same shape as the test fixture)
// ---------------------------------------------------------------------------

func buildCustomSet() []byte {
	customFMTID := types.MustGuidFromString("{11223344-5566-4788-99AA-BBCCDDDDEEFF}")

	dict := dictionary(map[uint32]string{2: "Title", 3: "Author"}, []uint32{2, 3})
	badString := prop(types.VT_LPSTR, append(u32(4096), []byte("broken\x00")...))

	entries := []entry{
		{0x00, dict},
		{0x01, prop(types.VT_I2, append(u16(1252), 0, 0))},
		{0x02, cpString("Forensic Title")},
		{0x03, unicodeString("复核作者")},
		{0x20, prop(types.VT_FILETIME, u64(0))},
		{0x21, prop(types.VT_FILETIME, u64(116302906200000000))},
		{0x22, prop(types.VT_FILETIME, u64(133594528891234567))},
		{0x23, prop(types.VT_FILETIME, u64(2650467744000000000))},
		{0x30, badString},
		{0x31, prop(types.VT_I4, u32(42))},
	}
	body := buildSet(entries)

	var h bytes.Buffer
	h.Write(u16(0xFFFE))
	h.Write(u16(0x0000))
	h.Write(u32(0x00020105))
	h.Write(make([]byte, 16))
	h.Write(u32(1))
	h.Write(guid(customFMTID))
	h.Write(u32(48))
	return append(h.Bytes(), body...)
}

type entry struct {
	id    uint32
	value []byte
}

func buildSet(entries []entry) []byte {
	n := len(entries)
	tableLen := 8 + 8*n
	offsets := make([]uint32, n)
	pos := align4(tableLen)
	for i, e := range entries {
		offsets[i] = uint32(pos)
		pos = align4(pos + len(e.value))
	}
	out := make([]byte, 0, pos)
	out = append(out, u32(uint32(pos))...)
	out = append(out, u32(uint32(n))...)
	for i, e := range entries {
		out = append(out, u32(e.id)...)
		out = append(out, u32(offsets[i])...)
	}
	for i, e := range entries {
		for len(out) < int(offsets[i]) {
			out = append(out, 0)
		}
		out = append(out, e.value...)
		for len(out) < align4(int(offsets[i])+len(e.value)) {
			out = append(out, 0)
		}
	}
	binary.LittleEndian.PutUint32(out[0:4], uint32(len(out)))
	return out
}

func dictionary(names map[uint32]string, order []uint32) []byte {
	var b bytes.Buffer
	b.Write(u32(uint32(len(order))))
	for _, id := range order {
		raw := append([]byte(names[id]), 0)
		if len(raw)%4 != 0 {
			raw = append(raw, make([]byte, 4-len(raw)%4)...)
		}
		b.Write(u32(id))
		b.Write(u32(uint32(len(raw))))
		b.Write(raw)
	}
	return b.Bytes()
}

func prop(id types.TypeID, payload []byte) []byte {
	return append(append(u16(uint16(id)), 0, 0), payload...)
}

func cpString(s string) []byte {
	raw := append([]byte(s), 0)
	if len(raw)%4 != 0 {
		raw = append(raw, make([]byte, 4-len(raw)%4)...)
	}
	return prop(types.VT_LPSTR, append(u32(uint32(len(raw))), raw...))
}

func unicodeString(s string) []byte {
	units := utf16.Encode([]rune(s))
	units = append(units, 0)
	payload := u32(uint32(len(units)))
	for _, u := range units {
		payload = append(payload, u16(u)...)
	}
	return prop(types.VT_LPWSTR, payload)
}

func guid(g types.Guid) []byte {
	out := make([]byte, 16)
	binary.LittleEndian.PutUint32(out[0:4], g.DataA)
	binary.LittleEndian.PutUint16(out[4:6], g.DataB)
	binary.LittleEndian.PutUint16(out[6:8], g.DataC)
	copy(out[8:], g.DataD[:])
	return out
}

func align4(n int) int { return (n + 3) &^ 3 }

func u16(v uint16) []byte {
	b := make([]byte, 2)
	binary.LittleEndian.PutUint16(b, v)
	return b
}

func u32(v uint32) []byte {
	b := make([]byte, 4)
	binary.LittleEndian.PutUint32(b, v)
	return b
}

func u64(v uint64) []byte {
	b := make([]byte, 8)
	binary.LittleEndian.PutUint64(b, v)
	return b
}
