// editcompact compacts an edited progressive MP4: it rewrites the file so
// that only the media its edit lists actually present remains, dropping the
// unused parts of the original mdat while keeping the movie timeline intact.
package main

import (
	"fmt"
	"io"
	"os"

	"github.com/Eyevinn/mp4ff/mp4"
)

func main() {
	if err := run(os.Args, os.Stdout, os.Stderr); err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		os.Exit(1)
	}
}

func run(args []string, stdout, stderr io.Writer) error {
	if len(args) != 3 {
		fmt.Fprintf(stderr, "usage: %s <input.mp4> <output.mp4>\n", appName(args))
		fmt.Fprintln(stderr, "Compact an edited MP4 by dropping media that the edit lists do not present.")
		return fmt.Errorf("expected input and output file paths")
	}
	inPath, outPath := args[1], args[2]
	inFile, err := os.Open(inPath)
	if err != nil {
		return fmt.Errorf("open input %q: %w", inPath, err)
	}
	defer inFile.Close()

	outFile, err := os.Create(outPath)
	if err != nil {
		return fmt.Errorf("create output %q: %w", outPath, err)
	}
	closed := false
	defer func() {
		if !closed {
			outFile.Close()
		}
	}()

	if err := mp4.CompactEditedFile(inFile, outFile); err != nil {
		return fmt.Errorf("compact %q: %w", inPath, err)
	}
	if err := outFile.Close(); err != nil {
		return fmt.Errorf("close output %q: %w", outPath, err)
	}
	closed = true
	fmt.Fprintf(stdout, "wrote compacted file %s\n", outPath)
	return nil
}

func appName(args []string) string {
	if len(args) > 0 {
		return args[0]
	}
	return "editcompact"
}
