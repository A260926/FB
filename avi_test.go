package riff

import (
	"bytes"
	"encoding/binary"
	"errors"
	"io"
	"math/big"
	"os"
	"path/filepath"
	"testing"
)

// --- small AVI builder used by the hand written tests ---------------------

func aviTestLE32(v uint32) []byte {
	b := make([]byte, 4)
	binary.LittleEndian.PutUint32(b, v)
	return b
}

func aviTestLE16(v uint16) []byte {
	b := make([]byte, 2)
	binary.LittleEndian.PutUint16(b, v)
	return b
}

func aviTestChunk(id string, payload []byte) []byte {
	if len(id) != 4 {
		panic("chunk id must be 4 bytes")
	}
	out := append([]byte(id), aviTestLE32(uint32(len(payload)))...)
	out = append(out, payload...)
	if len(payload)%2 != 0 {
		out = append(out, 0)
	}
	return out
}

func aviTestList(listType string, children ...[]byte) []byte {
	if len(listType) != 4 {
		panic("list type must be 4 bytes")
	}
	body := []byte(listType)
	for _, c := range children {
		body = append(body, c...)
	}
	out := append([]byte("LIST"), aviTestLE32(uint32(len(body)))...)
	out = append(out, body...)
	if len(body)%2 != 0 {
		out = append(out, 0)
	}
	return out
}

func aviTestRIFF(form string, children ...[]byte) []byte {
	body := []byte(form)
	for _, c := range children {
		body = append(body, c...)
	}
	out := append([]byte("RIFF"), aviTestLE32(uint32(len(body)))...)
	out = append(out, body...)
	if len(body)%2 != 0 {
		out = append(out, 0)
	}
	return out
}

func aviTestAvih(frames, streams uint32) []byte {
	b := make([]byte, 56)
	binary.LittleEndian.PutUint32(b[16:20], 1000) // dwMicroSecPerFrame
	binary.LittleEndian.PutUint32(b[32:36], frames)
	binary.LittleEndian.PutUint32(b[24:28], streams)
	return aviTestChunk("avih", b)
}

func aviTestStrh(fccType string, scale, rate, start, length, sampleSize uint32) []byte {
	b := make([]byte, 56)
	copy(b[0:4], []byte(fccType))
	binary.LittleEndian.PutUint32(b[20:24], scale)
	binary.LittleEndian.PutUint32(b[24:28], rate)
	binary.LittleEndian.PutUint32(b[28:32], start)
	binary.LittleEndian.PutUint32(b[32:36], length)
	binary.LittleEndian.PutUint32(b[44:48], sampleSize)
	return aviTestChunk("strh", b)
}

func aviTestVideoStrh(scale, rate, length uint32) []byte {
	return aviTestStrh("vids", scale, rate, 0, length, 0)
}

func aviTestAudioStrf(formatTag, channels uint16, sampleRate uint32, blockAlign, bits uint16) []byte {
	b := make([]byte, 16)
	binary.LittleEndian.PutUint16(b[0:2], formatTag)
	binary.LittleEndian.PutUint16(b[2:4], channels)
	binary.LittleEndian.PutUint32(b[4:8], sampleRate)
	binary.LittleEndian.PutUint32(b[8:12], sampleRate*uint32(channels)*uint32(bits)/8)
	binary.LittleEndian.PutUint16(b[12:14], blockAlign)
	binary.LittleEndian.PutUint16(b[14:16], bits)
	return aviTestChunk("strf", b)
}

func aviTestVideoStrf(width, height uint32) []byte {
	b := make([]byte, 40)
	binary.LittleEndian.PutUint32(b[0:4], 40)
	binary.LittleEndian.PutUint32(b[4:8], width)
	binary.LittleEndian.PutUint32(b[8:12], height)
	binary.LittleEndian.PutUint16(b[12:14], 1)
	binary.LittleEndian.PutUint16(b[14:16], 24)
	return aviTestChunk("strf", b)
}

func aviTestStrl(children ...[]byte) []byte { return aviTestList("strl", children...) }

