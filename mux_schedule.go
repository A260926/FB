package astits

import (
	"errors"
	"fmt"
	"sort"
)

// ScheduleDTSFromPTS marks a ScheduledPES.DTS as absent: the PTS is used as
// the decode timestamp.
const ScheduleDTSFromPTS int64 = -1

// ScheduledPES is one elementary stream PES handed to WriteDataBatch.
//
// PTS and DTS are unwrapped 90 kHz clock integers. DTS may be set to
// ScheduleDTSFromPTS, in which case the decode time defaults to the PTS.
// Timestamps are only reduced modulo 2^33 when the PES header is serialized.
type ScheduledPES struct {
	PID  uint16
	PTS  int64
	DTS  int64
	Data []byte
}

// WriteBatchOptions configures a single WriteDataBatch run.
//
// BitrateBitsPerSecond is the constant muxer output rate. BufferSizes maps
// every referenced elementary PID to its ES byte buffer capacity. PCR and
// PSI periods, as well as EndTime, are expressed in 90 kHz clock units.
// Only complete 188-byte packet slots whose end time is not later than
// EndTime are emitted.
type WriteBatchOptions struct {
	BitrateBitsPerSecond int64
	BufferSizes          map[uint16]int
	PCRPeriod90kHz       int64
	PSIPeriod90kHz       int64
	EndTime90kHz         int64
}

// ScheduleErrorKind classifies a deterministic scheduling failure.
type ScheduleErrorKind int

const (
	// ScheduleErrorPESTooLarge reports a single PES bigger than its track buffer.
	ScheduleErrorPESTooLarge ScheduleErrorKind = iota + 1
	// ScheduleErrorUndelivered reports a PES whose DTS is due before its last
	// ES byte has arrived.
	ScheduleErrorUndelivered
	// ScheduleErrorDeadline reports work that cannot be emitted before EndTime.
	ScheduleErrorDeadline
)

// ScheduleTime is a point on the 90 kHz clock kept as an exact rational:
// its value is Num/Den 90 kHz units. Den is always strictly positive.
type ScheduleTime struct {
	Num int64
	Den int64
}

// Integer reports the floor of the rational clock value.
func (t ScheduleTime) Integer() int64 {
	return t.Num / t.Den
}

// ScheduleError locates a scheduling failure on a specific PES and clock
// instant. PESIndex is the zero-based ordinal of the PES on its PID.
type ScheduleError struct {
	Kind     ScheduleErrorKind
	PID      uint16
	PESIndex int
	Time     ScheduleTime
}

func (e *ScheduleError) Error() string {
	switch e.Kind {
	case ScheduleErrorPESTooLarge:
		return fmt.Sprintf("astits: scheduled PES pid=%d index=%d is larger than its ES buffer", e.PID, e.PESIndex)
	case ScheduleErrorUndelivered:
		return fmt.Sprintf("astits: scheduled PES pid=%d index=%d is not fully delivered at time %d/%d (90kHz)", e.PID, e.PESIndex, e.Time.Num, e.Time.Den)
	case ScheduleErrorDeadline:
		return fmt.Sprintf("astits: scheduled PES pid=%d index=%d cannot be sent before the end time %d (90kHz)", e.PID, e.PESIndex, e.Time.Num/e.Time.Den)
	default:
		return "astits: scheduling failure"
	}
}

// scheduledItem is a validated ScheduledPES with its prebuilt PES header.
type scheduledItem struct {
	pid         uint16
	index       int
	pts, dts    int64
	data        []byte
	header      *PESHeader
	headerTotal int // fixed PES header (6 bytes) plus optional header bytes
}

// scheduleTrack is the per-PID transmission, buffer and decode state.
type scheduleTrack struct {
	pid      uint16
	capacity int
	occ      int // ES bytes arrived but not yet decoded
	items    []*scheduledItem

	sendHead int // first PES not fully transmitted
	decHead  int // first PES not yet decoded
	sent     int // ES bytes already transmitted for items[sendHead]

	lastDTS int64
}

func (t *scheduleTrack) allDecoded() bool {
	return t.decHead == len(t.items)
}

