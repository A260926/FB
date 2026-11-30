package mp4

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"testing"

	"github.com/abema/go-mp4/task_support/fixture"
	"github.com/abema/go-mp4/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Independent, test-local box construction and parsing.
//
// These helpers deliberately do not use the production decoder for anything
// that the assertions rely on: output run and saio addresses are interpreted
// from raw bytes, and sample/record bytes are read back from the output mdat.
// ---------------------------------------------------------------------------

func tU32(v uint32) []byte {
	b := make([]byte, 4)
	binary.BigEndian.PutUint32(b, v)
	return b
}

func tU64(v uint64) []byte {
	b := make([]byte, 8)
	binary.BigEndian.PutUint64(b, v)
	return b
}

func tI32(v int32) []byte {
	return tU32(uint32(v))
}

func tCat(parts ...[]byte) []byte {
	return bytes.Join(parts, nil)
}

func tSmallBox(typ string, parts ...[]byte) []byte {
	payload := tCat(parts...)
	return tCat(tU32(uint32(len(payload)+8)), []byte(typ), payload)
}

func tLargeBox(typ string, parts ...[]byte) []byte {
	payload := tCat(parts...)
	return tCat(tU32(1), []byte(typ), tU64(uint64(len(payload)+16)), payload)
}

func tFullBox(typ string, version uint8, flags uint32, parts ...[]byte) []byte {
	head := []byte{version, byte(flags >> 16), byte(flags >> 8), byte(flags)}
	return tSmallBox(typ, append([][]byte{head}, parts...)...)
}

func tFiller(n int, seed byte) []byte {
	out := make([]byte, n)
	for i := range out {
		out[i] = seed + byte(i*7)
	}
	return out
}

type rawBox struct {
	typ     string
	off     uint64
	size    uint64
	header  uint64
	payload uint64
}

func (b rawBox) end() uint64 { return b.off + b.size }

func tParseBoxes(t *testing.T, data []byte, start, end uint64) []rawBox {
	t.Helper()
	var boxes []rawBox
	for pos := start; pos < end; {
		if end-pos < 8 {
			t.Fatalf("truncated box header at %d", pos)
		}
		size := uint64(binary.BigEndian.Uint32(data[pos:]))
		typ := string(data[pos+4 : pos+8])
		header := uint64(8)
		if size == 1 {
			if end-pos < 16 {
				t.Fatalf("truncated large box header at %d", pos)
			}
			size = binary.BigEndian.Uint64(data[pos+8:])
			header = 16
		} else if size == 0 {
			size = end - pos
		}
		if size < header || pos+size > end {
			t.Fatalf("invalid box %q at %d size %d (end %d)", typ, pos, size, end)
		}
		boxes = append(boxes, rawBox{typ: typ, off: pos, size: size, header: header, payload: pos + header})
		pos += size
	}
	return boxes
}

func tFindBoxes(boxes []rawBox, typ string) []rawBox {
	var out []rawBox
	for _, b := range boxes {
		if b.typ == typ {
			out = append(out, b)
		}
	}
	return out
}

func tReadU32(t *testing.T, data []byte, off uint64) uint32 {
	t.Helper()
	if off+4 > uint64(len(data)) {
		t.Fatalf("u32 read out of range at %d", off)
	}
	return binary.BigEndian.Uint32(data[off:])
}

func tReadI32(t *testing.T, data []byte, off uint64) int32 {
	return int32(tReadU32(t, data, off))
}

func tReadU64(t *testing.T, data []byte, off uint64) uint64 {
	t.Helper()
	if off+8 > uint64(len(data)) {
		t.Fatalf("u64 read out of range at %d", off)
	}
	return binary.BigEndian.Uint64(data[off:])
}

// ---------------------------------------------------------------------------
// Fixture assembly.
// ---------------------------------------------------------------------------

// geom describes absolute positions of the assembled boxes.
type geom struct {
	moofOff    uint64
	mdatOffs   []uint64
	mdatBodies []uint64
}

// assemble places lead, then the moof produced by moofFn, then the mdat bodies.
// moofFn is called twice: once with placeholder geometry to measure the moof,
// and once with the final geometry.  The moof length must not depend on the
// offset values, only on which fields are present.
func tAssemble(t *testing.T, lead []byte, junkBetween []byte, moofFn func(g *geom) []byte, mdatBodies [][]byte, largeMdat []bool) []byte {
	t.Helper()
	placeholder := &geom{moofOff: uint64(len(lead)), mdatOffs: make([]uint64, len(mdatBodies)), mdatBodies: make([]uint64, len(mdatBodies))}
	for i := range placeholder.mdatBodies {
		placeholder.mdatBodies[i] = 8
	}
	moofDummy := moofFn(placeholder)
	moofLen := uint64(len(moofDummy))

	g := &geom{moofOff: uint64(len(lead))}
	cursor := g.moofOff + moofLen
	for i, body := range mdatBodies {
		if i == 1 && junkBetween != nil {
			cursor += uint64(len(junkBetween))
		}
		hdr := uint64(8)
		if i < len(largeMdat) && largeMdat[i] {
			hdr = 16
		}
		g.mdatOffs = append(g.mdatOffs, cursor)
		g.mdatBodies = append(g.mdatBodies, cursor+hdr)
		cursor += hdr + uint64(len(body))
	}

	moof := moofFn(g)
	if uint64(len(moof)) != moofLen {
		t.Fatalf("moof length changed between passes: %d vs %d", moofLen, len(moof))
	}

	var out []byte
	out = append(out, lead...)
	out = append(out, moof...)
	for i, body := range mdatBodies {
		if i == 1 && junkBetween != nil {
			out = append(out, junkBetween...)
		}
		if i < len(largeMdat) && largeMdat[i] {
			out = append(out, tLargeBox("mdat", body)...)
		} else {
			out = append(out, tSmallBox("mdat", body)...)
		}
	}
	return out
}

// sample payload helpers.
func tSample(tag string, n int) []byte {
	out := make([]byte, n)
	for i := range out {
		out[i] = tag[0] + byte(i)
	}
	return out
}

func tPlace(body []byte, rel uint64, samples ...[]byte) {
	pos := rel
	for _, s := range samples {
		copy(body[pos:], s)
		pos += uint64(len(s))
	}
}

// ---------------------------------------------------------------------------
// Media fixture: two tracks, several runs, negative offset, implicit
// successor base, scattered mdats, unused bytes, mixed default sources.
// ---------------------------------------------------------------------------

type mediaFixture struct {
	data []byte

	// Expected sample payloads in output order (traf -> trun -> sample),
	// including zero length entries.
	samples [][]byte
	// Expected per-run sample sizes.
	runSizes [][]uint32
	// Expected per-run (trackID, durations, ctos, flags) for preserved fields.
	trackIDs []uint32
	// Number of runs (truns) per traf.
	runCounts []int
}