// aviTestPCM16Stereo returns interleaved little endian 16 bit stereo samples. The
// left and right channels get clearly distinct value ranges.
func aviTestPCM16Stereo(left, right uint16, frames int) []byte {
	b := make([]byte, 0, 4*frames)
	for i := 0; i < frames; i++ {
		l := aviTestLE16(left + uint16(i))
		r := aviTestLE16(right + uint16(i))
		b = append(b, l...)
		b = append(b, r...)
	}
	return b
}

func aviTestPCM16Mono(base uint16, frames int) []byte {
	b := make([]byte, 0, 2*frames)
	for i := 0; i < frames; i++ {
		b = append(b, aviTestLE16(base+uint16(i))...)
	}
	return b
}

// aviTestBuildTrackAVI builds a small AVI with:
//
//	stream 00 : video
//	stream 01 : stereo 16 bit PCM audio, starts at 1.0s
//	stream 02 : mono 16 bit PCM audio, starts at 0.5s
//
// Audio data of stream 01 is split between the top level of movi and a
// LIST/rec; unknown chunks (including one with an odd size and one named
// "idx1") are interleaved. The last chunk of stream 01 is declared with a
// full buffer but its final frame is missing (the file ends early), which
// simulates a truncated archive pipe.
func aviTestBuildTrackAVI() (avi []byte, track0 [][]byte, track1 [][]byte, truncated []byte) {
	truncated = aviTestPCM16Stereo(0x0300, 0x9200, 2) // fully declared 8 bytes
	physical := truncated[:4]                         // the last frame is cut off

	a1 := aviTestPCM16Stereo(0x0100, 0x9000, 4)
	a2 := aviTestPCM16Stereo(0x0200, 0x9100, 2)
	b1 := aviTestPCM16Mono(0x4000, 3)
	b2 := aviTestPCM16Mono(0x4100, 2)

	hdrl := aviTestList("hdrl",
		aviTestAvih(50, 3),
		aviTestStrl(
			aviTestVideoStrh(33333, 500000, 50),
			aviTestVideoStrf(80, 60),
		),
		aviTestStrl(
			aviTestStrh("auds", 1, 8000, 8000, 8, 4),
			aviTestAudioStrf(1, 2, 8000, 4, 16),
		),
		aviTestStrl(
			aviTestStrh("auds", 1, 8000, 4000, 5, 2),
			aviTestAudioStrf(1, 1, 8000, 2, 16),
		),
	)

	movi := aviTestList("movi",
		aviTestChunk("JUNK", []byte{0xde, 0xad, 0xbe, 0xef}),
		aviTestChunk("01wb", a1),
		aviTestList("rec ",
			aviTestChunk("00dc", []byte{1, 2, 3, 4, 5, 6, 7, 8}),
			aviTestChunk("01wb", a2),
			aviTestChunk("zzzz", []byte{9, 8, 7}), // odd size -> padding
			aviTestChunk("00dc", []byte{0}),
		),
		aviTestChunk("00dc", []byte{1, 2, 3, 4}),
		aviTestChunk("02wb", b1),
		aviTestChunk("idx1", []byte{0xff, 0xff, 0xff, 0xff, 0xff}), // odd size
		aviTestList("rec ",
			aviTestChunk("00dc", []byte{1, 2}),
			aviTestChunk("02wb", b2),
		),
		aviTestChunk("01wb", truncated),
	)

	// Build a complete file, then cut its tail: this is what a non seekable
	// archive pipe that dies mid stream looks like. Container sizes still
	// declare the full chunk, so the reader must return the valid prefix and
	// report the unexpected end of input.
	avi = aviTestRIFF("AVI ", hdrl, movi)
	avi = avi[:len(avi)-(len(truncated)-len(physical))]
	track0 = [][]byte{a1, a2, physical}
	track1 = [][]byte{b1, b2}
	return avi, track0, track1, truncated
}

func aviTestPCMFromChunks(chunks [][]byte) []byte {
	var out []byte
	for _, c := range chunks {
		out = append(out, c...)
	}
	return out
}

// --- tests ----------------------------------------------------------------

