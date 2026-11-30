// Command layout-mutate builds an inert synthetic PE image, runs the layout
// mutation production path, verifies the new layout, and writes the output
// there is no execution or image loading anywhere in this example.
package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"os"

	pe "github.com/Binject/debug/pe"
	"github.com/Binject/debug/task_support/fixture"
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: layout-mutate <output-file>")
		os.Exit(2)
	}
	path := os.Args[1]

	for _, wide := range []bool{false, true} {
		in := fixture.Image(wide)
		plan := pe.LayoutMutation{
			FileOrder:    []int{2, 1, 0, 3},
			VirtualOrder: []int{1, 2, 0, 3},
			RawPad:       []uint32{0, 0, 0, 0},
			VirtualPad:   []uint32{0, 0, 0, 0},
			FaultIndex:   -1,
			MaxOutput:    1 << 20,
		}
		out, rep, err := pe.MutateLayout(in, plan)
		if err != nil {
			fail("mutate: %v", err)
		}
		if len(rep.Sections) != 4 || len(rep.References) == 0 || len(rep.Relocations) != 2 {
			fail("report shape sections=%d references=%d relocations=%d", len(rep.Sections), len(rep.References), len(rep.Relocations))
		}
		f, err := pe.NewFile(bytes.NewReader(out))
		if err != nil {
			fail("reparse: %v", err)
		}
		// Original section order is preserved in the headers; only placement moves.
		for i := range rep.Sections {
			s := rep.Sections[i]
			if f.Sections[i].Offset != s.NewRaw || f.Sections[i].VirtualAddress != s.NewRVA {
				fail("section %d placement mismatch", i)
			}
			if f.Sections[i].Size != s.NewSize || f.Sections[i].VirtualSize != s.NewVirtualSize {
				fail("section %d size mismatch", i)
			}
		}
		// The original .data section moves with its relocated pointer.
		base := uint64(0x400000)
		var got uint64 = uint64(binary.LittleEndian.Uint32(out[rep.Sections[0].NewRaw+0x10:]))
		if wide {
			base = 0x140000000
			got = binary.LittleEndian.Uint64(out[rep.Sections[0].NewRaw+0x10:])
		}
		if got != base+0x640 {
			fail("relocated pointer got %#x want %#x", got, base+0x640)
		}
	}
	if err := os.WriteFile(path, []byte("layout_mutation_ok\n"), 0o644); err != nil {
		fail("write output: %v", err)
	}
	fmt.Println("layout_mutation_ok")
}

func fail(format string, args ...interface{}) {
	fmt.Fprintf(os.Stderr, format+"\n", args...)
	os.Exit(1)
}