// arrived reports whether PES item idx has had all of its ES bytes sent.
func (t *scheduleTrack) arrived(idx int) bool {
	if idx < t.sendHead {
		return true
	}
	if idx > t.sendHead {
		return false
	}
	return t.sent == len(t.items[idx].data)
}

// batchScheduler drives one deterministic packet-slot clock.
type batchScheduler struct {
	m    *Muxer
	opts WriteBatchOptions

	tracks      map[uint32]*scheduleTrack
	orderedPIDs []uint16

	packets         int64 // already emitted 188-byte slots
	nextPCRDeadline int64
	nextPSIDeadline int64
	pcrEstablished  bool
	psiBurst        int  // 0: idle, 1: PAT is next, 2: PMT is next
	firstTablesSent bool // the opening PAT/PMT burst must precede the first PCR
}

const (
	// pcrReferenceByte is the zero-based byte offset of the adaptation field
	// byte carrying the last bit of PCR_base (ISO 13818-1 t(i) reference).
	pcrReferenceByte = 10
	schedulePCRWrap  = int64(1) << 33
)

// WriteDataBatch muxes one batch of per-track ordered PES onto a constant
// bitrate transport stream. The muxer must be freshly created and the method
// may be called at most once on it. The packet-at-a-time PES/TS writers of
// the muxer are reused; WriteData keeps its original, unrelated behavior.
func (m *Muxer) WriteDataBatch(pesList []ScheduledPES, opts WriteBatchOptions) error {
	if m.batchDone {
		return errors.New("astits: WriteDataBatch can only be used once per Muxer")
	}
	s := &batchScheduler{
		m:               m,
		opts:            opts,
		tracks:          map[uint32]*scheduleTrack{},
		nextPCRDeadline: 0,
		// The opening PAT/PMT burst is emitted unconditionally; the first
		// periodic retransmit is one PSI period after time zero.
		nextPSIDeadline: opts.PSIPeriod90kHz,
	}
	if err := s.validate(pesList); err != nil {
		return err
	}
	m.batchDone = true
	if len(pesList) == 0 {
		return nil
	}
	return s.run()
}

func (s *batchScheduler) validate(pesList []ScheduledPES) error {
	if s.opts.BitrateBitsPerSecond <= 0 {
		return errors.New("astits: batch bitrate must be positive")
	}
	if s.opts.PCRPeriod90kHz <= 0 || s.opts.PSIPeriod90kHz <= 0 {
		return errors.New("astits: batch PCR and PSI periods must be positive")
	}
	if s.opts.EndTime90kHz < 0 {
		return errors.New("astits: batch end time must not be negative")
	}
	if s.opts.BufferSizes == nil {
		return errors.New("astits: batch buffer sizes are required")
	}
	if _, ok := s.m.esContexts[uint32(s.m.pmt.PCRPID)]; !ok {
		return ErrPCRPIDInvalid
	}

	var pids []uint16
	for i := range pesList {
		in := pesList[i]
		ctx, ok := s.m.esContexts[uint32(in.PID)]
		if !ok {
			return fmt.Errorf("astits: batch PES %d references unknown PID %d", i, in.PID)
		}
		capacity, ok := s.opts.BufferSizes[in.PID]
		if !ok || capacity <= 0 {
			return fmt.Errorf("astits: batch buffer capacity for PID %d must be positive", in.PID)
		}
		if len(in.Data) == 0 {
			return fmt.Errorf("astits: batch PES pid=%d must carry a non-empty payload", in.PID)
		}
		if in.PTS < 0 {
			return fmt.Errorf("astits: batch PES pid=%d PTS must not be negative", in.PID)
		}
		dts := in.DTS
		if dts == ScheduleDTSFromPTS {
			dts = in.PTS
		}
		if dts < 0 {
			return fmt.Errorf("astits: batch PES pid=%d DTS must not be negative", in.PID)
		}

		t, exists := s.tracks[uint32(in.PID)]
		if !exists {
			t = &scheduleTrack{pid: in.PID, capacity: capacity, lastDTS: -1}
			s.tracks[uint32(in.PID)] = t
			pids = append(pids, in.PID)
		}
		if dts <= t.lastDTS {
			return fmt.Errorf("astits: batch PES DTS on PID %d must be strictly increasing", in.PID)
		}
		t.lastDTS = dts
		if len(in.Data) > capacity {
			return &ScheduleError{
				Kind:     ScheduleErrorPESTooLarge,
				PID:      in.PID,
				PESIndex: len(t.items),
				Time:     ScheduleTime{Num: 0, Den: 1},
			}
		}

		item := &scheduledItem{
			pid:   in.PID,
			index: len(t.items),
			pts:   in.PTS,
			dts:   dts,
			data:  in.Data,
		}
		item.header = s.buildPESHeader(ctx, in.PTS, dts)
		item.headerTotal = pesHeaderLength + int(calcPESOptionalHeaderLength(item.header.OptionalHeader))
		t.items = append(t.items, item)
	}

	sort.Slice(pids, func(i, j int) bool { return pids[i] < pids[j] })
	s.orderedPIDs = pids
	return nil
}