func TestAVISelectStreamByPhysicalOrder(t *testing.T) {
	avi, _, _, _ := aviTestBuildTrackAVI()

	a0, err := NewAVIAudioReader(bytes.NewReader(avi), 0)
	if err != nil {
		t.Fatalf("selecting audio track 0: %s", err)
	}
	if got, want := a0.StreamNumber(), 1; got != want {
		t.Errorf("audio track 0 maps to stream %d, want %d", got, want)
	}
	if got, want := a0.ChunkID(), [4]byte{'0', '1', 'w', 'b'}; got != want {
		t.Errorf("audio track 0 chunk ID = %q, want %q", got, want)
	}
	if a0.Channels() != 2 || a0.BitsPerSample() != 16 || a0.FrameSize() != 4 {
		t.Errorf("unexpected format for audio track 0: chans=%d bits=%d frame=%d",
			a0.Channels(), a0.BitsPerSample(), a0.FrameSize())
	}
	if got, want := a0.FirstFrameTime(), big.NewRat(8000, 8000); got.Cmp(want) != 0 {
		t.Errorf("track 0 first frame time = %s, want %s", got, want)
	}

	a1, err := NewAVIAudioReader(bytes.NewReader(avi), 1)
	if err != nil {
		t.Fatalf("selecting audio track 1: %s", err)
	}
	if got, want := a1.StreamNumber(), 2; got != want {
		t.Errorf("audio track 1 maps to stream %d, want %d", got, want)
	}
	if got, want := a1.FirstFrameTime(), big.NewRat(4000, 8000); got.Cmp(want) != 0 {
		t.Errorf("track 1 first frame time = %s, want %s", got, want)
	}
}

func TestAVIReadTrack0AcrossChunksAndRec(t *testing.T) {
	avi, expected, _, _ := aviTestBuildTrackAVI()
	want := aviTestPCMFromChunks(expected)

	a, err := NewAVIAudioReader(bytes.NewReader(avi), 0)
	if err != nil {
		t.Fatal(err)
	}

	// First read: the first top-level audio chunk (4 stereo frames).
	first := make([]byte, 16)
	n, ts, err := a.Read(first)
	if err != nil || n != 16 {
		t.Fatalf("first read: n=%d err=%v", n, err)
	}
	if ts.Cmp(big.NewRat(1, 1)) != 0 {
		t.Errorf("first read timestamp = %s, want 1", ts)
	}
	if !bytes.Equal(first, expected[0]) {
		t.Fatalf("first chunk payload mismatch:\n got %x\nwant %x", first, expected[0])
	}

	// Second read crosses into the chunk nested in LIST/rec and must report
	// the first frame it covers (frame 4 -> 4/8000s later).
	second := make([]byte, 8)
	n, ts, err = a.Read(second)
	if err != nil || n != 8 {
		t.Fatalf("second read: n=%d err=%v", n, err)
	}
	if ts.Cmp(big.NewRat(8004, 8000)) != 0 {
		t.Errorf("second read timestamp = %s, want 8004/8000", ts)
	}
	if !bytes.Equal(second, expected[1]) {
		t.Fatalf("rec nested chunk payload mismatch:\n got %x\nwant %x", second, expected[1])
	}

	// Third read reaches the truncated chunk. The valid prefix of that chunk
	// is still returned along with the correct timestamp.
	third := make([]byte, 8)
	n, ts, err = a.Read(third)
	if n != 4 {
		t.Errorf("truncated chunk read %d bytes, want 4", n)
	}
	if err == nil {
		t.Errorf("truncated chunk read didn't report an error")
	} else if !errors.Is(err, io.ErrUnexpectedEOF) {
		t.Errorf("truncated chunk error = %v, want ErrUnexpectedEOF", err)
	}
	if ts.Cmp(big.NewRat(8006, 8000)) != 0 {
		t.Errorf("third read timestamp = %s, want 8006/8000", ts)
	}
	if !bytes.Equal(third[:n], expected[2]) {
		t.Fatalf("truncated chunk prefix mismatch:\n got %x\nwant %x", third[:n], expected[2])
	}

	// The normal prefix is exactly the first two chunks; no bytes from the
	// video/unknown/other audio chunks leaked in.
	if got := append(append(first, second...), third[:n]...); !bytes.Equal(got, want) {
		t.Fatalf("concatenated PCM mismatch:\n got %x\nwant %x", got, want)
	}

	// Right channel samples are independently recognizable.
	for i := 0; i < 16; i += 4 {
		l := binary.LittleEndian.Uint16(first[i : i+2])
		r := binary.LittleEndian.Uint16(first[i+2 : i+4])
		if l >= 0x9000 || r < 0x9000 {
			t.Fatalf("frame %d channels not distinguishable: left=%#x right=%#x", i/4, l, r)
		}
	}
}

