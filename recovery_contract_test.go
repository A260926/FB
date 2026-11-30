package oggvorbis_test

// Contract tests for NewRecoveringReader. They rebuild streams from the real
// audio packets in testdata/test.ogg and testdata/long.ogg, recompute Ogg CRCs,
// and compare recovered PCM against an independent reference decode.

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"io"
	"math"
	"os"
	"testing"

	ogg "github.com/jfreymuth/oggvorbis"
	"github.com/jfreymuth/oggvorbis/task_support/taskcheck"
	"github.com/jfreymuth/oggvorbis/vorbis"
)

// ---------------------------------------------------------------------------
// Minimal test-only Ogg page parser/assembler.

type tPage struct {
	start, end int
	seq        uint32
	gran       int64
	flags      byte
	serial     uint32
	packets    [][]byte
	partial    []byte
}

func tParsePages(t *testing.T, data []byte) []tPage {
	t.Helper()
	var out []tPage
	pos := 0
	for pos+27 <= len(data) {
		if string(data[pos:pos+4]) != "OggS" {
			t.Fatalf("bad capture pattern at %d", pos)
		}
		ns := int(data[pos+26])
		if pos+27+ns > len(data) {
			t.Fatalf("truncated segment table at %d", pos)
		}
		gran := int64(binary.LittleEndian.Uint64(data[pos+6:]))
		serial := binary.LittleEndian.Uint32(data[pos+14:])
		seq := binary.LittleEndian.Uint32(data[pos+18:])
		body := 0
		segs := data[pos+27 : pos+27+ns]
		var sizes []int
		cur := 0
		for _, s := range segs {
			cur += int(s)
			body += int(s)
			if s < 255 {
				sizes = append(sizes, cur)
				cur = 0
			}
		}
		content := data[pos+27+ns : pos+27+ns+body]
		off := 0
		var pkts [][]byte
		for _, sz := range sizes {
			pkts = append(pkts, content[off:off+sz])
			off += sz
		}
		out = append(out, tPage{
			start: pos, end: pos + 27 + ns + body, seq: seq, gran: gran,
			flags: data[pos+5], serial: serial, packets: pkts, partial: content[off:],
		})
		pos += 27 + ns + body
	}
	return out
}

func tBuildCRC(page []byte) uint32 {
	var table [256]uint32
	for i := range table {
		r := uint32(i) << 24
		for j := 0; j < 8; j++ {
			if r&0x80000000 != 0 {
				r = (r << 1) ^ 0x04c11db7
			} else {
				r <<= 1
			}
		}
		table[i] = r
	}
	var crc uint32
	for _, b := range page {
		crc = (crc << 8) ^ table[byte(crc>>24)^b]
	}
	return crc
}

func tFixCRC(page []byte) {
	page[22], page[23], page[24], page[25] = 0, 0, 0, 0
	binary.LittleEndian.PutUint32(page[22:], tBuildCRC(page))
}

// tBuildPage assembles one Ogg page from complete packets and an optional
// unterminated trailing packet. partial must be a multiple of 255 bytes so the
// segment table can end on a 255 run.
func tBuildPage(serial, seq uint32, gran int64, flags byte, pkts [][]byte, partial []byte) []byte {
	var body, segs []byte
	for _, p := range pkts {
		n := len(p)
		for n >= 255 {
			segs = append(segs, 255)
			n -= 255
		}
		segs = append(segs, byte(n))
		body = append(body, p...)
	}
	if partial != nil {
		if len(partial)%255 != 0 {
			panic("partial packet length must be a multiple of 255")
		}
		for n := len(partial); n > 0; n -= 255 {
			segs = append(segs, 255)
		}
		body = append(body, partial...)
	}
	hdr := make([]byte, 27+len(segs))
	copy(hdr, "OggS")
	hdr[5] = flags
	binary.LittleEndian.PutUint64(hdr[6:], uint64(gran))
	binary.LittleEndian.PutUint32(hdr[14:], serial)
	binary.LittleEndian.PutUint32(hdr[18:], seq)
	hdr[26] = byte(len(segs))
	copy(hdr[27:], segs)
	page := append(hdr, body...)
	tFixCRC(page)
	return page
}