// buildPESHeader wraps the unwrapped timestamps to 33 bits at serialization
// time and picks the PTS/DTS indicator from the unwrapped values.
func (s *batchScheduler) buildPESHeader(ctx *esContext, pts, dts int64) *PESHeader {
	opt := &PESOptionalHeader{
		MarkerBits:      2,
		PTS:             newClockReference(wrapScheduleClock(pts), 0),
		PTSDTSIndicator: PTSDTSIndicatorOnlyPTS,
	}
	if dts != pts {
		opt.PTSDTSIndicator = PTSDTSIndicatorBothPresent
		opt.DTS = newClockReference(wrapScheduleClock(dts), 0)
	}
	return &PESHeader{
		StreamID:       ctx.es.StreamType.ToPESStreamID(),
		OptionalHeader: opt,
	}
}

func wrapScheduleClock(v int64) int64 {
	return v & (schedulePCRWrap - 1)
}

func (s *batchScheduler) run() error {
	for {
		if s.allDecoded() && s.psiBurst == 0 {
			return nil
		}

		k := s.packets + 1
		tm, err := s.packetEndTime(k)
		if err != nil {
			return err
		}
		if tm.Num > s.opts.EndTime90kHz*tm.Den {
			return s.deadlineError(tm)
		}

		// Priority 1: the opening PAT/PMT burst must be the very first bytes.
		if !s.firstTablesSent && s.psiBurst == 0 {
			s.psiBurst = 1
		}

		// Priority 2: a due PCR keeps its period within one packet slot. A PSI
		// burst already in progress is finished atomically first.
		if s.psiBurst != 0 {
			if err := s.emitTablePacket(); err != nil {
				return err
			}
			if s.psiBurst == 0 {
				s.firstTablesSent = true
			}
		} else if !s.pcrEstablished || tm.Num >= s.nextPCRDeadline*tm.Den {
			// PCR is always carried by an adaptation-only packet.
			if err := s.emitPCRPacket(k); err != nil {
				return err
			}
			s.pcrEstablished = true
			s.nextPCRDeadline += s.opts.PCRPeriod90kHz
		} else if tm.Num >= s.nextPSIDeadline*tm.Den {
			// Priority 3: a due program table burst (PAT then PMT, one packet
			// each). PSI and null packets consume transmission time as well.
			s.psiBurst = 1
			s.nextPSIDeadline += s.opts.PSIPeriod90kHz
			if err := s.emitTablePacket(); err != nil {
				return err
			}
		} else if t := s.selectTrack(); t != nil {
			// Priority 4: the feasible head PES with the earliest DTS.
			if err := s.emitMediaPacket(t); err != nil {
				return err
			}
		} else {
			// Priority 5: nothing sendable, pad with a null packet.
			if err := s.emitNullPacket(); err != nil {
				return err
			}
		}

		s.packets++
		if err := s.processDecodes(tm); err != nil {
			return err
		}
	}
}

func (s *batchScheduler) allDecoded() bool {
	for _, t := range s.tracks {
		if !t.allDecoded() {
			return false
		}
	}
	return true
}

