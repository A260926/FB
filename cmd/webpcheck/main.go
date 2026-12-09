// Copyright 2026 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

// Command webpcheck decodes WebP files the way the upload gateway does and
// prints, for each file, the decoded bounds or the error together with the
// number of bytes allocated while decoding.
package main

import (
	"bytes"
	"fmt"
	"os"
	"runtime"

	"golang.org/x/image/webp"
)

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: webpcheck file.webp...")
		os.Exit(2)
	}
	for _, name := range os.Args[1:] {
		data, err := os.ReadFile(name)
		if err != nil {
			fmt.Printf("%s: read: %v\n", name, err)
			continue
		}
		runtime.GC()
		var before, after runtime.MemStats
		runtime.ReadMemStats(&before)
		m, err := webp.Decode(bytes.NewReader(data))
		runtime.ReadMemStats(&after)
		alloc := after.TotalAlloc - before.TotalAlloc
		if err != nil {
			fmt.Printf("%s: %d bytes in, error: %v (allocated %d bytes)\n", name, len(data), err, alloc)
			continue
		}
		b := m.Bounds()
		fmt.Printf("%s: %d bytes in, %dx%d (allocated %d bytes)\n", name, len(data), b.Dx(), b.Dy(), alloc)
	}
}
