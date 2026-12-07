// SPDX-FileCopyrightText: 2026 The Pion community <https://pion.ly>
// SPDX-License-Identifier: MIT

// Command fec replays the task fixture stream through Decoder.DecodeFEC and
// demonstrates both the successful LBRR recovery + normal continuation path
// and the supported rejection / PLC-fallback paths. It is self-terminating:
// every assertion is executed in-process and the process exits non-zero if
// any expectation fails. On success it prints FEC_REPLAY_OK as its final
// line together with the supported FEC scope.
package main

import (
	"encoding/binary"
	"errors"
	"fmt"
	"math"
	"os"
	"path/filepath"

	"github.com/pion/opus"
)

const (
	rate            = 16000
	samplesPerFrame = rate / 50 // 320 samples per channel for 20 ms at 16 kHz
	warmupPackets   = 12
	missingIndex    = 12
	carrierIndex    = 13
	rmseLimit       = 0.06
)

var checks int

func check(ok bool, format string, args ...any) {
	checks++
	if !ok {
		fmt.Fprintf(os.Stderr, "FEC example check failed: "+format+"\n", args...)
		os.Exit(1)
	}
}

func fatal(err error) {
	if err != nil {
		fmt.Fprintf(os.Stderr, "FEC example fatal: %v\n", err)
		os.Exit(1)
	}
}

// fixturePath resolves the repository fixtures whether the example is launched
// from the repository root (as task_support/run.sh does with `go run
// ./examples/fec`) or from inside examples/fec.
func fixturePath(name string) string {
	candidates := []string{
		filepath.Join("fixtures", name),
		filepath.Join("..", "..", "fixtures", name),
		filepath.Join("..", "fixtures", name),
	}
	for _, candidate := range candidates {
		if _, err := os.Stat(candidate); err == nil {
			return candidate
		}
	}

	return candidates[0]
}

func loadPackets() [][]byte {
	raw, err := os.ReadFile(fixturePath("packets.bin"))
	fatal(err)

	var packets [][]byte
	for len(raw) > 0 {
		if len(raw) < 2 {
			fatal(fmt.Errorf("truncated packet length prefix"))
		}
		length := int(binary.LittleEndian.Uint16(raw))
		raw = raw[2:]
		check(length <= len(raw), "packet length %d overruns payload", length)
		packet := make([]byte, length)
		copy(packet, raw[:length])
		packets = append(packets, packet)
		raw = raw[length:]
	}
	check(len(packets) == 24, "expected 24 fixture packets, got %d", len(packets))

	return packets
}

func readInt16LE(name string) []int16 {
	raw, err := os.ReadFile(fixturePath(name))
	fatal(err)
	samples := make([]int16, len(raw)/2)
	for i := range samples {
		samples[i] = int16(binary.LittleEndian.Uint16(raw[2*i:]))
	}

	return samples
}

func nrmse(got, reference []int16) float64 {
	var squaredError, referencePower float64
	for i := range reference {
		delta := float64(got[i]) - float64(reference[i])
		squaredError += delta * delta
		referencePower += float64(reference[i]) * float64(reference[i])
	}

	return math.Sqrt(squaredError / (referencePower + 1))
}

func replayWarmup(packets [][]byte) *opus.Decoder {
	decoder, err := opus.NewDecoderWithOutput(rate, 1)
	fatal(err)
	buffer := make([]int16, samplesPerFrame)
	for i := range warmupPackets {
		n, decodeErr := decoder.DecodeToInt16(packets[i], buffer)
		fatal(decodeErr)
		check(n == samplesPerFrame, "warmup packet %d returned %d samples", i, n)
	}

	return &decoder
}