// tCorruptBody flips a body bit so the page CRC fails while the header parses.
// It also plants an OggS marker in the body if the page is large enough.
func tCorruptBody(data []byte, p tPage, plantFake bool) []byte {
	b := append([]byte(nil), data...)
	ns := int(b[p.start+26])
	lo := p.start + 27 + ns
	if p.end-lo <= 0 {
		panic("page has no body")
	}
	b[(lo+p.end)/2] ^= 0x40
	if plantFake && p.end-lo > 64 {
		copy(b[lo+8:], []byte("OggS"))
	}
	return b
}

// ---------------------------------------------------------------------------

type tAudioPacket struct {
	pkt  []byte
	gran int64
}

type tStream struct {
	headers [][]byte
	audio   []tAudioPacket
	pages   []tPage
	eos     int64
	ref     []float32 // sequential reference decode, trimmed to the EOS granule
	cum     []int64   // cum[i]: frames after decoding audio packet i in order
}

func tLoadStream(t *testing.T, name string) *tStream {
	t.Helper()
	data, err := os.ReadFile("testdata/" + name)
	if err != nil {
		t.Fatal(err)
	}
	pages := tParsePages(t, data)
	s := &tStream{pages: pages}
	for pi, p := range pages {
		for _, pk := range p.packets {
			if pi < 2 {
				s.headers = append(s.headers, append([]byte(nil), pk...))
			} else {
				s.audio = append(s.audio, tAudioPacket{append([]byte(nil), pk...), p.gran})
			}
		}
	}
	if len(s.headers) != 3 {
		t.Fatalf("%s: expected 3 headers, got %d", name, len(s.headers))
	}
	for _, p := range pages {
		if p.flags&4 != 0 {
			s.eos = p.gran
		}
	}
	var dec vorbis.Decoder
	for _, h := range s.headers {
		if err := dec.ReadHeader(h); err != nil {
			t.Fatal(err)
		}
	}
	s.cum = make([]int64, len(s.audio))
	var pos int64
	for i, a := range s.audio {
		out, err := dec.Decode(a.pkt)
		if err != nil {
			t.Fatal(err)
		}
		pos += int64(len(out))
		s.cum[i] = pos
	}
	s.ref = s.ref[:0]
	// Re-run to capture PCM (Decode returns fresh slices, but be explicit).
	var dec2 vorbis.Decoder
	for _, h := range s.headers {
		dec2.ReadHeader(h)
	}
	for _, a := range s.audio {
		out, err := dec2.Decode(a.pkt)
		if err != nil {
			t.Fatal(err)
		}
		s.ref = append(s.ref, out...)
	}
	s.ref = s.ref[:s.eos]
	return s
}

func (s *tStream) channels(t *testing.T) int {
	t.Helper()
	var dec vorbis.Decoder
	for _, h := range s.headers {
		if err := dec.ReadHeader(h); err != nil {
			t.Fatal(err)
		}
	}
	return dec.Channels()
}

// cumBefore returns the frames decoded through audio packet idx-1.
func (s *tStream) cumBefore(idx int) int64 {
	if idx <= 0 {
		return 0
	}
	return s.cum[idx-1]
}

// freshFrames decodes audio packets [first,last] with a decoder primed only by
// the headers, matching the recovering reader's recovery warm-up (the first
// packet therefore contributes no overlap).
func (s *tStream) freshFrames(t *testing.T, first, last int) int64 {
	t.Helper()
	var dec vorbis.Decoder
	for _, h := range s.headers {
		if err := dec.ReadHeader(h); err != nil {
			t.Fatal(err)
		}
	}
	var n int64
	for i := first; i <= last; i++ {
		out, err := dec.Decode(s.audio[i].pkt)
		if err != nil {
			t.Fatal(err)
		}
		n += int64(len(out))
	}
	return n
}

