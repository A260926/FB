package astits

import (
	"bytes"
	"context"
	"errors"
	"io"
	"testing"

	"github.com/asticode/go-astits/task_support/taskcheck"
)

// This file implements an independent, byte-level transport stream reader and
// an independent replay of the scheduling spec. It deliberately does not call
// any of the production parsers so that the checks cannot share a bug.

const (
	testVideoPID  uint16 = 0x100
	testAudioPID  uint16 = 0x101
	testPMTPID    uint16 = 0x1000
	testRateA     int64  = 9_000_000  // slot = 15.04 90kHz units, non integral
	testRateB     int64  = 10_000_000 // slot = 13.536 90kHz units, non integral
	testSlotNumer int64  = 1504 * 90000
)

// rat is an exact positive rational in 90 kHz units.
type rat struct{ n, d int64 }

func slotEnd(k int64, rate int64) rat { return rat{testSlotNumer * k, rate} }
func (r rat) leInteger(x int64) bool  { return r.n <= x*r.d }

// pcrTicks27 is the exact 27 MHz tick count at the byte-10 reference point of
// packet k (1-based): bits on the wire up to the last bit of that byte,
// divided by the constant bitrate, floored.
func pcrTicks27(k int64, rate int64) int64 {
	bits := (k-1)*1504 + 11*8
	return bits * 27_000_000 / rate
}

type parsedPacket struct {
	index      int
	pid        uint16
	pusi       bool
	hasAF      bool
	hasPayload bool
	cc         uint8
	afLen      int
	hasPCR     bool
	pcrBase    int64
	pcrExt     int64
	payload    []byte
}

type parsedPES struct {
	pid       uint16
	startPkt  int
	endPkt    int
	streamID  uint8
	indicator uint8
	pts       int64
	dts       int64
	hasDTS    bool
	headerLen int
	data      []byte
}

// parseTS is the standalone 188-byte packet reader.
func parseTS(c *taskcheck.C, raw []byte) []parsedPacket {
	c.Check(len(raw)%MpegTsPacketSize == 0, "output size %d is not a multiple of 188", len(raw))
	out := make([]parsedPacket, 0, len(raw)/MpegTsPacketSize)
	for off := 0; off+MpegTsPacketSize <= len(raw); off += MpegTsPacketSize {
		p := raw[off : off+MpegTsPacketSize]
		c.Check(p[0] == syncByte, "packet at offset %d lacks sync byte", off)
		pid := uint16(p[1]&0x1f)<<8 | uint16(p[2])
		afc := p[3] & 0x30
		pp := parsedPacket{
			index:      len(out) + 1,
			pid:        pid,
			pusi:       p[1]&0x40 != 0,
			hasAF:      afc == 0x20 || afc == 0x30,
			hasPayload: afc == 0x10 || afc == 0x30,
			cc:         p[3] & 0x0f,
		}
		payloadOff := 4
		if pp.hasAF {
			pp.afLen = int(p[4])
			if pp.afLen > 0 && p[5]&0x10 != 0 {
				pp.hasPCR = true
				b := p[6:12]
				pp.pcrBase = int64(uint64(b[0])<<25 | uint64(b[1])<<17 | uint64(b[2])<<9 |
					uint64(b[3])<<1 | uint64(b[4])>>7)
				pp.pcrExt = int64((uint16(b[4]&0x01)<<8)|uint16(b[5])) & 0x1ff
			}
			payloadOff = 5 + pp.afLen
		}
		if pp.hasPayload {
			pp.payload = append([]byte(nil), p[payloadOff:]...)
		}
		out = append(out, pp)
	}
	return out
}

func decodePTS5(b []byte) int64 {
	return int64(uint64(b[0]>>1&0x7)<<30 | uint64(b[1])<<22 | uint64(b[2]>>1&0x7f)<<15 |
		uint64(b[3])<<7 | uint64(b[4]>>1&0x7f))
}

