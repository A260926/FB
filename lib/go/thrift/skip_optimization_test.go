/*
 * Licensed to the Apache Software Foundation (ASF) under one
 * or more contributor license agreements. See the NOTICE file
 * distributed with this work for additional information
 * regarding copyright ownership. The ASF licenses this file
 * to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance
 * with the License. You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
 * KIND, either express or implied. See the License for the
 * specific language governing permissions and limitations
 * under the License.
 */

package thrift_test

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"runtime"
	"testing"

	"github.com/apache/thrift/lib/go/thrift"
)

// skipTestConf is the size configuration used by the unknown-field workload:
// the 64 KiB attachment and the ~3.5 MiB aggregate stream must fit.
func skipTestConf() *thrift.TConfiguration {
	return &thrift.TConfiguration{MaxMessageSize: 4 << 20, MaxFrameSize: 8 << 20}
}

// writeSkipWorkload writes the newer-schema request: known fields 1-3 and
// unknown large fields 7 (64 KiB binary), 8 (list of 300 strings) and 9
// (bool), matching repro/unknownfields.
func writeSkipWorkload(p thrift.TProtocol, i int) {
	ctx := context.Background()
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

// readSkipWorkload is the old-schema generated-code-shaped reader.
func readSkipWorkload(p thrift.TProtocol) (key string, ttl int32, sync bool, err error) {
	ctx := context.Background()
	if _, _, _, err = p.ReadMessageBegin(ctx); err != nil {
		return
	}
	if _, err = p.ReadStructBegin(ctx); err != nil {
		return
	}
	for {
		_, t, id, e := p.ReadFieldBegin(ctx)
		if e != nil {
			err = e
			return
		}
		if t == thrift.STOP {
			break
		}
		switch {
		case id == 1 && t == thrift.STRING:
			key, err = p.ReadString(ctx)
		case id == 2 && t == thrift.I32:
			ttl, err = p.ReadI32(ctx)
		case id == 3 && t == thrift.BOOL:
			sync, err = p.ReadBool(ctx)
		default:
			err = p.Skip(ctx, t)
		}
		if err != nil {
			return
		}
		if err = p.ReadFieldEnd(ctx); err != nil {
			return
		}
	}
	if err = p.ReadStructEnd(ctx); err != nil {
		return
	}
	err = p.ReadMessageEnd(ctx)
	return
}

func skipStackReader(t *testing.T, name string, data []byte) thrift.TProtocol {
	t.Helper()
	raw := &thrift.TMemoryBuffer{Buffer: bytes.NewBuffer(data)}
	switch name {
	case "binary":
		return thrift.NewTBinaryProtocolConf(raw, skipTestConf())
	case "compact":
		return thrift.NewTCompactProtocolConf(raw, skipTestConf())
	case "header-zlib":
		return thrift.NewTHeaderProtocolConf(raw, skipTestConf())
	default:
		t.Fatalf("unknown stack %q", name)
		return nil
	}
}

func skipStackWriter(t *testing.T, name string, buf *thrift.TMemoryBuffer) thrift.TProtocol {
	t.Helper()
	switch name {
	case "binary":
		return thrift.NewTBinaryProtocolConf(buf, skipTestConf())
	case "compact":
		return thrift.NewTCompactProtocolConf(buf, skipTestConf())
	case "header-zlib":
		c := skipTestConf()
		c.THeaderProtocolID = thrift.THeaderProtocolIDPtrMust(thrift.THeaderProtocolCompact)
		c.THeaderTransforms = []thrift.THeaderTransformID{thrift.TransformZlib}
		return thrift.NewTHeaderProtocolConf(buf, c)
	default:
		t.Fatalf("unknown stack %q", name)
		return nil
	}
}

// TestSkipFixUnknownLargeFieldsRoundTrip verifies that skipping the new large
// unknown fields leaves every known field and the message stream intact across
// all three stacks from the repro.
func TestSkipFixUnknownLargeFieldsRoundTrip(t *testing.T) {
	const n = 8
	for _, name := range []string{"binary", "compact", "header-zlib"} {
		t.Run(name, func(t *testing.T) {
			buf := thrift.NewTMemoryBuffer()
			w := skipStackWriter(t, name, buf)
			for i := 0; i < n; i++ {
				writeSkipWorkload(w, i)
			}
			data := append([]byte(nil), buf.Bytes()...)

			p := skipStackReader(t, name, data)
			var checksum int64
			for i := 0; i < n; i++ {
				key, ttl, sync, err := readSkipWorkload(p)
				if err != nil {
					t.Fatalf("request %d: %v", i, err)
				}
				if wantKey := fmt.Sprintf("key-%04d", i); key != wantKey {
					t.Errorf("request %d: key = %q, want %q", i, key, wantKey)
				}
				if ttl != int32(60+i) {
					t.Errorf("request %d: ttl = %d", i, ttl)
				}
				if wantSync := i%3 == 0; sync != wantSync {
					t.Errorf("request %d: sync = %v, want %v", i, sync, wantSync)
				}
				checksum += int64(len(key)) + int64(ttl)
				if sync {
					checksum++
				}
			}
			var want int64
			for i := 0; i < n; i++ {
				want += int64(len(fmt.Sprintf("key-%04d", i))) + int64(60+i)
				if i%3 == 0 {
					want++
				}
			}
			if checksum != want {
				t.Errorf("checksum = %d, want %d", checksum, want)
			}
		})
	}
}

// TestSkipFixStringDrainsExactly checks that the allocation-free string skip
// consumes exactly the declared payload and leaves the following byte
// readable, for every length class the old ReadString path distinguished.
func TestSkipFixStringDrainsExactly(t *testing.T) {
	lengths := []int{0, 1, 63, 64, 127, 128, 511, 512, 513, 1024, 4096, 64 << 10}
	for _, proto := range []string{"binary", "compact"} {
		t.Run(proto, func(t *testing.T) {
			ctx := context.Background()
			for _, n := range lengths {
				payload := bytes.Repeat([]byte{'x'}, n)
				buf := thrift.NewTMemoryBuffer()
				var w thrift.TProtocol
				if proto == "binary" {
					w = thrift.NewTBinaryProtocolConf(buf, skipTestConf())
				} else {
					w = thrift.NewTCompactProtocolConf(buf, skipTestConf())
				}
				if err := w.WriteString(ctx, string(payload)); err != nil {
					t.Fatalf("len=%d write: %v", n, err)
				}
				// A marker byte right after the value.
				if err := w.WriteByte(ctx, 0x5a); err != nil {
					t.Fatalf("len=%d marker write: %v", n, err)
				}
				data := append([]byte(nil), buf.Bytes()...)

				raw := &thrift.TMemoryBuffer{Buffer: bytes.NewBuffer(data)}
				var r thrift.TProtocol
				if proto == "binary" {
					r = thrift.NewTBinaryProtocolConf(raw, skipTestConf())
				} else {
					r = thrift.NewTCompactProtocolConf(raw, skipTestConf())
				}
				if err := r.Skip(ctx, thrift.STRING); err != nil {
					t.Fatalf("len=%d skip: %v", n, err)
				}
				marker, err := r.ReadByte(ctx)
				if err != nil {
					t.Fatalf("len=%d read marker: %v", n, err)
				}
				if marker != 0x5a {
					t.Fatalf("len=%d marker = %#x, want 0x5a (skip consumed wrong bytes)", n, marker)
				}
			}
		})
	}
}

// TestSkipFixStringAllocsPerValue is the resource gate at the skip primitive:
// skipping a string/binary value must average at most 0.05 heap allocations.
// The protocol and its scratch buffer are reused; each iteration rewrites the
// same encoded value into the memory buffer.
func TestSkipFixStringAllocsPerValue(t *testing.T) {
	ctx := context.Background()
	lengths := []int{12, 63, 64, 161, 512, 513, 64 << 10}
	for _, proto := range []string{"binary", "compact"} {
		for _, n := range lengths {
			t.Run(fmt.Sprintf("%s/len-%d", proto, n), func(t *testing.T) {
				payload := bytes.Repeat([]byte{'y'}, n)
				encode := thrift.NewTMemoryBuffer()
				var w thrift.TProtocol
				if proto == "binary" {
					w = thrift.NewTBinaryProtocolConf(encode, skipTestConf())
				} else {
					w = thrift.NewTCompactProtocolConf(encode, skipTestConf())
				}
				if err := w.WriteString(ctx, string(payload)); err != nil {
					t.Fatal(err)
				}
				frame := append([]byte(nil), encode.Bytes()...)

				raw := thrift.NewTMemoryBuffer()
				var p thrift.TProtocol
				if proto == "binary" {
					p = thrift.NewTBinaryProtocolConf(raw, skipTestConf())
				} else {
					p = thrift.NewTCompactProtocolConf(raw, skipTestConf())
				}
				allocs := testing.AllocsPerRun(200, func() {
					raw.Reset()
					if _, err := raw.Write(frame); err != nil {
						t.Fatal(err)
					}
					if err := p.Skip(ctx, thrift.STRING); err != nil {
						t.Fatal(err)
					}
				})
				if allocs > 0.05 {
					t.Fatalf("%s skip of %d-byte string costs %.3f allocs/value, want <= 0.05", proto, n, allocs)
				}
			})
		}
	}
}

// TestSkipFixRichTransportReadByteNoAlloc guards the per-byte heap escape
// that made the header stack spend one allocation per varint/field byte (the
// source of its roughly doubled allocation count versus plain binary/compact).
func TestSkipFixRichTransportReadByteNoAlloc(t *testing.T) {
	raw := &thrift.TMemoryBuffer{Buffer: bytes.NewBuffer(bytes.Repeat([]byte{0x41}, 1<<16))}
	rt := thrift.NewTRichTransport(raw)
	allocs := testing.AllocsPerRun(10000, func() {
		if _, err := rt.ReadByte(); err != nil {
			t.Fatal(err)
		}
	})
	if allocs > 0 {
		t.Fatalf("RichTransport.ReadByte costs %.3f allocs/op, want 0", allocs)
	}
}

// TestSkipFixUnknownFieldsAllocBudget mirrors repro/unknownfields' 40-request
// measurement for the plain binary and compact stacks: total heap bytes
// allocated while decoding the unknown-large-field stream must be at most
// 0.10 times the on-the-wire byte count.
func TestSkipFixUnknownFieldsAllocBudget(t *testing.T) {
	const n = 40
	for _, name := range []string{"binary", "compact"} {
		t.Run(name, func(t *testing.T) {
			buf := thrift.NewTMemoryBuffer()
			w := skipStackWriter(t, name, buf)
			for i := 0; i < n; i++ {
				writeSkipWorkload(w, i)
			}
			data := append([]byte(nil), buf.Bytes()...)

			runtime.GC()
			var m0, m1 runtime.MemStats
			runtime.ReadMemStats(&m0)
			p := skipStackReader(t, name, data)
			for i := 0; i < n; i++ {
				if _, _, _, err := readSkipWorkload(p); err != nil {
					t.Fatalf("request %d: %v", i, err)
				}
			}
			runtime.ReadMemStats(&m1)
			allocBytes := m1.TotalAlloc - m0.TotalAlloc
			ratio := float64(allocBytes) / float64(len(data))
			t.Logf("%s: %d wire bytes, %d allocated bytes (ratio %.4f), %d allocs",
				name, len(data), allocBytes, ratio, m1.Mallocs-m0.Mallocs)
			if ratio > 0.10 {
				t.Fatalf("%s allocation ratio %.4f > 0.10 (alloc=%d wire=%d)", name, ratio, allocBytes, len(data))
			}
		})
	}
}

// TestSkipFixReproDamageCategories locks the exact exception categories the
// task requires for the damaged attachment inputs from repro/unknownfields.
func TestSkipFixReproDamageCategories(t *testing.T) {
	ctx := context.Background()
	buf := thrift.NewTMemoryBuffer()
	writeSkipWorkload(thrift.NewTBinaryProtocolConf(buf, skipTestConf()), 1)
	good := append([]byte(nil), buf.Bytes()...)
	off := bytes.Index(good, []byte{0x0b, 0x00, 0x07}) + 3
	if off < 3 {
		t.Fatal("attachment field header not found")
	}

	describe := func(err error) (int, bool, bool) {
		var pe thrift.TProtocolException
		if !errors.As(err, &pe) {
			return -1, false, false
		}
		eof := errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF)
		return pe.TypeId(), eof, true
	}

	cases := []struct {
		name     string
		data     []byte
		wantType int
		wantEOF  bool
	}{
		{
			name:     "truncated inside attachment",
			data:     append([]byte(nil), good[:off+4+1000]...),
			wantType: thrift.UNKNOWN_PROTOCOL_EXCEPTION,
			wantEOF:  true,
		},
		{
			name:     "negative attachment length",
			data:     setTestLen(good, off, -5),
			wantType: thrift.NEGATIVE_SIZE,
			wantEOF:  false,
		},
		{
			name:     "attachment over size limit",
			data:     setTestLen(good, off, 5<<20),
			wantType: thrift.SIZE_LIMIT,
			wantEOF:  false,
		},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			p := thrift.NewTBinaryProtocolConf(&thrift.TMemoryBuffer{Buffer: bytes.NewBuffer(tc.data)}, skipTestConf())
			_, _, _, err := readSkipWorkload(p)
			if err == nil {
				t.Fatal("expected error, got nil")
			}
			gotType, gotEOF, isTPE := describe(err)
			if !isTPE {
				t.Fatalf("error %v is not a TProtocolException", err)
			}
			if gotType != tc.wantType || gotEOF != tc.wantEOF {
				t.Fatalf("got type=%d eof=%v (%v); want type=%d eof=%v",
					gotType, gotEOF, err, tc.wantType, tc.wantEOF)
			}
		})
	}

	// Nesting past the recursion depth must stay DEPTH_LIMIT.
	deep := depthTestMessage(t, 100)
	p := thrift.NewTBinaryProtocolConf(&thrift.TMemoryBuffer{Buffer: bytes.NewBuffer(deep)}, skipTestConf())
	if _, _, _, err := p.ReadMessageBegin(ctx); err != nil {
		t.Fatal(err)
	}
	if err := thrift.SkipDefaultDepth(ctx, p, thrift.STRUCT); err == nil {
		t.Fatal("expected depth limit error")
	} else {
		var pe thrift.TProtocolException
		if !errors.As(err, &pe) || pe.TypeId() != thrift.DEPTH_LIMIT {
			t.Fatalf("want DEPTH_LIMIT (%d), got %v", thrift.DEPTH_LIMIT, err)
		}
	}
}