// packetEndTime is the exact 90 kHz clock instant of the end of packet k:
// (1504 * k) bits divided by the bitrate, computed from the cumulative bit
// count rather than accumulated per-packet rounded values.
func (s *batchScheduler) packetEndTime(k int64) (ScheduleTime, error) {
	bits, ok := mul64Checked(int64(MpegTsPacketSize)*8, k)
	if !ok {
		return ScheduleTime{}, errors.New("astits: schedule clock overflow")
	}
	num, ok := mul64Checked(bits, 90000)
	if !ok {
		return ScheduleTime{}, errors.New("astits: schedule clock overflow")
	}
	return ScheduleTime{Num: num, Den: s.opts.BitrateBitsPerSecond}, nil
}

// pcrAt builds the PCR for the packet that ends at slot k. Its reference
// instant is the transmission time of byte offset 10 inside that packet.
func (s *batchScheduler) pcrAt(k int64) (*ClockReference, error) {
	bits, ok := mul64Checked(int64(MpegTsPacketSize)*8, k)
	if !ok {
		return nil, errors.New("astits: schedule clock overflow")
	}
	bits -= int64(MpegTsPacketSize-(pcrReferenceByte+1)) * 8

	// Exact 90 kHz rational, reduced before scaling to the 27 MHz clock.
	num, ok := mul64Checked(bits, 90000)
	if !ok {
		return nil, errors.New("astits: schedule clock overflow")
	}
	den := s.opts.BitrateBitsPerSecond
	if g := gcd64(num, den); g > 0 {
		num /= g
		den /= g
	}
	// 27 MHz ticks = 90 kHz time * 300. gcd is at least one for positive den.
	g := gcd64(300, den)
	num *= 300 / g
	den /= g
	ticks := num / den // floor of the exact 27 MHz instant
	base := (ticks / 300) & (schedulePCRWrap - 1)
	ext := ticks % 300
	return newClockReference(base, ext), nil
}

func (s *batchScheduler) emitTablePacket() error {
	var raw []byte
	if s.psiBurst == 1 {
		if err := s.m.generatePAT(); err != nil {
			return err
		}
		raw = s.m.patBytes.Bytes()
		s.psiBurst = 2
	} else {
		if err := s.m.generatePMT(); err != nil {
			return err
		}
		raw = s.m.pmtBytes.Bytes()
		s.psiBurst = 0
	}
	if len(raw) != MpegTsPacketSize {
		return fmt.Errorf("astits: PSI table spans %d bytes, only single-packet sections are supported", len(raw))
	}
	if _, err := s.m.w.Write(raw); err != nil {
		return err
	}
	return nil
}

func (s *batchScheduler) emitPCRPacket(k int64) error {
	pcr, err := s.pcrAt(k)
	if err != nil {
		return err
	}
	pid := s.m.pmt.PCRPID
	ctx := s.m.esContexts[uint32(pid)]
	// Adaptation-only packets reuse the latest continuity counter; only
	// payload packets increment it.
	pkt := &Packet{
		Header: PacketHeader{
			PID:                pid,
			HasAdaptationField: true,
			HasPayload:         false,
			ContinuityCounter:  uint8(ctx.cc.get()),
		},
		AdaptationField: &PacketAdaptationField{
			HasPCR: true,
			PCR:    pcr,
		},
	}
	if _, err := writePacket(s.m.bitsWriter, pkt, s.m.packetSize); err != nil {
		return err
	}
	return nil
}

func (s *batchScheduler) emitNullPacket() error {
	pkt := &Packet{
		Header: PacketHeader{
			PID:               PIDNull,
			HasPayload:        true,
			ContinuityCounter: 0,
		},
	}
	if _, err := writePacket(s.m.bitsWriter, pkt, s.m.packetSize); err != nil {
		return err
	}
	return nil
}

// nextESBytes returns the number of ES payload bytes the next packet of a
// track would carry, assuming it gets selected. PES header bytes reduce the
// room of the start packet but are never counted as ES bytes.
func (s *batchScheduler) nextESBytes(t *scheduleTrack) int {
	item := t.items[t.sendHead]
	remaining := len(item.data) - t.sent
	room := MpegTsPacketSize - 4 // 184 payload bytes after the 4-byte header
	if t.sent == 0 {
		room -= item.headerTotal
	}
	if remaining < room {
		return remaining
	}
	return room
}