// reassemblePES walks payload packets per ES PID and rebuilds every PES using
// PUSI boundaries only (video PES packet lengths are serialized as zero).
func reassemblePES(c *taskcheck.C, pkts []parsedPacket, esPIDs map[uint16]bool) []parsedPES {
	var got []parsedPES
	var cur *parsedPES
	var body bytes.Buffer
	flush := func(lastPkt int) {
		if cur == nil {
			return
		}
		cur.endPkt = lastPkt
		cur.data = append([]byte(nil), body.Bytes()[cur.headerLen:]...)
		got = append(got, *cur)
		cur = nil
		body.Reset()
	}
	for _, p := range pkts {
		if !esPIDs[p.pid] || !p.hasPayload {
			continue
		}
		if p.pusi {
			flush(p.index - 1)
			c.Check(len(p.payload) >= 9 && p.payload[0] == 0 && p.payload[1] == 0 && p.payload[2] == 1,
				"PES on pid %d packet %d lacks start code", p.pid, p.index)
			hdl := int(p.payload[8])
			cur = &parsedPES{
				pid:       p.pid,
				startPkt:  p.index,
				streamID:  p.payload[3],
				indicator: p.payload[7] >> 6 & 0x3,
				headerLen: 9 + hdl,
			}
			body.Write(p.payload)
			if cur.indicator == PTSDTSIndicatorOnlyPTS || cur.indicator == PTSDTSIndicatorBothPresent {
				cur.pts = decodePTS5(p.payload[9:14])
			}
			if cur.indicator == PTSDTSIndicatorBothPresent {
				cur.hasDTS = true
				cur.dts = decodePTS5(p.payload[14:19])
			}
		} else {
			c.Check(cur != nil && cur.pid == p.pid, "continuation packet %d has no PES in flight", p.index)
			body.Write(p.payload)
		}
	}
	flush(len(pkts))
	return got
}

type specPES struct {
	pid  uint16
	pts  int64
	dts  int64
	data []byte
}

func makePayload(pid uint16, idx, size int) []byte {
	b := make([]byte, size)
	for i := range b {
		b[i] = byte(pid) ^ byte(idx) ^ byte(i*7)
	}
	return b
}

func newBatchMuxer(w io.Writer) *Muxer {
	m := NewMuxer(context.Background(), w)
	if err := m.AddElementaryStream(PMTElementaryStream{
		ElementaryPID: testVideoPID, StreamType: StreamTypeH264Video,
	}); err != nil {
		panic(err)
	}
	if err := m.AddElementaryStream(PMTElementaryStream{
		ElementaryPID: testAudioPID, StreamType: StreamTypeAACAudio,
	}); err != nil {
		panic(err)
	}
	m.SetPCRPID(testVideoPID)
	return m
}

func batchInput(specs []specPES) []ScheduledPES {
	out := make([]ScheduledPES, len(specs))
	for i, s := range specs {
		out[i] = ScheduledPES{PID: s.pid, PTS: s.pts, DTS: s.dts, Data: s.data}
	}
	return out
}

// replayTrack is the independent per-PID ES buffer model.
type replayTrack struct {
	pid        uint16
	capacity   int
	occ        int
	queue      []specPES
	arrived    int
	decoded    int
	peakPreDec int
}

func replayBuffer(c *taskcheck.C, pkts []parsedPacket, specs []specPES, caps map[uint16]int, rate int64) map[uint16]*replayTrack {
	tracks := map[uint16]*replayTrack{}
	for pid, cap := range caps {
		tracks[pid] = &replayTrack{pid: pid, capacity: cap}
	}
	for _, s := range specs {
		tracks[s.pid].queue = append(tracks[s.pid].queue, s)
	}
	for _, p := range pkts {
		t, ok := tracks[p.pid]
		if ok && p.hasPayload {
			es := len(p.payload)
			if p.pusi {
				es -= 9 + int(p.payload[8])
			}
			c.Check(es > 0, "media packet %d carries no ES byte", p.index)
			t.occ += es
			t.arrived += es
		}
		// Arrival first, then every decode event due at this slot end.
		tm := slotEnd(int64(p.index), rate)
		for _, t := range tracks {
			if t.peakPreDec < t.occ {
				t.peakPreDec = t.occ
			}
			c.Check(t.occ <= t.capacity, "pid %d buffer %d exceeds capacity %d at slot %d",
				t.pid, t.occ, t.capacity, p.index)
			for t.decoded < len(t.queue) && int64(t.queue[t.decoded].dts)*tm.d <= tm.n {
				need := len(t.queue[t.decoded].data)
				c.Check(t.arrived >= t.decodedTotal()+need,
					"pid %d PES %d decoded at slot %d before full arrival", t.pid, t.decoded, p.index)
				t.occ -= need
				t.decoded++
			}
		}
	}
	return tracks
}

func (t *replayTrack) decodedTotal() int {
	n := 0
	for i := 0; i < t.decoded; i++ {
		n += len(t.queue[i].data)
	}
	return n
}

