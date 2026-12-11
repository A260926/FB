// Command triage walks an NTFS image the way our evidence triage service
// does: list the directory tree from the root, then stream every $DATA
// attribute of the first MFT entries through a small read buffer and hash
// it. Images ending in .gz are decompressed into memory first.
//
//	go run ./examples/triage <image> [read-size]
package main

import (
	"bytes"
	"compress/gzip"
	"crypto/sha1"
	"fmt"
	"io"
	"os"
	"runtime"
	"strconv"
	"strings"
	"time"

	"www.velocidex.com/golang/go-ntfs/parser"
)

func openImage(path string) (io.ReaderAt, error) {
	if !strings.HasSuffix(path, ".gz") {
		return os.Open(path)
	}
	fd, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer fd.Close()
	zr, err := gzip.NewReader(fd)
	if err != nil {
		return nil, err
	}
	data, err := io.ReadAll(zr)
	if err != nil {
		return nil, err
	}
	return bytes.NewReader(data), nil
}

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: triage <image> [read-size]")
		os.Exit(2)
	}
	readSize := 1024
	if len(os.Args) > 2 {
		if v, err := strconv.Atoi(os.Args[2]); err == nil && v > 0 {
			readSize = v
		}
	}

	img, err := openImage(os.Args[1])
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	reader, _ := parser.NewPagedReader(img, 1024, 10000)
	ctx, err := parser.GetNTFSContext(reader, 0, parser.GetDefaultOptions())
	if err != nil {
		fmt.Fprintln(os.Stderr, "open:", err)
		os.Exit(1)
	}

	start := time.Now()
	root, err := ctx.GetMFT(5)
	if err == nil {
		fmt.Printf("listing root directory ...\n")
		entries := parser.ListDir(ctx, root)
		fmt.Printf("root: %d entries (%v)\n", len(entries), time.Since(start))
	}

	var before runtime.MemStats
	runtime.ReadMemStats(&before)
	buf := make([]byte, readSize)
	for id := int64(0); id < 64; id++ {
		entry, err := ctx.GetMFT(id)
		if err != nil {
			continue
		}
		stream, err := parser.OpenStream(ctx, entry, 128,
			parser.WILDCARD_STREAM_ID, parser.WILDCARD_STREAM_NAME)
		if err != nil || stream == nil {
			continue
		}
		var m0, m1 runtime.MemStats
		runtime.ReadMemStats(&m0)
		t0 := time.Now()
		h := sha1.New()
		var off int64
		for {
			n, err := stream.ReadAt(buf, off)
			h.Write(buf[:n])
			off += int64(n)
			if n == 0 || (err != nil && err != io.EOF) {
				if err != nil && err != io.EOF {
					fmt.Printf("  mft %d: read error at %d: %v\n", id, off, err)
				}
				break
			}
		}
		runtime.ReadMemStats(&m1)
		fmt.Printf("mft %-3d %10d bytes  sha1 %x  %8v  alloc %d bytes\n",
			id, off, h.Sum(nil)[:6], time.Since(t0).Round(time.Microsecond),
			m1.TotalAlloc-m0.TotalAlloc)
	}
	var after runtime.MemStats
	runtime.ReadMemStats(&after)
	fmt.Printf("done in %v, total allocated %d bytes\n",
		time.Since(start).Round(time.Millisecond), after.TotalAlloc-before.TotalAlloc)
}
