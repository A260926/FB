// packcheck indexes pack files the way a fetch or receive-pack would, into
// an in-memory object store, and reports what was stored and how many bytes
// the Go runtime allocated while doing so.
//
// For a thin pack, the objects it is allowed to reference from the receiving
// repository are taken from files named <pack>.base*.<type> next to it.
//
// Usage:
//
//	packcheck <pack> [<pack> ...]
package main

import (
	"bytes"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"strings"

	"github.com/go-git/go-git/v6/plumbing"
	"github.com/go-git/go-git/v6/plumbing/format/packfile"
	"github.com/go-git/go-git/v6/storage/memory"
)

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: packcheck <pack> [<pack> ...]")
		os.Exit(2)
	}
	for _, path := range os.Args[1:] {
		check(path)
	}
}

func check(path string) {
	name := filepath.Base(path)
	data, err := os.ReadFile(path)
	if err != nil {
		fmt.Printf("%s: %v\n", name, err)
		return
	}

	st := memory.NewStorage()
	known := map[plumbing.Hash]bool{}
	bases, _ := filepath.Glob(strings.TrimSuffix(path, ".pack") + ".base*")
	for _, b := range bases {
		t, err := plumbing.ParseObjectType(strings.TrimPrefix(filepath.Ext(b), "."))
		if err != nil {
			continue
		}
		content, err := os.ReadFile(b)
		if err != nil {
			continue
		}
		o := st.NewEncodedObject()
		o.SetType(t)
		o.SetSize(int64(len(content)))
		w, _ := o.Writer()
		_, _ = w.Write(content)
		_ = w.Close()
		h, _ := st.SetEncodedObject(o)
		known[h] = true
	}

	runtime.GC()
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	_, err = packfile.NewParser(bytes.NewReader(data), packfile.WithStorage(st)).Parse()
	runtime.ReadMemStats(&after)
	alloc := float64(after.TotalAlloc-before.TotalAlloc) / (1 << 20)

	if err != nil {
		fmt.Printf("%s: %d bytes, error: %v (allocated %.1f MiB)\n", name, len(data), err, alloc)
		return
	}

	var n int
	var largest int64
	iter, _ := st.IterEncodedObjects(plumbing.AnyObject)
	_ = iter.ForEach(func(o plumbing.EncodedObject) error {
		if known[o.Hash()] {
			return nil
		}
		n++
		largest = max(largest, o.Size())
		r, err := o.Reader()
		if err != nil {
			return nil
		}
		defer r.Close()
		got, _ := io.ReadAll(r)
		if int64(len(got)) != o.Size() {
			fmt.Printf("  %s %s: header says %d bytes, content has %d\n", o.Type(), o.Hash(), o.Size(), len(got))
		}
		return nil
	})
	fmt.Printf("%s: %d bytes, ok, %d objects stored, largest %d bytes (allocated %.1f MiB)\n",
		name, len(data), n, largest, alloc)
}