func checkContinuity(c *taskcheck.C, pkts []parsedPacket) {
	last := map[uint16]uint8{}
	seen := map[uint16]bool{}
	for _, p := range pkts {
		if p.pid == PIDNull {
			continue
		}
		prev, ok := last[p.pid]
		if p.hasPayload {
			if !ok {
				c.Check(p.cc == 0, "pid %d first payload CC is %d", p.pid, p.cc)
			} else {
				c.Check(p.cc == (prev+1)&0xf, "pid %d payload CC discontinuity at packet %d", p.pid, p.index)
			}
			last[p.pid] = p.cc
			seen[p.pid] = true
		} else if p.hasAF && ok {
			c.Check(p.cc == prev, "adaptation-only packet %d changed CC on pid %d", p.index, p.pid)
		}
	}
	c.Check(len(seen) >= 3, "expected PAT, PMT and media PIDs, saw %d", len(seen))
}

func checkPCR(c *taskcheck.C, pkts []parsedPacket, rate, pcrPeriod int64) (firstMedia, firstPCR int) {
	var pcrSlots []int
	firstMedia = -1
	firstPCR = -1
	for _, p := range pkts {
		if (p.pid == testVideoPID || p.pid == testAudioPID) && p.hasPayload && firstMedia < 0 {
			firstMedia = p.index
		}
		if p.hasPCR {
			if firstPCR < 0 {
				firstPCR = p.index
			}
			c.Check(p.pid == testVideoPID, "PCR on unexpected pid %d", p.pid)
			c.Check(!p.hasPayload, "PCR must be adaptation-only")
			want := pcrTicks27(int64(p.index), rate)
			got := p.pcrBase*300 + p.pcrExt
			c.Check(got == want, "PCR at packet %d = %d ticks, want %d", p.index, got, want)
			pcrSlots = append(pcrSlots, p.index)
		}
	}
	c.Check(firstPCR >= 0 && firstMedia >= 0 && firstPCR < firstMedia,
		"first PCR packet %d must precede first media packet %d", firstPCR, firstMedia)
	// Periodicity applies between established PCRs; the first interval only
	// establishes the clock after the opening PAT/PMT burst.
	for i := 2; i < len(pcrSlots); i++ {
		diffBits := testSlotNumer * int64(pcrSlots[i]-pcrSlots[i-1])
		c.Check(diffBits <= pcrPeriod*rate+testSlotNumer && diffBits >= pcrPeriod*rate-testSlotNumer,
			"PCR period error exceeds one slot between packets %d and %d", pcrSlots[i-1], pcrSlots[i])
	}
	return
}

func checkPSI(c *taskcheck.C, pkts []parsedPacket, rate, psiPeriod int64) (patSlots []int) {
	var pmtSlots []int
	for _, p := range pkts {
		switch p.pid {
		case PIDPAT:
			c.Check(p.pusi && p.hasPayload && p.payload[0] == 0 && p.payload[1] == 0x00,
				"PAT packet %d malformed", p.index)
			// payload layout: pointer, table id, section length, tsid,
			// version/section bytes, then program number at [9:11] and PID at [11:13]
			pmtPID := uint16(p.payload[11]&0x1f)<<8 | uint16(p.payload[12])
			c.Check(pmtPID == testPMTPID, "PAT advertises pmt pid %d", pmtPID)
			patSlots = append(patSlots, p.index)
		case testPMTPID:
			c.Check(p.pusi && p.hasPayload && p.payload[0] == 0 && p.payload[1] == 0x02,
				"PMT packet %d malformed", p.index)
			// PCR PID follows the section/version/section-number bytes.
			pcrPID := uint16(p.payload[9]&0x1f)<<8 | uint16(p.payload[10])
			c.Check(pcrPID == testVideoPID, "PMT PCR pid is %d", pcrPID)
			pmtSlots = append(pmtSlots, p.index)
		}
	}
	c.Check(len(patSlots) >= 1 && len(patSlots) == len(pmtSlots), "PAT/PMT burst counts differ")
	for i, s := range patSlots {
		// PAT and PMT are the two packets of one burst.
		c.Check(i < len(pmtSlots) && pmtSlots[i] == s+1, "PAT at %d not followed by PMT at %d", s, s+1)
		if i == 0 {
			continue
		}
		diffBits := testSlotNumer * int64(s-patSlots[i-1])
		c.Check(diffBits <= psiPeriod*rate+testSlotNumer && diffBits >= psiPeriod*rate-testSlotNumer,
			"PSI period error exceeds one slot between bursts ending at packets %d and %d", patSlots[i-1], s)
	}
	return
}

// ---------------------------------------------------------------------------
// TestScheduleClock: rational packet-slot clock, PCR, PSI timing and cutoff.
// ---------------------------------------------------------------------------

func TestScheduleClock(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		clockSmallScenario(c)
		clockRetransmitScenario(c)
		clockWrapScenario(c)
	})
}