func TestAVIReadTrack1PrefixUnaffectedByBadRegion(t *testing.T) {
	avi, _, expected, _ := aviTestBuildTrackAVI()

	a, err := NewAVIAudioReader(bytes.NewReader(avi), 1)
	if err != nil {
		t.Fatal(err)
	}
	prefix := make([]byte, 10) // b1 (6 bytes) + b2 (4 bytes)
	n, ts, err := a.Read(prefix)
	if err != nil || n != 10 {
		t.Fatalf("track 1 prefix read: n=%d err=%v", n, err)
	}
	if ts.Cmp(big.NewRat(1, 2)) != 0 {
		t.Errorf("track 1 timestamp = %s, want 1/2", ts)
	}
	if want := aviTestPCMFromChunks(expected); !bytes.Equal(prefix, want) {
		t.Fatalf("track 1 payload mismatch:\n got %x\nwant %x", prefix, want)
	}

	// The truncated stream 01 chunk is not this stream: it must never be
	// returned as audio here. The walker reports the underlying truncation
	// while skipping it.
	n, _, err = a.Read(make([]byte, 4))
	if n != 0 {
		t.Errorf("got %d bytes from another/truncated stream", n)
	}
	if err == nil || !errors.Is(err, io.ErrUnexpectedEOF) {
		t.Errorf("expected ErrUnexpectedEOF after the good prefix, got %v", err)
	}
}

func TestAVIFixtureAudioTrack(t *testing.T) {
	f, err := os.Open(filepath.Join("fixtures", "sample.avi"))
	if err != nil {
		t.Skipf("fixture unavailable: %s", err)
	}
	defer f.Close()

	a, err := NewAVIAudioReader(f, 0)
	if err != nil {
		t.Fatal(err)
	}
	if a.StreamNumber() != 1 {
		t.Errorf("stream number = %d, want 1", a.StreamNumber())
	}
	if a.ChunkID() != [4]byte{'0', '1', 'w', 'b'} {
		t.Errorf("chunk ID = %q, want 01wb", a.ChunkID())
	}
	if a.Channels() != 1 || a.BitsPerSample() != 8 || a.SampleRate() != 22050 || a.FrameSize() != 1 {
		t.Errorf("unexpected fixture format: chans=%d bits=%d rate=%d frame=%d",
			a.Channels(), a.BitsPerSample(), a.SampleRate(), a.FrameSize())
	}
	if a.FirstFrameTime().Cmp(new(big.Rat)) != 0 {
		t.Errorf("fixture first frame time = %s, want 0", a.FirstFrameTime())
	}

	// First chunk is 11025 bytes: 0.5s at 22050Hz.
	buf := make([]byte, 11025)
	n, ts, err := a.Read(buf)
	if err != nil || n != 11025 {
		t.Fatalf("first read: n=%d err=%v", n, err)
	}
	if ts.Cmp(new(big.Rat)) != 0 {
		t.Errorf("first chunk timestamp = %s, want 0", ts)
	}
	n, ts, err = a.Read(make([]byte, 1))
	if err != nil || n != 1 {
		t.Fatalf("second read: n=%d err=%v", n, err)
	}
	if ts.Cmp(big.NewRat(1, 2)) != 0 {
		t.Errorf("second chunk first frame timestamp = %s, want 1/2", ts)
	}
}

