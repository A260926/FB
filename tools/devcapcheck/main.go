// Copyright 2012 The GoSNMP Authors. All rights reserved.  Use of this
// source code is governed by a BSD-style license that can be found in the
// LICENSE file.

// devcapcheck decodes hex-encoded SNMP responses captured from devices and
// prints what the collector would store for each varbind, together with the
// decoder's allocation cost.
//
//	go run ./tools/devcapcheck [file.hex ...]   (default: testdata/devcap/*.hex)
package main

import (
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/gosnmp/gosnmp"
)

func main() {
	files := os.Args[1:]
	if len(files) == 0 {
		files, _ = filepath.Glob("testdata/devcap/*.hex")
	}
	g := &gosnmp.GoSNMP{}
	for _, f := range files {
		b, err := os.ReadFile(f)
		if err != nil {
			fmt.Println(f, err)
			continue
		}
		pkt, err := hex.DecodeString(strings.TrimSpace(string(b)))
		if err != nil {
			fmt.Println(f, err)
			continue
		}
		fmt.Printf("== %s (%d bytes)\n", filepath.Base(f), len(pkt))
		p, err := g.SnmpDecodePacket(pkt)
		if err != nil {
			fmt.Printf("   error: %v\n", err)
			continue
		}
		if len(p.Variables) > 6 {
			byType := map[gosnmp.Asn1BER]int{}
			for _, v := range p.Variables {
				byType[v.Type]++
			}
			fmt.Printf("   %d varbinds by type: %v\n", len(p.Variables), byType)
		} else {
			for _, v := range p.Variables {
				fmt.Printf("   %-36s %-12v %v\n", v.Name, v.Type, v.Value)
			}
		}
		if n := len(p.Variables); n > 0 {
			allocs := testing.AllocsPerRun(200, func() { g.SnmpDecodePacket(pkt) })
			fmt.Printf("   decode cost: %.1f allocs/packet, %.2f allocs/varbind\n", allocs, allocs/float64(n))
		}
	}
}
