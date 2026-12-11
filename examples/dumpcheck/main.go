// dumpcheck parses each EVTX file given on the command line through the
// library's FastEvents API and prints, per file, how many events came out and
// how much the parse allocated. With -json the events themselves are printed.
package main

import (
	"bufio"
	"flag"
	"fmt"
	"os"
	"runtime"
	"time"

	"github.com/0xrawsec/golang-evtx/evtx"
)

func main() {
	dump := flag.Bool("json", false, "print events as JSON lines on stdout")
	flag.Parse()
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for _, path := range flag.Args() {
		runtime.GC()
		var m0, m1 runtime.MemStats
		runtime.ReadMemStats(&m0)
		start := time.Now()
		ef, err := evtx.OpenDirty(path)
		if err != nil {
			fmt.Fprintf(os.Stderr, "%s: open: %v\n", path, err)
			continue
		}
		n := 0
		for e := range ef.FastEvents() {
			n++
			if *dump {
				out.Write(evtx.ToJSON(e))
				out.WriteByte('\n')
			}
		}
		ef.Close()
		runtime.ReadMemStats(&m1)
		fmt.Fprintf(os.Stderr, "%s: events=%d allocs=%d alloc_bytes=%d elapsed=%s\n",
			path, n, m1.Mallocs-m0.Mallocs, m1.TotalAlloc-m0.TotalAlloc, time.Since(start).Round(time.Millisecond))
	}
}