func TestAVIErrors(t *testing.T) {
	avi, _, _, _ := aviTestBuildTrackAVI()

	if _, err := NewAVIAudioReader(bytes.NewReader(avi)); !errors.Is(err, ErrNoAudioTrackSpecified) {
		t.Errorf("no track: got %v, want ErrNoAudioTrackSpecified", err)
	}
	if _, err := NewAVIAudioReader(bytes.NewReader(avi), -1); !errors.Is(err, ErrNoAudioTrackSpecified) {
		t.Errorf("negative track: got %v, want ErrNoAudioTrackSpecified", err)
	}
	if _, err := NewAVIAudioReader(bytes.NewReader(avi), 2); !errors.Is(err, ErrAudioTrackNotFound) {
		t.Errorf("missing track: got %v, want ErrAudioTrackNotFound", err)
	}

	wav, err := os.Open(filepath.Join("fixtures", "sample.wav"))
	if err == nil {
		_, err = NewAVIAudioReader(wav, 0)
		wav.Close()
		if err == nil || !errors.Is(err, ErrFmtNotSupported) {
			t.Errorf("wav input: got %v, want ErrFmtNotSupported", err)
		}
	}
}

func TestAVIRejectsBadStreamDescription(t *testing.T) {
	base := func(sth []byte, stf []byte) []byte {
		hdrl := aviTestList("hdrl", aviTestAvih(0, 1), aviTestStrl(sth, stf))
		movi := aviTestList("movi", aviTestChunk("01wb", aviTestPCM16Stereo(0x1000, 0x9000, 2)))
		return aviTestRIFF("AVI ", hdrl, movi)
	}

	goodStrh := aviTestStrh("auds", 1, 8000, 0, 4, 4)
	goodStrf := aviTestAudioStrf(1, 2, 8000, 4, 16)

	cases := []struct {
		name string
		sth  []byte
		stf  []byte
	}{
		{"clock ratio", aviTestStrh("auds", 1, 8000, 0, 4, 4), aviTestAudioStrf(1, 2, 44100, 4, 16)},
		{"sample size", aviTestStrh("auds", 1, 8000, 0, 4, 2), goodStrf},
		{"block align", goodStrh, aviTestAudioStrf(1, 2, 8000, 3, 16)},
		{"compressed", goodStrh, aviTestAudioStrf(2, 2, 8000, 4, 16)},
		{"three channels", goodStrh, aviTestAudioStrf(1, 3, 8000, 6, 16)},
		{"zero scale", aviTestStrh("auds", 0, 8000, 0, 4, 4), goodStrf},
	}
	for _, c := range cases {
		_, err := NewAVIAudioReader(bytes.NewReader(base(c.sth, c.stf)), 0)
		if err == nil {
			t.Errorf("%s: no error returned", c.name)
			continue
		}
		if !errors.Is(err, ErrInvalidAVIStream) && !errors.Is(err, ErrUnsupportedAudio) {
			t.Errorf("%s: unexpected error %v", c.name, err)
		}
	}

	a, err := NewAVIAudioReader(bytes.NewReader(base(goodStrh, goodStrf)), 0)
	if err != nil {
		t.Fatalf("control case failed: %s", err)
	}
	if a.FrameSize() != 4 {
		t.Errorf("control frame size = %d, want 4", a.FrameSize())
	}
}

// TestAVINonSeekablePipe exercises the reader through an input that can only
// be consumed in order.
func TestAVINonSeekablePipe(t *testing.T) {
	avi, expected, _, _ := aviTestBuildTrackAVI()
	pr, pw := io.Pipe()
	go func() {
		pw.Write(avi)
		pw.Close()
	}()
	defer pr.Close()

	a, err := NewAVIAudioReader(pr, 0)
	if err != nil {
		t.Fatal(err)
	}
	got := make([]byte, 24)
	if _, _, err := a.Read(got); err != nil {
		t.Fatal(err)
	}
	if want := aviTestPCMFromChunks(expected[:2]); !bytes.Equal(got, want) {
		t.Fatalf("pipe prefix mismatch:\n got %x\nwant %x", got, want)
	}
}
