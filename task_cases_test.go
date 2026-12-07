// SPDX-FileCopyrightText: 2026 The Pion community <https://pion.ly>
// SPDX-License-Identifier: MIT

package opus

import (
	"encoding/binary"
	"errors"
	"math"
	"os"
	"testing"

	"github.com/pion/opus/task_support/taskcheck"
)

// task_cases_test.go covers the DecodeFEC contract required by the task:
//
//   - TestTaskNormal:    real LBRR recovery PCM versus the independent
//                        libopus reference and the supported output rates;
//   - TestTaskInteraction: FEC recovery followed by normal decoding of the
//                        same carrier and the next packet (state continuity),
//                        plus the no-LBRR -> PLC fallback with state
//                        equivalence to a standalone DecodePLC;
//   - TestTaskFailure:  the rejection range (scope, history, capacity and
//                        structural validation) and the no-write / no-history
//                       -advance guarantees.
//
// Every comparison decoder replays the warmup prefix on its own fresh
// Decoder; a Decoder contains slices and resampler scratch state and is never
// shallow-copied between instances.

const (
	taskFixturePackets   = "fixtures/packets.bin"
	taskFixtureFECRef    = "fixtures/fec-int16le.bin"
	taskFixtureContRef   = "fixtures/continuation-int16le.bin"
	taskMissingIndex     = 12
	taskCarrierIndex     = 13
	taskWarmupPackets    = 12
	taskReferenceRMSEMax = 0.06
)

func taskLoadPackets(t *testing.T) [][]byte {
	t.Helper()

	raw, err := os.ReadFile(taskFixturePackets)
	if err != nil {
		t.Fatalf("read %s: %v", taskFixturePackets, err)
	}

	var packets [][]byte
	for len(raw) > 0 {
		if len(raw) < 2 {
			t.Fatal("packets.bin: truncated length prefix")
		}
		length := int(binary.LittleEndian.Uint16(raw))
		raw = raw[2:]
		if length > len(raw) {
			t.Fatalf("packets.bin: packet length %d overruns remaining %d bytes", length, len(raw))
		}
		packets = append(packets, append([]byte(nil), raw[:length]...))
		raw = raw[length:]
	}
	if len(packets) != 24 {
		t.Fatalf("packets.bin: expected 24 packets, got %d", len(packets))
	}

	return packets
}

func taskReadInt16LE(t *testing.T, path string) []int16 {
	t.Helper()

	raw, err := os.ReadFile(path)
	if err != nil {
		t.Fatalf("read %s: %v", path, err)
	}
	if len(raw)%2 != 0 {
		t.Fatalf("%s: odd byte length %d", path, len(raw))
	}
	samples := make([]int16, len(raw)/2)
	for i := range samples {
		samples[i] = int16(binary.LittleEndian.Uint16(raw[2*i:]))
	}

	return samples
}

func taskNRMSE(got, reference []int16) float64 {
	n := min(len(got), len(reference))
	var squaredError, referencePower float64
	for i := range n {
		delta := float64(got[i]) - float64(reference[i])
		squaredError += delta * delta
		referencePower += float64(reference[i]) * float64(reference[i])
	}

	return math.Sqrt(squaredError / (referencePower + 1))
}

func taskInt16Mismatches(a, b []int16) int {
	n := min(len(a), len(b))
	mismatches := 0
	for i := range n {
		if a[i] != b[i] {
			mismatches++
		}
	}

	return mismatches
}

func taskInt16Energy(samples []int16) int64 {
	var energy int64
	for _, sample := range samples {
		if sample < 0 {
			energy -= int64(sample)
		} else {
			energy += int64(sample)
		}
	}

	return energy
}

// taskReplayPrefix creates a fresh decoder at the requested output rate and
// channel count and normally decodes the first warmupCount fixture packets,
// returning the decoder and the reused output buffer. Each call builds an
// independent decoder instance; callers never share or copy a Decoder.
func taskReplayPrefix(t *testing.T, sampleRate, channels int, packets [][]byte, warmupCount int) (*Decoder, []int16) {
	t.Helper()

	decoder, err := NewDecoderWithOutput(sampleRate, channels)
	if err != nil {
		t.Fatalf("NewDecoderWithOutput(%d,%d): %v", sampleRate, channels, err)
	}
	output := make([]int16, sampleRate/50*channels)
	for index := range warmupCount {
		samplesPerChannel, decodeErr := decoder.DecodeToInt16(packets[index], output)
		if decodeErr != nil {
			t.Fatalf("warmup packet %d: %v", index, decodeErr)
		}
		if samplesPerChannel != sampleRate/50 {
			t.Fatalf("warmup packet %d returned %d samples/channel, want %d", index, samplesPerChannel, sampleRate/50)
		}
	}

	return &decoder, output
}