func clockSmallScenario(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	specs := []specPES{
		{testVideoPID, 1000, 1000, makePayload(testVideoPID, 0, 100)},
		{testAudioPID, 2000, 1900, makePayload(testAudioPID, 0, 50)},
	}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         2000,
	})
	c.Check(err == nil, "small batch failed: %v", err)
	pkts := parseTS(c, buf.Bytes())
	c.Check(len(pkts) == 127, "small batch packet count = %d, want 127", len(pkts))

	// Hand-computed slot layout.
	c.Check(pkts[0].pid == PIDPAT && pkts[1].pid == testPMTPID, "first packets are not PAT/PMT")
	c.Check(pkts[2].hasPCR && !pkts[2].hasPayload, "packet 3 is not an adaptation-only PCR")
	c.Check(pkts[3].pid == testVideoPID && pkts[3].pusi, "packet 4 is not the video PES start")
	c.Check(pkts[4].pid == testAudioPID && pkts[4].pusi, "packet 5 is not the audio PES start")
	for k := 5; k < len(pkts); k++ {
		c.Check(pkts[k].pid == PIDNull, "packet %d is not null padding", k+1)
	}
	last := slotEnd(int64(len(pkts)), testRateA)
	c.Check(last.leInteger(2000), "last slot %d/%d exceeds end time", last.n, last.d)

	got := reassemblePES(c, pkts, map[uint16]bool{testVideoPID: true, testAudioPID: true})
	c.Check(len(got) == 2, "reassembled %d PES, want 2", len(got))
	c.Check(bytes.Equal(got[0].data, specs[0].data) && got[0].pid == testVideoPID, "video payload identity mismatch")
	c.Check(bytes.Equal(got[1].data, specs[1].data) && got[1].pid == testAudioPID, "audio payload identity mismatch")
	c.Check(got[0].indicator == PTSDTSIndicatorOnlyPTS && got[0].pts == 1000 && !got[0].hasDTS, "video PTS header wrong")
	c.Check(got[1].indicator == PTSDTSIndicatorBothPresent && got[1].pts == 2000 && got[1].hasDTS && got[1].dts == 1900,
		"audio PTS/DTS header wrong")

	checkContinuity(c, pkts)
	checkPCR(c, pkts, testRateA, 9000)
	tracks := replayBuffer(c, pkts, specs, map[uint16]int{testVideoPID: 1024, testAudioPID: 1024}, testRateA)
	for pid, t := range tracks {
		c.Check(t.decoded == len(t.queue) && t.occ == 0, "pid %d not fully decoded", pid)
	}
}

func clockRetransmitScenario(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	specs := []specPES{
		{testVideoPID, 500, 500, makePayload(testVideoPID, 0, 300)},
		{testAudioPID, 700, 650, makePayload(testAudioPID, 0, 60)},
	}
	const pcrPeriod, psiPeriod int64 = 200, 300
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateB,
		BufferSizes:          map[uint16]int{testVideoPID: 4096, testAudioPID: 4096},
		PCRPeriod90kHz:       pcrPeriod,
		PSIPeriod90kHz:       psiPeriod,
		EndTime90kHz:         3000,
	})
	c.Check(err == nil, "retransmit batch failed: %v", err)
	pkts := parseTS(c, buf.Bytes())
	patSlots := checkPSI(c, pkts, testRateB, psiPeriod)
	firstMedia, firstPCR := checkPCR(c, pkts, testRateB, pcrPeriod)
	c.Check(firstMedia > firstPCR, "PCR %d does not precede media %d", firstPCR, firstMedia)
	c.Check(len(patSlots) >= 2, "expected a retransmitted PSI burst, got %d PATs", len(patSlots))

	// Every PAT burst is immediately followed by a PMT packet.
	for _, s := range patSlots {
		c.Check(pkts[s].pid == testPMTPID, "PAT at %d is not followed by PMT", s)
	}

	// Naive media-only clocking cannot reproduce the PCR values: null and PSI
	// slots consume transmission time too.
	mediaBeforeFirstPCR := 0
	for _, p := range pkts[:firstPCR] {
		if p.hasPayload && p.pid != PIDPAT && p.pid != testPMTPID {
			mediaBeforeFirstPCR++
		}
	}
	naive := pcrTicks27(int64(mediaBeforeFirstPCR+1), testRateB)
	real := pcrTicks27(int64(firstPCR), testRateB)
	c.Check(naive != real, "media-only clock unexpectedly matches the real PCR (%d)", real)

	got := reassemblePES(c, pkts, map[uint16]bool{testVideoPID: true, testAudioPID: true})
	c.Check(len(got) == 2 && bytes.Equal(got[0].data, specs[0].data) && bytes.Equal(got[1].data, specs[1].data),
		"retransmit scenario payload mismatch")
	checkContinuity(c, pkts)
	replayBuffer(c, pkts, specs, map[uint16]int{testVideoPID: 4096, testAudioPID: 4096}, testRateB)
}