func buildMediaFixture(t *testing.T) *mediaFixture {
	t.Helper()

	// Traf 1: absolute base inside mdat A, first run has a negative data
	// offset; second run continues from the first run's end and uses the tfhd
	// default sample size.
	run1 := [][]byte{tSample("V", 10), nil, tSample("W", 7)}
	run1Dur := []uint32{10, 20, 30}
	run1Flags := []uint32{0x01010000, 0x01020000, 0x01030000}
	run1CTO := []int32{-5, 0, 7}

	run2 := [][]byte{tSample("X", 5), tSample("Y", 5)}
	run3 := [][]byte{tSample("P", 4), tSample("Q", 6)}
	run3CTO := []int32{100, 200}
	run4 := [][]byte{tSample("R", 3), tSample("S", 3)}
	run5 := [][]byte{tSample("T", 2), tSample("U", 6)}
	run5Dur := []uint32{11, 22}

	bodyA := tFiller(128, 0x21)
	tPlace(bodyA, 16, run1...)
	tPlace(bodyA, 33, run2...)
	bodyB := tFiller(64, 0x61)
	tPlace(bodyB, 8, run3...)
	tPlace(bodyB, 18, run4...)
	bodyC := tFiller(32, 0x71)
	tPlace(bodyC, 6, run5...)

	lead := tSmallBox("free", tFiller(12, 0x03))
	junk := tSmallBox("skip", tFiller(5, 0x99))

	moofFn := func(g *geom) []byte {
		mdatABody := g.mdatBodies[0]
		base1 := mdatABody + 40
		run1Start := mdatABody + 16
		run3Start := g.mdatBodies[1] + 8

		tfhd1 := tFullBox("tfhd", 0, 0x000001|0x000002|0x000008|0x000010|0x000020,
			tU32(1),
			tU64(base1),
			tU32(3),  // sample description index
			tU32(90), // default duration
			tU32(5),  // default sample size
			tU32(0x02000000),
		)
		tfdt1 := tFullBox("tfdt", 1, 0, tU64(0x0000000200000001))
		trun1 := tFullBox("trun", 1, 0x000001|0x000100|0x000200|0x000400|0x000800,
			tU32(3), tI32(int32(run1Start)-int32(base1)),
			tU32(run1Dur[0]), tU32(uint32(len(run1[0]))), tU32(run1Flags[0]), tI32(run1CTO[0]),
			tU32(run1Dur[1]), tU32(0), tU32(run1Flags[1]), tI32(run1CTO[1]),
			tU32(run1Dur[2]), tU32(uint32(len(run1[2]))), tU32(run1Flags[2]), tI32(run1CTO[2]),
		)
		// No data offset: continues from the previous run's data end.
		trun2 := tFullBox("trun", 0, 0x000000,
			tU32(2),
		)
		freeInTraf := tSmallBox("free", []byte("INNER-FREE"))

		tfhd2 := tFullBox("tfhd", 0, 0x000000, tU32(2))
		tfdt2 := tFullBox("tfdt", 0, 0, tU32(12345))
		trun3 := tFullBox("trun", 0, 0x000001|0x000200|0x000800,
			tU32(2), tI32(int32(run3Start)-int32(base1+3)),
			tU32(uint32(len(run3[0]))), tI32(run3CTO[0]),
			tU32(uint32(len(run3[1]))), tI32(run3CTO[1]),
		)
		// No data offset and no sample sizes: continues and uses the trex
		// default sample size for track 2.
		trun4 := tFullBox("trun", 0, 0x000000, tU32(2))

		// Track 3: implicit base (neither explicit form).  Its first run has a
		// signed data offset relative to the previous traf's data end; the
		// second run follows implicitly and carries durations/flags.
		tfhd3 := tFullBox("tfhd", 0, 0x000008|0x000020, tU32(3), tU32(45), tU32(0x01050000))
		tfdt3 := tFullBox("tfdt", 1, 0, tU64(0x0000000300000000))
		run5Start := g.mdatBodies[2] + 6
		cont2 := g.mdatBodies[1] + 18 + 6 // end of trun4's samples
		trun5 := tFullBox("trun", 0, 0x000001|0x000200|0x000100|0x000400,
			tU32(2), tI32(int32(run5Start)-int32(cont2)),
			tU32(run5Dur[0]), tU32(uint32(len(run5[0]))), tU32(0x01060000),
			tU32(run5Dur[1]), tU32(uint32(len(run5[1]))), tU32(0x01070000),
		)
		// Explicit zero-sized sample: no bytes, but the entry is retained.
		trun6 := tFullBox("trun", 0, 0x000200, tU32(1), tU32(0))

		traf1 := tSmallBox("traf", tfhd1, tfdt1, freeInTraf, trun1, trun2)
		traf2 := tSmallBox("traf", tfhd2, tfdt2, trun3, trun4)
		traf3 := tSmallBox("traf", tfhd3, tfdt3, trun5, trun6)
		return tLargeBox("moof", tFullBox("mfhd", 0, 0, tU32(77)), traf1, traf2, traf3)
	}

	// moov/mvex/trex: track 2 relies on the trex default sample size for its
	// final run.
	trax2 := tSmallBox("trak", tSmallBox("mdia", tSmallBox("minf", tSmallBox("stbl"))))
	trex2 := tFullBox("trex", 0, 0, tU32(2), tU32(1), tU32(50), tU32(3), tU32(0))
	trex3 := tFullBox("trex", 0, 0, tU32(3), tU32(1), tU32(0), tU32(3), tU32(0))
	moov := tSmallBox("moov",
		tSmallBox("mvhd", tFullBox("mvhd", 0, 0)),
		trax2,
		tSmallBox("mvex", trex2, trex3),
	)
	// The moov is placed after the media data; the repacker only reads it.
	data := tAssemble(t, lead, junk, moofFn, [][]byte{bodyA, bodyB, bodyC}, []bool{false, false, false})
	data = append(data, moov...)

	return &mediaFixture{
		data: data,
		samples: [][]byte{
			run1[0], run1[1], run1[2], run2[0], run2[1],
			run3[0], run3[1], run4[0], run4[1],
			run5[0], run5[1], nil,
		},
		runSizes:  [][]uint32{{10, 0, 7}, {5, 5}, {4, 6}, {3, 3}, {2, 6}, {0}},
		trackIDs:  []uint32{1, 1, 2, 2, 3, 3},
		runCounts: []int{2, 2, 2},
	}
}