// repage rebuilds the stream with `perPage` audio packets per page. Page
// granules are the cumulative frame count after the last packet on the page,
// exactly as a real encoder emits them.
func (s *tStream) repage(perPage int) []byte {
	var out []byte
	serial := uint32(0x5eed)
	for i, h := range s.headers {
		flags := byte(0)
		if i == 0 {
			flags = 2
		}
		out = append(out, tBuildPage(serial, uint32(i), 0, flags, [][]byte{h}, nil)...)
	}
	seq := uint32(len(s.headers))
	for i := 0; i < len(s.audio); i += perPage {
		j := i + perPage
		if j > len(s.audio) {
			j = len(s.audio)
		}
		var pkts [][]byte
		for k := i; k < j; k++ {
			pkts = append(pkts, s.audio[k].pkt)
		}
		flags := byte(0)
		gran := s.cum[j-1]
		if j == len(s.audio) {
			flags = 4
			gran = s.eos
		}
		out = append(out, tBuildPage(serial, seq, gran, flags, pkts, nil)...)
		seq++
	}
	return out
}

// repageSeq is repage with page sequence numbers starting at seqBase, allowing
// wrap-around to be exercised.
func (s *tStream) repageSeq(perPage int, seqBase uint32) []byte {
	out := append([]byte(nil), s.repage(perPage)...)
	// Rewrite sequence numbers in order.
	pos := 0
	seq := seqBase
	for pos+27 <= len(out) {
		ns := int(out[pos+26])
		body := 0
		for _, v := range out[pos+27 : pos+27+ns] {
			body += int(v)
		}
		binary.LittleEndian.PutUint32(out[pos+18:], seq)
		tFixCRC(out[pos : pos+27+ns+body])
		seq++
		pos += 27 + ns + body
	}
	return out
}

// pageRange returns the audio index range [first,last] covered by the audio
// page at pageIndex of a stream built by repage. repage places each of the
// three headers on its own page, so audio pages start at index 3.
func pageRange(s *tStream, perPage, pageIndex int) (int, int) {
	first := (pageIndex - 3) * perPage
	last := first + perPage
	if last > len(s.audio) {
		last = len(s.audio)
	}
	return first, last - 1
}

func recReadAll(t *testing.T, r *ogg.Reader, block int) ([]float32, error) {
	t.Helper()
	var out []float32
	buf := make([]float32, block)
	for {
		n, err := r.Read(buf)
		out = append(out, buf[:n]...)
		if err == io.EOF {
			return out, nil
		}
		if err != nil {
			return out, err
		}
		if n == 0 && block > 0 {
			return out, fmt.Errorf("no progress")
		}
	}
}

func decodeRec(t *testing.T, data []byte, opts ogg.RecoveryOptions, block int) ([]float32, *ogg.Reader, error) {
	t.Helper()
	r, err := ogg.NewRecoveringReader(bytes.NewReader(data), opts)
	if err != nil {
		return nil, nil, err
	}
	out, err := recReadAll(t, r, block)
	return out, r, err
}

func sameSamples(a, b []float32) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

// checkRecovered asserts confirmed prefix, zero silence, and matching survivor.
func checkRecovered(t *testing.T, c *taskcheck.C, got, ref []float32, ch, L, start int64, label string) {
	t.Helper()
	prefixOK := int64(0)
	for prefixOK < L && prefixOK < int64(len(got)) && got[prefixOK] == ref[prefixOK] {
		prefixOK++
	}
	c.Check(prefixOK == L, "%s: confirmed prefix matches only to %d of %d", label, prefixOK, L)
	nonzero := int64(-1)
	for i := L; i < start && i < int64(len(got)); i++ {
		if got[i] != 0 {
			nonzero = i
			break
		}
	}
	c.Check(nonzero == -1, "%s: silence has non-zero value at %d", label, nonzero)
	tailBad := int64(-1)
	for i := start; i < int64(len(got)) && i < int64(len(ref)); i++ {
		if got[i] != ref[i] {
			tailBad = i
			break
		}
	}
	c.Check(tailBad == -1, "%s: survivor differs at %d", label, tailBad)
	c.Check(L%ch == 0 && start%ch == 0, "%s: unaligned boundaries %d/%d", label, L, start)
}

