// Package main contains an example.
package main

import (
	"bufio"
	"bytes"
	"flag"
	"fmt"
	"io"
	"log"
	"math/rand"
	"runtime"
	"strconv"

	"github.com/bluenviron/gortsplib/v5/pkg/base"
	"github.com/bluenviron/gortsplib/v5/pkg/conn"
)

// This example shows how to:
// 1. build the byte stream that a RTSP client receives when playing with RTP/RTCP over TCP
//    (responses with SDP bodies, server requests and interleaved frames on the same connection).
// 2. deliver it in chunks, like TCP segments arriving from the network.
// 3. read it back with conn.Conn, keeping every frame payload until the end (like a jitter buffer).
// 4. print what was read and how much memory the reader allocated per frame.

type chunkReader struct {
	data []byte
	seg  int
	rnd  *rand.Rand
}

func (r *chunkReader) Read(p []byte) (int, error) {
	if len(r.data) == 0 {
		return 0, io.EOF
	}
	n := r.seg
	if n <= 0 {
		n = 1 + r.rnd.Intn(1500)
	}
	if n > len(p) {
		n = len(p)
	}
	if n > len(r.data) {
		n = len(r.data)
	}
	copy(p, r.data[:n])
	r.data = r.data[n:]
	return n, nil
}

type item struct {
	kind    string // "res", "req", "frame"
	status  int
	method  string
	cseq    string
	body    []byte
	channel int
	payload []byte
}

func sdp(rnd *rand.Rand) []byte {
	var b bytes.Buffer
	b.WriteString("v=0\r\no=- 0 0 IN IP4 127.0.0.1\r\ns=Stream\r\nc=IN IP4 0.0.0.0\r\nt=0 0\r\n")
	b.WriteString("m=video 0 RTP/AVP 96\r\na=control:trackID=0\r\na=rtpmap:96 H264/90000\r\n")
	b.WriteString("a=fmtp:96 packetization-mode=1; sprop-parameter-sets=")
	for i := 0; i < 400+rnd.Intn(2000); i++ {
		b.WriteByte("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"[rnd.Intn(62)])
	}
	b.WriteString("\r\nm=audio 0 RTP/AVP 97\r\na=control:trackID=1\r\na=rtpmap:97 MPEG4-GENERIC/48000/2\r\n")
	return b.Bytes()
}

func payload(rnd *rand.Rand, n int) []byte {
	p := make([]byte, n)
	rnd.Read(p) //nolint:errcheck
	if n > 0 {
		p[0] = 0x80
	}
	return p
}

func buildSession(rnd *rand.Rand, frames int) ([]byte, []item) {
	var out bytes.Buffer
	var items []item
	cseq := 1

	res := func(body []byte) {
		h := base.Header{"CSeq": base.HeaderValue{strconv.Itoa(cseq)}}
		if body != nil {
			h["Content-Type"] = base.HeaderValue{"application/sdp"}
			h["Content-Length"] = base.HeaderValue{strconv.Itoa(len(body))}
		}
		r := base.Response{StatusCode: base.StatusOK, StatusMessage: "OK", Header: h, Body: body}
		buf, _ := r.Marshal()
		out.Write(buf)
		items = append(items, item{kind: "res", status: 200, cseq: strconv.Itoa(cseq), body: body})
		cseq++
	}

	res(nil)
	res(sdp(rnd))
	res(nil)
	res(nil)
	res(nil)

	for i := 0; i < frames; i++ {
		switch {
		case i%97 == 50:
			res(sdp(rnd))
		case i%131 == 70:
			u, _ := base.ParseURL("rtsp://127.0.0.1:8554/stream")
			body := []byte("position: " + strconv.Itoa(i) + "\r\n")
			r := base.Request{Method: base.SetParameter, URL: u, Header: base.Header{
				"CSeq":           base.HeaderValue{strconv.Itoa(1000 + i)},
				"Content-Type":   base.HeaderValue{"text/parameters"},
				"Content-Length": base.HeaderValue{strconv.Itoa(len(body))},
			}, Body: body}
			buf, _ := r.Marshal()
			out.Write(buf)
			items = append(items, item{kind: "req", method: "SET_PARAMETER", cseq: strconv.Itoa(1000 + i), body: body})
		}

		ch := 0
		n := 200 + rnd.Intn(1200)
		switch {
		case i%10 == 9:
			ch, n = 1, 28+rnd.Intn(60)
		case i%53 == 0:
			n = 4000 + rnd.Intn(12000)
		}
		p := payload(rnd, n)
		f := base.InterleavedFrame{Channel: ch, Payload: p}
		buf, _ := f.Marshal()
		out.Write(buf)
		items = append(items, item{kind: "frame", channel: ch, payload: p})
	}

	return out.Bytes(), items
}