func clockWrapScenario(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	const wrap = int64(1) << 33
	// Unwrapped timestamps exceed 33 bits while the decode schedule stays in
	// the first few slots. Serialization must reduce both fields mod 2^33.
	specs := []specPES{
		{testVideoPID, wrap + 54321, 54231, makePayload(testVideoPID, 0, 40)},
		{testAudioPID, wrap + 1234, 1000, makePayload(testAudioPID, 1, 24)},
	}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         60000,
	})
	c.Check(err == nil, "wrap batch failed: %v", err)
	pkts := parseTS(c, buf.Bytes())
	got := reassemblePES(c, pkts, map[uint16]bool{testVideoPID: true, testAudioPID: true})
	c.Check(len(got) == 2, "wrap scenario reassembled %d PES", len(got))
	byPID := map[uint16]parsedPES{}
	for _, g := range got {
		byPID[g.pid] = g
	}
	v, a := byPID[testVideoPID], byPID[testAudioPID]
	c.Check(v.pts == 54321 && v.hasDTS && v.dts == 54231, "33-bit video wrap wrong: pts=%d dts=%d", v.pts, v.dts)
	c.Check(a.pts == 1234 && a.hasDTS && a.dts == 1000, "33-bit audio wrap wrong: pts=%d dts=%d", a.pts, a.dts)

	// The default-DTS path and both timestamp fields share this reduction;
	// check the 33-bit modulus directly to avoid a wall-clock-long run.
	c.Check(wrapScheduleClock(wrap+777) == 777, "33-bit wrap reduction wrong")
	c.Check(wrapScheduleClock(0) == 0 && wrapScheduleClock(wrap-1) == wrap-1, "boundary wrap wrong")
}

// ---------------------------------------------------------------------------
// TestScheduleBuffer: ES byte accounting, blocking and decode-driven release.
// ---------------------------------------------------------------------------

func TestScheduleBuffer(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		bufferWaitScenario(c)
		interleaveScenario(c)
	})
}

func bufferWaitScenario(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	// Capacity holds exactly one video PES. V1 is the earliest remaining head
	// but blocked; the later-DTS audio PES is feasible and must go first.
	specs := []specPES{
		{testVideoPID, 300, 300, makePayload(testVideoPID, 0, 170)},
		{testVideoPID, 350, 350, makePayload(testVideoPID, 1, 170)},
		{testAudioPID, 400, 400, makePayload(testAudioPID, 0, 10)},
	}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 170, testAudioPID: 64},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         1000,
	})
	c.Check(err == nil, "buffer wait batch failed: %v", err)
	pkts := parseTS(c, buf.Bytes())
	c.Check(len(pkts) == 27, "buffer wait packet count = %d, want 27", len(pkts))

	// k1 PAT, k2 PMT, k3 PCR, k4 video V0, k5 audio (buffer rule overrides the
	// earlier DTS of blocked V1), k6..k20 nulls, k20 decodes V0, k21 V1, ...
	c.Check(pkts[3].pid == testVideoPID && pkts[3].pusi, "slot 4 should start V0")
	c.Check(pkts[4].pid == testAudioPID && pkts[4].pusi, "feasible audio PES must preempt blocked video head")
	for k := 5; k < 20; k++ {
		c.Check(pkts[k].pid == PIDNull, "slot %d should be null while video buffer is full", k+1)
	}
	c.Check(pkts[20].pid == testVideoPID && pkts[20].pusi, "V1 should be sent at slot 21, got pid %d", pkts[20].pid)

	// Counterexample against whole-PES global DTS ordering: an audio packet
	// leaves before every video PES packet is on the wire.
	c.Check(pkts[4].index < pkts[20].index, "per-packet rule did not diverge from atomic PES ordering")

	tracks := replayBuffer(c, pkts, specs, map[uint16]int{testVideoPID: 170, testAudioPID: 64}, testRateA)
	vt := tracks[testVideoPID]
	c.Check(vt.peakPreDec == 170, "video peak occupancy %d, want 170 (PES headers not counted)", vt.peakPreDec)
	c.Check(vt.decoded == 2 && vt.occ == 0, "video track did not drain")
	c.Check(tracks[testAudioPID].decoded == 1, "audio track did not drain")

	// Counterexample against decoding before arrival: at slot 20 V0's bytes are
	// still counted after arrival and only released by the due decode event.
	var slot20VideoOcc int
	occ := 0
	for _, p := range pkts[:20] {
		if p.pid == testVideoPID && p.hasPayload {
			es := len(p.payload)
			if p.pusi {
				es -= 9 + int(p.payload[8])
			}
			occ += es
		}
	}
	slot20VideoOcc = occ
	c.Check(slot20VideoOcc == 170, "pre-decode occupancy at slot 20 is %d, want 170", slot20VideoOcc)

	got := reassemblePES(c, pkts, map[uint16]bool{testVideoPID: true, testAudioPID: true})
	c.Check(len(got) == 3, "reassembled %d PES in buffer scenario", len(got))
	for i, g := range got {
		var want specPES
		for _, s := range specs {
			if s.pid == g.pid && s.pts == g.pts {
				want = s
			}
		}
		c.Check(bytes.Equal(g.data, want.data), "PES %d payload mismatch on pid %d", i, g.pid)
	}
	checkContinuity(c, pkts)
}