func TestRepackMedia(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		fx := buildMediaFixture(t)

		moofOff := uint64(len(tSmallBox("free", tFiller(12, 0x03))))
		src := bytes.NewReader(fx.data)
		src.Seek(7, io.SeekStart)

		var out bytes.Buffer
		err := RepackFragment(src, moofOff, &out)
		c.Check(err == nil, "RepackFragment failed: %v", err)
		if err != nil {
			return
		}
		pos, _ := src.Seek(0, io.SeekCurrent)
		c.Check(pos == 7, "source cursor not restored: %d", pos)

		got := out.Bytes()
		top := tParseBoxes(t, got, 0, uint64(len(got)))
		c.Check(len(top) == 2, "expected one moof and one mdat, got %d boxes", len(top))
		if len(top) != 2 {
			return
		}
		c.Check(top[0].typ == "moof" && top[0].off == 0, "moof is not first at offset 0")
		c.Check(top[1].typ == "mdat", "mdat is not second")

		moof := top[0]
		mdat := top[1]
		children := tParseBoxes(t, got, moof.payload, moof.end())
		c.Check(len(tFindBoxes(children, "mfhd")) == 1, "expected exactly one mfhd")
		traf1ChildrenForFree := tParseBoxes(t, got, tFindBoxes(children, "traf")[0].payload, tFindBoxes(children, "traf")[0].end())
		c.Check(len(tFindBoxes(traf1ChildrenForFree, "free")) == 1, "traf free box not preserved")

		trafs := tFindBoxes(children, "traf")
		c.Check(len(trafs) == 3, "expected three trafs, got %d", len(trafs))

		// The mdat body must be exactly the concatenation of the expected
		// samples: no filler, no unused source bytes, original order.
		var expected []byte
		for _, s := range fx.samples {
			expected = append(expected, s...)
		}
		body := got[mdat.payload:mdat.end()]
		c.Check(bytes.Equal(body, expected), "mdat body is not the expected sample concatenation: got %d bytes want %d", len(body), len(expected))

		// Walk the output run metadata and verify that every data offset lands
		// on the real bytes of that run.
		sampleCursor := mdat.payload
		runIdx := 0
		sampleIdx := 0
		for ti, traf := range trafs {
			kids := tParseBoxes(t, got, traf.payload, traf.end())
			tfhds := tFindBoxes(kids, "tfhd")
			c.Check(len(tfhds) == 1, "traf %d: expected one tfhd", ti)
			if len(tfhds) != 1 {
				continue
			}
			flags := tReadU32(t, got, tfhds[0].payload) & 0x00ffffff
			c.Check(flags&0x000001 == 0, "traf %d: base_data_offset still present", ti)
			c.Check(flags&0x020000 != 0, "traf %d: default-base-is-moof not set", ti)
			trackID := tReadU32(t, got, tfhds[0].payload+4)
			c.Check(trackID == fx.trackIDs[ti*2], "traf %d: track ID %d want %d", ti, trackID, fx.trackIDs[ti*2])

			truns := tFindBoxes(kids, "trun")
			wantTruns := fx.runCounts[ti]
			c.Check(len(truns) == wantTruns, "traf %d: expected %d truns, got %d", ti, wantTruns, len(truns))
			for ri, trun := range truns {
				runFlags := tReadU32(t, got, trun.payload) & 0x00ffffff
				c.Check(runFlags&0x000001 != 0, "traf %d run %d: data offset missing", ti, ri)
				count := tReadU32(t, got, trun.payload+4)
				offset := tReadI32(t, got, trun.payload+8)
				sizes := fx.runSizes[runIdx]
				c.Check(count == uint32(len(sizes)), "traf %d run %d: sample count %d want %d", ti, ri, count, len(sizes))
				if uint32(len(sizes)) != count {
					break
				}
				if offset >= 0 {
					// Read the run's bytes at the address given by the new offset.
					var want []byte
					k := sampleIdx
					for _, size := range sizes {
						if uint64(len(fx.samples[k])) != uint64(size) {
							want = nil
							break
						}
						want = append(want, fx.samples[k]...)
						k++
					}
					start := uint64(offset)
					c.Check(start+uint64(len(want)) <= uint64(len(got)),
						"traf %d run %d: run bytes out of output range", ti, ri)
					if start+uint64(len(want)) <= uint64(len(got)) {
						c.Check(bytes.Equal(got[start:start+uint64(len(want))], want),
							"traf %d run %d: bytes at data offset do not match the samples", ti, ri)
					}
				}
				c.Check(offset >= 0 && uint64(offset) == sampleCursor-moof.off,
					"traf %d run %d: data offset %d does not point at %d", ti, ri, offset, sampleCursor-moof.off)
				if trun.payload+12+uint64(len(sizes))*4 <= trun.end() && ti == 0 && ri == 0 {
					// spot check preserved durations/flags/cto for the first run
					entry := trun.payload + 12
					c.Check(tReadU32(t, got, entry+4) == sizes[0], "first entry size changed")
					c.Check(tReadU32(t, got, entry+8) == 0x01010000, "first entry flags changed")
					c.Check(tReadI32(t, got, entry+12) == -5, "first entry composition offset changed")
				}
				for range sizes {
					sampleCursor += uint64(len(fx.samples[sampleIdx]))
					sampleIdx++
				}
				runIdx++
			}
		}
		c.Check(sampleCursor == mdat.end(), "runs do not cover the whole mdat body: consumed %d of %d", sampleCursor-mdat.payload, mdat.end()-mdat.payload)

		// Preserved defaults and entry fields.
		traf0Kids := tParseBoxes(t, got, trafs[0].payload, trafs[0].end())
		tfhd0 := tFindBoxes(traf0Kids, "tfhd")[0]
		tf0 := tReadU32(t, got, tfhd0.payload) & 0x00ffffff
		c.Check(tf0&0x000002 != 0 && tReadU32(t, got, tfhd0.payload+8) == 3, "sample description index lost")
		c.Check(tf0&0x000008 != 0 && tReadU32(t, got, tfhd0.payload+12) == 90, "default duration lost")
		c.Check(tf0&0x000010 != 0 && tReadU32(t, got, tfhd0.payload+16) == 5, "default sample size lost")
		c.Check(tf0&0x000020 != 0 && tReadU32(t, got, tfhd0.payload+20) == 0x02000000, "default sample flags lost")

		traf2Kids := tParseBoxes(t, got, trafs[2].payload, trafs[2].end())
		tfhd2Out := tFindBoxes(traf2Kids, "tfhd")[0]
		tf2 := tReadU32(t, got, tfhd2Out.payload) & 0x00ffffff
		c.Check(tf2&0x000010 == 0, "tfhd gained a default sample size")
		c.Check(tf2&0x000008 != 0 && tReadU32(t, got, tfhd2Out.payload+8) == 45, "track 3 default duration lost")
		c.Check(tf2&0x000020 != 0 && tReadU32(t, got, tfhd2Out.payload+12) == 0x01050000, "track 3 default flags lost")
		trun5Out := tFindBoxes(traf2Kids, "trun")[0]
		e := trun5Out.payload + 12
		c.Check(tReadU32(t, got, e) == 11, "track 3 first duration lost")
		c.Check(tReadU32(t, got, e+4) == 2, "track 3 first sample size lost")
		c.Check(tReadU32(t, got, e+8) == 0x01060000, "track 3 first sample flags lost")
		c.Check(tReadU32(t, got, e+12) == 22, "track 3 second duration lost")
		c.Check(tReadU32(t, got, e+16) == 6, "track 3 second sample size lost")
		c.Check(tReadU32(t, got, e+20) == 0x01070000, "track 3 second sample flags lost")

		// The final explicit zero-sized sample survives as an entry.
		trun6Out := tFindBoxes(traf2Kids, "trun")[1]
		c.Check(tReadU32(t, got, trun6Out.payload+4) == 1, "zero-sized sample entry dropped")
		c.Check(tReadU32(t, got, trun6Out.payload+12) == 0, "zero-sized sample entry size changed")

		// Zero-sized sample entry is retained in the rewritten trun.
		firstTraf := tParseBoxes(t, got, trafs[0].payload, trafs[0].end())
		firstTrun := tFindBoxes(firstTraf, "trun")[0]
		c.Check(tReadU32(t, got, firstTrun.payload+4) == 3, "zero-sized sample was dropped")

		// Short reads are handled by io.ReadFull in the copy loop.
		shortSrc := &slowReader{data: fx.data}
		var shortOut bytes.Buffer
		err = RepackFragment(shortSrc, moofOff, &shortOut)
		c.Check(err == nil, "short-read reader failed: %v", err)
		c.Check(bytes.Equal(shortOut.Bytes(), got), "short-read output differs from direct output")

		// tfdt and mfhd content are preserved verbatim.
		tfdt := tFindBoxes(firstTraf, "tfdt")
		c.Check(len(tfdt) == 1 && tReadU64(t, got, tfdt[0].payload+4) == 0x0000000200000001, "tfdt v1 value not preserved")
		mfhd := tFindBoxes(children, "mfhd")[0]
		c.Check(tReadU32(t, got, mfhd.payload+4) == 77, "mfhd sequence number changed")
	})
}

