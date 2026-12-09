package mpeg2

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"testing"
)

type emittedFrame struct {
	cid TS_STREAM_TYPE
	b   []byte
	pts uint64
	dts uint64
}

// feedFile drives the demuxer through its public Input entry point and returns
// the delivered frames together with the error Input returned. Frame slices are
// copied because the demuxer reuses its internal buffers across callbacks.
func feedFile(t *testing.T, path string) ([]emittedFrame, error) {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	d := NewTSDemuxer()
	var frames []emittedFrame
	d.OnFrame = func(cid TS_STREAM_TYPE, frame []byte, pts, dts uint64) {
		cp := make([]byte, len(frame))
		copy(cp, frame)
		frames = append(frames, emittedFrame{cid, cp, pts, dts})
	}
	return frames, d.Input(bytes.NewReader(data))
}

func countByType(frames []emittedFrame) (video, audio int) {
	for _, f := range frames {
		switch f.cid {
		case TS_STREAM_H264, TS_STREAM_H265:
			video++
		case TS_STREAM_AAC:
			audio++
		}
	}
	return
}

// extractReference pulls the H.264 and AAC elementary streams out of a TS file
// with ffmpeg. Tests that need the external ground truth skip when it is absent.
func extractReference(t *testing.T, tsPath string) (h264, aac []byte, ok bool) {
	t.Helper()
	if _, err := exec.LookPath("ffmpeg"); err != nil {
		return nil, nil, false
	}
	dir := t.TempDir()
	vPath := filepath.Join(dir, "ref.h264")
	aPath := filepath.Join(dir, "ref.aac")
	cmd := exec.Command("ffmpeg", "-y", "-i", tsPath,
		"-map", "0:v", "-c", "copy", vPath,
		"-map", "0:a", "-c", "copy", aPath)
	if err := cmd.Run(); err != nil {
		return nil, nil, false
	}
	h264, err := os.ReadFile(vPath)
	if err != nil {
		return nil, nil, false
	}
	aac, err = os.ReadFile(aPath)
	if err != nil {
		return nil, nil, false
	}
	return h264, aac, true
}

// splitH264AUs splits a reference Annex B stream into access units with any
// leading AUD removed, matching the demuxer's emitted frame boundaries.
func splitH264AUs(es []byte) [][]byte {
	var auds []int
	i := 0
	for i+4 < len(es) {
		if es[i] == 0 && es[i+1] == 0 && es[i+2] == 1 && es[i+3] == 9 {
			auds = append(auds, i)
			i += 4
			continue
		}
		if es[i] == 0 && es[i+1] == 0 && es[i+2] == 0 && es[i+3] == 1 && es[i+4] == 9 {
			auds = append(auds, i)
			i += 5
			continue
		}
		i++
	}
	var aus [][]byte
	for k, a := range auds {
		audLen := 3 + 2
		if a+4 < len(es) && es[a+3] != 9 {
			audLen = 4 + 2
		}
		content := a + audLen
		end := len(es)
		if k+1 < len(auds) {
			end = auds[k+1]
		}
		aus = append(aus, es[content:end])
	}
	return aus
}

// splitADTS robustly walks ADTS frames, resyncing over any filler bytes.
func splitADTS(data []byte) [][]byte {
	var out [][]byte
	pos, n := 0, len(data)
	for pos+7 <= n {
		if data[pos] != 0xFF || data[pos+1]&0xF0 != 0xF0 {
			pos++
			continue
		}
		sfi := (data[pos+2] >> 2) & 0x0f
		fl := int(data[pos+3]&0x03)<<11 | int(data[pos+4])<<3 | int(data[pos+5]>>5)
		if sfi >= 13 || fl < 7 || pos+fl > n {
			pos++
			continue
		}
		out = append(out, data[pos:pos+fl])
		pos += fl
	}
	return out
}

func refFrames(h264, aac []byte) (v, a [][]byte) {
	return splitH264AUs(h264), splitADTS(aac)
}

// orderedSubset reports whether every emitted frame byte-matches a reference
// frame in strictly increasing order.
func orderedSubset(got, ref [][]byte) (int, bool) {
	r, matched := 0, 0
	for _, g := range got {
		found := false
		for r < len(ref) {
			if bytes.Equal(g, ref[r]) {
				found = true
				r++
				matched++
				break
			}
			r++
		}
		if !found {
			return matched, false
		}
	}
	return matched, true
}

