package oggvorbis

import (
	"bytes"
	"errors"
	"fmt"
	"io"

	"github.com/jfreymuth/oggvorbis/vorbis"
)

// RecoveryOptions configures the error tolerant reader returned by
// NewRecoveringReader.
//
// Both fields must be positive. The zero value is rejected.
type RecoveryOptions struct {
	// MaxScanBytes bounds, in input bytes, how far the reader looks ahead after
	// a damaged page, and how much compressed audio may be consumed while a
	// recovery anchor is pending.
	MaxScanBytes int
	// MaxGapFrames is the largest number of frames that may be replaced by
	// silence when repairing a gap.
	MaxGapFrames int64
}

// ErrRecovery is the category for every unrecoverable condition found by a
// Reader created with NewRecoveringReader. The specific causes wrap it, so
// callers can use errors.Is while still seeing the detailed message.
var ErrRecovery = errors.New("oggvorbis: unrecoverable stream")

var (
	errRecoveryOptions = fmt.Errorf("%w: RecoveryOptions must contain positive limits", ErrRecovery)
	errRecoverySetup   = fmt.Errorf("%w: damaged or incomplete vorbis headers", ErrRecovery)
	errRecoveryNoAudio = fmt.Errorf("%w: damage before an audio granule was confirmed", ErrRecovery)
	errRecoveryGap     = fmt.Errorf("%w: gap exceeds MaxGapFrames", ErrRecovery)
	errRecoveryScan    = fmt.Errorf("%w: recovery scan exceeds MaxScanBytes", ErrRecovery)
	errRecoveryPCM     = fmt.Errorf("%w: pending recovery PCM exceeds its limit", ErrRecovery)
	errRecoveryForeign = fmt.Errorf("%w: unexpected stream serial number or BOS page", ErrRecovery)
	errRecoverySeq     = fmt.Errorf("%w: page sequence number rewind or duplicate", ErrRecovery)
	errRecoveryEnd     = fmt.Errorf("%w: end of stream reached before a recovery anchor", ErrRecovery)
	errRecoveryOverlap = fmt.Errorf("%w: recovered audio would overlap confirmed audio", ErrRecovery)
	errRecoveryPacket  = fmt.Errorf("%w: audio packet failed to decode", ErrRecovery)
)

// recoveringReader adds page resynchronisation to the strict Reader. It keeps
// the same decoding chain but owns page and packet acquisition so that a lost
// or corrupt page can be skipped without seeking.
type recoveringReader struct {
	in   *recInput
	opts RecoveryOptions
	r    *Reader

	serial  uint32
	lastSeq uint32

	headersDone    bool
	audioConfirmed bool
	headers        [3][]byte

	cur      *page
	pktIdx   int
	rest     []byte
	lastPack bool

	// pending output for a repaired gap, in delivery order.
	pendingZeros int64
	pendingPCM   []float32
	pendingPos   int

	gapL int64
	err  error
}

// NewRecoveringReader creates a Reader that repairs missing or corrupt Ogg
// audio pages instead of failing.
//
// The source is always treated as non seekable, even when it implements
// io.Seeker, so recovery never reads backwards; SetPosition on the returned
// Reader reports that the stream is not seekable. Length becomes known only
// once the end-of-stream granule has been confirmed.
func NewRecoveringReader(in io.Reader, opts RecoveryOptions) (*Reader, error) {
	if in == nil || opts.MaxScanBytes <= 0 || opts.MaxGapFrames <= 0 {
		return nil, errRecoveryOptions
	}
	r := new(Reader)
	r.r.source = in // deliberately leaves r.r.seeker nil
	rr := &recoveringReader{in: &recInput{src: in}, opts: opts, r: r}
	r.recovery = rr
	if err := rr.init(); err != nil {
		return nil, err
	}
	return r, nil
}