// taskTOCPacket builds a minimal code-0 (or selected frame-code) Opus packet
// with the given configuration number, stereo flag and frame code plus body
// bytes after the TOC.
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

func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		packets := taskLoadPackets(t)
		fecReference := taskReadInt16LE(t, taskFixtureFECRef)
		c.Check(len(fecReference) == 320, "FEC reference holds 320 samples, got %d", len(fecReference))

		// The headline path: 16 kHz mono output, 12 warmup packets, packet 12
		// missing, packet 13 carries the LBRR recovery for packet 12.
		decoder, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		recovered := make([]int16, 320)
		samples, isFEC, err := decoder.DecodeFEC(packets[taskCarrierIndex], recovered)
		c.Check(err == nil, "DecodeFEC carrier 13 returns no error: %v", err)
		c.Check(isFEC, "carrier 13 carries LBRR and reports recovered=true")
		c.Check(samples == 320, "DecodeFEC returns 320 samples/channel at 16 kHz, got %d", samples)
		c.Check(taskInt16Energy(recovered) > 0, "recovered PCM is non-silent")

		rmse := taskNRMSE(recovered, fecReference)
		c.Check(rmse <= taskReferenceRMSEMax, "recovered FEC PCM NRMSE vs independent libopus reference = %.6f (limit %.2f)", rmse, taskReferenceRMSEMax)
		t.Logf("TaskNormal 16k FEC NRMSE=%.6f", rmse)

		// The recovery must be real LBRR audio, not the PLC substitute and not
		// the carrier's own current frame. The independent reference evidence
		// records 309/320 differing samples for both comparisons.
		plcDecoder, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		plcOutput := make([]int16, 320)
		c.Check(plcDecoder.DecodePLC(plcOutput) == nil, "control DecodePLC succeeds")
		vsPLC := taskInt16Mismatches(recovered, plcOutput)
		c.Check(vsPLC > 200, "LBRR recovery differs from PLC output (%d/320 samples)", vsPLC)

		normalDecoder, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		normalCarrier := make([]int16, 320)
		normalSamples, normalErr := normalDecoder.DecodeToInt16(packets[taskCarrierIndex], normalCarrier)
		c.Check(normalErr == nil && normalSamples == 320, "control normal decode of carrier 13 succeeds (%d, %v)", normalSamples, normalErr)
		vsNormal := taskInt16Mismatches(recovered, normalCarrier)
		c.Check(vsNormal > 200, "LBRR recovery differs from normal carrier-13 output (%d/320 samples)", vsNormal)

		// Every supported mono output rate must recover exactly rate/50
		// samples per channel with healthy audio after replaying the same
		// prefix on an independent decoder.
		for _, rate := range []int{8000, 12000, 16000, 24000, 48000} {
			rateDecoder, _ := taskReplayPrefix(t, rate, 1, packets, taskWarmupPackets)
			expectedSamples := rate / 50
			rateOutput := make([]int16, expectedSamples)
			gotSamples, gotFEC, gotErr := rateDecoder.DecodeFEC(packets[taskCarrierIndex], rateOutput)
			c.Check(gotErr == nil, "rate %d: DecodeFEC succeeds: %v", rate, gotErr)
			c.Check(gotFEC, "rate %d: carrier reports LBRR recovered", rate)
			c.Check(gotSamples == expectedSamples, "rate %d: returns %d samples/channel, got %d", rate, expectedSamples, gotSamples)
			c.Check(len(rateOutput) == expectedSamples && taskInt16Energy(rateOutput) > 0, "rate %d: output buffer filled with non-silent PCM", rate)
		}
	})
}

