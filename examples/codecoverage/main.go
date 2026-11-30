// Command codecoverage demonstrates the offline File.AuditCodeCoverage API:
// it prints which CodeDirectory hash slots protect the executable bytes of a
// thin little-endian Mach-O, without executing the image or evaluating trust.
package main

import (
	"bytes"
	"fmt"
	"os"

	macho "github.com/blacktop/go-macho"
	"github.com/blacktop/go-macho/task_support/fixture"
)

func main() {
	var (
		f   *macho.File
		err error
	)
	if len(os.Args) > 1 {
		f, err = macho.Open(os.Args[1])
		if err != nil {
			fmt.Fprintf(os.Stderr, "open %s: %v\n", os.Args[1], err)
			os.Exit(1)
		}
	} else {
		// Default input: the in-repo signed, scattered synthetic image.
		f, err = macho.NewFile(bytes.NewReader(fixture.Image(true, true)))
		if err != nil {
			fmt.Fprintf(os.Stderr, "load fixture: %v\n", err)
			os.Exit(1)
		}
	}
	defer f.Close()

	report, err := f.AuditCodeCoverage()
	if err != nil {
		fmt.Fprintf(os.Stderr, "audit: %v\n", err)
		os.Exit(1)
	}

	for _, d := range report.Directories {
		note := "supported"
		if d.Unsupported != "" {
			note = "unsupported: " + d.Unsupported
		}
		fmt.Printf("directory[%d] slotType=%#x blobOffset=%#x codeLimit=%#x hashType=%d pages=%d %s\n",
			d.Index, d.SlotType, d.BlobOffset, d.CodeLimit, d.HashType, len(d.Pages), note)
		for _, p := range d.Pages {
			fmt.Printf("  slot=%-3d file=[%#06x,%#06x) hashAt=%#x scatter=%d state=%s\n",
				p.Slot, p.FileOffset, p.FileOffset+p.Size, p.HashOffset, p.ScatterIndex, p.State)
		}
	}
	for _, r := range report.Regions {
		fmt.Printf("region segment=%d file=[%#06x,%#06x) vm=%#010x size=%#x\n",
			r.SegmentIndex, r.FileOffset, r.FileOffset+r.Size, r.VMAddress, r.Size)
		for _, s := range r.Directories {
			fmt.Printf("  directory[%d] state=%s slots=%v\n", s.DirectoryIndex, s.State, s.Slots)
		}
	}

	// Fixed summary line consumed by the task harness.
	fmt.Printf("COVERAGE_EXAMPLE regions=%d\n", len(report.Regions))
}