func replay(data []byte, exp []item, seg int, rnd *rand.Rand) {
	c := conn.NewConn(bufio.NewReader(&chunkReader{data: data, seg: seg, rnd: rnd}), io.Discard)

	var got []item
	var readErr error
	for {
		what, err := c.Read()
		if err != nil {
			if err != io.EOF {
				readErr = err
			}
			break
		}
		switch w := what.(type) {
		case *base.Response:
			got = append(got, item{kind: "res", status: int(w.StatusCode), cseq: first(w.Header["CSeq"]), body: w.Body})
		case *base.Request:
			got = append(got, item{kind: "req", method: string(w.Method), cseq: first(w.Header["CSeq"]), body: w.Body})
		case *base.InterleavedFrame:
			got = append(got, item{kind: "frame", channel: w.Channel, payload: w.Payload})
		}
	}

	mismatch := -1
	for i := 0; i < len(got) && i < len(exp); i++ {
		if !same(got[i], exp[i]) {
			mismatch = i
			break
		}
	}

	segName := strconv.Itoa(seg)
	if seg <= 0 {
		segName = "random"
	}
	log.Printf("segment=%s read %d/%d items, first mismatch at %d, error: %v",
		segName, len(got), len(exp), mismatch, readErr)
}

func first(v base.HeaderValue) string {
	if len(v) == 0 {
		return ""
	}
	return v[0]
}

func same(a, b item) bool {
	return a.kind == b.kind && a.status == b.status && a.method == b.method && a.cseq == b.cseq &&
		bytes.Equal(a.body, b.body) && a.channel == b.channel && bytes.Equal(a.payload, b.payload)
}

func allocsPerFrame(seg int) {
	rnd := rand.New(rand.NewSource(7))
	var out bytes.Buffer
	frames := 20000
	total := 0
	for i := 0; i < frames; i++ {
		f := base.InterleavedFrame{Channel: 0, Payload: payload(rnd, 200+rnd.Intn(1200))}
		buf, _ := f.Marshal()
		out.Write(buf)
		total += len(f.Payload)
	}
	data := out.Bytes()

	var m0, m1 runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&m0)

	c := conn.NewConn(bufio.NewReader(&chunkReader{data: data, seg: seg, rnd: rnd}), io.Discard)
	n := 0
	for {
		_, err := c.Read()
		if err != nil {
			break
		}
		n++
	}

	runtime.ReadMemStats(&m1)
	log.Printf("steady RTP: %d frames, %.3f allocations/frame, %.3f bytes allocated per payload byte",
		n, float64(m1.Mallocs-m0.Mallocs)/float64(n), float64(m1.TotalAlloc-m0.TotalAlloc)/float64(total))
}

func main() {
	seg := flag.Int("seg", 1448, "bytes delivered per read (0 = random)")
	flag.Parse()

	rnd := rand.New(rand.NewSource(1))
	data, exp := buildSession(rnd, 3000)
	fmt.Printf("session: %d bytes, %d items\n", len(data), len(exp))

	replay(data, exp, len(data), rnd)
	replay(data, exp, *seg, rnd)
	allocsPerFrame(*seg)
}