// ---------------------------------------------------------------------------

func TestRecoveryPCM(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		opts := ogg.RecoveryOptions{MaxScanBytes: 1 << 20, MaxGapFrames: 1 << 20}

		// test.ogg must match test.raw, and be identical to the strict reader.
		oggData, err := os.ReadFile("testdata/test.ogg")
		c.Check(err == nil, "read test.ogg: %v", err)
		rawData, err := os.ReadFile("testdata/test.raw")
		c.Check(err == nil, "read test.raw: %v", err)
		got, r, err := decodeRec(t, oggData, opts, 113)
		c.Check(err == nil, "normal decode: %v", err)
		c.Check(len(got)*4 == len(rawData), "normal values %d vs raw bytes %d", len(got), len(rawData))
		if len(got)*4 == len(rawData) && len(rawData) > 0 {
			bad := 0
			for i := range got {
				want := math.Float32frombits(binary.LittleEndian.Uint32(rawData[i*4:]))
				if math.Abs(float64(got[i]-want)) > 0.00002 {
					bad++
				}
			}
			c.Check(bad == 0, "test.ogg vs test.raw: %d samples outside tolerance", bad)
		}
		strictQuick, err := strictReadAll(oggData)
		c.Check(err == nil, "strict test.ogg: %v", err)
		c.Check(sameSamples(got, strictQuick), "recovering test.ogg is not sample identical to strict reader")
		c.Check(r.Position() == 44100, "position %d", r.Position())
		c.Check(r.Length() == 44100, "length %d", r.Length())
		c.Check(r.SampleRate() == 44100, "rate %d", r.SampleRate())
		c.Check(r.Channels() == 1, "channels %d", r.Channels())
		c.Check(r.Bitrate().Nominal != 0 || r.Bitrate().Maximum != 0 || r.CommentHeader().Vendor != "", "format queries empty")
		c.Check(r.SetPosition(10) != nil, "SetPosition must fail")

		// long.ogg must be bit-identical to the strict reader.
		longData, err := os.ReadFile("testdata/long.ogg")
		c.Check(err == nil, "read long.ogg: %v", err)
		strict, err := strictReadAll(longData)
		c.Check(err == nil, "strict long: %v", err)
		rec, rr, err := decodeRec(t, longData, opts, 1000)
		c.Check(err == nil, "recovering long: %v", err)
		c.Check(sameSamples(rec, strict), "long recovering output differs from strict")
		c.Check(rr.Position() == 882000, "long position %d", rr.Position())
		c.Check(rr.Length() == 882000, "long length %d", rr.Length())

		// Repaired streams: exact prefix, silence width, and survivor tail.
		stream := tLoadStream(t, "long.ogg")
		ch := int64(stream.channels(t))
		perPage := 41

		for _, kind := range []string{"drop", "crc"} {
			sb := stream.repage(perPage)
			pages := tParsePages(t, sb)
			target := 5
			var bad []byte
			if kind == "drop" {
				bad = append(bad, sb[:pages[target].start]...)
				bad = append(bad, sb[pages[target].end:]...)
			} else {
				bad = tCorruptBody(sb, pages[target], false)
			}
			first, _ := pageRange(stream, perPage, target)
			L := stream.cumBefore(first)
			recFirst, recLast := pageRange(stream, perPage, target+1)
			G := stream.cum[recLast]
			start := G - stream.freshFrames(t, recFirst, recLast)

			got, r, err := decodeRec(t, bad, opts, 127)
			c.Check(err == nil, "%s page: %v", kind, err)
			if err != nil {
				continue
			}
			c.Check(int64(len(got)) == stream.eos*ch, "%s: %d values, want %d", kind, len(got), stream.eos*ch)
			c.Check(r.Position() == stream.eos, "%s position %d", kind, r.Position())
			c.Check(r.Length() == stream.eos, "%s length %d", kind, r.Length())
			checkRecovered(t, c, got, stream.ref, ch, L, start, kind)
		}

		// Two consecutive damaged pages.
		sb := stream.repage(perPage)
		pages := tParsePages(t, sb)
		bad := tCorruptBody(sb, pages[5], false)
		bad = tCorruptBody(bad, tParsePages(t, bad)[6], false)
		first, _ := pageRange(stream, perPage, 5)
		L := stream.cumBefore(first)
		recFirst, recLast := pageRange(stream, perPage, 7)
		start := stream.cum[recLast] - stream.freshFrames(t, recFirst, recLast)
		got, _, err = decodeRec(t, bad, opts, 511)
		c.Check(err == nil, "consecutive: %v", err)
		if err == nil {
			checkRecovered(t, c, got, stream.ref, ch, L, start, "consecutive")
			c.Check(int64(len(got)) == stream.eos*ch, "consecutive produced %d", len(got))
		}
	})
}

