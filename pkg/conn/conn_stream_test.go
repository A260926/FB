package conn_test

import (
	"bufio"
	"bytes"
	"io"
	"math/rand"
	"runtime"
	"strconv"
	"testing"

	"github.com/stretchr/testify/require"

	"github.com/bluenviron/gortsplib/v5/pkg/base"
	"github.com/bluenviron/gortsplib/v5/pkg/conn"
)

// segmentedReader feeds a byte stream to a bufio.Reader in chunks, mimicking
// TCP segment arrival. A fixed seg <= 0 selects random chunk sizes. When
// maxBytes > 0 the reader reports EOF after delivering exactly that many
// bytes, simulating a connection dropped mid-session.
type segmentedReader struct {
	data      []byte
	seg       int
	rnd       *rand.Rand
	maxBytes  int
	delivered int
}

func (r *segmentedReader) Read(p []byte) (int, error) {
	if r.delivered >= len(r.data) || (r.maxBytes > 0 && r.delivered >= r.maxBytes) {
		return 0, io.EOF
	}

	n := r.seg
	if n <= 0 {
		n = 1 + r.rnd.Intn(1500)
	}
	if n > len(p) {
		n = len(p)
	}
	if rem := len(r.data) - r.delivered; n > rem {
		n = rem
	}
	if r.maxBytes > 0 {
		if left := r.maxBytes - r.delivered; n > left {
			n = left
		}
	}

	copy(p, r.data[r.delivered:r.delivered+n])
	r.delivered += n
	return n, nil
}

type streamItem struct {
	kind    string
	status  base.StatusCode
	message string
	method  base.Method
	url     string
	header  base.Header
	body    []byte
	channel int
	payload []byte
}

func itemFromWhat(what any) streamItem {
	switch w := what.(type) {
	case *base.Response:
		return streamItem{
			kind:    "res",
			status:  w.StatusCode,
			message: w.StatusMessage,
			header:  w.Header,
			body:    w.Body,
		}
	case *base.Request:
		url := ""
		if w.URL != nil {
			url = w.URL.String()
		}
		return streamItem{
			kind:   "req",
			method: w.Method,
			url:    url,
			header: w.Header,
			body:   w.Body,
		}
	case *base.InterleavedFrame:
		return streamItem{
			kind:    "frame",
			channel: w.Channel,
			payload: w.Payload,
		}
	}
	return streamItem{}
}

func readStream(t *testing.T, r io.Reader) ([]streamItem, error) {
	t.Helper()

	c := conn.NewConn(bufio.NewReader(r), io.Discard)
	var got []streamItem

	for {
		what, err := c.Read()
		if err != nil {
			return got, err
		}
		got = append(got, itemFromWhat(what))
	}
}

func mustFrame(t *testing.T, channel int, payload []byte) []byte {
	t.Helper()
	buf, err := (&base.InterleavedFrame{Channel: channel, Payload: payload}).Marshal()
	require.NoError(t, err)
	return buf
}

