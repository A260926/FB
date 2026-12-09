package msgpack_test

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"reflect"
	"runtime"
	"testing"

	"github.com/vmihailenco/msgpack/v5"
)

// totalAlloc returns the number of bytes allocated on the heap while fn runs.
func totalAlloc(fn func()) uint64 {
	var m1, m2 runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&m1)
	fn()
	runtime.ReadMemStats(&m2)
	return m2.TotalAlloc - m1.TotalAlloc
}

// corruptPackets returns packets that are truncated or declare lengths the
// payload does not contain. eofTargets lists the decode targets for which
// decoding the packet must fail with an error matching
// io.EOF/io.ErrUnexpectedEOF; other targets reject the packet with a type
// mismatch error before hitting the truncation.
var corruptPackets = []struct {
	name       string
	pkt        []byte
	eofTargets []string
}{
	{"truncated-array32", []byte{0xdd, 0x00, 0x28, 0x00, 0x00, 0xc0, 0xc0, 0xc0, 0xc0},
		[]string{"interface{}", "[]interface{}", "[]int", "[]string", "RawMessage"}},
	{"truncated-array16", []byte{0xdc, 0xff, 0xff},
		[]string{"interface{}", "[]interface{}", "[]int", "[]string", "RawMessage"}},
	{"truncated-map32", []byte{0xdf, 0x00, 0x28, 0x00, 0x00, 0xc0, 0xc0},
		[]string{"interface{}", "map[string]string", "map[string]interface", "RawMessage"}},
	{"truncated-map16", []byte{0xde, 0xff, 0xff},
		[]string{"interface{}", "map[string]string", "map[string]interface", "RawMessage"}},
	{"truncated-bin32", append([]byte{0xc6, 0x0c, 0x80, 0x00, 0x00}, make([]byte, 22)...),
		[]string{"interface{}", "[]byte", "RawMessage"}},
	{"truncated-str32", append([]byte{0xdb, 0x0c, 0x80, 0x00, 0x00}, make([]byte, 22)...),
		[]string{"interface{}", "string", "RawMessage"}},
	{"truncated-str16", append([]byte{0xda, 0xea, 0x60}, []byte("abc")...),
		[]string{"interface{}", "string", "RawMessage"}},
	{"truncated-bin8", append([]byte{0xc4, 0xc8}, []byte("ab")...),
		[]string{"interface{}", "[]byte", "RawMessage"}},
	{"truncated-ext32", []byte{0xc9, 0x0c, 0x80, 0x00, 0x00, 0xff, 0x02},
		[]string{"interface{}", "RawMessage"}},
	{"truncated-uint64", []byte{0xcf, 0x01},
		[]string{"interface{}", "RawMessage"}},
	{"truncated-fixarray", []byte{0x93},
		[]string{"interface{}", "[]interface{}", "[]int", "[]string", "RawMessage"}},
	{"empty", []byte{}, nil}, // nil: every target fails with EOF
	{"invalid-code", []byte{0xc1}, []string{}},
}

func allocBudget(pktLen int) uint64 {
	return 3<<20 + 48*uint64(pktLen)
}

// expectsEOF reports whether decoding the packet into the named target must
// fail with an io.EOF/io.ErrUnexpectedEOF compatible error.
func expectsEOF(eofTargets []string, target string) bool {
	if eofTargets == nil {
		return true
	}
	for _, t := range eofTargets {
		if t == target {
			return true
		}
	}
	return false
}

func decodeTargets() map[string]func() interface{} {
	return map[string]func() interface{}{
		"interface{}":          func() interface{} { return new(interface{}) },
		"[]interface{}":        func() interface{} { return new([]interface{}) },
		"[]int":                func() interface{} { return new([]int) },
		"[]string":             func() interface{} { return new([]string) },
		"[]byte":               func() interface{} { return new([]byte) },
		"string":               func() interface{} { return new(string) },
		"map[string]string":    func() interface{} { return new(map[string]string) },
		"map[string]interface": func() interface{} { return new(map[string]interface{}) },
		"RawMessage":           func() interface{} { return new(msgpack.RawMessage) },
	}
}