func TestFieldCaptureCompliant(t *testing.T) {
	frames, err := feedFile(t, "../testdata/field_capture.ts")
	video, audio := countByType(frames)
	if video != 202 || audio != 349 {
		t.Fatalf("frame counts video=%d audio=%d, want 202/349", video, audio)
	}
	if err != nil {
		t.Fatalf("compliant stream must not error, got %v", err)
	}
	// every delivered video frame must start with real NAL data, never an AUD
	for _, f := range frames {
		if f.cid == TS_STREAM_H264 && len(f.b) >= 3 &&
			f.b[0] == 0 && f.b[1] == 0 && (f.b[2] == 1) {
			if f.b[3] == 9 {
				t.Fatal("AUD was not stripped")
			}
		}
	}

	h264, aac, ok := extractReference(t, "../testdata/field_capture.ts")
	if !ok {
		t.Skip("ffmpeg not available; skipping byte-exact ground truth check")
	}
	refV, refA := refFrames(h264, aac)
	var gotV, gotA [][]byte
	for _, f := range frames {
		if f.cid == TS_STREAM_H264 {
			gotV = append(gotV, f.b)
		} else {
			gotA = append(gotA, f.b)
		}
	}
	if len(gotV) != len(refV) || len(gotA) != len(refA) {
		t.Fatalf("reference count mismatch v %d/%d a %d/%d", len(gotV), len(refV), len(gotA), len(refA))
	}
	for i := range refV {
		if !bytes.Equal(gotV[i], refV[i]) {
			t.Fatalf("video frame %d differs (got %d bytes, ref %d)", i, len(gotV[i]), len(refV[i]))
		}
	}
	for i := range refA {
		if !bytes.Equal(gotA[i], refA[i]) {
			t.Fatalf("aac frame %d differs (got %d bytes, ref %d)", i, len(gotA[i]), len(refA[i]))
		}
	}
}

func TestLossyLinkNoFabrication(t *testing.T) {
	frames, err := feedFile(t, "../testdata/lossy_link.ts")
	if err == nil {
		t.Fatal("damaged stream must report an error")
	}
	video, audio := countByType(frames)
	if video == 0 || audio == 0 {
		t.Fatalf("expected salvaged frames, got video=%d audio=%d", video, audio)
	}

	h264, aac, ok := extractReference(t, "../testdata/lossy_link.ts")
	if !ok {
		t.Skip("ffmpeg not available; skipping byte-exact ground truth check")
	}
	refV, refA := refFrames(h264, aac)
	var gotV, gotA [][]byte
	for _, f := range frames {
		if f.cid == TS_STREAM_H264 {
			gotV = append(gotV, f.b)
		} else {
			gotA = append(gotA, f.b)
		}
	}
	if mv, ok := orderedSubset(gotV, refV); !ok {
		t.Fatalf("video not an ordered byte-exact subset, matched %d/%d", mv, len(gotV))
	}
	if ma, ok := orderedSubset(gotA, refA); !ok {
		t.Fatalf("aac not an ordered byte-exact subset, matched %d/%d", ma, len(gotA))
	}
	// A damaged stream may only lose frames, never invent them.
	if len(gotV) > len(refV) || len(gotA) > len(refA) {
		t.Fatal("demuxer emitted more frames than the source contains")
	}
}

// TestNeverPanicsOnGarbage feeds arbitrary, hostile byte sequences and requires
// the demuxer to always return rather than panic or loop forever.
func TestNeverPanicsOnGarbage(t *testing.T) {
	streams := [][]byte{
		nil,
		{},
		make([]byte, 188), // all zero
		bytes.Repeat([]byte{0x47}, 188*10),
		bytes.Repeat([]byte{0xff}, 188*10),
		{0x47, 0x00, 0x00, 0x10}, // truncated packet
	}
	// deterministic pseudo-random fill
	seed := uint64(0x12345678)
	rand := make([]byte, 188*50)
	for i := range rand {
		seed = seed*6364136223846793005 + 1442695040888963407
		rand[i] = byte(seed >> 33)
	}
	streams = append(streams, rand)
	// interleave valid sync bytes with random payload
	mixed := make([]byte, 188*20)
	for i := range mixed {
		if i%188 == 0 {
			mixed[i] = 0x47
		} else {
			seed = seed*2862933555777941757 + 3037000493
			mixed[i] = byte(seed >> 33)
		}
	}
	streams = append(streams, mixed)

	for idx, s := range streams {
		d := NewTSDemuxer()
		d.OnFrame = func(TS_STREAM_TYPE, []byte, uint64, uint64) {}
		d.OnTSPacket = func(*TSPacket) {}
		func() {
			defer func() {
				if r := recover(); r != nil {
					t.Fatalf("stream %d panicked: %v", idx, r)
				}
			}()
			for len(s) > 0 {
				// feed one packet at a time to exercise every boundary
				n := TS_PAKCET_SIZE
				if n > len(s) {
					n = len(s)
				}
				for j := 0; j < n; j++ {
					d.rbuf[j] = s[j]
				}
				d.nb = n
				d.processPacket(d.rbuf[:n])
				s = s[n:]
			}
			d.flush()
		}()
	}
}

