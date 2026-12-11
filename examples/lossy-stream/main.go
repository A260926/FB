// SPDX-FileCopyrightText: 2026 The Pion community <https://pion.ly>
// SPDX-License-Identifier: MIT

// lossy-stream decodes an Ogg Opus file twice: once as recorded and once with
// a share of its packets damaged the way they show up on a lossy RTP path
// (truncated payloads, mismatched TOC bytes, broken frame lengths). It prints
// how many packets were rejected and the steady-state heap allocations per
// packet for both runs.
package main

import (
	"bytes"
	"errors"
	"flag"
	"fmt"
	"io"
	"math/rand"
	"os"
	"runtime"

	"github.com/pion/opus"
	"github.com/pion/opus/pkg/oggreader"
)

func readPackets(path string) ([][]byte, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	reader, _, err := oggreader.NewWith(bytes.NewReader(data))
	if err != nil {
		return nil, err
	}
	var packets [][]byte
	for {
		packet, _, err := reader.ParseNextPacket()
		if errors.Is(err, io.EOF) {
			return packets, nil
		}
		if err != nil {
			return nil, err
		}
		if bytes.HasPrefix(packet, []byte("OpusHead")) || bytes.HasPrefix(packet, []byte("OpusTags")) {
			continue
		}
		packets = append(packets, append([]byte(nil), packet...))
	}
}

func damage(packets [][]byte, rate float64, seed int64) [][]byte {
	rng := rand.New(rand.NewSource(seed)) //nolint:gosec
	out := make([][]byte, 0, len(packets))
	for i, packet := range packets {
		if rng.Float64() >= rate || len(packet) < 3 {
			out = append(out, packet)

			continue
		}
		damaged := append([]byte(nil), packet...)
		switch rng.Intn(4) {
		case 0:
			damaged = damaged[:1+rng.Intn(len(damaged)-1)]
		case 1:
			other := packets[rng.Intn(len(packets))]
			damaged[0] = other[0]
		case 2:
			damaged[1] = byte(rng.Intn(256))
		case 3:
			if i+1 < len(packets) {
				next := packets[i+1]
				damaged = append(damaged[:len(damaged)/2], next[len(next)/2:]...)
			}
		}
		out = append(out, damaged)
	}

	return out
}

func run(name string, packets [][]byte, sampleRate, channels int) {
	decoder, err := opus.NewDecoderWithOutput(sampleRate, channels)
	if err != nil {
		panic(err)
	}
	out := make([]float32, 5760*channels)
	rejected := 0
	for _, packet := range packets {
		if _, err := decoder.DecodeToFloat32(packet, out); err != nil {
			rejected++
		}
	}

	const rounds = 5
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	for range rounds {
		for _, packet := range packets {
			_, _ = decoder.DecodeToFloat32(packet, out)
		}
	}
	runtime.ReadMemStats(&after)
	total := float64(rounds * len(packets))
	fmt.Printf("%-8s packets=%d rejected=%d allocs/packet=%.3f bytes/packet=%.1f\n",
		name, len(packets), rejected,
		float64(after.Mallocs-before.Mallocs)/total,
		float64(after.TotalAlloc-before.TotalAlloc)/total)
}

func main() {
	rate := flag.Float64("damage", 0.25, "share of packets to damage")
	seed := flag.Int64("seed", 1, "damage pattern seed")
	sampleRate := flag.Int("rate", 48000, "output sample rate")
	channels := flag.Int("channels", 2, "output channels")
	flag.Parse()
	if flag.NArg() != 1 {
		fmt.Fprintln(os.Stderr, "usage: lossy-stream [flags] file.ogg")
		os.Exit(2)
	}
	packets, err := readPackets(flag.Arg(0))
	if err != nil {
		panic(err)
	}
	run("clean", packets, *sampleRate, *channels)
	run("damaged", damage(packets, *rate, *seed), *sampleRate, *channels)
}