// ---------------------------------------------------------------------------
// Auxiliary record fixture.
// ---------------------------------------------------------------------------

type auxFixture struct {
	data []byte
	// Expected output sample bytes in order.
	samples [][]byte
	// Expected external record bytes for traf 1.
	external []byte
	// Embedded senc record bytes for traf 2.
	embedded []byte
	// Original senc record bytes for comparison.
}

func buildAuxFixture(t *testing.T) *auxFixture {
	t.Helper()

	s1 := [][]byte{tSample("a", 3), tSample("b", 2), tSample("c", 4)}
	s2 := [][]byte{tSample("d", 5), tSample("e", 5)}
	external := []byte{0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5}
	embedded := []byte{0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7}
	saizSizes := []byte{2, 3, 1} // total 6, matches external

	bodyA := tFiller(64, 0x11)
	tPlace(bodyA, 8, s1...)
	bodyB := tFiller(64, 0x31)
	tPlace(bodyB, 16, s2...)
	bodyC := tFiller(32, 0x51)
	tPlace(bodyC, 4, external)

	moofFn := func(g *geom) []byte {
		base1 := uint64(g.moofOff) // default-base-is-moof for traf 1
		run1Start := g.mdatBodies[0] + 8
		recordsAbs := g.mdatBodies[2] + 4
		tfhd1 := tFullBox("tfhd", 0, 0x020000, tU32(1))
		tfdt1 := tFullBox("tfdt", 0, 0, tU32(9))
		trun1 := tFullBox("trun", 0, 0x000001|0x000200|0x000100|0x000800,
			tU32(3), tI32(int32(run1Start)-int32(base1)),
			tU32(1), tU32(uint32(len(s1[0]))), tI32(0),
			tU32(2), tU32(uint32(len(s1[1]))), tI32(10),
			tU32(3), tU32(uint32(len(s1[2]))), tI32(20),
		)
		saiz1 := tFullBox("saiz", 0, 0x000001, tCat([]byte("cenc"), tU32(0x42), []byte{0}, tU32(3), saizSizes))
		// Input saio is version 1 with a small value: the output must choose
		// version 0 and recompute the address.
		saio1 := tFullBox("saio", 1, 0x000001, []byte("cenc"), tU32(0x42), tU32(1), tU64(recordsAbs-base1))

		traf1 := tSmallBox("traf", tfhd1, tfdt1, saiz1, saio1, trun1)

		// Traf 2 uses an absolute base (with the field present) so the rewritten
		// tfhd shrinks; the embedded senc and saio addresses must follow.
		base2 := uint64(0)
		run2Start := g.mdatBodies[1] + 16
		tfhd2 := tFullBox("tfhd", 0, 0x000001, tU32(2), tU64(base2))
		tfdt2 := tFullBox("tfdt", 1, 0, tU64(0x0000000100000000))
		saiz2 := tFullBox("saiz", 0, 0, []byte{4}, tU32(2))
		// The saio offset is computed once the senc position is known.  The
		// senc payload is 8 bytes of header plus 8 record bytes.
		// We locate the senc by building the traf with a placeholder first.
		buildTraf2 := func(saioOffset uint64) []byte {
			saio2 := tFullBox("saio", 0, 0, tU32(1), tU32(uint32(saioOffset)))
			senc := tFullBox("senc", 0, 0, tU32(2), embedded)
			trun2 := tFullBox("trun", 0, 0x000001|0x000200,
				tU32(2), tI32(int32(run2Start)-int32(base2)),
				tU32(uint32(len(s2[0]))), tU32(uint32(len(s2[1]))),
			)
			return tSmallBox("traf", tfhd2, tfdt2, saiz2, saio2, senc, trun2)
		}

		// Measure the senc record position inside traf 2.  Only the saio value
		// changes between passes, not its size, so a placeholder is enough to
		// locate the records relative to the moof.
		placeholderTraf2 := buildTraf2(0)
		mfhd := tFullBox("mfhd", 0, 0, tU32(7))
		moofPlaceholder := tSmallBox("moof", mfhd, traf1, placeholderTraf2)
		placeholderChildren := tParseBoxes(t, moofPlaceholder, 8, uint64(len(moofPlaceholder)))
		trafsPH := tFindBoxes(placeholderChildren, "traf")
		kidsPH := tParseBoxes(t, moofPlaceholder, trafsPH[1].payload, trafsPH[1].end())
		sencPH := tFindBoxes(kidsPH, "senc")[0]
		recordOffsetInMoof := sencPH.payload + 8

		traf2 := buildTraf2(recordOffsetInMoof)
		return tSmallBox("moof", mfhd, traf1, traf2)
	}

	data := tAssemble(t, nil, nil, moofFn, [][]byte{bodyA, bodyB, bodyC}, []bool{false, false, true})
	return &auxFixture{
		data:     data,
		samples:  append(append([][]byte{}, s1...), s2...),
		external: external,
		embedded: embedded,
	}
}