func strictReadAll(data []byte) ([]float32, error) {
	r, err := ogg.NewReader(bytes.NewReader(data))
	if err != nil {
		return nil, err
	}
	var out []float32
	buf := make([]float32, 1000)
	for {
		n, e := r.Read(buf)
		out = append(out, buf[:n]...)
		if e == io.EOF {
			return out, nil
		}
		if e != nil {
			return out, e
		}
		if n == 0 {
			return out, fmt.Errorf("no progress")
		}
	}
}

func TestRecoveryPages(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		opts := ogg.RecoveryOptions{MaxScanBytes: 1 << 20, MaxGapFrames: 1 << 20}
		stream := tLoadStream(t, "long.ogg")
		ch := int64(stream.channels(t))

		// Repaginated streams with mixed long/short windows decode identically.
		for _, perPage := range []int{1, 7, 50, 200} {
			sb := stream.repage(perPage)
			got, r, err := decodeRec(t, sb, opts, 256)
			c.Check(err == nil, "perPage %d: %v", perPage, err)
			if err != nil {
				continue
			}
			c.Check(sameSamples(got, stream.ref), "perPage %d differs from reference", perPage)
			c.Check(r.Length() == stream.eos, "perPage %d length %d", perPage, r.Length())
		}

		// A packet split across pages, including a first page with no complete
		// packet, must decode identically.
		for _, split := range []int{255, 510, 765} {
			sb := repageSplit(stream, 41, 120, split)
			got, _, err := decodeRec(t, sb, opts, 333)
			c.Check(err == nil, "split %d: %v", split, err)
			if err == nil {
				c.Check(sameSamples(got, stream.ref), "split %d differs from reference", split)
			}
		}

		// A fake OggS marker inside the damaged page body must not be taken as
		// the recovery point; recovery must land on the next real page.
		sb := stream.repage(41)
		pages := tParsePages(t, sb)
		bad := tCorruptBody(sb, pages[6], true)
		first, _ := pageRange(stream, 41, 6)
		L := stream.cumBefore(first)
		recFirst, recLast := pageRange(stream, 41, 7)
		start := stream.cum[recLast] - stream.freshFrames(t, recFirst, recLast)
		got, _, err := decodeRec(t, bad, opts, 129)
		c.Check(err == nil, "fake capture: %v", err)
		if err == nil {
			checkRecovered(t, c, got, stream.ref, ch, L, start, "fake capture")
		}

		// EOS trimming by the final granule, chosen inside the last packet's
		// output so it trims real padding (as an encoder would).
		lastPktFrames := stream.cum[len(stream.cum)-1] - stream.cum[len(stream.cum)-2]
		trimGran := stream.cum[len(stream.cum)-2] + lastPktFrames/2
		sb = stream.repage(41)
		pages = tParsePages(t, sb)
		last := len(pages) - 1
		trimmed := append([]byte(nil), sb...)
		binary.LittleEndian.PutUint64(trimmed[pages[last].start+6:], uint64(trimGran))
		tFixCRC(trimmed[pages[last].start:pages[last].end])
		strictTrim, serr := strictReadAll(trimmed)
		c.Check(serr == nil, "strict eos trim: %v", serr)
		got, r, err := decodeRec(t, trimmed, opts, 97)
		c.Check(err == nil, "eos trim: %v", err)
		if err == nil {
			c.Check(r.Length() == trimGran, "eos trim length %d want %d", r.Length(), trimGran)
			c.Check(int64(len(got)) == trimGran*ch, "eos trim values %d", len(got))
			c.Check(sameSamples(got, strictTrim), "eos trim PCM differs from strict reader")
		}

		// Length is only final after the EOS granule is read; before that it is
		// unknown for a non-seekable stream.
		full := stream.repage(41)
		r, err = ogg.NewRecoveringReader(bytes.NewReader(full), opts)
		c.Check(err == nil, "length init: %v", err)
		if err == nil {
			c.Check(r.Length() == 0, "length before EOF should be unknown, got %d", r.Length())
			firstRead := make([]float32, 64)
			_, _ = r.Read(firstRead)
			c.Check(r.Length() == 0, "length changed too early: %d", r.Length())
		}
	})
}