// buildReplaySession constructs a mixed RTSP/TCP session: responses with SDP
// bodies (including empty reason phrases and duplicate headers), requests
// with bodies, extra blank lines between messages and interleaved frames of
// many sizes, including frames larger than the arena slab.
func buildReplaySession(t *testing.T, frames int) (data []byte, want []streamItem, ends []int) {
	t.Helper()

	rnd := rand.New(rand.NewSource(42))
	var wire bytes.Buffer

	addRaw := func(raw []byte, item streamItem) {
		wire.Write(raw)
		want = append(want, item)
		ends = append(ends, wire.Len())
	}

	addMessage := func(raw []byte, item streamItem, extraBlankLines int) {
		addRaw(raw, item)
		for i := 0; i < extraBlankLines; i++ {
			wire.WriteString("\r\n")
		}
	}

	// 1. ordinary response without body.
	addMessage(
		[]byte("RTSP/1.0 200 OK\r\n"+
			"CSeq: 1\r\n"+
			"\r\n"),
		streamItem{kind: "res", status: 200, message: "OK", header: base.Header{
			"CSeq": base.HeaderValue{"1"},
		}},
		1)

	// 2. response with an empty reason phrase and no trailing space.
	addMessage(
		[]byte("RTSP/1.0 200\r\n"+
			"CSeq: 2\r\n"+
			"\r\n"),
		streamItem{kind: "res", status: 200, message: "", header: base.Header{
			"CSeq": base.HeaderValue{"2"},
		}},
		0)

	// 3. response with an empty reason phrase explicitly terminated by a space.
	addMessage(
		[]byte("RTSP/1.0 200 \r\n"+
			"CSeq: 3\r\n"+
			"\r\n"),
		streamItem{kind: "res", status: 200, message: "", header: base.Header{
			"CSeq": base.HeaderValue{"3"},
		}},
		1)

	// 4. response with duplicate headers and a large SDP body that contains
	//    the tokens which used to trigger the post-body desynchronization.
	sdp := func() []byte {
		var b bytes.Buffer
		b.WriteString("v=0\r\no=- 0 0 IN IP4 127.0.0.1\r\ns=Stream\r\nc=IN IP4 0.0.0.0\r\nt=0 0\r\n")
		b.WriteString("m=video 0 RTP/AVP 96\r\na=control:trackID=0\r\na=rtpmap:96 H264/90000\r\n")
		b.WriteString("a=fmtp:96 packetization-mode=1; sprop-parameter-sets=")
		for i := 0; i < 1800; i++ {
			b.WriteByte("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"[rnd.Intn(62)])
		}
		b.WriteString("\r\nm=audio 0 RTP/AVP 97\r\na=control:trackID=1\r\na=rtpmap:97 MPEG4-GENERIC/48000/2\r\n")
		return b.Bytes()
	}()
	sdpRaw, err := (&base.Response{
		StatusCode:    base.StatusOK,
		StatusMessage: "OK",
		Header: base.Header{
			"CSeq":             base.HeaderValue{"4"},
			"Content-Type":     base.HeaderValue{"application/sdp"},
			"Content-Length":   base.HeaderValue{strconv.Itoa(len(sdp))},
			"WWW-Authenticate": base.HeaderValue{"Digest realm=\"r\"", "Basic realm=\"r\""},
		},
		Body: sdp,
	}).Marshal()
	require.NoError(t, err)
	addMessage(sdpRaw, streamItem{
		kind:    "res",
		status:  200,
		message: "OK",
		header: base.Header{
			"CSeq":             base.HeaderValue{"4"},
			"Content-Type":     base.HeaderValue{"application/sdp"},
			"Content-Length":   base.HeaderValue{strconv.Itoa(len(sdp))},
			"WWW-Authenticate": base.HeaderValue{"Digest realm=\"r\"", "Basic realm=\"r\""},
		},
		body: sdp,
	}, 1)

	// 5. a SET_PARAMETER request with a body (server receiving direction).
	reqBody := []byte("position: 42\r\n")
	reqURL, err := base.ParseURL("rtsp://127.0.0.1:8554/stream")
	require.NoError(t, err)
	reqRaw, err := (&base.Request{
		Method: base.SetParameter,
		URL:    reqURL,
		Header: base.Header{
			"CSeq":           base.HeaderValue{"1000"},
			"Content-Type":   base.HeaderValue{"text/parameters"},
			"Content-Length": base.HeaderValue{strconv.Itoa(len(reqBody))},
		},
		Body: reqBody,
	}).Marshal()
	require.NoError(t, err)
	addMessage(reqRaw, streamItem{
		kind:   "req",
		method: base.SetParameter,
		url:    "rtsp://127.0.0.1:8554/stream",
		header: base.Header{
			"CSeq":           base.HeaderValue{"1000"},
			"Content-Type":   base.HeaderValue{"text/parameters"},
			"Content-Length": base.HeaderValue{strconv.Itoa(len(reqBody))},
		},
		body: reqBody,
	}, 1)

	// 6. many interleaved frames with a realistic size mix.
	for i := 0; i < frames; i++ {
		channel := 0
		n := 200 + rnd.Intn(1200)
		switch {
		case i%10 == 9:
			channel = 1
			n = 28 + rnd.Intn(60)
		case i%53 == 0:
			n = 4000 + rnd.Intn(12000)
		case i%97 == 0:
			n = 65535 // protocol maximum, dedicated allocation path
		}

		payload := make([]byte, n)
		_, err := rnd.Read(payload)
		require.NoError(t, err)
		if n > 0 {
			payload[0] = 0x80
		}

		addRaw(mustFrame(t, channel, payload), streamItem{
			kind:    "frame",
			channel: channel,
			payload: payload,
		})

		// occasionally interleave a text message between frames.
		if i%250 == 100 {
			raw := []byte("RTSP/1.0 200 OK\r\nCSeq: " + strconv.Itoa(100+i/250) + "\r\n\r\n")
			addMessage(raw, streamItem{
				kind:    "res",
				status:  200,
				message: "OK",
				header:  base.Header{"CSeq": base.HeaderValue{strconv.Itoa(100 + i/250)}},
			}, 0)
		}
	}

	return wire.Bytes(), want, ends
}

