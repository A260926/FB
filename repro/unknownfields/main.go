// Command unknownfields decodes requests written by a newer client (which adds
// fields an older server does not know) with a reader shaped like the code the
// Go generator emits for the older schema, and prints how much heap the decode
// costs on each protocol/transport stack. It also feeds a few damaged copies of
// the same requests through the reader and prints the error each one yields.
//
//	go run ./repro/unknownfields
package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"runtime"

	"github.com/apache/thrift/lib/go/thrift"
)

var ctx = context.Background()

func conf() *thrift.TConfiguration {
	return &thrift.TConfiguration{MaxMessageSize: 4 << 20, MaxFrameSize: 8 << 20}
}

type stackKind struct {
	name   string
	writer func(t thrift.TTransport) thrift.TProtocol
	reader func(t thrift.TTransport) thrift.TProtocol
}

var stacks = []stackKind{
	{"binary", func(t thrift.TTransport) thrift.TProtocol { return thrift.NewTBinaryProtocolConf(t, conf()) },
		func(t thrift.TTransport) thrift.TProtocol { return thrift.NewTBinaryProtocolConf(t, conf()) }},
	{"compact", func(t thrift.TTransport) thrift.TProtocol { return thrift.NewTCompactProtocolConf(t, conf()) },
		func(t thrift.TTransport) thrift.TProtocol { return thrift.NewTCompactProtocolConf(t, conf()) }},
	{"header+zlib", func(t thrift.TTransport) thrift.TProtocol {
		c := conf()
		c.THeaderProtocolID = thrift.THeaderProtocolIDPtrMust(thrift.THeaderProtocolCompact)
		c.THeaderTransforms = []thrift.THeaderTransformID{thrift.TransformZlib}
		return thrift.NewTHeaderProtocolConf(t, c)
	}, func(t thrift.TTransport) thrift.TProtocol { return thrift.NewTHeaderProtocolConf(t, conf()) }},
}

// writeRequest writes the newer schema: fields 1-3 are known to the old
// server, fields 7-9 were added later.
func writeRequest(p thrift.TProtocol, i int) {
	p.WriteMessageBegin(ctx, "put", thrift.CALL, int32(i))
	p.WriteStructBegin(ctx, "PutRequest")
	p.WriteFieldBegin(ctx, "key", thrift.STRING, 1)
	p.WriteString(ctx, fmt.Sprintf("key-%04d", i))
	p.WriteFieldEnd(ctx)
	p.WriteFieldBegin(ctx, "attachment", thrift.STRING, 7)
	p.WriteBinary(ctx, bytes.Repeat([]byte{byte(i)}, 64<<10))
	p.WriteFieldEnd(ctx)
	p.WriteFieldBegin(ctx, "trace", thrift.LIST, 8)
	p.WriteListBegin(ctx, thrift.STRING, 300)
	for j := 0; j < 300; j++ {
		p.WriteString(ctx, fmt.Sprintf("span-%06d-%s", j, bytes.Repeat([]byte{'x'}, j%150)))
	}
	p.WriteListEnd(ctx)
	p.WriteFieldEnd(ctx)
	p.WriteFieldBegin(ctx, "ttl", thrift.I32, 2)
	p.WriteI32(ctx, int32(60+i))
	p.WriteFieldEnd(ctx)
	p.WriteFieldBegin(ctx, "sampled", thrift.BOOL, 9)
	p.WriteBool(ctx, i%2 == 0)
	p.WriteFieldEnd(ctx)
	p.WriteFieldBegin(ctx, "sync", thrift.BOOL, 3)
	p.WriteBool(ctx, i%3 == 0)
	p.WriteFieldEnd(ctx)
	p.WriteFieldStop(ctx)
	p.WriteStructEnd(ctx)
	p.WriteMessageEnd(ctx)
	p.Flush(ctx)
}

type putRequest struct {
	Key  string
	TTL  int32
	Sync bool
}

