// Command bzscan decodes every .bz2 file in the given directories with this
// package and reports what happened to each one.
//
// If a directory has a file named EXPECTED, every line in it reads either
//
//	<name> ok <sha256 of the decompressed data>
//	<name> reject
//
// as produced by the reference bzip2 tool, and bzscan compares against it.
//
// Usage:
//
//	go run ./cmd/bzscan [-timeout 2s] [-bench] dir...
package main

import (
	"bufio"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"syscall"
	"time"

	"github.com/dsnet/compress/bzip2"
)

type outcome struct {
	n     int
	sum   string
	err   error
	panic interface{}
}

func decode(data []byte) (o outcome) {
	defer func() {
		if x := recover(); x != nil {
			o.panic = x
		}
	}()
	zr, err := bzip2.NewReader(bytes.NewReader(data), nil)
	if err != nil {
		o.err = err
		return o
	}
	h := sha256.New()
	n, err := io.Copy(h, zr)
	o.n, o.err, o.sum = int(n), err, hex.EncodeToString(h.Sum(nil))
	return o
}

func loadExpected(dir string) map[string][]string {
	exp := map[string][]string{}
	f, err := os.Open(filepath.Join(dir, "EXPECTED"))
	if err != nil {
		return exp
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		if fs := strings.Fields(sc.Text()); len(fs) >= 2 {
			exp[fs[0]] = fs[1:]
		}
	}
	return exp
}

func cpuTime() time.Duration {
	var ru syscall.Rusage
	syscall.Getrusage(syscall.RUSAGE_SELF, &ru)
	return time.Duration(ru.Utime.Nano() + ru.Stime.Nano())
}

func main() {
	timeout := flag.Duration("timeout", 2*time.Second, "give up on a file after this long")
	bench := flag.Bool("bench", false, "measure decode speed on the files that the reference accepts")
	flag.Parse()

	var problems int
	for _, dir := range flag.Args() {
		exp := loadExpected(dir)
		names, _ := filepath.Glob(filepath.Join(dir, "*.bz2"))
		sort.Strings(names)
		for _, path := range names {
			name := filepath.Base(path)
			data, err := os.ReadFile(path)
			if err != nil {
				fmt.Println(name, "read error:", err)
				continue
			}
			want := exp[name]

			if *bench {
				if len(want) < 2 || want[0] != "ok" {
					continue
				}
				o := decode(data)
				if o.err != nil || o.panic != nil {
					fmt.Printf("%-28s cannot bench: %v %v\n", name, o.err, o.panic)
					continue
				}
				const rounds = 5
				t0, c0 := time.Now(), cpuTime()
				for i := 0; i < rounds; i++ {
					decode(data)
				}
				wall, cpu := time.Since(t0), cpuTime()-c0
				mb := float64(o.n) * rounds / 1e6
				fmt.Printf("%-28s %8d bytes  %6.1f MB/s wall  %6.1f MB/s cpu\n", name, o.n, mb/wall.Seconds(), mb/cpu.Seconds())
				continue
			}

			ch := make(chan outcome, 1)
			start := time.Now()
			go func() { ch <- decode(data) }()
			var o outcome
			var status string
			select {
			case o = <-ch:
			case <-time.After(*timeout):
				status = fmt.Sprintf("TIMEOUT after %v", *timeout)
			}
			elapsed := time.Since(start).Round(time.Microsecond)
			switch {
			case status != "":
			case o.panic != nil:
				status = fmt.Sprintf("PANIC: %v", o.panic)
			case o.err != nil:
				status = fmt.Sprintf("error: %v", o.err)
			default:
				status = fmt.Sprintf("ok, %d bytes", o.n)
			}
			note := ""
			if len(want) > 0 {
				switch {
				case strings.HasPrefix(status, "TIMEOUT") || o.panic != nil:
					note = "  <-- problem"
				case want[0] == "reject" && o.err == nil:
					note = "  <-- reference rejects this file"
				case want[0] == "ok" && o.err == nil && len(want) > 1 && want[1] != o.sum:
					note = "  <-- output differs from reference"
				case want[0] == "ok" && o.err != nil:
					note = "  <-- reference decodes this file"
				}
			}
			if note != "" {
				problems++
			}
			fmt.Printf("%-28s %7d B  %-12v %s%s\n", name, len(data), elapsed, status, note)
		}
	}
	if !*bench {
		fmt.Println("files with problems:", problems)
	}
}