// repageSplit splits the packet at audio index splitIdx after splitAt bytes,
// placing the prefix alone on a page (no complete packet).
func repageSplit(s *tStream, perPage, splitIdx, splitAt int) []byte {
	if splitAt >= len(s.audio[splitIdx].pkt) {
		splitAt = len(s.audio[splitIdx].pkt) / 255 * 255
	}
	var out []byte
	serial := uint32(0x5eed)
	for i, h := range s.headers {
		flags := byte(0)
		if i == 0 {
			flags = 2
		}
		out = append(out, tBuildPage(serial, uint32(i), 0, flags, [][]byte{h}, nil)...)
	}
	seq := uint32(len(s.headers))
	i := 0
	for i < len(s.audio) {
		if i == splitIdx {
			p := s.audio[i].pkt
			out = append(out, tBuildPage(serial, seq, -1, 0, nil, p[:splitAt])...)
			seq++
			pkts := [][]byte{p[splitAt:]}
			j := i + 1
			for j < len(s.audio) && j < i+perPage {
				pkts = append(pkts, s.audio[j].pkt)
				j++
			}
			flags := byte(1)
			gran := s.cum[j-1]
			if j == len(s.audio) {
				flags |= 4
				gran = s.eos
			}
			out = append(out, tBuildPage(serial, seq, gran, flags, pkts, nil)...)
			seq++
			i = j
			continue
		}
		j := i + perPage
		if j > len(s.audio) {
			j = len(s.audio)
		}
		var pkts [][]byte
		for k := i; k < j; k++ {
			pkts = append(pkts, s.audio[k].pkt)
		}
		flags := byte(0)
		gran := s.cum[j-1]
		if j == len(s.audio) {
			flags = 4
			gran = s.eos
		}
		out = append(out, tBuildPage(serial, seq, gran, flags, pkts, nil)...)
		seq++
		i = j
	}
	return out
}

