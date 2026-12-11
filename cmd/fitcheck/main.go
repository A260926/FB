// Command fitcheck decodes FIT files and prints a short summary for each,
// including how much heap the decoder allocated.
package main

import (
	"bytes"
	"flag"
	"fmt"
	"os"
	"runtime"

	"github.com/tormoder/fit"
)

func main() {
	chained := flag.Bool("chained", false, "decode input as chained FIT files")
	flag.Parse()
	for _, path := range flag.Args() {
		data, err := os.ReadFile(path)
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		var before, after runtime.MemStats
		runtime.ReadMemStats(&before)
		var files []*fit.File
		if *chained {
			files, err = fit.DecodeChained(bytes.NewReader(data))
		} else {
			var f *fit.File
			f, err = fit.Decode(bytes.NewReader(data))
			if f != nil {
				files = append(files, f)
			}
		}
		runtime.ReadMemStats(&after)
		fmt.Printf("%s: %d bytes in, %d bytes allocated, %d file(s)\n",
			path, len(data), after.TotalAlloc-before.TotalAlloc, len(files))
		for i, f := range files {
			fmt.Printf("  #%d type=%v header=%v\n", i+1, f.Type(), f.Header)
		}
		if err != nil {
			fmt.Printf("  error: %v\n", err)
		}
	}
}