func TestCorruptPacketNoPanicBoundedAlloc(t *testing.T) {
	for _, tc := range corruptPackets {
		for targetName, newTarget := range decodeTargets() {
			target := newTarget()
			var err error
			alloc := totalAlloc(func() {
				err = msgpack.Unmarshal(tc.pkt, target)
			})
			if err == nil {
				t.Errorf("Unmarshal(%s) into %s: expected error, got nil", tc.name, targetName)
			}
			if expectsEOF(tc.eofTargets, targetName) &&
				!errors.Is(err, io.EOF) && !errors.Is(err, io.ErrUnexpectedEOF) {
				t.Errorf("Unmarshal(%s) into %s: expected EOF-ish error, got %v", tc.name, targetName, err)
			}
			if budget := allocBudget(len(tc.pkt)); alloc > budget {
				t.Errorf("Unmarshal(%s) into %s: allocated %d bytes, budget is %d",
					tc.name, targetName, alloc, budget)
			}
		}
	}
}

type opaqueReader struct {
	r io.Reader
}

func (o opaqueReader) Read(p []byte) (int, error) { return o.r.Read(p) }

func TestCorruptPacketStreamBoundedAlloc(t *testing.T) {
	readers := map[string]func([]byte) io.Reader{
		"bytes-reader": func(b []byte) io.Reader { return bytes.NewReader(b) },
		"opaque-bufio": func(b []byte) io.Reader { return opaqueReader{bytes.NewReader(b)} },
	}
	for _, tc := range corruptPackets {
		for readerName, newReader := range readers {
			for targetName, newTarget := range decodeTargets() {
				target := newTarget()
				var err error
				alloc := totalAlloc(func() {
					err = msgpack.NewDecoder(newReader(tc.pkt)).Decode(target)
				})
				if err == nil {
					t.Errorf("stream[%s] Decode(%s) into %s: expected error, got nil",
						readerName, tc.name, targetName)
				}
				if expectsEOF(tc.eofTargets, targetName) &&
					!errors.Is(err, io.EOF) && !errors.Is(err, io.ErrUnexpectedEOF) {
					t.Errorf("stream[%s] Decode(%s) into %s: expected EOF-ish error, got %v",
						readerName, tc.name, targetName, err)
				}
				if budget := allocBudget(len(tc.pkt)); alloc > budget {
					t.Errorf("stream[%s] Decode(%s) into %s: allocated %d bytes, budget is %d",
						readerName, tc.name, targetName, alloc, budget)
				}
			}
		}
	}
}

func nestedArrayPacket(depth int) []byte {
	pkt := make([]byte, 0, depth+1)
	pkt = append(pkt, bytes.Repeat([]byte{0x91}, depth)...) // array of 1 element
	pkt = append(pkt, 0xc0)                                 // nil
	return pkt
}

func nestedMapPacket(depth int) []byte {
	pkt := make([]byte, 0, 3*depth+1)
	pkt = append(pkt, bytes.Repeat([]byte{0x81, 0xa1, 'a'}, depth)...) // {"a": ...}
	pkt = append(pkt, 0xc0)
	return pkt
}

func TestExcessiveNestingRejected(t *testing.T) {
	const depth = 1000000

	pkts := map[string][]byte{
		"nested-arrays": nestedArrayPacket(depth),
		"nested-maps":   nestedMapPacket(depth),
	}
	for name, pkt := range pkts {
		var v interface{}
		if err := msgpack.Unmarshal(pkt, &v); err == nil {
			t.Errorf("Unmarshal(%s): expected error, got nil", name)
		}

		var sv []interface{}
		if err := msgpack.Unmarshal(pkt, &sv); err == nil {
			t.Errorf("Unmarshal(%s) into []interface{}: expected error, got nil", name)
		}

		var raw msgpack.RawMessage
		if err := msgpack.Unmarshal(pkt, &raw); err == nil {
			t.Errorf("Unmarshal(%s) into RawMessage: expected error, got nil", name)
		}

		if err := msgpack.NewDecoder(bytes.NewReader(pkt)).Decode(&v); err == nil {
			t.Errorf("stream Decode(%s): expected error, got nil", name)
		}

		dec := msgpack.NewDecoder(bytes.NewReader(pkt))
		if err := dec.Decode(&struct{}{}); err == nil {
			t.Errorf("stream Decode(%s) into struct (skip path): expected error, got nil", name)
		}
	}
}

type recursiveStruct struct {
	Next *recursiveStruct `msgpack:"next"`
}