// readRequest has the shape of generated Read code for the older schema.
func readRequest(p thrift.TProtocol) (putRequest, error) {
	var r putRequest
	if _, _, _, err := p.ReadMessageBegin(ctx); err != nil {
		return r, err
	}
	if _, err := p.ReadStructBegin(ctx); err != nil {
		return r, err
	}
	for {
		_, t, id, err := p.ReadFieldBegin(ctx)
		if err != nil {
			return r, err
		}
		if t == thrift.STOP {
			break
		}
		switch {
		case id == 1 && t == thrift.STRING:
			r.Key, err = p.ReadString(ctx)
		case id == 2 && t == thrift.I32:
			r.TTL, err = p.ReadI32(ctx)
		case id == 3 && t == thrift.BOOL:
			r.Sync, err = p.ReadBool(ctx)
		default:
			err = p.Skip(ctx, t)
		}
		if err != nil {
			return r, err
		}
		if err := p.ReadFieldEnd(ctx); err != nil {
			return r, err
		}
	}
	if err := p.ReadStructEnd(ctx); err != nil {
		return r, err
	}
	return r, p.ReadMessageEnd(ctx)
}

func describe(err error) string {
	var pe thrift.TProtocolException
	if errors.As(err, &pe) {
		return fmt.Sprintf("TProtocolException type=%d eof=%v (%v)", pe.TypeId(), errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF), err)
	}
	return fmt.Sprintf("%T (%v)", err, err)
}

func main() {
	const n = 40
	for _, s := range stacks {
		buf := thrift.NewTMemoryBuffer()
		w := s.writer(buf)
		for i := 0; i < n; i++ {
			writeRequest(w, i)
		}
		data := append([]byte(nil), buf.Bytes()...)

		var sum int64
		runtime.GC()
		var m0, m1 runtime.MemStats
		runtime.ReadMemStats(&m0)
		p := s.reader(&thrift.TMemoryBuffer{Buffer: bytes.NewBuffer(data)})
		for i := 0; i < n; i++ {
			r, err := readRequest(p)
			if err != nil {
				fmt.Printf("%-12s request %d: %s\n", s.name, i, describe(err))
				break
			}
			sum += int64(len(r.Key)) + int64(r.TTL)
			if r.Sync {
				sum++
			}
		}
		runtime.ReadMemStats(&m1)
		alloc := m1.TotalAlloc - m0.TotalAlloc
		fmt.Printf("%-12s %d requests, %7.2f MiB on the wire, %7.2f MiB allocated (%.2fx), %6d allocations/request, checksum %d\n",
			s.name, n, float64(len(data))/(1<<20), float64(alloc)/(1<<20), float64(alloc)/float64(len(data)),
			(m1.Mallocs-m0.Mallocs)/n, sum)
	}

	// Damaged inputs: the same request cut short, and with the length of the
	// unknown attachment field rewritten.
	buf := thrift.NewTMemoryBuffer()
	writeRequest(thrift.NewTBinaryProtocolConf(buf, conf()), 1)
	good := append([]byte(nil), buf.Bytes()...)
	off := bytes.Index(good, []byte{0x0b, 0x00, 0x07}) + 3
	damaged := map[string][]byte{
		"truncated inside attachment": good[:off+4+1000],
		"negative attachment length":  setLen(good, off, -5),
		"attachment over size limit":  setLen(good, off, 5<<20),
	}
	for _, name := range []string{"truncated inside attachment", "negative attachment length", "attachment over size limit"} {
		p := thrift.NewTBinaryProtocolConf(&thrift.TMemoryBuffer{Buffer: bytes.NewBuffer(damaged[name])}, conf())
		_, err := readRequest(p)
		fmt.Printf("binary %-28s -> %s\n", name, describe(err))
	}
}

func setLen(b []byte, off int, v int32) []byte {
	d := append([]byte(nil), b...)
	binary.BigEndian.PutUint32(d[off:], uint32(v))
	return d
}