// init reads the three vorbis headers and repeats the strict reader's warm-up
// so that an undamaged input produces identical samples.
func (rr *recoveringReader) init() error {
	p, _, end, err := rr.readPageAt()
	if err != nil {
		return fmt.Errorf("%w: %v", errRecoverySetup, err)
	}
	rr.serial = p.StreamSerialNumber
	rr.lastSeq = p.PageSequenceNumber
	rr.cur = p
	if p.HeaderTypeFlag&headerFlagContinuedPacket != 0 {
		rr.pktIdx = 1
	}
	rr.in.discardBefore(end)

	for i := 0; i < 3; i++ {
		pkt, err := rr.nextHeaderPacket()
		if err != nil {
			if errors.Is(err, ErrRecovery) {
				return err
			}
			return fmt.Errorf("%w: %v", errRecoverySetup, err)
		}
		if err := rr.r.dec.ReadHeader(pkt); err != nil {
			return fmt.Errorf("%w: %v", errRecoverySetup, err)
		}
		rr.headers[i] = append([]byte(nil), pkt...)
	}
	rr.headersDone = true
	// If headers and the first audio packets share a page, that page's granule
	// already confirms audio.
	if rr.cur != nil && rr.cur.AbsoluteGranulePosition >= 0 && rr.pktIdx < rr.cur.packetCount {
		rr.audioConfirmed = true
	}

	rr.r.originalBuffer = make([]float32, rr.r.dec.BufferSize())
	rerr := rr.fillBuffer()
	if rr.cur != nil && rr.pktIdx >= rr.cur.packetCount {
		offset := rr.cur.AbsoluteGranulePosition - rr.r.position
		if offset < 0 {
			rr.r.buffer = rr.r.buffer[-offset:]
		}
		rr.r.position = rr.cur.AbsoluteGranulePosition
		if rr.cur.isLast() {
			rr.r.length = rr.r.position
		}
	}
	return rerr
}

func (rr *recoveringReader) nextHeaderPacket() ([]byte, error) {
	if rr.cur == nil || rr.pktIdx >= rr.cur.packetCount {
		if err := rr.advanceStrict(); err != nil {
			return nil, err
		}
	}
	pkt := rr.cur.packets[rr.pktIdx]
	rr.pktIdx++
	return pkt, nil
}

// advanceStrict moves to the next page while only headers have been read. Any
// irregularity is fatal: recovery never starts here.
func (rr *recoveringReader) advanceStrict() error {
	if rr.cur != nil {
		rr.rest = append([]byte(nil), rr.cur.packets[rr.cur.packetCount]...)
	}
	p, _, end, err := rr.readPageAt()
	if err != nil {
		return err
	}
	if p.StreamSerialNumber != rr.serial || p.isFirst() {
		return errRecoveryForeign
	}
	if p.PageSequenceNumber-rr.lastSeq != 1 {
		return errRecoverySetup
	}
	rr.lastSeq = p.PageSequenceNumber
	rr.cur = p
	rr.pktIdx = 0
	if len(rr.rest) > 0 {
		p.packets[0] = append(rr.rest, p.packets[0]...)
		rr.rest = nil
	}
	rr.in.discardBefore(end)
	return nil
}

func (rr *recoveringReader) canRecover() bool {
	return rr.headersDone && rr.audioConfirmed
}

// readNext produces the next batch of interleaved samples, mirroring the
// strict Reader.read. It never returns (0, nil): a packet that decodes to zero
// frames is skipped internally.
func (rr *recoveringReader) readNext(p []float32) (int, error) {
	for {
		n, err := rr.readNextOne(p)
		if err != nil || n > 0 {
			return n, err
		}
	}
}

func (rr *recoveringReader) readNextOne(p []float32) (int, error) {
	for {
		if rr.pendingZeros > 0 || rr.pendingPos < len(rr.pendingPCM) {
			return rr.deliverPending(p)
		}
		rr.pendingPCM = nil
		rr.pendingPos = 0

		if rr.err != nil {
			return 0, rr.err
		}
		if rr.lastPack {
			return 0, io.EOF
		}
		if rr.cur == nil || rr.pktIdx >= rr.cur.packetCount {
			if err := rr.advanceNormal(); err != nil {
				if rr.err == nil {
					rr.err = err
				}
				return 0, err
			}
			if rr.pendingZeros > 0 || rr.pendingPos < len(rr.pendingPCM) {
				return rr.deliverPending(p)
			}
			continue
		}

		ch := rr.r.dec.Channels()
		pkt := rr.cur.packets[rr.pktIdx]
		rr.pktIdx++
		last := rr.pktIdx == rr.cur.packetCount && rr.cur.isLast()
		if last {
			rr.lastPack = true
		}
		out, err := rr.r.dec.DecodeInto(pkt, p)
		if err != nil {
			return 0, errRecoveryPacket
		}
		n := len(out)
		rr.r.position += int64(n / ch)
		if last {
			discard := int(rr.r.position-rr.cur.AbsoluteGranulePosition) * ch
			if discard > 0 {
				n -= discard
				if n < 0 {
					n = 0
				}
			}
			rr.r.position = rr.cur.AbsoluteGranulePosition
			rr.r.length = rr.r.position
		}
		return n, nil
	}
}