func TestConnReadSegmentationIndependent(t *testing.T) {
	data, want, _ := buildReplaySession(t, 900)

	segmentations := []struct {
		name string
		seg  int
		seed int64
	}{
		{"byte", 1, 0},
		{"two", 2, 0},
		{"three", 3, 0},
		{"seven", 7, 0},
		{"minbuf", 16, 0},
		{"small", 64, 0},
		{"medium", 100, 0},
		{"512", 512, 0},
		{"mtu", 1448, 0},
		{"eth-mss", 1460, 0},
		{"near-bufio", 4095, 0},
		{"bufio", 4096, 0},
		{"over-bufio", 4097, 0},
		{"slab", 8192, 0},
		{"whole", len(data), 0},
		{"random-seed-1", 0, 1},
		{"random-seed-2", 0, 2},
		{"random-seed-3", 0, 3},
	}

	for _, sc := range segmentations {
		t.Run(sc.name, func(t *testing.T) {
			var r io.Reader = &segmentedReader{data: data, seg: sc.seg}
			if sc.seg <= 0 {
				r = &segmentedReader{
					data: data,
					seg:  0,
					rnd:  rand.New(rand.NewSource(sc.seed)),
				}
			}

			got, err := readStream(t, r)
			require.ErrorIs(t, err, io.EOF)
			require.Len(t, got, len(want))

			for i := range want {
				require.Equalf(t, want[i], got[i], "item %d (%s)", i, want[i].kind)
			}
		})
	}

	// Many independent random chunkings, including chunk sizes that cluster
	// around header and frame boundaries.
	for seed := int64(100); seed < 140; seed++ {
		t.Run("random-sweep-"+strconv.FormatInt(seed, 10), func(t *testing.T) {
			r := &segmentedReader{data: data, seg: 0, rnd: rand.New(rand.NewSource(seed))}
			got, err := readStream(t, r)
			require.ErrorIs(t, err, io.EOF)
			require.Len(t, got, len(want))
			for i := range want {
				require.Equalf(t, want[i], got[i], "seed %d item %d (%s)", seed, i, want[i].kind)
			}
		})
	}
}

func TestConnReadDisconnectDeliversCompleteItems(t *testing.T) {
	data, want, ends := buildReplaySession(t, 120)

	// Cut at every message boundary and one byte before each boundary, under
	// the worst-case byte-at-a-time delivery and a normal chunk size.
	for _, seg := range []int{1, 1448} {
		for i, end := range ends {
			cuts := []int{end}
			if end > 0 {
				cuts = append(cuts, end-1)
			}

			for _, cut := range cuts {
				name := "seg" + strconv.Itoa(seg) + "-item" + strconv.Itoa(i) + "-cut" + strconv.Itoa(cut)
				t.Run(name, func(t *testing.T) {
					r := &segmentedReader{data: data, seg: seg, maxBytes: cut}
					got, err := readStream(t, r)
					require.Error(t, err)

					k := 0
					for _, e := range ends {
						if e <= cut {
							k++
						} else {
							break
						}
					}

					require.Len(t, got, k)
					for j := 0; j < k; j++ {
						require.Equalf(t, want[j], got[j], "delivered item %d", j)
					}
				})
			}
		}
	}

	// Immediate disconnect before any byte.
	t.Run("immediate", func(t *testing.T) {
		got, err := readStream(t, bytes.NewReader(nil))
		require.ErrorIs(t, err, io.EOF)
		require.Empty(t, got)
	})
}

