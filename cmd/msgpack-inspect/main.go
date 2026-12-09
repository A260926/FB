// Command msgpack-inspect decodes MessagePack payloads captured from the
// ingest gateway and reports what the decoder did with each one.
//
//	go run ./cmd/msgpack-inspect [-stream] file...
package main

import (
	"bufio"
	"bytes"
	"flag"
	"fmt"
	"io"
	"os"
	"runtime"
	"time"

	"github.com/vmihailenco/msgpack/v5"
)

type plainReader struct{ r io.Reader }

func (p plainReader) Read(b []byte) (int, error) { return p.r.Read(b) }

func main() {
	stream := flag.Bool("stream", false, "decode through a plain io.Reader instead of msgpack.Unmarshal")
	flag.Parse()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, name := range flag.Args() {
		data, err := os.ReadFile(name)
		if err != nil {
			fmt.Fprintf(w, "%s: %v\n", name, err)
			continue
		}
		var before, after runtime.MemStats
		runtime.GC()
		runtime.ReadMemStats(&before)
		start := time.Now()
		var v interface{}
		if *stream {
			err = msgpack.NewDecoder(plainReader{bytes.NewReader(data)}).Decode(&v)
		} else {
			err = msgpack.Unmarshal(data, &v)
		}
		elapsed := time.Since(start)
		runtime.ReadMemStats(&after)
		status := fmt.Sprintf("ok %T", v)
		if err != nil {
			status = "error: " + err.Error()
		}
		fmt.Fprintf(w, "%-40s %8d bytes  %-28s heap allocated %12d bytes  %v\n",
			name, len(data), status, after.TotalAlloc-before.TotalAlloc, elapsed.Round(time.Microsecond))
	}
}