func TestRepackAux(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		fx := buildAuxFixture(t)

		src := bytes.NewReader(fx.data)
		src.Seek(5, io.SeekStart)
		var out bytes.Buffer
		err := RepackFragment(src, 0, &out)
		c.Check(err == nil, "RepackFragment failed: %v", err)
		if err != nil {
			return
		}
		pos, _ := src.Seek(0, io.SeekCurrent)
		c.Check(pos == 5, "source cursor not restored: %d", pos)

		got := out.Bytes()
		top := tParseBoxes(t, got, 0, uint64(len(got)))
		c.Check(len(top) == 2 && top[0].typ == "moof" && top[0].off == 0 && top[1].typ == "mdat",
			"unexpected output box layout")
		if len(top) != 2 {
			return
		}
		moof := top[0]
		mdat := top[1]
		children := tParseBoxes(t, got, moof.payload, moof.end())
		trafs := tFindBoxes(children, "traf")
		c.Check(len(trafs) == 2, "expected two trafs, got %d", len(trafs))
		if len(trafs) != 2 {
			return
		}

		// mdat body: all samples in order, then external records, nothing else.
		var expected []byte
		for _, s := range fx.samples {
			expected = append(expected, s...)
		}
		sampleBytes := len(expected)
		expected = append(expected, fx.external...)
		c.Check(bytes.Equal(got[mdat.payload:mdat.end()], expected),
			"mdat body mismatch: got %d bytes want %d", mdat.end()-mdat.payload, len(expected))

		// Traf 1: external records after all samples.
		kids1 := tParseBoxes(t, got, trafs[0].payload, trafs[0].end())
		saiz1 := tFindBoxes(kids1, "saiz")
		saio1 := tFindBoxes(kids1, "saio")
		c.Check(len(saiz1) == 1 && len(saio1) == 1, "traf 1: missing saiz/saio")
		truns1 := tFindBoxes(kids1, "trun")
		c.Check(len(truns1) == 1, "traf 1: expected one trun")
		if len(saiz1) == 1 && len(saio1) == 1 && len(truns1) == 1 {
			// aux_info_type presence and content preserved.
			saizFlags := tReadU32(t, got, saiz1[0].payload) & 0x00ffffff
			saioFlags := tReadU32(t, got, saio1[0].payload) & 0x00ffffff
			c.Check(saizFlags&1 == 1 && saioFlags&1 == 1, "aux_info_type presence lost")
			c.Check(string(got[saiz1[0].payload+4:saiz1[0].payload+8]) == "cenc", "saiz aux type changed")
			c.Check(string(got[saio1[0].payload+4:saio1[0].payload+8]) == "cenc", "saio aux type changed")
			c.Check(tReadU32(t, got, saiz1[0].payload+8) == 0x42, "saiz aux param changed")
			c.Check(tReadU32(t, got, saio1[0].payload+8) == 0x42, "saio aux param changed")
			c.Check(tReadU32(t, got, saiz1[0].payload+13) == 3, "saiz sample count changed")

			// Output saio must be version 0 (small address) even though the
			// input was version 1.
			saioVer := got[saio1[0].payload]
			c.Check(saioVer == 0, "saio version %d, want 0 for a small address", saioVer)
			entryCount := tReadU32(t, got, saio1[0].payload+12)
			c.Check(entryCount == 1, "saio entry count %d", entryCount)
			if saioVer == 0 {
				addr := uint64(tReadU32(t, got, saio1[0].payload+16))
				want := mdat.payload + uint64(sampleBytes)
				c.Check(addr == want, "external saio address %d want %d", addr, want)
				c.Check(bytes.Equal(got[addr:addr+uint64(len(fx.external))], fx.external),
					"external records not found at saio address")
			}
		}

		// Traf 2: embedded senc stays in place; saio points at its records.
		kids2 := tParseBoxes(t, got, trafs[1].payload, trafs[1].end())
		saiz2 := tFindBoxes(kids2, "saiz")
		saio2 := tFindBoxes(kids2, "saio")
		senc2 := tFindBoxes(kids2, "senc")
		c.Check(len(saiz2) == 1 && len(saio2) == 1 && len(senc2) == 1,
			"traf 2: missing saiz/saio/senc")
		if len(saiz2) == 1 && len(saio2) == 1 && len(senc2) == 1 {
			saizFlags := tReadU32(t, got, saiz2[0].payload) & 0x00ffffff
			saioFlags := tReadU32(t, got, saio2[0].payload) & 0x00ffffff
			c.Check(saizFlags&1 == 0 && saioFlags&1 == 0, "unexpected aux_info_type flag")
			c.Check(tReadU32(t, got, saiz2[0].payload+5) == 2, "saiz sample count changed")
			c.Check(got[saiz2[0].payload+4] == 4, "saiz default size changed")

			c.Check(tReadU32(t, got, senc2[0].payload+4) == 2, "senc sample count changed")
			recordsAbs := senc2[0].payload + 8
			c.Check(bytes.Equal(got[recordsAbs:recordsAbs+8], fx.embedded), "embedded senc records changed")
			saioVer := got[saio2[0].payload]
			c.Check(saioVer == 0, "embedded saio version %d", saioVer)
			if saioVer == 0 {
				addr := uint64(tReadU32(t, got, saio2[0].payload+8))
				c.Check(addr == recordsAbs, "embedded saio address %d want %d (recomputed after box size changes)", addr, recordsAbs)
			}
		}

		// The embedded senc must not have been moved into the mdat.
		c.Check(!bytes.Contains(got[mdat.payload:mdat.end()], fx.embedded), "embedded records leaked into mdat")

		// Walk every sample via the output run metadata and read its bytes from
		// the output, independently of the fixture's expectations above.
		readSamples := func() [][]byte {
			var samples [][]byte
			children := tParseBoxes(t, got, moof.payload, moof.end())
			for _, traf := range tFindBoxes(children, "traf") {
				kids := tParseBoxes(t, got, traf.payload, traf.end())
				tfhds := tFindBoxes(kids, "tfhd")
				if len(tfhds) != 1 {
					return nil
				}
				tfhdFlags := tReadU32(t, got, tfhds[0].payload) & 0x00ffffff
				var defaultSize uint32
				pos := tfhds[0].payload + 4
				if tfhdFlags&0x01 != 0 {
					pos += 8
				}
				if tfhdFlags&0x02 != 0 {
					pos += 4
				}
				if tfhdFlags&0x08 != 0 {
					pos += 4
				}
				if tfhdFlags&0x10 != 0 {
					defaultSize = tReadU32(t, got, pos)
				}
				last := uint64(0)
				for _, trun := range tFindBoxes(kids, "trun") {
					flags := tReadU32(t, got, trun.payload) & 0x00ffffff
					count := tReadU32(t, got, trun.payload+4)
					var runPos uint64
					if flags&0x01 != 0 {
						runPos = moof.off + uint64(int64(tReadI32(t, got, trun.payload+8)))
					} else {
						runPos = last
					}
					entry := trun.payload + 12
					if flags&0x04 != 0 {
						entry += 4
					}
					entryLen := uint64(0)
					for _, bit := range []uint32{0x100, 0x200, 0x400, 0x800} {
						if flags&bit != 0 {
							entryLen += 4
						}
					}
					for i := uint32(0); i < count; i++ {
						size := defaultSize
						if flags&0x200 != 0 {
							pos := entry
							if flags&0x100 != 0 {
								pos += 4
							}
							size = tReadU32(t, got, pos)
						}
						if runPos+uint64(size) > uint64(len(got)) {
							t.Fatalf("sample range out of output: runPos=%d size=%d flags=%#x count=%d", runPos, size, flags, count)
						}
						samples = append(samples, got[runPos:runPos+uint64(size)])
						runPos += uint64(size)
						entry += entryLen
					}
					last = runPos
				}
			}
			return samples
		}
		gotSamples := readSamples()
		c.Check(len(gotSamples) == len(fx.samples), "output sample count %d want %d", len(gotSamples), len(fx.samples))
		if len(gotSamples) == len(fx.samples) {
			for i := range fx.samples {
				c.Check(bytes.Equal(gotSamples[i], fx.samples[i]), "sample %d bytes differ", i)
			}
			// The zero-sized auxiliary sample exists but contributes no bytes.
			c.Check(mdat.end()-mdat.payload == uint64(sampleBytes+len(fx.external)), "mdat body size changed")
		}
	})
}