func (rr *recoveringReader) deliverPending(p []float32) (int, error) {
	ch := rr.r.dec.Channels()
	if ch <= 0 {
		return 0, errRecoveryPCM
	}
	total := 0
	if rr.pendingZeros > 0 {
		frames := int64(len(p) / ch)
		if frames > rr.pendingZeros {
			frames = rr.pendingZeros
		}
		n := int(frames) * ch
		for i := 0; i < n; i++ {
			p[i] = 0
		}
		rr.pendingZeros -= frames
		rr.r.position += frames
		total += n
		p = p[n:]
	}
	if rr.pendingPos < len(rr.pendingPCM) {
		n := copy(p, rr.pendingPCM[rr.pendingPos:])
		n -= n % ch
		rr.pendingPos += n
		rr.r.position += int64(n / ch)
		total += n
	}
	if rr.pendingPos >= len(rr.pendingPCM) {
		rr.pendingPCM = nil
		rr.pendingPos = 0
	}
	return total, nil
}

// fillBuffer follows the strict reader: keep decoding until one batch of
// samples is available, or an error occurs. Empty decodes are skipped.
func (rr *recoveringReader) fillBuffer() error {
	for {
		n, err := rr.readNext(rr.r.originalBuffer)
		rr.r.buffer = rr.r.originalBuffer[:n]
		if err != nil || n > 0 {
			return err
		}
	}
}

// advanceNormal reads the next page during normal playback, switching to
// recovery if the page is damaged or if the sequence number jumped forward.
// It may return (nil, nil) when it skipped an empty page.
func (rr *recoveringReader) advanceNormal() error {
	for {
		if rr.cur != nil {
			rr.rest = append([]byte(nil), rr.cur.packets[rr.cur.packetCount]...)
		}
		p, start, end, err := rr.readPageAt()
		if err != nil {
			if errors.Is(err, io.EOF) {
				return err
			}
			if errors.Is(err, io.ErrUnexpectedEOF) && rr.cur != nil && rr.cur.isLast() {
				return err
			}
			if isPageDamage(err) {
				if !rr.canRecover() {
					return err
				}
				rr.gapL = rr.r.position
				rr.rest = nil
				return rr.startScanRecovery(start)
			}
			return err
		}
		if p.StreamSerialNumber != rr.serial || p.isFirst() {
			return errRecoveryForeign
		}
		d := p.PageSequenceNumber - rr.lastSeq
		if d == 0 || d >= 1<<31 {
			return errRecoverySeq
		}
		if d != 1 {
			if !rr.canRecover() {
				return errRecoveryNoAudio
			}
			rr.gapL = rr.r.position
			rr.rest = nil
			return rr.collect(p, end, start+int64(rr.opts.MaxScanBytes))
		}
		rr.lastSeq = p.PageSequenceNumber
		rr.in.discardBefore(end)
		if p.packetCount == 0 {
			// A page without a complete packet: accumulate the continuation
			// bytes in rest. Storing them back into the page keeps the loop-top
			// copy from dropping fragments when a packet spans several pages.
			rr.rest = append(rr.rest, p.packets[0]...)
			p.packets[0] = rr.rest
			rr.cur = p
			rr.pktIdx = p.packetCount
			if p.AbsoluteGranulePosition >= 0 {
				rr.audioConfirmed = true
			}
			continue
		}
		rr.cur = p
		rr.pktIdx = 0
		if len(rr.rest) > 0 {
			p.packets[0] = append(rr.rest, p.packets[0]...)
			rr.rest = nil
		}
		if p.AbsoluteGranulePosition >= 0 {
			rr.audioConfirmed = true
		}
		return nil
	}
}

func isPageDamage(err error) bool {
	return err == errChecksum || err == errCapturePattern || err == errUnsupportedVersion
}

// startScanRecovery looks for a usable successor page and then collects audio
// until an anchor is found. recStart is the start of the page where the gap was
// detected; the whole recovery may inspect at most MaxScanBytes beyond it.
func (rr *recoveringReader) startScanRecovery(recStart int64) error {
	search := recStart + 1
	if search < rr.in.base {
		search = rr.in.base
	}
	budgetEnd := recStart + int64(rr.opts.MaxScanBytes)
	rr.in.discardBefore(search)
	res, err := rr.scan(search, budgetEnd)
	if err != nil {
		return err
	}
	return rr.collect(res.page, res.end, budgetEnd)
}

// scanResult is the page found by scan.
type scanResult struct {
	page *page
	end  int64
}

