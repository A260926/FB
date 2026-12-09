// Command lpstat reads line-protocol and prints per-measurement point
// counts and timestamp ranges, followed by any decode errors.
//
// By default only the measurement name and timestamp of each entry are
// decoded; -full also decodes every tag and field. Input is streamed
// from the named file (or stdin); -whole loads the entire input into
// memory first, and -chunk limits the size of each read from the input
// (which is how data typically arrives from a network connection).
// -mem prints Go heap statistics for the decode run to stderr.
package main

import (
	"bufio"
	"flag"
	"fmt"
	"io"
	"io/ioutil"
	"os"
	"runtime"
	"sort"
	"time"

	"github.com/influxdata/line-protocol/v2/lineprotocol"
)

var (
	full  = flag.Bool("full", false, "decode all tags and fields, not just measurement and time")
	whole = flag.Bool("whole", false, "read the whole input into memory before decoding")
	chunk = flag.Int("chunk", 0, "maximum number of bytes per read from the input (0 means no limit)")
	mem   = flag.Bool("mem", false, "print heap allocation statistics to stderr")
)

type stat struct {
	points     int
	minT, maxT int64
	strBytes   int
}

type limitedReader struct {
	r io.Reader
	n int
}

func (l limitedReader) Read(p []byte) (int, error) {
	if len(p) > l.n {
		p = p[:l.n]
	}
	return l.r.Read(p)
}

func main() {
	flag.Usage = func() {
		fmt.Fprintf(os.Stderr, "usage: lpstat [-full] [-whole] [-chunk n] [-mem] [file]\n")
		flag.PrintDefaults()
	}
	flag.Parse()
	var in io.Reader = os.Stdin
	if flag.NArg() > 0 {
		f, err := os.Open(flag.Arg(0))
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(2)
		}
		defer f.Close()
		in = f
	}
	var data []byte
	if *whole {
		var err error
		if data, err = ioutil.ReadAll(in); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(2)
		}
	} else if *chunk > 0 {
		in = limitedReader{in, *chunk}
	}

	var ms runtime.MemStats
	runtime.ReadMemStats(&ms)
	alloc0, mallocs0 := ms.TotalAlloc, ms.Mallocs
	var dec *lineprotocol.Decoder
	if *whole {
		dec = lineprotocol.NewDecoderWithBytes(data)
	} else {
		dec = lineprotocol.NewDecoder(in)
	}
	stats := map[string]*stat{}
	var errs []error
	entries := 0
	for dec.Next() {
		entries++
		m, err := dec.Measurement()
		if err != nil {
			errs = append(errs, err)
			continue
		}
		st := stats[string(m)]
		if st == nil {
			st = &stat{minT: 1<<63 - 1, maxT: -1 << 63}
			stats[string(m)] = st
		}
		if *full {
			if !decodeRest(dec, st, &errs) {
				continue
			}
		}
		t, err := dec.Time(lineprotocol.Nanosecond, time.Time{})
		if err != nil {
			errs = append(errs, err)
			continue
		}
		st.points++
		if ns := t.UnixNano(); ns < st.minT {
			st.minT = ns
		}
		if ns := t.UnixNano(); ns > st.maxT {
			st.maxT = ns
		}
	}
	runtime.ReadMemStats(&ms)
	alloc, mallocs := ms.TotalAlloc-alloc0, ms.Mallocs-mallocs0

	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	names := make([]string, 0, len(stats))
	for name := range stats {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		st := stats[name]
		fmt.Fprintf(w, "%q points=%d", name, st.points)
		if st.points > 0 {
			fmt.Fprintf(w, " time=[%d,%d]", st.minT, st.maxT)
		}
		if *full {
			fmt.Fprintf(w, " stringbytes=%d", st.strBytes)
		}
		fmt.Fprintln(w)
	}
	for _, err := range errs {
		fmt.Fprintf(w, "error: %v\n", err)
	}
	fmt.Fprintf(w, "entries=%d errors=%d\n", entries, len(errs))
	if err := dec.Err(); err != nil {
		fmt.Fprintf(w, "read error: %v\n", err)
	}
	if *mem {
		runtime.ReadMemStats(&ms)
		fmt.Fprintf(os.Stderr, "heap: allocated %d bytes in %d allocations (sys %d)\n", alloc, mallocs, ms.HeapSys)
	}
}

func decodeRest(dec *lineprotocol.Decoder, st *stat, errs *[]error) bool {
	for {
		key, _, err := dec.NextTag()
		if err != nil {
			*errs = append(*errs, err)
			return false
		}
		if key == nil {
			break
		}
	}
	for {
		key, val, err := dec.NextField()
		if err != nil {
			*errs = append(*errs, err)
			return false
		}
		if key == nil {
			break
		}
		if val.Kind() == lineprotocol.String {
			st.strBytes += len(val.BytesV())
		}
	}
	return true
}