// selectTrack applies the deterministic rule: among head PESes whose next
// packet would not overflow the ES buffer, pick the earliest DTS, then the
// smallest PID. Head PESes are never skipped.
func (s *batchScheduler) selectTrack() *scheduleTrack {
	var best *scheduleTrack
	for _, pid := range s.orderedPIDs {
		t := s.tracks[uint32(pid)]
		if t.sendHead >= len(t.items) {
			continue
		}
		take := s.nextESBytes(t)
		if t.occ+take > t.capacity {
			continue
		}
		if best == nil {
			best = t
			continue
		}
		bestItem := best.items[best.sendHead]
		item := t.items[t.sendHead]
		if item.dts < bestItem.dts || (item.dts == bestItem.dts && t.pid < best.pid) {
			best = t
		}
	}
	return best
}

func (s *batchScheduler) emitMediaPacket(t *scheduleTrack) error {
	item := t.items[t.sendHead]
	ctx := s.m.esContexts[uint32(t.pid)]
	isStart := t.sent == 0

	s.m.buf.Reset()
	totalWritten, payloadWritten, err := writePESData(
		s.m.bufWriter,
		item.header,
		item.data[t.sent:],
		isStart,
		MpegTsPacketSize-4,
	)
	if err != nil {
		return err
	}

	pkt := &Packet{
		Header: PacketHeader{
			PID:                       t.pid,
			HasPayload:                true,
			PayloadUnitStartIndicator: isStart,
			ContinuityCounter:         uint8(ctx.cc.inc()),
		},
		Payload: s.m.buf.Bytes(),
	}
	if leftover := MpegTsPacketSize - 4 - totalWritten; leftover > 0 {
		pkt.Header.HasAdaptationField = true
		pkt.AdaptationField = newStuffingAdaptationField(leftover)
	}
	if _, err := writePacket(s.m.bitsWriter, pkt, s.m.packetSize); err != nil {
		return err
	}

	t.sent += payloadWritten
	t.occ += payloadWritten
	if t.sent == len(item.data) {
		t.sendHead++
		t.sent = 0
	}
	return nil
}

// processDecodes consumes every fully arrived PES whose DTS is due at tm.
// Arrival at this packet end happens before decoding, and every decode event
// between two packet ends is drained here. A due but incomplete PES is a
// hard failure: no frame dropping, DTS rewriting or buffer resizing.
func (s *batchScheduler) processDecodes(tm ScheduleTime) error {
	for _, pid := range s.orderedPIDs {
		t := s.tracks[uint32(pid)]
		for t.decHead < len(t.items) {
			item := t.items[t.decHead]
			if item.dts*tm.Den > tm.Num {
				break
			}
			if !t.arrived(t.decHead) {
				return &ScheduleError{
					Kind:     ScheduleErrorUndelivered,
					PID:      item.pid,
					PESIndex: item.index,
					Time:     tm,
				}
			}
			t.occ -= len(item.data)
			t.decHead++
		}
	}
	return nil
}

// deadlineError points at the earliest unprocessed PES (DTS, then PID) when
// the next packet slot would already exceed EndTime.
func (s *batchScheduler) deadlineError(tm ScheduleTime) error {
	var target *scheduledItem
	for _, pid := range s.orderedPIDs {
		t := s.tracks[uint32(pid)]
		if t.decHead >= len(t.items) {
			continue
		}
		item := t.items[t.decHead]
		if target == nil || item.dts < target.dts || (item.dts == target.dts && item.pid < target.pid) {
			target = item
		}
	}
	if target == nil {
		return &ScheduleError{Kind: ScheduleErrorDeadline, PID: 0, PESIndex: -1, Time: tm}
	}
	return &ScheduleError{
		Kind:     ScheduleErrorDeadline,
		PID:      target.pid,
		PESIndex: target.index,
		Time:     tm,
	}
}

func mul64Checked(a, b int64) (int64, bool) {
	if a == 0 || b == 0 {
		return 0, true
	}
	r := a * b
	if r/a != b {
		return 0, false
	}
	return r, true
}

func gcd64(a, b int64) int64 {
	if a < 0 {
		a = -a
	}
	if b < 0 {
		b = -b
	}
	for b != 0 {
		a, b = b, a%b
	}
	return a
}