// TestRepackLargeFields exercises the 64-bit box header and saio version
// selection logic without streaming a multi-gigabyte file.
func TestRepackLargeFields(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Box header sizing thresholds.
		hs, ok := repackHeaderSize(0)
		c.Check(ok && hs == SmallHeaderSize, "empty payload should use a 32-bit header")
		hs, ok = repackHeaderSize(repackMaxUint32 - SmallHeaderSize)
		c.Check(ok && hs == SmallHeaderSize, "boundary payload should use a 32-bit header")
		hs, ok = repackHeaderSize(repackMaxUint32 - SmallHeaderSize + 1)
		c.Check(ok && hs == LargeHeaderSize, "over-boundary payload should use a 64-bit header")
		hs, ok = repackHeaderSize(repackMaxUint32 + 100)
		c.Check(ok && hs == LargeHeaderSize, "large payload should use a 64-bit header")

		// 64-bit header encoding.
		huge := repackMaxUint32 + 100
		hdr, err := repackEncodeHeader(BoxTypeMdat(), huge, LargeHeaderSize)
		c.Check(err == nil, "encode large header: %v", err)
		if len(hdr) == 16 {
			c.Check(binary.BigEndian.Uint32(hdr) == 1, "large header size field must be 1")
			c.Check(string(hdr[4:8]) == "mdat", "large header type wrong")
			c.Check(binary.BigEndian.Uint64(hdr[8:]) == huge, "large header size value wrong")
		}
		hdr, err = repackEncodeHeader(BoxTypeMdat(), 123, SmallHeaderSize)
		c.Check(err == nil && len(hdr) == 8, "encode small header: %v", err)
		if len(hdr) == 8 {
			c.Check(binary.BigEndian.Uint32(hdr) == 123, "small header size wrong")
		}

		// saio version selection and encoding sizes.
		aux := &repackAux{}
		c.Check(repackSaioVersion(0) == 0, "zero address should use version 0")
		c.Check(repackSaioVersion(repackMaxUint32) == 0, "32-bit address should use version 0")
		c.Check(repackSaioVersion(repackMaxUint32+1) == 1, "over-32-bit address should use version 1")
		v0 := repackEncodeSaio(aux, 0, 0x1234)
		c.Check(len(v0) == 4+4+4, "saio v0 payload size %d", len(v0))
		c.Check(v0[0] == 0 && binary.BigEndian.Uint32(v0[8:]) == 0x1234, "saio v0 encoding wrong")
		v1 := repackEncodeSaio(aux, 1, 0x1_0000_1234)
		c.Check(len(v1) == 4+4+8, "saio v1 payload size %d", len(v1))
		c.Check(v1[0] == 1 && binary.BigEndian.Uint64(v1[8:]) == 0x1_0000_1234, "saio v1 encoding wrong")

		// aux_info_type presence is preserved in the rendered saio.
		aux.auxPresent = true
		aux.auxType = [4]byte{'c', 'e', 'n', 'c'}
		aux.auxParam = 0x99
		v0 = repackEncodeSaio(aux, 0, 7)
		c.Check(len(v0) == 4+8+4+4, "saio v0 aux payload size %d", len(v0))
		c.Check(binary.BigEndian.Uint32(v0)&0xffffff == 1, "aux flag not rendered")
		c.Check(string(v0[4:8]) == "cenc" && binary.BigEndian.Uint32(v0[8:]) == 0x99, "aux info not rendered")

		// tfhd rendering drops the absolute base and forces default-base-is-moof.
		var tfhd Tfhd
		tfhd.Version = 0
		tfhd.Flags = [3]byte{0, 0, 0}
		tfhd.TrackID = 9
		tfhd.BaseDataOffset = 0xdeadbeef
		tfhd.SetFlags(0x000001 | 0x000010 | 0x020000)
		tfhd.DefaultSampleSize = 33
		out := repackEncodeTfhd(&tfhd)
		flags := binary.BigEndian.Uint32(out) & 0xffffff
		c.Check(flags&0x000001 == 0, "absolute base not removed")
		c.Check(flags&0x020000 != 0, "default-base-is-moof not set")
		c.Check(binary.BigEndian.Uint32(out[4:]) == 9, "track ID changed")
		c.Check(binary.BigEndian.Uint32(out[8:]) == 33, "default sample size changed")
		c.Check(len(out) == 12, "tfhd payload size %d", len(out))
	})
}

// ---------------------------------------------------------------------------
// Rejection tests.
// ---------------------------------------------------------------------------

