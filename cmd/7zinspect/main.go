// Command 7zinspect opens each archive named on the command line, reads every
// entry to the end and reports what happened, the way the upload worker does.
package main

import (
	"fmt"
	"io"
	"os"
	"runtime"

	"github.com/bodgit/sevenzip"
)

func inspect(path string) (int, int64, error) {
	r, err := sevenzip.OpenReader(path)
	if err != nil {
		return 0, 0, err
	}
	defer r.Close()

	var (
		n     int
		total int64
	)

	for _, f := range r.File {
		if f.FileInfo().IsDir() {
			continue
		}

		rc, err := f.Open()
		if err != nil {
			return n, total, fmt.Errorf("%s: %w", f.Name, err)
		}

		w, err := io.Copy(io.Discard, rc)
		rc.Close()

		total += w
		if err != nil {
			return n, total, fmt.Errorf("%s: %w", f.Name, err)
		}

		n++
	}

	return n, total, nil
}

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: 7zinspect archive.7z [...]")
		os.Exit(2)
	}

	var ms runtime.MemStats

	for _, p := range os.Args[1:] {
		runtime.ReadMemStats(&ms)
		before := ms.TotalAlloc

		n, size, err := inspect(p)

		runtime.ReadMemStats(&ms)

		st, _ := os.Stat(p)
		in := int64(0)
		if st != nil {
			in = st.Size()
		}

		status := "ok"
		if err != nil {
			status = "error: " + err.Error()
		}

		fmt.Printf("%s\tin=%dB\tentries=%d\tout=%dB\theap_alloc=%.1fMiB\t%s\n",
			p, in, n, size, float64(ms.TotalAlloc-before)/(1<<20), status)
	}
}
