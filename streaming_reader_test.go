package astits

import (
	"bufio"
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"math/rand"
	"os"
	"testing"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"
)

// regressionChunkReader hands its buffer out in random tiny pieces, mimicking
// a TCP connection or os.Pipe whose Read calls regularly return short reads.
type regressionChunkReader struct {
	r   io.Reader
	rnd *rand.Rand
	max int
}

func (c *regressionChunkReader) Read(p []byte) (int, error) {
	n := 1 + c.rnd.Intn(c.max)
	if n < len(p) {
		p = p[:n]
	}
	return c.r.Read(p)
}

// regressionFingerprint summarizes everything the consumer relies on for one
// DemuxerData item: table identifiers, PID, timestamps and the full payload
// hash, so two demux runs can be compared item by item.
func regressionFingerprint(d *DemuxerData) string {
	switch {
	case d.PAT != nil:
		s := fmt.Sprintf("PAT pid=%d ts=%d", d.PID, d.PAT.TransportStreamID)
		for _, p := range d.PAT.Programs {
			s += fmt.Sprintf(" %d->%d", p.ProgramNumber, p.ProgramMapID)
		}
		return s
	case d.PMT != nil:
		s := fmt.Sprintf("PMT pid=%d prog=%d pcr=%d", d.PID, d.PMT.ProgramNumber, d.PMT.PCRPID)
		for _, e := range d.PMT.ElementaryStreams {
			s += fmt.Sprintf(" %d:%d", e.ElementaryPID, e.StreamType)
		}
		return s
	case d.PES != nil:
		h := sha256.Sum256(d.PES.Data)
		var pts, dts int64 = -1, -1
		if d.PES.Header != nil && d.PES.Header.OptionalHeader != nil {
			if d.PES.Header.OptionalHeader.PTS != nil {
				pts = d.PES.Header.OptionalHeader.PTS.Base
			}
			if d.PES.Header.OptionalHeader.DTS != nil {
				dts = d.PES.Header.OptionalHeader.DTS.Base
			}
		}
		sid := uint8(0)
		if d.PES.Header != nil {
			sid = d.PES.Header.StreamID
		}
		return fmt.Sprintf("PES pid=%d sid=%d pts=%d dts=%d len=%d sha=%s",
			d.PID, sid, pts, dts, len(d.PES.Data), hex.EncodeToString(h[:]))
	case d.SDT != nil:
		return fmt.Sprintf("SDT pid=%d", d.PID)
	case d.EIT != nil:
		return fmt.Sprintf("EIT pid=%d", d.PID)
	case d.NIT != nil:
		return fmt.Sprintf("NIT pid=%d", d.PID)
	case d.TOT != nil:
		return fmt.Sprintf("TOT pid=%d", d.PID)
	}
	return fmt.Sprintf("OTHER pid=%d", d.PID)
}

func demuxRegressionFingerprints(t *testing.T, r io.Reader) []string {
	t.Helper()
	dmx := NewDemuxer(context.Background(), r)
	var out []string
	for {
		d, err := dmx.NextData()
		if err != nil {
			if errors.Is(err, ErrNoMorePackets) {
				return out
			}
			t.Fatalf("NextData returned unexpected error: %v", err)
		}
		out = append(out, regressionFingerprint(d))
	}
}

// TestStreamingReaderOutputMatchesFile is the core regression for the switch
// from local files to pipe/TCP inputs: every reader shape, including readers
// that only return a few bytes per Read and readers wrapped in bufio, must
// yield the exact same ordered sequence (PAT, PMT, every PES PID/timestamps/
// content) as a whole-file decode, and must terminate with ErrNoMorePackets.
func TestStreamingReaderOutputMatchesFile(t *testing.T) {
	raw, err := os.ReadFile("testdata/capture/ch7_stuffed.ts")
	require.NoError(t, err)

	want := demuxRegressionFingerprints(t, bytes.NewReader(raw))
	require.Len(t, want, 632)
	// The opening PAT and the PMT it advertises must survive streaming reads.
	assert.Contains(t, want[0], "PAT pid=0")
	assert.Contains(t, want[1], "PMT pid=4096")

	pipeChunked := func(max int, seed int64) io.Reader {
		pr, pw := io.Pipe()
		go func() {
			_, copyErr := io.Copy(pw, bytes.NewReader(raw))
			_ = pw.CloseWithError(copyErr)
		}()
		return &regressionChunkReader{r: pr, rnd: rand.New(rand.NewSource(seed)), max: max}
	}

	cases := []struct {
		name string
		r    io.Reader
	}{
		{"bytes.Reader", bytes.NewReader(raw)},
		{"bytes.Buffer", bytes.NewBuffer(append([]byte(nil), raw...))},
		{"file", mustOpenCapture(t)},
		{"chunked-1-seed-1", &regressionChunkReader{r: bytes.NewReader(raw), rnd: rand.New(rand.NewSource(1)), max: 1}},
		{"chunked-64-seed-7", &regressionChunkReader{r: bytes.NewReader(raw), rnd: rand.New(rand.NewSource(7)), max: 64}},
		{"chunked-1460-seed-3", &regressionChunkReader{r: bytes.NewReader(raw), rnd: rand.New(rand.NewSource(3)), max: 1460}},
		{"bufio-chunked-tiny-buffer", bufio.NewReaderSize(
			&regressionChunkReader{r: bytes.NewReader(raw), rnd: rand.New(rand.NewSource(5)), max: 8}, 16)},
		{"bufio-whole", bufio.NewReaderSize(bytes.NewReader(raw), 4096)},
		{"pipe-chunked-64", pipeChunked(64, 1)},
		{"pipe-chunked-1", pipeChunked(1, 42)},
		{"pipe-chunked-bufio", bufio.NewReaderSize(pipeChunked(3, 11), 64)},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			got := demuxRegressionFingerprints(t, tc.r)
			assert.Equal(t, want, got)
		})
	}
}

func mustOpenCapture(t *testing.T) *os.File {
	t.Helper()
	f, err := os.Open("testdata/capture/ch7_stuffed.ts")
	require.NoError(t, err)
	t.Cleanup(func() { _ = f.Close() })
	return f
}

// TestPacketPoolDiscardsNullPackets guards the memory leak on streams stuffed
// with PID 0x1FFF null packets: they carry no PSI/PES data and must never be
// queued in an accumulator that would grow for the lifetime of a long-running
// demuxer. Real payload PIDs keep being accumulated.
func TestPacketPoolDiscardsNullPackets(t *testing.T) {
	pool := newPacketPool(newProgramMap())

	for i := 0; i < 10000; i++ {
		ps := pool.addUnlocked(&Packet{Header: PacketHeader{
			PID:               PIDNull,
			HasPayload:        true,
			ContinuityCounter: uint8(i),
		}, Payload: bytes.Repeat([]byte{0xff}, 184)})
		assert.Nil(t, ps)
	}
	assert.Empty(t, pool.b, "null packets must not create a per-PID accumulator")

	// A regular payload PID is still tracked and accumulated.
	ps := pool.addUnlocked(&Packet{Header: PacketHeader{PID: 256, HasPayload: true}, Payload: []byte{0, 0, 1, 0xe0, 0, 0, 0x80, 0, 0}})
	assert.Empty(t, ps)
	acc := pool.b[256]
	require.NotNil(t, acc)
	assert.Len(t, acc.q, 1)
}
