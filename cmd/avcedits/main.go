// Command avcedits exports an AVC track of a plain, self-contained,
// unencrypted MP4 as an independently-decodable Annex B stream plus a JSON
// edit report.
//
// Usage:
//
//	avcedits -track ID input.mp4 output.h264 output.json
package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"os"

	mp4 "github.com/abema/go-mp4"
)

func main() {
	if err := run(os.Args[1:]); err != nil {
		fmt.Fprintln(os.Stderr, "avcedits:", err)
		os.Exit(1)
	}
}

func run(args []string) error {
	fs := flag.NewFlagSet("avcedits", flag.ContinueOnError)
	trackID := fs.Uint("track", 0, "track ID of the AVC track to export")
	if err := fs.Parse(args); err != nil {
		return err
	}
	if fs.NArg() != 2 && fs.NArg() != 3 {
		return fmt.Errorf("usage: avcedits -track ID input.mp4 output.h264 [output.json]")
	}
	inputPath := fs.Arg(0)
	outputPath := fs.Arg(1)
	jsonPath := ""
	if fs.NArg() == 3 {
		jsonPath = fs.Arg(2)
	}

	in, err := os.Open(inputPath)
	if err != nil {
		return err
	}
	defer in.Close()

	out, err := os.Create(outputPath)
	if err != nil {
		return err
	}
	report, err := mp4.ExportAVCEdits(in, out, uint32(*trackID))
	if closeErr := out.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		os.Remove(outputPath)
		return err
	}

	if jsonPath != "" {
		data, err := json.MarshalIndent(report, "", "  ")
		if err != nil {
			return err
		}
		data = append(data, '\n')
		jf, err := os.OpenFile(jsonPath, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o644)
		if err != nil {
			return err
		}
		if _, err := jf.Write(data); err != nil {
			jf.Close()
			return err
		}
		if err := jf.Close(); err != nil {
			return err
		}
	}
	fmt.Printf("exported %d samples in %d edits to %s\n", len(report.Samples), len(report.Edits), outputPath)
	return nil
}