// TestSteadyStateAllocs measures heap activity per TS packet once the demuxer's
// reusable buffers have reached their steady size. The budget is 0.25
// allocations and 40 bytes per packet.
func TestSteadyStateAllocs(t *testing.T) {
	data, err := os.ReadFile("../testdata/field_capture.ts")
	if err != nil {
		t.Fatal(err)
	}
	nPkt := len(data) / TS_PAKCET_SIZE
	// warm up so every reusable buffer is already grown
	warm := NewTSDemuxer()
	warm.OnFrame = func(TS_STREAM_TYPE, []byte, uint64, uint64) {}
	if err := warm.Input(bytes.NewReader(data)); err != nil {
		t.Fatal(err)
	}

	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	d := NewTSDemuxer()
	d.OnFrame = func(TS_STREAM_TYPE, []byte, uint64, uint64) {}
	if err := d.Input(bytes.NewReader(data)); err != nil {
		t.Fatal(err)
	}
	runtime.ReadMemStats(&after)

	mallocs := after.Mallocs - before.Mallocs
	bytes := after.TotalAlloc - before.TotalAlloc
	perPktAllocs := float64(mallocs) / float64(nPkt)
	perPktBytes := float64(bytes) / float64(nPkt)
	t.Logf("per TS packet (Input): %.4f allocs, %.2f bytes (n=%d)", perPktAllocs, perPktBytes, nPkt)
	if perPktAllocs > 0.25 {
		t.Fatalf("%.4f allocations/packet exceeds 0.25", perPktAllocs)
	}
	if perPktBytes > 40 {
		t.Fatalf("%.2f bytes/packet exceeds 40", perPktBytes)
	}

	// Isolate the demuxer itself (no reader) on a persistent instance: after the
	// first run every map and reusable buffer exists, so later runs show the true
	// steady state allocation rate.
	pd := NewTSDemuxer()
	pd.OnFrame = func(TS_STREAM_TYPE, []byte, uint64, uint64) {}
	proc := func() {
		for i := 0; i < nPkt; i++ {
			pd.processPacket(data[i*TS_PAKCET_SIZE : (i+1)*TS_PAKCET_SIZE])
		}
		pd.flush()
	}
	proc() // warm up the reusable buffers
	allocs := testing.AllocsPerRun(5, proc) / float64(nPkt)
	t.Logf("per TS packet (process only): %.4f allocs", allocs)
	if allocs > 0.25 {
		t.Fatalf("%.4f process allocations/packet exceeds 0.25", allocs)
	}
}

// TestPacketCallback exercises the unchanged OnTSPacket signature and confirms
// every input packet is observed exactly once.
func TestPacketCallback(t *testing.T) {
	data, err := os.ReadFile("../testdata/field_capture.ts")
	if err != nil {
		t.Fatal(err)
	}
	nPkt := len(data) / TS_PAKCET_SIZE
	d := NewTSDemuxer()
	seen := 0
	d.OnTSPacket = func(pkg *TSPacket) {
		if pkg == nil {
			t.Fatal("nil packet in callback")
		}
		seen++
	}
	for i := 0; i < nPkt; i++ {
		d.processPacket(data[i*TS_PAKCET_SIZE : (i+1)*TS_PAKCET_SIZE])
	}
	if seen != nPkt {
		t.Fatalf("packet callback fired %d times, want %d", seen, nPkt)
	}
}