func TestRepackReject(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		checkReject := func(name string, data []byte, moofOff uint64) {
			src := bytes.NewReader(data)
			src.Seek(3, io.SeekStart)
			var out bytes.Buffer
			err := RepackFragment(src, moofOff, &out)
			c.Check(err != nil, "%s: expected an error", name)
			c.Check(out.Len() == 0, "%s: wrote %d bytes before rejecting", name, out.Len())
			pos, _ := src.Seek(0, io.SeekCurrent)
			c.Check(pos == 3, "%s: source cursor not restored: %d", name, pos)
		}

		// Builds a moof at offset 0 plus one mdat with the given body, using a
		// callback that receives the mdat body offset (for data offsets).
		build := func(moofFn func(mdatBody uint64) []byte, mdatBody []byte) []byte {
			dummy := moofFn(0)
			moofLen := uint64(len(dummy))
			return append(moofFn(moofLen+8), tSmallBox("mdat", mdatBody)...)
		}

		basicTfhd := func(flags uint32, extra ...[]byte) []byte {
			parts := [][]byte{tU32(1)}
			parts = append(parts, extra...)
			return tFullBox("tfhd", 0, flags, parts...)
		}
		trun := func(off int32, sizes ...uint32) []byte {
			parts := [][]byte{tU32(uint32(len(sizes))), tI32(off)}
			for _, s := range sizes {
				parts = append(parts, tU32(s))
			}
			return tFullBox("trun", 0, 0x000001|0x000200, parts...)
		}

		// Both explicit base forms.
		data := build(func(md uint64) []byte {
			tfhd := tFullBox("tfhd", 0, 0x000001|0x020000, tU32(1), tU64(0))
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, trun(8, 4)))
		}, tFiller(16, 1))
		checkReject("both bases", data, 0)

		// Sample outside every mdat.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, trun(int32(md+200), 4)))
		}, tFiller(16, 1))
		checkReject("sample outside mdat", data, 0)

		// Unsupported box inside moof and inside traf.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("trak"), tSmallBox("traf", tfhd, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("unsupported box in moof", data, 0)

		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, tSmallBox("mdat"), trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("unsupported box in traf", data, 0)

		// Duplicate track ID.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, trun(int32(md), 4)),
				tSmallBox("traf", tfhd, trun(int32(md)+4, 4)))
		}, tFiller(16, 1))
		checkReject("duplicate track", data, 0)

		// Track ID zero.
		data = build(func(md uint64) []byte {
			tfhd := tFullBox("tfhd", 0, 0x020000, tU32(0))
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("track id zero", data, 0)

		// Default sample size needed but no trex and no default.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			tr := tFullBox("trun", 0, 0x000001, tU32(1), tI32(int32(md)))
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, tr))
		}, tFiller(16, 1))
		checkReject("missing trex", data, 0)

		// saiz without saio and saio without saiz.
		saiz := func(count uint32) []byte {
			return tFullBox("saiz", 0, 0, []byte{2}, tU32(count))
		}
		saio := func(ver uint8, entries uint32, off uint64) []byte {
			if ver == 0 {
				return tFullBox("saio", 0, 0, tU32(entries), tU32(uint32(off)))
			}
			return tFullBox("saio", 1, 0, tU32(entries), tU64(off))
		}
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saiz(1), trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("saiz only", data, 0)

		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saio(0, 1, md), trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("saio only", data, 0)

		// Orphan senc.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			senc := tFullBox("senc", 0, 0, tU32(1), []byte{1, 2})
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, senc, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("orphan senc", data, 0)

		// Multiple saio offsets.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			// One sample, one record byte at md; entry_count = 2.
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saiz(1), saio(0, 2, md), trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("multiple saio offsets", data, 0)

		// saiz sample count mismatch.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saiz(2), saio(0, 1, md), trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("saiz count mismatch", data, 0)

		// Records outside any mdat and not matching senc.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saiz(1), saio(0, 1, md+500), trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("records outside mdat", data, 0)

		// Records overlapping a sample.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saiz(2), saio(0, 1, md), trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("records overlap samples", data, 0)

		// Two trafs with overlapping records.
		data = build(func(md uint64) []byte {
			tfhd1 := tFullBox("tfhd", 0, 0x020000, tU32(1))
			tfhd2 := tFullBox("tfhd", 0, 0x020000, tU32(2))
			// Samples after the record bytes.
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd1, saiz(1), saio(0, 1, md), trun(int32(md)+8, 2)),
				tSmallBox("traf", tfhd2, saiz(1), saio(0, 1, md), trun(int32(md)+10, 2)))
		}, tFiller(32, 1))
		checkReject("records overlap each other", data, 0)

		// senc sample count mismatch.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			saiz := tFullBox("saiz", 0, 0, []byte{2}, tU32(1)) // one sample of 2 bytes
			// saio points at the senc records (after the 8 byte header).
			var sencPos func(moofLen uint64) uint64
			_ = sencPos
			senc := tFullBox("senc", 0, 0, tU32(2), []byte{1, 2}) // count 2 != saiz count 1
			// We cannot easily know the senc position here, so point saio into
			// the mdat and rely on the count check to fire first.
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saiz, saio(0, 1, md), senc, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("senc count mismatch", data, 0)

		// Truncated file: the top level moof claims more bytes than exist.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("truncated file", data[:len(data)-6], 0)

		// Unknown moof offset.
		checkReject("missing moof", data, 4096)

		// Later-track error must not write anything.
		data = build(func(md uint64) []byte {
			tfhd1 := tFullBox("tfhd", 0, 0x020000, tU32(1))
			tfhd2 := tFullBox("tfhd", 0, 0x020000, tU32(2))
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd1, trun(int32(md), 4)),
				tSmallBox("traf", tfhd2, trun(int32(md)+1000, 4)))
		}, tFiller(16, 1))
		checkReject("later traf error", data, 0)

		// saiz/saio aux_info_type presence or content mismatch.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			saizBox := tFullBox("saiz", 0, 0x000001, tCat([]byte("cenc"), tU32(1), []byte{1}, tU32(1)))
			saioBox := tFullBox("saio", 0, 0, tU32(1), tU32(uint32(md)))
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saizBox, saioBox, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("aux presence mismatch", data, 0)

		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			saizBox := tFullBox("saiz", 0, 0x000001, tCat([]byte("cenc"), tU32(1), []byte{1}, tU32(1)))
			saioBox := tFullBox("saio", 0, 0x000001, tCat([]byte("cbc1"), tU32(1), tU32(1), tU32(uint32(md))))
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saizBox, saioBox, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("aux type mismatch", data, 0)

		// Truncated senc payload (claims 2 records, only 1 byte present).
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			saizBox := tFullBox("saiz", 0, 0, []byte{2}, tU32(1))
			sencBox := tFullBox("senc", 0, 0, tU32(1), []byte{0xAA})
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saizBox, saio(0, 1, md), sencBox, trun(int32(md)+8, 4)))
		}, tFiller(32, 1))
		checkReject("truncated senc", data, 0)

		// Missing tfhd.
		data = build(func(md uint64) []byte {
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("missing tfhd", data, 0)

		// Duplicate mfhd / duplicate tfhd.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, tfhd, trun(int32(md), 4)))
		}, tFiller(16, 1))
		checkReject("duplicate tfhd", data, 0)

		// A senc box alongside external records is ambiguous.
		data = build(func(md uint64) []byte {
			tfhd := basicTfhd(0x020000)
			saizBox := tFullBox("saiz", 0, 0, []byte{1}, tU32(1))
			sencBox := tFullBox("senc", 0, 0, tU32(1), []byte{9})
			return tSmallBox("moof", tFullBox("mfhd", 0, 0, tU32(1)),
				tSmallBox("traf", tfhd, saizBox, saio(0, 1, md), sencBox, trun(int32(md)+16, 4)))
		}, tFiller(64, 1))
		checkReject("senc plus external records", data, 0)

		// I/O error identity during the copy phase.
		fx := buildMediaFixture(t)
		moofOff := uint64(len(tSmallBox("free", tFiller(12, 0x03))))
		sentinel := errors.New("sentinel read failure")
		failing := &failAtReader{data: fx.data, failAt: moofOff + 300, err: sentinel}
		var out bytes.Buffer
		err := RepackFragment(failing, moofOff, &out)
		c.Check(errors.Is(err, sentinel), "read error identity lost: %v", err)

		// Short write returns the writer's error unchanged.
		writerErr := errors.New("sentinel write failure")
		src := bytes.NewReader(fx.data)
		err = RepackFragment(src, moofOff, &failAtWriter{limit: 4, err: writerErr})
		c.Check(errors.Is(err, writerErr), "write error identity lost: %v", err)

		// A writer that always reports a zero-length write yields ErrShortWrite.
		err = RepackFragment(bytes.NewReader(fx.data), moofOff, zeroWriter{})
		c.Check(errors.Is(err, io.ErrShortWrite), "zero write not reported as ErrShortWrite: %v", err)
	})
}

