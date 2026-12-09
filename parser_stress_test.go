package quickfix

import (
	"bytes"
	"fmt"
	"io"
	"math/rand"
	"os"
	"runtime"
	"strings"
	"testing"
	"time"
)

// stressFrame builds a raw FIX frame whose BodyLength is computed correctly.
func stressFrame(beginString, body string) []byte {
	var b bytes.Buffer
	b.WriteString("8=")
	b.WriteString(beginString)
	b.WriteByte('\001')
	b.WriteString("9=")
	l := len(body) + 1 // body plus the SOH that precedes the checksum field
	fmt.Fprintf(&b, "%d", l)
	b.WriteByte('\001')
	b.WriteString(body)
	b.WriteByte('\001')
	b.WriteString("10=")
	b.WriteString("000")
	b.WriteByte('\001')
	return b.Bytes()
}

type stressWholeReader struct {
	data []byte
	pos  int
}

func (r *stressWholeReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	n := copy(p, r.data[r.pos:])
	r.pos += n
	return n, nil
}

type stressChunkReader struct {
	data            []byte
	pos, size, seed int
	rng             *rand.Rand
}

func (r *stressChunkReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	if r.rng == nil {
		r.rng = rand.New(rand.NewSource(int64(r.seed)))
	}
	n := r.size
	if r.rng.Intn(4) == 0 {
		n = 1 + r.rng.Intn(r.size)
	}
	if n > len(p) {
		n = len(p)
	}
	if n > len(r.data)-r.pos {
		n = len(r.data) - r.pos
	}
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

func stressDrain(t *testing.T, rd io.Reader) (msgs []string, end error) {
	t.Helper()
	p := newParser(rd)
	for {
		msg, err := p.ReadMessage()
		if err != nil {
			return msgs, err
		}
		msgs = append(msgs, msg.String())
	}
}

// stressRichStream builds a stream mixing valid frames, embedded frames, bad
// versions, bad lengths, truncated tails and noise.
func stressRichStream() []byte {
	var b bytes.Buffer
	good1 := stressFrame("FIX.4.2", "35=D\00134=1\00149=A\00156=B")
	good2 := stressFrame("FIXT.1.1", "35=8\00134=2\00149=B\00156=A")
	good3 := stressFrame("FIX.4.4", "35=X\00134=3")

	b.WriteString("misdirected log noise http://x?a=8=b&c=d\n")
	b.Write(good1)
	b.WriteString("8=FIX.9.9\0019=5\001hello\00110=000\001")
	b.Write(good2)
	// Bad body length whose declared end is short and contains a valid frame.
	b.WriteString("8=FIX.4.2\0019=0000000003\001")
	b.Write(good3)
	b.WriteString("8=FIX.4.2\0019=12abc\001")
	b.Write(good1)
	b.WriteString("8=FIX.4.2\0019=0\001")
	b.Write(good2)
	b.WriteString("8=")
	b.WriteString("8=FIX.4.2\0019=9999\001partial tail")
	return b.Bytes()
}

func TestParserReaderSegmentation(t *testing.T) {
	data := stressRichStream()
	want, wantErr := stressDrain(t, &stressWholeReader{data: data})
	if wantErr != io.EOF {
		t.Fatalf("whole read end = %v", wantErr)
	}
	for size := 1; size <= 64; size++ {
		got, err := stressDrain(t, &stressChunkReader{data: data, size: size, seed: size})
		if len(got) != len(want) {
			t.Fatalf("segment size %d delivered %d messages, want %d", size, len(got), len(want))
		}
		for i := range want {
			if got[i] != want[i] {
				t.Fatalf("segment size %d message %d mismatch", size, i)
			}
		}
		if err != io.EOF {
			t.Fatalf("segment size %d end = %v", size, err)
		}
	}
}

// stressReferenceFrames independently applies the accepted-frame rules to a
// complete input buffer. It is used as an oracle for randomized streams.
func stressReferenceFrames(data []byte) []string {
	validVersions := []string{
		BeginStringFIX40, BeginStringFIX41, BeginStringFIX42,
		BeginStringFIX43, BeginStringFIX44, BeginStringFIXT11,
	}
	var out []string
	for pos := 0; pos < len(data); {
		j := bytes.Index(data[pos:], startMarker)
		if j < 0 {
			break
		}
		j += pos

		var beginEnd int
		for _, v := range validVersions {
			if len(data) > j+2+len(v) &&
				string(data[j+2:j+2+len(v)]) == v &&
				data[j+2+len(v)] == fieldDelim {
				beginEnd = j + 2 + len(v) + 1
				break
			}
		}
		if beginEnd == 0 || !bytes.HasPrefix(data[beginEnd:], bodyLengthMarker) {
			pos = j + 1
			continue
		}

		i := beginEnd + len(bodyLengthMarker)
		digits := 0
		value := 0
		okLen := false
		for i < len(data) {
			c := data[i]
			if c == fieldDelim {
				okLen = digits > 0 && value > 0 && digits <= maxBodyLengthDigits
				break
			}
			if c < '0' || c > '9' || digits >= maxBodyLengthDigits {
				break
			}
			digits++
			value = value*10 + int(c-'0')
			i++
		}
		if !okLen || value > maxFrameBodyLength {
			pos = j + 1
			continue
		}

		checksumStart := i + 1 + value
		if checksumStart+checksumFieldLen <= len(data) &&
			checksumStart > 0 && data[checksumStart-1] == fieldDelim &&
			string(data[checksumStart : checksumStart+checksumFieldLen])[0:3] == "10=" &&
			stressIsThreeDigits(data[checksumStart+3:checksumStart+6]) &&
			data[checksumStart+6] == fieldDelim {
			out = append(out, string(data[j:checksumStart+checksumFieldLen]))
			pos = checksumStart + checksumFieldLen
		} else {
			pos = j + 1
		}
	}
	return out
}

func stressIsThreeDigits(b []byte) bool {
	return len(b) == 3 &&
		b[0] >= '0' && b[0] <= '9' &&
		b[1] >= '0' && b[1] <= '9' &&
		b[2] >= '0' && b[2] <= '9'
}

// TestParserReaderRandomMatchesReference feeds randomized streams mixing
// valid frames, malformed headers, embedded frames and arbitrary noise
// through the parser and compares the delivered messages with the oracle
// under several segmentations.
func TestParserReaderRandomMatchesReference(t *testing.T) {
	rng := rand.New(rand.NewSource(20261209))
	versions := []string{BeginStringFIX40, BeginStringFIX41, BeginStringFIX42, BeginStringFIX43, BeginStringFIX44, BeginStringFIXT11}
	junk := []string{
		"8=FIX.9.9\x019=5\x01abc\x0110=000\x01",
		"8=\x019=\x01",
		"8=FIX.4.2\x019=0\x01",
		"8=FIX.4.2\x019=abc\x01",
		"8=FIX.4.2\x019=1234567890\x01",
		"8=FIX.4.2\x019=999999999\x01",
		"8=FIX.4.2",
		"8=FIX.4.3\x019=2000000\x01",
		"plain text 8= with equals",
		"\x01\x01garbage\x01",
	}

	for iter := 0; iter < 200; iter++ {
		var b bytes.Buffer
		for k := 0; k < 1+rng.Intn(6); k++ {
			switch rng.Intn(3) {
			case 0:
				body := fmt.Sprintf("35=D\x0134=%d\x0149=A\x0156=B\x0155=%s", rng.Intn(1000), []string{"INTC", "ZZZ", "510300"}[rng.Intn(3)])
				b.Write(stressFrame(versions[rng.Intn(len(versions))], body))
			case 1:
				b.WriteString(junk[rng.Intn(len(junk))])
			case 2:
				b.WriteString(strings.Repeat("noise ", 1+rng.Intn(50)))
			}
		}
		data := b.Bytes()
		want := stressReferenceFrames(data)

		got, _ := stressDrain(t, &stressWholeReader{data: data})
		if !stressEqualStrings(got, want) {
			t.Fatalf("iteration %d: whole read delivered %d frames, reference %d\nstream=%q\ngot=%q\nwant=%q",
				iter, len(got), len(want), data, got, want)
		}
		for _, size := range []int{1, 2, 3, 7, 17} {
			got, _ := stressDrain(t, &stressChunkReader{data: data, size: size, seed: iter*31 + size})
			if !stressEqualStrings(got, want) {
				t.Fatalf("iteration %d segment %d: delivered %d frames, reference %d", iter, size, len(got), len(want))
			}
		}
	}
}

func stressEqualStrings(a, b []string) bool {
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

func TestParserReaderSegmentationCaptures(t *testing.T) {
	data, err := os.ReadFile("testdata/captures/md_feed.fix")
	if err != nil {
		t.Skip(err)
	}
	want, _ := stressDrain(t, &stressWholeReader{data: data})
	for _, size := range []int{1, 2, 3, 5, 7, 100, 1448, 65536} {
		got, _ := stressDrain(t, &stressChunkReader{data: data, size: size, seed: size})
		if len(got) != len(want) {
			t.Fatalf("segment size %d: %d messages, want %d", size, len(got), len(want))
		}
		for i := range want {
			if got[i] != want[i] {
				t.Fatalf("segment size %d: message %d differs", size, i)
			}
		}
	}
}

func TestParserReaderMemoryBounded(t *testing.T) {
	if testing.Short() {
		t.Skip("skipping memory bound test in short mode")
	}
	// ~3 MB of misdirected log noise and ~2 MB of frames, largest ~70 KB.
	// The noise includes frame-like fragments and an absurd declared length;
	// neither may grow the reader's working set.
	var b bytes.Buffer
	line := "2026-12-08T01:00:00Z INFO forwarded log line with numbers 12345 and text\n"
	b.WriteString(strings.Repeat(line, 3*1024*1024/len(line)+1)[:3*1024*1024])
	b.WriteString("8=FIX.4.4\x019=999999999\x01")
	b.WriteString("value=8 and a stray 8=")
	for i := 0; i < 30; i++ {
		body := fmt.Sprintf("35=X\00134=%d\00149=A\00156=B\00155=ZZZ\001", i)
		body += strings.Repeat("269=0\001270=1.23\001271=100\001", 2200) // ~66 KB
		b.Write(stressFrame("FIX.4.4", body))
	}
	data := b.Bytes()

	rd := &stressChunkReader{data: data, size: 1448, seed: 7}
	var st runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&st)
	base := st.HeapAlloc
	peak := base
	p := newParser(rd)
	n := 0
	for {
		msg, err := p.ReadMessage()
		if err != nil {
			if err != io.EOF {
				t.Fatalf("end = %v", err)
			}
			break
		}
		n++
		_ = msg
		// Sample live heap at frame boundaries. A GC before reading makes the
		// sample measure retained memory rather than accumulated garbage.
		runtime.GC()
		runtime.ReadMemStats(&st)
		if st.HeapAlloc > peak {
			peak = st.HeapAlloc
		}
	}
	if n != 30 {
		t.Fatalf("delivered %d frames, want 30", n)
	}
	t.Logf("stream %d bytes, %d frames; peak live heap +%d KiB (base %d KiB)",
		len(data), n, (peak-base)/1024, base/1024)
	if peak-base > 512*1024 {
		t.Fatalf("reader-side peak extra heap %d KiB exceeds 512 KiB", (peak-base)/1024)
	}
}

func TestParserReaderThroughput(t *testing.T) {
	if testing.Short() {
		t.Skip("skipping throughput test in short mode")
	}
	small := stressFrame("FIX.4.2", "35=D\00134=1\00149=A\00156=B\00155=INTC\00154=1\00138=100\00140=1")
	smallStream := bytes.Repeat(small, 20000) // ~1.4 MB of small frames

	var big bytes.Buffer
	big.Write(bytes.Repeat([]byte("noise 1234567890 abcdef\n"), 300*1024/25))
	body := "35=X\00134=1\00149=A\00156=B\001"
	body += strings.Repeat("269=0\001270=1.23\001271=100\001", 40000) // ~1 MB
	big.Write(stressFrame("FIX.4.4", body))
	big.Write(bytes.Repeat([]byte("tail noise 987654321\n"), 100*1024/19))

	timeParse := func(data []byte, chunk int) (int, time.Duration) {
		// Take the fastest of several runs so scheduler noise does not inflate
		// the measurement.
		var best time.Duration
		var frames int
		for attempt := 0; attempt < 5; attempt++ {
			rd := &stressChunkReader{data: data, size: chunk, seed: 3 + attempt}
			p := newParser(rd)
			n := 0
			start := time.Now()
			for {
				_, err := p.ReadMessage()
				if err != nil {
					break
				}
				n++
			}
			d := time.Since(start)
			if best == 0 || d < best {
				best = d
				frames = n
			}
		}
		return frames, best
	}

	nSmall, dSmall := timeParse(smallStream, 64)
	nBig, dBig := timeParse(big.Bytes(), 64)
	smallPerByte := float64(dSmall) / float64(len(smallStream))
	bigPerByte := float64(dBig) / float64(len(big.Bytes()))
	t.Logf("small: %d frames %.3fs %.1f ns/byte; big: %d frames %.3fs %.1f ns/byte; ratio %.2f",
		nSmall, dSmall.Seconds(), smallPerByte, nBig, dBig.Seconds(), bigPerByte, bigPerByte/smallPerByte)
	if nBig != 1 {
		t.Fatalf("big stream delivered %d frames, want 1", nBig)
	}
	if ratio := bigPerByte / smallPerByte; ratio > 5 {
		t.Fatalf("per-byte cost ratio %.2f exceeds 5x", ratio)
	}
}
