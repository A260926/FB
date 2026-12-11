// SPDX-FileCopyrightText: 2026 The Pion community <https://pion.ly>
// SPDX-License-Identifier: MIT

// Package main replays raw SCTP packets captured on the wire into a server
// association and reports how much heap each packet costs on receipt.
//
//	go run ./examples/inbound-replay                       # every file in ./examples/inbound-replay/captures
//	go run ./examples/inbound-replay a.bin b.bin           # specific captures
package main

import (
	"fmt"
	"io"
	"net"
	"os"
	"path/filepath"
	"runtime"
	"sort"

	"github.com/pion/logging"
	"github.com/pion/sctp"
)

func main() {
	files := os.Args[1:]
	if len(files) == 0 {
		dir := filepath.Join("examples", "inbound-replay", "captures")
		matches, err := filepath.Glob(filepath.Join(dir, "*.bin"))
		if err != nil || len(matches) == 0 {
			fmt.Fprintf(os.Stderr, "no captures found in %s\n", dir)
			os.Exit(2)
		}
		sort.Strings(matches)
		files = matches
	}

	local, remote := net.Pipe()
	go func() { _, _ = io.Copy(io.Discard, remote) }() // drain anything the server sends

	loggerFactory := logging.NewDefaultLoggerFactory()
	loggerFactory.DefaultLogLevel = logging.LogLevelWarn

	go func() {
		_, err := sctp.Server(sctp.Config{NetConn: local, LoggerFactory: loggerFactory, Name: "replay"})
		if err != nil {
			fmt.Fprintln(os.Stderr, "server:", err)
		}
	}()

	// A tiny datagram the server rejects immediately; writing it guarantees the
	// previous packet has been fully handled by the receive loop.
	sync := []byte{0, 0, 0, 0}
	if _, err := remote.Write(sync); err != nil {
		fmt.Fprintln(os.Stderr, "write:", err)
		os.Exit(1)
	}

	var before, after runtime.MemStats
	for _, name := range files {
		raw, err := os.ReadFile(name) //nolint:gosec
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		runtime.GC()
		runtime.ReadMemStats(&before)
		if _, err := remote.Write(raw); err != nil {
			fmt.Fprintln(os.Stderr, "write:", err)
			os.Exit(1)
		}
		if _, err := remote.Write(sync); err != nil {
			fmt.Fprintln(os.Stderr, "write:", err)
			os.Exit(1)
		}
		runtime.ReadMemStats(&after)
		fmt.Printf("%-32s %6d bytes on the wire  %9d bytes allocated on receipt\n",
			filepath.Base(name), len(raw), after.TotalAlloc-before.TotalAlloc)
	}
}