func interleaveScenario(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	specs := []specPES{
		{testVideoPID, 100, 100, makePayload(testVideoPID, 0, 10)},
		{testAudioPID, 50, 50, makePayload(testAudioPID, 0, 10)},
		{testAudioPID, 120, 120, makePayload(testAudioPID, 1, 10)},
		{testVideoPID, 120, 120, makePayload(testVideoPID, 1, 10)},
		{testAudioPID, 300, 300, makePayload(testAudioPID, 2, 10)},
		{testVideoPID, 250, 250, makePayload(testVideoPID, 2, 10)},
	}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateB,
		BufferSizes:          map[uint16]int{testVideoPID: 4096, testAudioPID: 4096},
		PCRPeriod90kHz:       100000,
		PSIPeriod90kHz:       100000,
		EndTime90kHz:         312,
	})
	c.Check(err == nil, "interleave batch failed: %v", err)
	pkts := parseTS(c, buf.Bytes())

	// Slots 1..3 are PAT, PMT, PCR; then strict head-DTS order, ties by PID.
	wantOrder := []uint16{testAudioPID, testVideoPID, testVideoPID, testAudioPID, testVideoPID, testAudioPID}
	for i, want := range wantOrder {
		c.Check(pkts[3+i].pid == want && pkts[3+i].pusi, "media slot %d pid = %d, want %d", i+4, pkts[3+i].pid, want)
	}
	// The tied DTS 120 pair resolves to the smaller PID first.
	c.Check(pkts[5].pid == testVideoPID && pkts[6].pid == testAudioPID, "DTS tie was not broken by PID")

	last := slotEnd(int64(len(pkts)), testRateB)
	c.Check(last.leInteger(312), "interleave last slot exceeds end time")
	tracks := replayBuffer(c, pkts, specs, map[uint16]int{testVideoPID: 4096, testAudioPID: 4096}, testRateB)
	for pid, t := range tracks {
		c.Check(t.decoded == len(t.queue) && t.occ == 0, "pid %d not fully decoded", pid)
	}
	got := reassemblePES(c, pkts, map[uint16]bool{testVideoPID: true, testAudioPID: true})
	c.Check(len(got) == 6, "interleave reassembled %d PES", len(got))
	var perPID map[uint16]int
	perPID = map[uint16]int{}
	for _, g := range got {
		perPID[g.pid]++
		c.Check(!g.hasDTS, "default-DTS PES on pid %d serialized an explicit DTS", g.pid)
	}
	c.Check(perPID[testVideoPID] == 3 && perPID[testAudioPID] == 3, "per-track PES counts wrong")

	// Explicit per-track ordering: the reassembled PES of every PID must match
	// the input sequence, packet indices increasing and timestamps strictly
	// increasing (DTS is only present when it differs from the PTS).
	inputByPID := map[uint16][]specPES{}
	for _, s := range specs {
		inputByPID[s.pid] = append(inputByPID[s.pid], s)
	}
	gotByPID := map[uint16][]parsedPES{}
	for _, g := range got {
		gotByPID[g.pid] = append(gotByPID[g.pid], g)
	}
	for _, pid := range []uint16{testVideoPID, testAudioPID} {
		want := inputByPID[pid]
		have := gotByPID[pid]
		c.Check(len(have) == len(want), "pid %d reassembled count = %d, want %d", pid, len(have), len(want))
		prevPkt := 0
		for i := 0; i < len(have) && i < len(want); i++ {
			c.Check(have[i].startPkt > prevPkt, "pid %d PES %d not in packet order", pid, i)
			c.Check(have[i].pts == want[i].pts, "pid %d PES %d PTS = %d, want %d", pid, i, have[i].pts, want[i].pts)
			if have[i].hasDTS {
				c.Check(have[i].dts == want[i].dts, "pid %d PES %d DTS = %d, want %d", pid, i, have[i].dts, want[i].dts)
			}
			if i > 0 {
				c.Check(have[i].pts > have[i-1].pts, "pid %d PTS not strictly increasing", pid)
			}
			prevPkt = have[i].startPkt
		}
	}
	checkContinuity(c, pkts)
}