func main() {
	packets := loadPackets()
	fecReference := readInt16LE("fec-int16le.bin")
	continuationReference := readInt16LE("continuation-int16le.bin")
	fmt.Printf("FEC replay: %d packets loaded; packet %d is the simulated loss; packet %d is the LBRR carrier\n",
		len(packets), missingIndex, carrierIndex)

	// --- Normal path: warm up, recover the missing 20 ms from carrier 13. ---
	decoder := replayWarmup(packets)
	recovered := make([]int16, samplesPerFrame)
	samples, recoveredFlag, err := decoder.DecodeFEC(packets[carrierIndex], recovered)
	fatal(err)
	check(samples == samplesPerFrame, "DecodeFEC returned %d samples, want %d", samples, samplesPerFrame)
	check(recoveredFlag, "carrier 13 must report recovered=true (LBRR present)")
	recoveryError := nrmse(recovered, fecReference)
	fmt.Printf("DecodeFEC carrier %d: samples=%d recovered=%v NRMSE vs independent libopus reference=%.6f (limit %.2f)\n",
		carrierIndex, samples, recoveredFlag, recoveryError, rmseLimit)
	check(recoveryError <= rmseLimit, "recovery NRMSE %.6f exceeds %.2f", recoveryError, rmseLimit)

	// The recovered audio is genuine LBRR content: it differs from PLC and
	// from the carrier's own normal frame (the fixture evidence records 309
	// differing samples for each comparison).
	plcDecoder := replayWarmup(packets)
	plcOutput := make([]int16, samplesPerFrame)
	fatal(plcDecoder.DecodePLC(plcOutput))
	plcDifferences := 0
	for i := range recovered {
		if recovered[i] != plcOutput[i] {
			plcDifferences++
		}
	}
	check(plcDifferences > 200, "LBRR recovery must differ from PLC, got %d/320 equal-difference", plcDifferences)
	fmt.Printf("LBRR recovery vs PLC: %d/320 samples differ\n", plcDifferences)

	normalDecoder := replayWarmup(packets)
	normalCarrier := make([]int16, samplesPerFrame)
	n, err := normalDecoder.DecodeToInt16(packets[carrierIndex], normalCarrier)
	fatal(err)
	check(n == samplesPerFrame, "normal carrier decode samples=%d", n)
	carrierDifferences := 0
	for i := range recovered {
		if recovered[i] != normalCarrier[i] {
			carrierDifferences++
		}
	}
	check(carrierDifferences > 200, "LBRR recovery must differ from normal carrier audio, got %d/320", carrierDifferences)
	fmt.Printf("LBRR recovery vs normal carrier %d: %d/320 samples differ\n", carrierIndex, carrierDifferences)

	// --- Interaction path: same carrier then packet 14 on the FEC decoder. ---
	playback := make([]int16, samplesPerFrame)
	for offset, packetIndex := range []int{carrierIndex, carrierIndex + 1} {
		n, decodeErr := decoder.DecodeToInt16(packets[packetIndex], playback)
		fatal(decodeErr)
		check(n == samplesPerFrame, "post-FEC packet %d samples=%d", packetIndex, n)
		chunk := continuationReference[offset*samplesPerFrame : (offset+1)*samplesPerFrame]
		continuationError := nrmse(playback, chunk)
		fmt.Printf("post-FEC normal decode packet %d: NRMSE vs reference=%.6f (limit %.2f)\n",
			packetIndex, continuationError, rmseLimit)
		check(continuationError <= rmseLimit, "continuation packet %d NRMSE %.6f exceeds %.2f",
			packetIndex, continuationError, rmseLimit)
	}

	// --- No-LBRR fallback: packet 0 has a clear LBRR flag -> PLC path. ---
	fallbackDecoder := replayWarmup(packets)
	fallbackOutput := make([]int16, samplesPerFrame)
	fallbackSamples, fallbackRecovered, fallbackErr := fallbackDecoder.DecodeFEC(packets[0], fallbackOutput)
	fatal(fallbackErr)
	check(fallbackSamples == samplesPerFrame && !fallbackRecovered, "LBRR-free carrier must return recovered=false with %d samples", fallbackSamples)
	controlPLC := replayWarmup(packets)
	controlOutput := make([]int16, samplesPerFrame)
	fatal(controlPLC.DecodePLC(controlOutput))
	for i := range fallbackOutput {
		check(fallbackOutput[i] == controlOutput[i], "no-LBRR DecodeFEC must match standalone DecodePLC at sample %d", i)
	}
	fmt.Println("no-LBRR carrier 0: DecodeFEC matched standalone DecodePLC bit-for-bit (recovered=false)")

	// --- Rejection paths: unsupported scope must return ErrUnsupportedFEC
	//     without touching history or the caller's buffer. ---
	fresh, err := opus.NewDecoderWithOutput(rate, 1)
	fatal(err)
	freshOut := make([]int16, samplesPerFrame)
	_, _, freshErr := fresh.DecodeFEC(packets[carrierIndex], freshOut)
	check(errors.Is(freshErr, opus.ErrUnsupportedFEC), "pre-warmup call must wrap ErrUnsupportedFEC, got %v", freshErr)
	fmt.Printf("rejection: decoder without warmup -> ErrUnsupportedFEC (%v)\n", freshErr)

	rejectCases := []struct {
		name   string
		packet []byte
	}{
		{"CELT-only packet", taskTOCPacket(19, false, 0, 0x00, 0x01)},
		{"Hybrid packet", taskTOCPacket(13, false, 0, 0x00, 0x01)},
		{"stereo SILK packet", func() []byte {
			p := append([]byte(nil), packets[carrierIndex]...)
			p[0] = 0x2C
			return p
		}()},
		{"40 ms packet", func() []byte {
			p := append([]byte(nil), packets[carrierIndex]...)
			p[0] = 0x30
			return p
		}()},
		{"code-1 multi-frame packet", taskTOCPacket(5, false, 1, 0x10, 0x10)},
	}
	warmed := replayWarmup(packets)
	for _, tc := range rejectCases {
		out := make([]int16, samplesPerFrame)
		_, _, rejectErr := warmed.DecodeFEC(tc.packet, out)
		check(errors.Is(rejectErr, opus.ErrUnsupportedFEC), "%s must wrap ErrUnsupportedFEC, got %v", tc.name, rejectErr)
		fmt.Printf("rejection: %s -> ErrUnsupportedFEC\n", tc.name)
	}

	smallOut := make([]int16, 10)
	_, _, smallErr := warmed.DecodeFEC(packets[carrierIndex], smallOut)
	check(smallErr != nil, "undersized output must be rejected")
	fmt.Printf("rejection: output buffer too small -> %v\n", smallErr)

	// The rejected calls left the warmed decoder's history intact: the real
	// carrier still recovers within the reference bound.
	afterReject := make([]int16, samplesPerFrame)
	afterN, afterRec, afterErr := warmed.DecodeFEC(packets[carrierIndex], afterReject)
	fatal(afterErr)
	check(afterRec && afterN == samplesPerFrame, "decoder remains usable after rejections")
	check(nrmse(afterReject, fecReference) <= rmseLimit, "recovery after rejections still within RMSE bound")

	fmt.Printf("FEC scope: 20 ms, single Opus frame (frame code 0), SILK-only, mono encoded;\n")
	fmt.Printf("output rates 8/12/16/24/48 kHz mono; LBRR recovery uses the live prediction/\n")
	fmt.Printf("synthesis/resampler/soft-clip history; carriers without LBRR use the PLC path;\n")
	fmt.Printf("other modes, stereo, non-20 ms durations, bandwidth switches, missing warmup\n")
	fmt.Printf("history and undersized buffers are rejected (ErrUnsupportedFEC / buffer error)\n")
	fmt.Printf("without advancing decoder history. Executed %d assertions.\n", checks)
	fmt.Println("FEC_REPLAY_OK")
}

func taskTOCPacket(configurationNumber byte, stereo bool, frameCode byte, body ...byte) []byte {
	toc := byte(configurationNumber<<3) | frameCode
	if stereo {
		toc |= 0b00000100
	}
	packet := make([]byte, 0, 1+len(body))
	packet = append(packet, toc)
	packet = append(packet, body...)

	return packet
}