func setTestLen(b []byte, off int, v int32) []byte {
	d := append([]byte(nil), b...)
	u := uint32(v)
	d[off] = byte(u >> 24)
	d[off+1] = byte(u >> 16)
	d[off+2] = byte(u >> 8)
	d[off+3] = byte(u)
	return d
}

// depthTestMessage builds a strict binary call whose field 7 is a chain of
// more than thrift.DEFAULT_RECURSION_DEPTH nested structs.
func depthTestMessage(t *testing.T, levels int) []byte {
	t.Helper()
	ctx := context.Background()
	mem := thrift.NewTMemoryBuffer()
	p := thrift.NewTBinaryProtocolConf(mem, skipTestConf())
	if err := p.WriteMessageBegin(ctx, "put", thrift.CALL, 1); err != nil {
		t.Fatal(err)
	}
	if err := p.WriteStructBegin(ctx, "PutRequest"); err != nil {
		t.Fatal(err)
	}
	if err := p.WriteFieldBegin(ctx, "deep", thrift.STRUCT, 7); err != nil {
		t.Fatal(err)
	}
	for i := 0; i < levels; i++ {
		// Binary nested field header: type STRUCT (0x0c), id 1 (i16 BE).
		if err := p.WriteByte(ctx, thrift.STRUCT); err != nil {
			t.Fatal(err)
		}
		if err := p.WriteI16(ctx, 1); err != nil {
			t.Fatal(err)
		}
	}
	for i := 0; i < levels+1; i++ {
		if err := p.WriteByte(ctx, thrift.STOP); err != nil {
			t.Fatal(err)
		}
	}
	if err := p.WriteFieldEnd(ctx); err != nil {
		t.Fatal(err)
	}
	if err := p.WriteFieldStop(ctx); err != nil {
		t.Fatal(err)
	}
	if err := p.WriteStructEnd(ctx); err != nil {
		t.Fatal(err)
	}
	if err := p.WriteMessageEnd(ctx); err != nil {
		t.Fatal(err)
	}
	if err := p.Flush(ctx); err != nil {
		t.Fatal(err)
	}
	return append([]byte(nil), mem.Bytes()...)
}