func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		packets := taskLoadPackets(t)
		fecReference := taskReadInt16LE(t, taskFixtureFECRef)
		continuationReference := taskReadInt16LE(t, taskFixtureContRef)
		c.Check(len(continuationReference) == 640, "continuation reference holds 640 samples, got %d", len(continuationReference))

		// Interaction sequence exactly as the fixed consumer: warm up, recover
		// packet 12 from carrier 13 via DecodeFEC, then normally decode the
		// same carrier 13 and the following packet 14. The continuation
		// reference was produced by one independent libopus instance running
		// the same FEC-then-normal sequence.
		decoder, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		fecOutput := make([]int16, 320)
		fecSamples, recovered, fecErr := decoder.DecodeFEC(packets[taskCarrierIndex], fecOutput)
		c.Check(fecErr == nil && recovered && fecSamples == 320, "interaction DecodeFEC ok (n=%d rec=%v err=%v)", fecSamples, recovered, fecErr)
		c.Check(taskNRMSE(fecOutput, fecReference) <= taskReferenceRMSEMax, "interaction FEC PCM within reference bound")

		playback := make([]int16, 320)
		for offset, packetIndex := range []int{taskCarrierIndex, taskCarrierIndex + 1} {
			samples, err := decoder.DecodeToInt16(packets[packetIndex], playback)
			c.Check(err == nil && samples == 320, "post-FEC normal decode of packet %d ok (n=%d err=%v)", packetIndex, samples, err)
			referenceChunk := continuationReference[offset*320 : (offset+1)*320]
			rmse := taskNRMSE(playback, referenceChunk)
			c.Check(rmse <= taskReferenceRMSEMax, "packet %d continuation NRMSE=%.6f (limit %.2f)", packetIndex, rmse, taskReferenceRMSEMax)
			t.Logf("TaskInteraction packet %d continuation NRMSE=%.6f", packetIndex, rmse)
		}

		// The normal carrier playback must not re-deliver the recovered
		// previous-window audio.
		c.Check(taskInt16Mismatches(playback, fecOutput) > 200, "normal packet 14/13 playback is distinct from recovered window")

		// No-LBRR fallback: packet 0 carries no LBRR (its header LBRR flag is
		// clear). DecodeFEC must take the identical PLC path as a standalone
		// DecodePLC on a separately replayed control instance, and the state
		// after the two calls must stay equivalent for later normal decoding.
		fallbackDecoder, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		fallbackOutput := make([]int16, 320)
		fbSamples, fbRecovered, fbErr := fallbackDecoder.DecodeFEC(packets[0], fallbackOutput)
		c.Check(fbErr == nil, "LBRR-free carrier DecodeFEC succeeds: %v", fbErr)
		c.Check(!fbRecovered, "LBRR-free carrier reports recovered=false")
		c.Check(fbSamples == 320, "LBRR-free fallback returns 320 samples, got %d", fbSamples)

		plcControl, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		plcControlOutput := make([]int16, 320)
		c.Check(plcControl.DecodePLC(plcControlOutput) == nil, "control DecodePLC succeeds")
		c.Check(taskInt16Mismatches(fallbackOutput, plcControlOutput) == 0, "no-LBRR DecodeFEC PCM is bit-identical to standalone DecodePLC")

		for _, packetIndex := range []int{taskCarrierIndex, taskCarrierIndex + 1} {
			fbPlay := make([]int16, 320)
			ctrlPlay := make([]int16, 320)
			fbN, fbE := fallbackDecoder.DecodeToInt16(packets[packetIndex], fbPlay)
			ctrlN, ctrlE := plcControl.DecodeToInt16(packets[packetIndex], ctrlPlay)
			c.Check(fbE == nil && ctrlE == nil && fbN == 320 && ctrlN == 320, "post-PLC/fallback normal decode packet %d (fb=%v ctrl=%v)", packetIndex, fbE, ctrlE)
			c.Check(taskInt16Mismatches(fbPlay, ctrlPlay) == 0, "state after no-LBRR DecodeFEC matches state after DecodePLC for packet %d", packetIndex)
		}

		// A second LBRR-free fixture packet (16..19 have clear LBRR flags)
		// takes the same fallback contract.
		secondFallback, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		secondOutput := make([]int16, 320)
		secondSamples, secondRecovered, secondErr := secondFallback.DecodeFEC(packets[16], secondOutput)
		c.Check(secondErr == nil && !secondRecovered && secondSamples == 320, "packet 16 (no LBRR) falls back to PLC (n=%d rec=%v err=%v)", secondSamples, secondRecovered, secondErr)
	})
}