// ---------------------------------------------------------------------------
// TestScheduleFailures: deterministic error locations and write failures.
// ---------------------------------------------------------------------------

type failWriter struct {
	buf       bytes.Buffer
	failAfter int
	err       error
}

func (w *failWriter) Write(p []byte) (int, error) {
	if w.buf.Len()+len(p) > w.failAfter {
		return 0, w.err
	}
	return w.buf.Write(p)
}

func TestScheduleFailures(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		failureUndelivered(c)
		failureTooLarge(c)
		failureDeadline(c)
		failurePCRCrowdsSlot(c)
		failureWriter(c)
		failureValidation(c)
	})
}

func asScheduleError(c *taskcheck.C, err error) *ScheduleError {
	c.Check(err != nil, "expected scheduling error")
	var se *ScheduleError
	c.Check(errors.As(err, &se), "error %v is not a ScheduleError", err)
	if se == nil {
		c.Check(false, "cannot continue without ScheduleError")
		return &ScheduleError{}
	}
	return se
}

func failureUndelivered(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	specs := []specPES{{testVideoPID, 50, 50, makePayload(testVideoPID, 0, 1000)}}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 4096, testAudioPID: 4096},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         100000,
	})
	se := asScheduleError(c, err)
	c.Check(se.Kind == ScheduleErrorUndelivered, "undelivered kind = %d", se.Kind)
	c.Check(se.PID == testVideoPID && se.PESIndex == 0, "undelivered locator = pid %d index %d", se.PID, se.PESIndex)
	want := slotEnd(4, testRateA) // first media slot end: DTS 50 is already due
	c.Check(se.Time.Num == want.n && se.Time.Den == want.d, "undelivered time = %d/%d, want %d/%d",
		se.Time.Num, se.Time.Den, want.n, want.d)
}

func failureTooLarge(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	specs := []specPES{{testVideoPID, 900, 900, makePayload(testVideoPID, 0, 101)}}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 100, testAudioPID: 100},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         100000,
	})
	se := asScheduleError(c, err)
	c.Check(se.Kind == ScheduleErrorPESTooLarge && se.PID == testVideoPID && se.PESIndex == 0,
		"too-large locator wrong: %+v", se)
	c.Check(buf.Len() == 0, "too-large validation wrote %d bytes", buf.Len())
}

func failureDeadline(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	specs := []specPES{
		{testVideoPID, 1000, 1000, makePayload(testVideoPID, 0, 100)},
		{testAudioPID, 2000, 1900, makePayload(testAudioPID, 0, 50)},
	}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         100,
	})
	se := asScheduleError(c, err)
	c.Check(se.Kind == ScheduleErrorDeadline, "deadline kind = %d", se.Kind)
	c.Check(se.PID == testVideoPID && se.PESIndex == 0, "deadline locator = pid %d index %d", se.PID, se.PESIndex)
	pkts := parseTS(c, buf.Bytes())
	c.Check(len(pkts) == 6, "deadline run emitted %d packets", len(pkts))
	next := slotEnd(int64(len(pkts)+1), testRateA)
	c.Check(!next.leInteger(100), "deadline reported although slot %d still fits", len(pkts)+1)
}

func failurePCRCrowdsSlot(c *taskcheck.C) {
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	// A 400-byte PES needs three media slots (170, 170 and 60 ES bytes). The
	// second PCR (period 80) is due exactly on the last media slot 6 and takes
	// it; slot 7 already exceeds the end time 100, so the PES cannot finish.
	specs := []specPES{{testVideoPID, 100000, 100000, makePayload(testVideoPID, 0, 400)}}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 4096, testAudioPID: 4096},
		PCRPeriod90kHz:       80,
		PSIPeriod90kHz:       100000,
		EndTime90kHz:         100,
	})
	se := asScheduleError(c, err)
	c.Check(se.Kind == ScheduleErrorDeadline && se.PID == testVideoPID && se.PESIndex == 0,
		"PCR crowding locator wrong: %+v", se)
	pkts := parseTS(c, buf.Bytes())
	c.Check(len(pkts) == 6, "PCR crowding emitted %d packets, want 6", len(pkts))
	c.Check(pkts[5].hasPCR && !pkts[5].hasPayload, "last emitted packet is not the crowding PCR")
	c.Check(pkts[3].pid == testVideoPID && pkts[3].pusi, "PES should start at slot 4")
	c.Check(pkts[4].pid == testVideoPID && !pkts[4].pusi, "slot 5 should carry the second PES fragment")
}