func TestRecoveryBounds(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		good := ogg.RecoveryOptions{MaxScanBytes: 1 << 20, MaxGapFrames: 1 << 20}
		stream := tLoadStream(t, "long.ogg")
		perPage := 41
		sb := stream.repage(perPage)
		pages := tParsePages(t, sb)
		badCRC := tCorruptBody(sb, pages[6], false)

		for _, bad := range []ogg.RecoveryOptions{{}, {MaxScanBytes: 1}, {MaxGapFrames: 1}} {
			_, err := ogg.NewRecoveringReader(bytes.NewReader(sb), bad)
			c.Check(err != nil, "options %+v accepted", bad)
		}

		// A clean gap and CRC damage recover with generous limits.
		if _, _, err := decodeRec(t, badCRC, good, 113); err != nil {
			c.Check(false, "clean recovery failed: %v", err)
		}

		// Gap over MaxGapFrames fails.
		_, _, err := decodeRec(t, badCRC, ogg.RecoveryOptions{MaxScanBytes: 1 << 20, MaxGapFrames: 1000}, 113)
		c.Check(err != nil, "gap over MaxGapFrames accepted")

		// Scan over MaxScanBytes fails.
		_, _, err = decodeRec(t, badCRC, ogg.RecoveryOptions{MaxScanBytes: 200, MaxGapFrames: 1 << 20}, 113)
		c.Check(err != nil, "scan over MaxScanBytes accepted")

		// A contiguous damaged run larger than MaxScanBytes fails, while the
		// same run below the budget recovers. Use one-packet pages so many
		// pages fit inside a modest budget.
		fine := stream.repage(1)
		finePages := tParsePages(t, fine)
		runBad := append([]byte(nil), fine...)
		for pi := 200; pi <= 300; pi++ {
			runBad = tCorruptBody(runBad, finePages[pi], false)
		}
		runSpan := finePages[300].end - finePages[200].start
		_, _, err = decodeRec(t, runBad, ogg.RecoveryOptions{MaxScanBytes: runSpan / 2, MaxGapFrames: 1 << 20}, 113)
		c.Check(err != nil, "contiguous run larger than MaxScanBytes accepted")
		if _, _, err := decodeRec(t, runBad, ogg.RecoveryOptions{MaxScanBytes: runSpan + 4096, MaxGapFrames: 1 << 20}, 113); err != nil {
			c.Check(false, "contiguous run within MaxScanBytes failed: %v", err)
		}

		// Sequence rewind (huge forward distance) and duplicate (distance 0)
		// must be rejected as recovery points.
		for _, seq := range []uint32{pages[5].seq - 1, pages[5].seq - 2} {
			b := append([]byte(nil), sb...)
			b = tCorruptBody(b, pages[5], false)
			tSetSeq(b, pages[6], seq)
			_, _, err := decodeRec(t, b, good, 113)
			c.Check(err != nil, "sequence %d accepted as recovery point", seq)
		}

		// Foreign serial number.
		b := append([]byte(nil), sb...)
		b = tCorruptBody(b, pages[5], false)
		tSetSerial(b, pages[6], pages[6].serial+1)
		_, _, err = decodeRec(t, b, good, 113)
		c.Check(err != nil, "foreign serial accepted")

		// BOS page in the middle.
		b = append([]byte(nil), sb...)
		b = tCorruptBody(b, pages[5], false)
		b[pages[6].start+5] |= 2
		tFixCRC(b[pages[6].start:pages[6].end])
		_, _, err = decodeRec(t, b, good, 113)
		c.Check(err != nil, "BOS page accepted as recovery point")

		// Sequence numbers use uint32 forward distance: a wrap-around gap is a
		// normal forward jump, while a half-circle distance is rejected.
		wrap := stream.repageSeq(perPage, 0xfffffff0)
		got, r, err := decodeRec(t, wrap, good, 113)
		c.Check(err == nil, "sequence wrap: %v", err)
		if err == nil {
			c.Check(sameSamples(got, stream.ref), "sequence wrap PCM differs")
			c.Check(r.Length() == stream.eos, "sequence wrap length %d", r.Length())
		}
		b = append([]byte(nil), wrap...)
		b = tCorruptBody(b, tParsePages(t, b)[5], false)
		tSetSeq(b, tParsePages(t, b)[6], pages[6].seq-0x80000000)
		_, _, err = decodeRec(t, b, good, 113)
		c.Check(err != nil, "half-circle sequence distance accepted")

		// EOS before an anchor.
		b = append([]byte(nil), sb...)
		last := len(pages) - 1
		b = tCorruptBody(b, pages[last-1], false)
		b = tCorruptBody(b, pages[last], false)
		_, _, err = decodeRec(t, b, good, 113)
		c.Check(err != nil, "EOS before anchor accepted")

		// Physical truncation before an anchor.
		b = append([]byte(nil), sb[:pages[6].start]...)
		b = tCorruptBody(b, tParsePages(t, b)[5], false)
		_, _, err = decodeRec(t, b, good, 113)
		c.Check(err != nil, "physical EOF before anchor accepted")

		// Damaged headers fail at construction.
		hdrBad := tCorruptBody(sb, pages[1], false)
		_, err = ogg.NewRecoveringReader(bytes.NewReader(hdrBad), good)
		c.Check(err != nil, "damaged header accepted")

		// A valid page holding a packet that cannot be decoded must fail: the
		// reader must not guess silence for undecodable audio.
		b = append([]byte(nil), sb...)
		b = tCorruptBody(b, pages[5], false)
		target := pages[7].start + 27 + int(b[pages[7].start+26])
		b[target] = 0xff
		b[target+1] = 0xff
		tFixCRC(b[pages[7].start:pages[7].end])
		_, _, err = decodeRec(t, b, good, 113)
		c.Check(err != nil, "undecodable packet accepted")

		// SetPosition stays unavailable even for a seekable source.
		r, err = ogg.NewRecoveringReader(bytes.NewReader(sb), good)
		c.Check(err == nil, "seekable init: %v", err)
		if err == nil {
			c.Check(r.SetPosition(100) != nil, "SetPosition must fail")
		}

		// Damage before any audio granule was confirmed must fail.
		var pre []byte
		serial := uint32(0xabc)
		pre = append(pre, tBuildPage(serial, 0, 0, 2, [][]byte{stream.headers[0]}, nil)...)
		pre = append(pre, tBuildPage(serial, 1, 0, 0, [][]byte{stream.headers[1], stream.headers[2]}, nil)...)
		audioPage := tBuildPage(serial, 2, stream.cum[0], 0, [][]byte{stream.audio[0].pkt}, nil)
		ap := tParsePages(t, audioPage)
		pre = append(pre, tCorruptBody(audioPage, ap[0], false)...)
		_, err = ogg.NewRecoveringReader(bytes.NewReader(pre), good)
		c.Check(err != nil, "damage before first audio granule accepted")

		// A forward sequence jump after the headers but before any audio granule
		// is confirmed must fail rather than silently start recovery.
		var jump []byte
		jump = append(jump, tBuildPage(serial, 0, 0, 2, [][]byte{stream.headers[0]}, nil)...)
		jump = append(jump, tBuildPage(serial, 1, 0, 0, [][]byte{stream.headers[1], stream.headers[2]}, nil)...)
		jump = append(jump, tBuildPage(serial, 5, -1, 0, [][]byte{stream.audio[0].pkt, stream.audio[1].pkt}, nil)...)
		for i := 2; i < 20; i++ {
			jump = append(jump, tBuildPage(serial, uint32(5+i-1), stream.cum[i], 0, [][]byte{stream.audio[i].pkt}, nil)...)
		}
		_, err = ogg.NewRecoveringReader(bytes.NewReader(jump), good)
		c.Check(err != nil, "sequence jump before first audio granule accepted")
	})
}

func tSetSeq(b []byte, p tPage, seq uint32) {
	binary.LittleEndian.PutUint32(b[p.start+18:], seq)
	tFixCRC(b[p.start:p.end])
}

func tSetSerial(b []byte, p tPage, serial uint32) {
	binary.LittleEndian.PutUint32(b[p.start+14:], serial)
	tFixCRC(b[p.start:p.end])
}