// scan searches forward for the first page with a valid checksum, the same
// serial number, and a forward sequence number. Candidate pages must start no
// later than limit.
func (rr *recoveringReader) scan(search, limit int64) (scanResult, error) {
	var res scanResult
	if search > limit {
		return res, errRecoveryScan
	}
	for {
		cand, ok, err := rr.in.findCapture(search, limit)
		if err != nil {
			if errors.Is(err, io.EOF) {
				return res, errRecoveryEnd
			}
			return res, err
		}
		if !ok {
			return res, errRecoveryScan
		}
		rr.in.pos = cand
		p, _, end, perr := rr.readPageAt()
		if perr != nil {
			if errors.Is(perr, io.EOF) || errors.Is(perr, io.ErrUnexpectedEOF) {
				return res, errRecoveryEnd
			}
			if !isPageDamage(perr) {
				return res, perr
			}
			next := cand + 1
			if perr == errChecksum && p != nil && p.StreamSerialNumber == rr.serial && end > cand {
				next = end
			}
			if next <= cand {
				next = cand + 1
			}
			search = next
			if search > limit {
				return res, errRecoveryScan
			}
			rr.in.discardBefore(search)
			continue
		}
		if p.StreamSerialNumber != rr.serial || p.isFirst() {
			return res, errRecoveryForeign
		}
		d := p.PageSequenceNumber - rr.lastSeq
		if d == 0 || d >= 1<<31 {
			return res, errRecoverySeq
		}
		rr.lastSeq = p.PageSequenceNumber
		res.page, res.end = p, end
		return res, nil
	}
}

// collect decodes complete packets from the recovery page onward until a
// non-EOS page with a non-negative granule provides the anchor. The decoded
// samples are buffered until the anchor is known.
//
// budgetEnd is the absolute input offset that must not be crossed while
// waiting for the anchor.
func (rr *recoveringReader) collect(first *page, firstEnd, budgetEnd int64) error {
	rr.lastSeq = first.PageSequenceNumber
	rr.audioConfirmed = true

	dec := new(vorbis.Decoder)
	for i := 0; i < 3; i++ {
		if err := dec.ReadHeader(rr.headers[i]); err != nil {
			return errRecoverySetup
		}
	}
	ch := dec.Channels()
	if ch <= 0 {
		return errRecoverySetup
	}
	maxFrames := int64(dec.BufferSize() / ch)
	capFrames := rr.opts.MaxGapFrames + 2*maxFrames
	workspace := make([]float32, dec.BufferSize())

	var rec []float32
	var recFrames int64
	var carry []byte
	anchored := false

	decode := func(pkt []byte) error {
		out, err := dec.DecodeInto(pkt, workspace)
		if err != nil {
			return errRecoveryPacket
		}
		n := int64(len(out) / ch)
		// Room is reserved for the exact silence gap plus two maximum packet
		// outputs, so a legitimate recovery never trips this bound.
		if recFrames+n > capFrames {
			return errRecoveryPCM
		}
		rec = append(rec, out...)
		recFrames += n
		return nil
	}

	page := first
	end := firstEnd
	for {
		// The first recovery page was already located by scan and may extend
		// past the budget; only pages fetched beyond it are bounded.
		if end > budgetEnd && page != first {
			return errRecoveryScan
		}
		if page.isLast() {
			return errRecoveryEnd
		}

		// Drop any continuation suffix whose packet start was lost. This
		// applies to the first page of a repair, and to any page whose
		// predecessor was not decoded as part of this collection.
		pktStart := 0
		if page.HeaderTypeFlag&headerFlagContinuedPacket != 0 && len(carry) == 0 {
			pktStart = 1
		}
		if pktStart == 0 && len(carry) > 0 && page.packetCount > 0 {
			firstPkt := append(append([]byte(nil), carry...), page.packets[0]...)
			if err := decode(firstPkt); err != nil {
				return err
			}
			anchored = true
			pktStart = 1
		}
		for i := pktStart; i < page.packetCount; i++ {
			if err := decode(page.packets[i]); err != nil {
				return err
			}
			anchored = true
		}
		if page.packetCount == 0 {
			// A page that consists only of continuation bytes: remember them
			// unless they belong to a lost packet.
			if pktStart > 0 {
				carry = nil
			} else {
				carry = append(carry, page.packets[0]...)
			}
		} else {
			carry = append([]byte(nil), page.packets[page.packetCount]...)
		}

		if anchored && page.AbsoluteGranulePosition >= 0 && !page.isLast() {
			g := page.AbsoluteGranulePosition
			startCoord := g - recFrames
			if startCoord < rr.gapL {
				return errRecoveryOverlap
			}
			gap := startCoord - rr.gapL
			if gap > rr.opts.MaxGapFrames {
				return errRecoveryGap
			}
			rr.r.dec = *dec
			rr.cur = page
			rr.pktIdx = page.packetCount
			rr.rest = carry
			rr.pendingZeros = gap
			rr.pendingPCM = rec
			rr.pendingPos = 0
			rr.r.buffer = nil
			rr.in.discardBefore(end)
			return nil
		}

		rr.in.discardBefore(end)
		next, _, nend, err := rr.readPageAt()
		if err != nil {
			if errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF) {
				return errRecoveryEnd
			}
			if !isPageDamage(err) {
				return err
			}
			// Another damaged page before an anchor: resynchronise and restart
			// collection. The samples decoded so far cannot be positioned.
			res, serr := rr.scan(end+1, budgetEnd)
			if serr != nil {
				return serr
			}
			return rr.collect(res.page, res.end, budgetEnd)
		}
		if next.StreamSerialNumber != rr.serial || next.isFirst() {
			return errRecoveryForeign
		}
		d := next.PageSequenceNumber - rr.lastSeq
		if d == 0 || d >= 1<<31 {
			return errRecoverySeq
		}
		if d != 1 {
			// Another gap while waiting for an anchor; unanchored samples are
			// discarded and collection restarts at the new page.
			return rr.collect(next, nend, budgetEnd)
		}
		rr.lastSeq = next.PageSequenceNumber
		page = next
		end = nend
	}
}