func failureWriter(c *taskcheck.C) {
	sentinel := errors.New("synthetic write failure")
	fw := &failWriter{failAfter: 2 * MpegTsPacketSize, err: sentinel}
	m := newBatchMuxer(fw)
	specs := []specPES{{testVideoPID, 1000, 1000, makePayload(testVideoPID, 0, 40)}}
	err := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         2000,
	})
	c.Check(errors.Is(err, sentinel), "writer error %v is not the sentinel", err)
	c.Check(fw.buf.Len() == 2*MpegTsPacketSize, "no rollback expectation: kept %d bytes", fw.buf.Len())

	// The batch state is dead after a write failure: no second batch allowed.
	errAgain := m.WriteDataBatch(batchInput(specs), WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         2000,
	})
	c.Check(errAgain != nil, "muxer accepted a second batch after failure")
}

func failureValidation(c *taskcheck.C) {
	base := func() ([]ScheduledPES, WriteBatchOptions) {
		specs := []specPES{{testVideoPID, 100, 100, makePayload(testVideoPID, 0, 20)}}
		in := batchInput(specs)
		opts := WriteBatchOptions{
			BitrateBitsPerSecond: testRateA,
			BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
			PCRPeriod90kHz:       9000,
			PSIPeriod90kHz:       90000,
			EndTime90kHz:         2000,
		}
		return in, opts
	}

	run := func(mut func(*[]ScheduledPES, *WriteBatchOptions)) error {
		var buf bytes.Buffer
		m := newBatchMuxer(&buf)
		in, opts := base()
		mut(&in, &opts)
		return m.WriteDataBatch(in, opts)
	}

	c.Check(run(func(_ *[]ScheduledPES, o *WriteBatchOptions) { o.BitrateBitsPerSecond = 0 }) != nil, "zero bitrate accepted")
	c.Check(run(func(_ *[]ScheduledPES, o *WriteBatchOptions) { o.PCRPeriod90kHz = 0 }) != nil, "zero PCR period accepted")
	c.Check(run(func(_ *[]ScheduledPES, o *WriteBatchOptions) { o.PSIPeriod90kHz = -1 }) != nil, "negative PSI period accepted")
	c.Check(run(func(_ *[]ScheduledPES, o *WriteBatchOptions) { o.BufferSizes = map[uint16]int{testAudioPID: 1024} }) != nil, "missing buffer size accepted")
	c.Check(run(func(_ *[]ScheduledPES, o *WriteBatchOptions) { o.BufferSizes[testVideoPID] = 0 }) != nil, "zero capacity accepted")
	c.Check(run(func(in *[]ScheduledPES, _ *WriteBatchOptions) { (*in)[0].Data = nil }) != nil, "empty payload accepted")
	c.Check(run(func(in *[]ScheduledPES, _ *WriteBatchOptions) {
		*in = append(*in, ScheduledPES{PID: testVideoPID, PTS: 90, DTS: 90, Data: makePayload(testVideoPID, 1, 10)})
	}) != nil, "non increasing DTS accepted")
	c.Check(run(func(in *[]ScheduledPES, _ *WriteBatchOptions) { (*in)[0].PID = 0x200 }) != nil, "unknown PID accepted")

	// An empty batch on a fresh muxer writes nothing and succeeds.
	var buf bytes.Buffer
	m := newBatchMuxer(&buf)
	c.Check(m.WriteDataBatch(nil, WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         2000,
	}) == nil, "empty batch rejected")
	c.Check(buf.Len() == 0, "empty batch wrote %d bytes", buf.Len())

	// The batch entry point is single-use even on success.
	c.Check(m.WriteDataBatch(nil, WriteBatchOptions{
		BitrateBitsPerSecond: testRateA,
		BufferSizes:          map[uint16]int{testVideoPID: 1024, testAudioPID: 1024},
		PCRPeriod90kHz:       9000,
		PSIPeriod90kHz:       90000,
		EndTime90kHz:         2000,
	}) != nil, "second batch on same muxer accepted")
}