func TestConnFramePayloadOwnership(t *testing.T) {
	const frames = 400

	var wire bytes.Buffer
	want := make([][]byte, frames)
	for i := 0; i < frames; i++ {
		n := []int{1, 4, 28, 88, 200, 1000, 4095, 4096, 4097, 8192, 8193, 16000, 65535}[i%13]
		p := make([]byte, n)
		for j := range p {
			p[j] = byte((i*31 + j*7 + j/257) & 0xff)
		}
		want[i] = p
		wire.Write(mustFrame(t, i%2, p))
	}
	data := wire.Bytes()

	// All payloads are retained (like a jitter buffer / recording queue) and
	// compared only after the whole session has been read: slab sharing must
	// never overwrite a retained frame.
	t.Run("retain-all", func(t *testing.T) {
		c := conn.NewConn(bufio.NewReader(&segmentedReader{data: data, seg: 1}), io.Discard)
		held := make([][]byte, 0, frames)
		for i := 0; ; i++ {
			what, err := c.Read()
			if err != nil {
				require.ErrorIs(t, err, io.EOF)
				break
			}
			f := what.(*base.InterleavedFrame)
			require.Equal(t, i%2, f.Channel)
			require.Equal(t, want[i], f.Payload)
			held = append(held, f.Payload)
		}
		require.Len(t, held, frames)
		for i := range want {
			require.Equal(t, want[i], held[i])
		}
	})

	// The upper layer paints each payload immediately after receiving it and
	// appends bytes; subsequent reads must still yield correct frames.
	t.Run("paint-and-append", func(t *testing.T) {
		c := conn.NewConn(bufio.NewReader(&segmentedReader{data: data, seg: 3}), io.Discard)
		for i := 0; i < frames; i++ {
			what, err := c.Read()
			require.NoError(t, err)
			f := what.(*base.InterleavedFrame)
			require.Equal(t, want[i], f.Payload)

			for j := range f.Payload {
				f.Payload[j] = 0xAB
			}
			f.Payload = append(f.Payload, 0xEE, 0xEF)
			require.Len(t, f.Payload, len(want[i])+2)
		}

		_, err := c.Read()
		require.Error(t, err)
	})

	// In-place rewrite of even frames must not touch the odd neighbors that
	// share the same slabs.
	t.Run("mutate-neighbors", func(t *testing.T) {
		c := conn.NewConn(bufio.NewReader(&segmentedReader{data: data, seg: 1448}), io.Discard)
		held := make([][]byte, 0, frames)
		for {
			what, err := c.Read()
			if err != nil {
				require.ErrorIs(t, err, io.EOF)
				break
			}
			held = append(held, what.(*base.InterleavedFrame).Payload)
		}
		require.Len(t, held, frames)

		for i := 0; i < frames; i += 2 {
			held[i][0] = 0x5A
		}
		for i := 1; i < frames; i += 2 {
			require.Equal(t, want[i], held[i], "odd frame %d corrupted", i)
		}
		for i := 0; i < frames; i += 2 {
			require.Equal(t, byte(0x5A), held[i][0])
			require.Equal(t, want[i][1:], held[i][1:])
		}
	})
}

func measureFrameBudget(t *testing.T, frames int, seg int, seed int64) (float64, float64) {
	t.Helper()

	rnd := rand.New(rand.NewSource(seed))
	var wire bytes.Buffer
	payloadBytes := 0
	for i := 0; i < frames; i++ {
		n := 200 + rnd.Intn(1200)
		p := make([]byte, n)
		_, err := rnd.Read(p)
		require.NoError(t, err)
		payloadBytes += n
		wire.Write(mustFrame(t, 0, p))
	}
	data := wire.Bytes()

	runtime.GC()
	var m0 runtime.MemStats
	runtime.ReadMemStats(&m0)

	c := conn.NewConn(bufio.NewReader(&segmentedReader{data: data, seg: seg}), io.Discard)
	n := 0
	for {
		_, err := c.Read()
		if err != nil {
			break
		}
		n++
	}
	require.Equal(t, frames, n)

	var m1 runtime.MemStats
	runtime.ReadMemStats(&m1)

	return float64(m1.Mallocs-m0.Mallocs) / float64(n),
		float64(m1.TotalAlloc-m0.TotalAlloc) / float64(payloadBytes)
}

func TestConnFrameAllocationBudgetLongSession(t *testing.T) {
	allocsPerFrame, bytesPerPayload := measureFrameBudget(t, 20000, 1448, 7)
	t.Logf("long: %.3f allocations/frame, %.3f bytes/payload byte", allocsPerFrame, bytesPerPayload)
	require.LessOrEqual(t, allocsPerFrame, 0.25)
	require.LessOrEqual(t, bytesPerPayload, 1.6)
}

func TestConnFrameAllocationBudgetShortSession(t *testing.T) {
	allocsPerFrame, bytesPerPayload := measureFrameBudget(t, 300, 1, 11)
	t.Logf("short byte-at-a-time: %.3f allocations/frame, %.3f bytes/payload byte", allocsPerFrame, bytesPerPayload)
	require.LessOrEqual(t, allocsPerFrame, 0.25)
	require.LessOrEqual(t, bytesPerPayload, 1.6)
}