func TestExcessiveNestingRecursiveStruct(t *testing.T) {
	const depth = 1000000
	pkt := bytes.Repeat([]byte{0x81, 0xa4, 'n', 'e', 'x', 't'}, depth) // {"next": ...}
	pkt = append(pkt, 0xc0)

	var v recursiveStruct
	if err := msgpack.Unmarshal(pkt, &v); err == nil {
		t.Fatal("expected error decoding 1M-deep recursive struct, got nil")
	}
}

func TestLegitDeepNestingDecodes(t *testing.T) {
	const depth = 512 // deepest nesting in production traffic

	pkt := nestedArrayPacket(depth)
	var v interface{}
	if err := msgpack.Unmarshal(pkt, &v); err != nil {
		t.Fatalf("Unmarshal %d-deep array: %v", depth, err)
	}

	// Verify the decoded structure matches the input.
	cur := v
	for i := 0; i < depth; i++ {
		arr, ok := cur.([]interface{})
		if !ok || len(arr) != 1 {
			t.Fatalf("level %d: expected 1-element array, got %T", i, cur)
		}
		cur = arr[0]
	}
	if cur != nil {
		t.Fatalf("innermost value: expected nil, got %v", cur)
	}

	// The typed path must work as well.
	var sv []interface{}
	if err := msgpack.Unmarshal(pkt, &sv); err != nil {
		t.Fatalf("Unmarshal %d-deep array into []interface{}: %v", depth, err)
	}

	// And skipping it.
	var raw msgpack.RawMessage
	if err := msgpack.Unmarshal(pkt, &raw); err != nil {
		t.Fatalf("Unmarshal %d-deep array into RawMessage: %v", depth, err)
	}
	if len(raw) != len(pkt) {
		t.Fatalf("RawMessage len = %d, expected %d", len(raw), len(pkt))
	}
}

func TestLegitLargeMessageRoundTrip(t *testing.T) {
	type bigMsg struct {
		Ints   []int                  `msgpack:"ints"`
		Strs   []string               `msgpack:"strs"`
		Map    map[string]int         `msgpack:"map"`
		MapIf  map[string]interface{} `msgpack:"mapif"`
		Blob   []byte                 `msgpack:"blob"`
		Text   string                 `msgpack:"text"`
		Ifaces []interface{}          `msgpack:"ifaces"`
	}

	in := bigMsg{
		Ints:   make([]int, 1000000),
		Strs:   make([]string, 100000),
		Map:    make(map[string]int, 100000),
		MapIf:  make(map[string]interface{}, 100000),
		Blob:   make([]byte, 3<<20),
		Text:   string(bytes.Repeat([]byte("x"), 2<<20)),
		Ifaces: make([]interface{}, 100000),
	}
	for i := range in.Ints {
		in.Ints[i] = i
	}
	for i := range in.Strs {
		in.Strs[i] = fmt.Sprintf("key-%d", i)
	}
	for i := range in.Blob {
		in.Blob[i] = byte(i)
	}
	for i := 0; i < 100000; i++ {
		in.Map[fmt.Sprintf("k%d", i)] = i
		in.MapIf[fmt.Sprintf("k%d", i)] = int64(i)
		in.Ifaces[i] = int64(i)
	}

	data, err := msgpack.Marshal(in)
	if err != nil {
		t.Fatal(err)
	}

	for _, tc := range []struct {
		name   string
		decode func(interface{}) error
	}{
		{"whole-package", func(v interface{}) error { return msgpack.Unmarshal(data, v) }},
		{"stream", func(v interface{}) error {
			return msgpack.NewDecoder(bytes.NewReader(data)).Decode(v)
		}},
		{"stream-opaque", func(v interface{}) error {
			return msgpack.NewDecoder(opaqueReader{bytes.NewReader(data)}).Decode(v)
		}},
	} {
		var out bigMsg
		if err := tc.decode(&out); err != nil {
			t.Fatalf("%s: %v", tc.name, err)
		}
		if !reflect.DeepEqual(in.Ints, out.Ints) ||
			!reflect.DeepEqual(in.Strs, out.Strs) ||
			!reflect.DeepEqual(in.Map, out.Map) ||
			!reflect.DeepEqual(in.Blob, out.Blob) ||
			in.Text != out.Text {
			t.Fatalf("%s: decoded message differs from the original", tc.name)
		}
		if len(out.MapIf) != len(in.MapIf) || len(out.Ifaces) != len(in.Ifaces) {
			t.Fatalf("%s: decoded message differs from the original", tc.name)
		}
	}
}