// readPageAt parses one page at the current input position. On failure the
// position is restored and, for a checksum error where the header parsed, the
// returned page and its end offset let the caller skip the damaged body.
func (rr *recoveringReader) readPageAt() (*page, int64, int64, error) {
	start := rr.in.pos
	p := new(page)
	if err := p.readHeader(rr.in); err != nil {
		rr.in.pos = start
		return nil, start, start, err
	}
	bodyEnd := rr.in.pos + int64(p.totalSize)
	if err := p.readContent(rr.in); err != nil {
		rr.in.pos = start
		return p, start, bodyEnd, err
	}
	return p, start, rr.in.pos, nil
}

// recInput is a forward-only buffered reader. Bytes read from the source are
// retained until explicitly discarded so a damaged page can be re-examined
// without seeking back.
type recInput struct {
	src    io.Reader
	buf    []byte
	base   int64
	pos    int64
	err    error
	tmp    [8192]byte
	noprog int
}

func (in *recInput) end() int64 { return in.base + int64(len(in.buf)) }

func (in *recInput) fillMore() error {
	for {
		n, err := in.src.Read(in.tmp[:])
		if n > 0 {
			in.buf = append(in.buf, in.tmp[:n]...)
			in.noprog = 0
		}
		if err != nil {
			in.err = err
			return nil
		}
		if n > 0 {
			return nil
		}
		in.noprog++
		if in.noprog > 100 {
			in.err = io.ErrNoProgress
			return in.err
		}
	}
}

func (in *recInput) Read(p []byte) (int, error) {
	if len(p) == 0 {
		return 0, nil
	}
	for in.pos >= in.end() {
		if in.err != nil {
			return 0, in.err
		}
		if err := in.fillMore(); err != nil {
			return 0, err
		}
	}
	n := copy(p, in.buf[in.pos-in.base:])
	in.pos += int64(n)
	return n, nil
}

// discardBefore releases buffered bytes before the absolute position abs.
func (in *recInput) discardBefore(abs int64) {
	if abs <= in.base {
		return
	}
	if abs > in.end() {
		abs = in.end()
	}
	in.buf = in.buf[abs-in.base:]
	in.base = abs
	if in.pos < abs {
		in.pos = abs
	}
}

// findCapture searches for the Ogg capture pattern in [from, limit]. It reads
// from the source as needed and reports a candidate even before validating it.
func (in *recInput) findCapture(from, limit int64) (int64, bool, error) {
	if from < in.base {
		from = in.base
	}
	if from > limit {
		return 0, false, nil
	}
	cursor := from
	want := limit + 4
	for {
		searchEnd := in.end()
		if searchEnd > want {
			searchEnd = want
		}
		if cursor < searchEnd {
			seg := in.buf[cursor-in.base : searchEnd-in.base]
			if idx := bytes.Index(seg, capturePattern[:]); idx >= 0 {
				cand := cursor + int64(idx)
				if cand <= limit {
					return cand, true, nil
				}
				return 0, false, nil
			}
			if searchEnd-3 > cursor {
				cursor = searchEnd - 3
			} else {
				cursor = searchEnd
			}
		}
		if in.end() >= want {
			return 0, false, nil
		}
		if in.err != nil {
			return 0, false, io.EOF
		}
		if err := in.fillMore(); err != nil {
			return 0, false, err
		}
	}
}