type failAtReader struct {
	data   []byte
	pos    int64
	failAt uint64
	err    error
	failed bool
}

func (r *failAtReader) Read(p []byte) (int, error) {
	if !r.failed && uint64(r.pos) >= r.failAt {
		r.failed = true
		return 0, r.err
	}
	if r.pos >= int64(len(r.data)) {
		return 0, io.EOF
	}
	n := copy(p, r.data[r.pos:])
	r.pos += int64(n)
	return n, nil
}

func (r *failAtReader) Seek(offset int64, whence int) (int64, error) {
	switch whence {
	case io.SeekStart:
		r.pos = offset
	case io.SeekCurrent:
		r.pos += offset
	case io.SeekEnd:
		r.pos = int64(len(r.data)) + offset
	}
	return r.pos, nil
}

type failAtWriter struct {
	written int
	limit   int
	err     error
}

func (w *failAtWriter) Write(p []byte) (int, error) {
	if w.written >= w.limit {
		return 0, w.err
	}
	n := len(p)
	if w.written+n > w.limit {
		n = w.limit - w.written
	}
	w.written += n
	return n, w.err
}

type slowReader struct {
	data []byte
	pos  int64
}

func (r *slowReader) Read(p []byte) (int, error) {
	if r.pos >= int64(len(r.data)) {
		return 0, io.EOF
	}
	n := 3
	if len(p) < n {
		n = len(p)
	}
	if rem := len(r.data) - int(r.pos); n > rem {
		n = rem
	}
	copy(p, r.data[r.pos:r.pos+int64(n)])
	r.pos += int64(n)
	return n, nil
}

func (r *slowReader) Seek(offset int64, whence int) (int64, error) {
	switch whence {
	case io.SeekStart:
		r.pos = offset
	case io.SeekCurrent:
		r.pos += offset
	case io.SeekEnd:
		r.pos = int64(len(r.data)) + offset
	}
	return r.pos, nil
}

type zeroWriter struct{}

func (zeroWriter) Write([]byte) (int, error) { return 0, nil }

// ---------------------------------------------------------------------------
// Example.
// ---------------------------------------------------------------------------

func ExampleRepackFragment() {
	data := fixture.Simple()
	var out bytes.Buffer
	if err := RepackFragment(bytes.NewReader(data), 0, &out); err != nil {
		fmt.Println("error:", err)
		return
	}
	got := out.Bytes()

	top := tParseBoxesNoTest(got)
	moof := findBoxByType(top, "moof")
	mdat := findBoxByType(top, "mdat")
	trafs := tFindDescendants(got, moof, "traf")

	var payloads [][]byte
	for _, traf := range trafs {
		var defaultSize uint32
		kids := tParseBoxesNoTest(got[traf.payload:traf.end()])
		for i := range kids {
			kids[i].off += traf.payload
			kids[i].payload += traf.payload
		}
		for _, kid := range kids {
			if kid.typ == "tfhd" {
				flags := binary.BigEndian.Uint32(got[kid.payload:]) & 0x00ffffff
				if flags&0x10 != 0 {
					// TrackID, then optional fields; with 0x18 the sample size is
					// the second optional field after track ID.
					pos := kid.payload + 4 + 4
					if flags&0x01 != 0 {
						pos += 8
					}
					if flags&0x02 != 0 {
						pos += 4
					}
					if flags&0x08 != 0 {
						pos += 4
					}
					defaultSize = binary.BigEndian.Uint32(got[pos:])
				}
			}
		}
		for _, run := range kids {
			if run.typ != "trun" {
				continue
			}
			flags := binary.BigEndian.Uint32(got[run.payload:]) & 0x00ffffff
			if flags&1 == 0 {
				fmt.Println("missing data offset")
				return
			}
			count := binary.BigEndian.Uint32(got[run.payload+4:])
			offset := int32(binary.BigEndian.Uint32(got[run.payload+8:]))
			if offset < 0 || uint64(offset) > uint64(len(got)) {
				fmt.Println("bad data offset")
				return
			}
			pos := uint64(int32(moof.off) + offset)
			for i := uint32(0); i < count; i++ {
				payloads = append(payloads, got[pos:pos+uint64(defaultSize)])
				pos += uint64(defaultSize)
			}
		}
	}
	fmt.Printf("moof=%d mdat=%d samples=%d first=%s second=%s\n",
		moof.size, mdat.end()-mdat.payload, len(payloads), payloads[0], payloads[1])
	// Output: moof=92 mdat=8 samples=2 first=A001 second=B002
}

// Example-only helpers that do not require *testing.T.
func tParseBoxesNoTest(data []byte) []rawBox {
	var boxes []rawBox
	for pos := uint64(0); pos < uint64(len(data)); {
		size := uint64(binary.BigEndian.Uint32(data[pos:]))
		typ := string(data[pos+4 : pos+8])
		header := uint64(8)
		if size == 1 {
			size = binary.BigEndian.Uint64(data[pos+8:])
			header = 16
		} else if size == 0 {
			size = uint64(len(data)) - pos
		}
		boxes = append(boxes, rawBox{typ: typ, off: pos, size: size, header: header, payload: pos + header})
		pos += size
	}
	return boxes
}

func findBoxByType(boxes []rawBox, typ string) rawBox {
	for _, b := range boxes {
		if b.typ == typ {
			return b
		}
	}
	panic("box not found: " + typ)
}

func tFindDescendants(data []byte, parent rawBox, typ string) []rawBox {
	var out []rawBox
	children := tParseBoxesNoTest(data[parent.payload:parent.end()])
	for i := range children {
		children[i].off += parent.payload
		children[i].payload += parent.payload
	}
	for _, b := range children {
		if b.typ == typ {
			out = append(out, b)
		}
		if b.typ == "traf" || b.typ == "moof" {
			out = append(out, tFindDescendants(data, b, typ)...)
		}
	}
	return out
}