func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		packets := taskLoadPackets(t)
		fecReference := taskReadInt16LE(t, taskFixtureFECRef)
		marker := int16(0x4A5A)

		// 1. No accumulated history: a fresh decoder must reject rather than
		//    invent recovery state.
		fresh, err := NewDecoderWithOutput(16000, 1)
		c.Check(err == nil, "fresh decoder creation: %v", err)
		freshOut := make([]int16, 320)
		for i := range freshOut {
			freshOut[i] = marker
		}
		n, recovered, callErr := fresh.DecodeFEC(packets[taskCarrierIndex], freshOut)
		c.Check(callErr != nil, "DecodeFEC before any warmup returns an error")
		c.Check(errors.Is(callErr, ErrUnsupportedFEC), "precondition rejection wraps ErrUnsupportedFEC, got %v", callErr)
		c.Check(n == 0 && !recovered, "precondition rejection returns zero samples and recovered=false")
		untouched := true
		for _, sample := range freshOut {
			if sample != marker {
				untouched = false
				break
			}
		}
		c.Check(untouched, "rejected call does not write the output buffer")

		// 2. Insufficient output capacity is rejected before any write or state
		//    change; the decoder remains fully usable afterwards.
		sized, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		smallOut := make([]int16, 100)
		for i := range smallOut {
			smallOut[i] = marker
		}
		n, recovered, callErr = sized.DecodeFEC(packets[taskCarrierIndex], smallOut)
		c.Check(callErr != nil, "undersized output returns an error")
		c.Check(errors.Is(callErr, errOutBufferTooSmall), "undersized output wraps errOutBufferTooSmall, got %v", callErr)
		c.Check(!errors.Is(callErr, ErrUnsupportedFEC), "capacity failure is not an unsupported-FEC scope error")
		c.Check(n == 0 && !recovered, "undersized call returns zero samples")
		untouched = true
		for _, sample := range smallOut {
			if sample != marker {
				untouched = false
				break
			}
		}
		c.Check(untouched, "undersized call does not write the output buffer")

		emptyOut := []int16{}
		_, _, emptyErr := sized.DecodeFEC(packets[taskCarrierIndex], emptyOut)
		c.Check(errors.Is(emptyErr, errOutBufferTooSmall), "zero-length output rejected with errOutBufferTooSmall, got %v", emptyErr)

		goodOut := make([]int16, 320)
		goodN, goodRec, goodErr := sized.DecodeFEC(packets[taskCarrierIndex], goodOut)
		c.Check(goodErr == nil && goodRec && goodN == 320, "decoder still recovers after rejected capacity calls")
		c.Check(taskNRMSE(goodOut, fecReference) <= taskReferenceRMSEMax, "history untouched by capacity rejection (NRMSE %.6f)", taskNRMSE(goodOut, fecReference))

		// 3. Scope rejections. Each case uses an independent warmed decoder so
		//    the history precondition is satisfied and the rejection is about
		//    the packet/configuration itself.
		rejectCases := []struct {
			name     string
			packet   []byte
			rate     int
			channels int
		}{
			{"CELT-only mode", taskTOCPacket(19, false, 0, 0x00, 0x01, 0x02), 16000, 1},
			{"Hybrid mode", taskTOCPacket(13, false, 0, 0x00, 0x01), 16000, 1},
			{"stereo encoded SILK", func() []byte {
				p := append([]byte(nil), packets[taskCarrierIndex]...)
				p[0] = 0x2C // config 5 (MB 20ms) | stereo flag | code 0
				return p
			}(), 16000, 1},
			{"10 ms duration", func() []byte {
				p := append([]byte(nil), packets[taskCarrierIndex]...)
				p[0] = 0x20 // config 4: MB 10 ms
				return p
			}(), 16000, 1},
			{"40 ms duration", func() []byte {
				p := append([]byte(nil), packets[taskCarrierIndex]...)
				p[0] = 0x30 // config 6: MB 40 ms
				return p
			}(), 16000, 1},
			{"60 ms duration", func() []byte {
				p := append([]byte(nil), packets[taskCarrierIndex]...)
				p[0] = 0x38 // config 7: MB 60 ms
				return p
			}(), 16000, 1},
			{"bandwidth switch to NB", func() []byte {
				p := append([]byte(nil), packets[taskCarrierIndex]...)
				p[0] = 0x08 // config 1: NB 20 ms, while history is MB
				return p
			}(), 16000, 1},
			{"code-1 two equal frames", taskTOCPacket(5, false, 1, 0x10, 0x10), 16000, 1},
			{"code-3 arbitrary frames", taskTOCPacket(5, false, 3, 0x01), 16000, 1},
			{"stereo output configuration", packets[taskCarrierIndex], 16000, 2},
			{"unsupported output rate", packets[taskCarrierIndex], 44100, 1},
		}

		for _, tc := range rejectCases {
			var decoder *Decoder
			var out []int16
			if tc.rate == 44100 {
				// NewDecoderWithOutput rejects 44.1 kHz at construction; build
				// a valid 16k decoder but exercise the rate guard via a zero
				// sample-rate decoder is not reachable through the constructor,
				// so instead verify constructor rejection directly below.
				d, constructorErr := NewDecoderWithOutput(tc.rate, tc.channels)
				c.Check(constructorErr != nil, "%s: constructor rejects %d Hz", tc.name, tc.rate)
				_ = d
				continue
			}
			decoder, _ = taskReplayPrefix(t, tc.rate, tc.channels, packets, taskWarmupPackets)
			out = make([]int16, tc.rate/50*tc.channels)
			caseN, caseRec, caseErr := decoder.DecodeFEC(tc.packet, out)
			c.Check(caseErr != nil, "%s: DecodeFEC rejects", tc.name)
			c.Check(errors.Is(caseErr, ErrUnsupportedFEC), "%s: error wraps ErrUnsupportedFEC, got %v", tc.name, caseErr)
			c.Check(caseN == 0 && !caseRec, "%s: returns zero samples/recovered=false", tc.name)
		}

		// A bandwidth-switch rejection must not advance history: the same
		// decoder still recovers the real MB carrier afterwards.
		switchDecoder, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		nbCarrier := append([]byte(nil), packets[taskCarrierIndex]...)
		nbCarrier[0] = 0x08
		switchOut := make([]int16, 320)
		_, _, switchErr := switchDecoder.DecodeFEC(nbCarrier, switchOut)
		c.Check(errors.Is(switchErr, ErrUnsupportedFEC), "bandwidth switch rejected: %v", switchErr)
		afterSwitch := make([]int16, 320)
		afterN, afterRec, afterErr := switchDecoder.DecodeFEC(packets[taskCarrierIndex], afterSwitch)
		c.Check(afterErr == nil && afterRec && afterN == 320, "history intact after bandwidth-switch rejection")
		c.Check(taskNRMSE(afterSwitch, fecReference) <= taskReferenceRMSEMax, "post-rejection recovery still matches reference")

		// 4. Structurally illegal packets are rejected by the existing packet
		//    validation before SILK parsing, with the malformed convention and
		//    NOT as an FEC scope error.
		malformedCases := []struct {
			name   string
			packet []byte
		}{
			{"empty packet", []byte{}},
			{"code-2 length overruns", []byte{0x2A, 200, 0x00}},
			{"code-3 zero frame count", []byte{0x2B, 0x00}},
			{"code-3 truncated frame count", []byte{0x2B}},
		}
		malformedDecoder, _ := taskReplayPrefix(t, 16000, 1, packets, taskWarmupPackets)
		for _, mc := range malformedCases {
			malformedOut := make([]int16, 320)
			_, _, malformedErr := malformedDecoder.DecodeFEC(mc.packet, malformedOut)
			c.Check(malformedErr != nil, "%s: rejected", mc.name)
			c.Check(errors.Is(malformedErr, errMalformedPacket) || errors.Is(malformedErr, errTooShortForTableOfContentsHeader),
				"%s: uses existing packet validation error, got %v", mc.name, malformedErr)
			c.Check(!errors.Is(malformedErr, ErrUnsupportedFEC), "%s: structural failure is not ErrUnsupportedFEC", mc.name)
		}
	})
}
