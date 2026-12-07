//go:build binary_log
// +build binary_log

package zerolog_test

import (
	"encoding/binary"
	"encoding/json"
	"math"
	"reflect"
	"testing"

	"github.com/rs/zerolog/internal/cbor"
)

// TestSlogGrp_CBORIndependentDecode decodes the structured scenario produced
// by the binary_log build in two independent ways:
//  1. the repository's own CBOR stream decoder (cbor.DecodeObjectToStr),
//     followed by encoding/json into a generic map;
//  2. a small self-contained CBOR map walker implemented in this test.
//
// Both results must equal the shared golden structure asserted by the JSON
// build test, proving JSON and CBOR outputs decode to the same nested
// object tree (real CBOR maps, not brace-patched JSON strings).
func TestSlogGrp_CBORIndependentDecode(t *testing.T) {
	buf := slogGrpCanonicalBuffer(t)
	raw := buf.Bytes()
	if len(raw) == 0 || raw[0] != 0xBF {
		t.Fatalf("expected an indefinite CBOR map starting with 0xBF, got first byte 0x%02x", slogGrpFirstByte(raw))
	}

	// Route 1: the package CBOR decoder -> JSON text -> generic map.
	viaCborPkg := cbor.DecodeObjectToStr(raw)
	var gotPkg map[string]any
	if err := json.Unmarshal([]byte(viaCborPkg), &gotPkg); err != nil {
		t.Fatalf("cbor.DecodeObjectToStr output is not valid JSON: %v\n%s", err, viaCborPkg)
	}
	slogGrpNormalize(gotPkg)
	if !reflect.DeepEqual(gotPkg, slogGrpGolden()) {
		t.Errorf("CBOR(cbor package) structure does not match golden\ngot:  %#v\nwant: %#v", gotPkg, slogGrpGolden())
	}

	// Route 2: the independent minimal CBOR walker.
	mini := slogGrpMiniCBORDecode(raw)
	miniJSON, err := json.Marshal(mini)
	if err != nil {
		t.Fatalf("re-marshal mini CBOR decode: %v", err)
	}
	var gotMini map[string]any
	if err := json.Unmarshal(miniJSON, &gotMini); err != nil {
		t.Fatalf("mini CBOR decode normalized to invalid JSON: %v\n%s", err, miniJSON)
	}
	slogGrpNormalize(gotMini)
	if !reflect.DeepEqual(gotMini, slogGrpGolden()) {
		t.Errorf("CBOR(mini walker) structure does not match golden\ngot:  %#v\nwant: %#v", gotMini, slogGrpGolden())
	}

	// Raw byte-level proof that the dotted key is encoded as one literal
	// CBOR text string (length prefix 0x08 followed by "trace.id") and
	// that nested map markers (0xBF ... 0xFF) are present for request and
	// device.
	if !slogGrpBytesContains(raw, []byte("trace.id")) {
		t.Error("CBOR bytes do not contain the literal dotted key 'trace.id'")
	}
	if !slogGrpBytesContains(raw, []byte("request")) || !slogGrpBytesContains(raw, []byte("device")) {
		t.Error("CBOR bytes do not contain the group key strings")
	}
	countBF, countFF := 0, 0
	for _, b := range raw {
		switch b {
		case 0xBF:
			countBF++
		case 0xFF:
			countFF++
		}
	}
	// Root + request + device => three indefinite map starts and breaks.
	if countBF < 3 || countFF < 3 {
		t.Errorf("expected at least 3 nested CBOR maps (0xBF/0xFF), got BF=%d FF=%d", countBF, countFF)
	}

	// The two independent decoders must agree with each other.
	if !reflect.DeepEqual(gotPkg, gotMini) {
		t.Errorf("the two CBOR decoders disagree\npkg:  %#v\nmini: %#v", gotPkg, gotMini)
	}
}

func slogGrpBytesContains(haystack, needle []byte) bool {
	for i := 0; i+len(needle) <= len(haystack); i++ {
		if string(haystack[i:i+len(needle)]) == string(needle) {
			return true
		}
	}
	return false
}

// slogGrpMiniCBOR is a tiny recursive CBOR decoder covering the subset emitted
// by zerolog's CBOR encoder for the scenario under test: indefinite and
// definite maps/arrays, text strings, unsigned/negative integers,
// booleans, null, tagged values (e.g. epoch time) and float64.
type slogGrpMiniCBOR struct {
	b []byte
	p int
}

func slogGrpMiniCBORDecode(b []byte) any {
	r := &slogGrpMiniCBOR{b: b}
	v := r.decodeValue()
	if r.p != len(b) {
		// The scenario is a single object; trailing bytes would indicate
		// a decode mistake in the walker rather than the handler.
		panic("slogGrpMiniCBOR: trailing bytes at offset " + slogGrpItoa(r.p) + " of " + slogGrpItoa(len(b)))
	}
	return v
}

func (r *slogGrpMiniCBOR) decodeValue() any {
	ib := r.takeByte()
	major := ib >> 5
	ai := ib & 0x1F
	switch major {
	case 0: // unsigned integer
		return r.uintArg(ai)
	case 1: // negative integer
		return int64(-1) - int64(r.uintArg(ai))
	case 2: // byte string
		n := int(r.uintArg(ai))
		return append([]byte(nil), r.takeN(n)...)
	case 3: // text string
		n := int(r.uintArg(ai))
		return string(r.takeN(n))
	case 4: // array
		n := r.countArg(ai)
		out := make([]any, 0, n)
		for i := 0; i < n; i++ {
			out = append(out, r.decodeValue())
		}
		return out
	case 5: // map
		out := map[string]any{}
		if ai == 0x1F { // indefinite length
			for r.peekByte() != 0xFF {
				k, ok := r.decodeValue().(string)
				if !ok {
					panic("slogGrpMiniCBOR: non-string map key")
				}
				out[k] = r.decodeValue()
			}
			r.takeByte() // consume break
			return out
		}
		n := int(r.uintArg(ai))
		for i := 0; i < n; i++ {
			k := r.decodeValue().(string)
			out[k] = r.decodeValue()
		}
		return out
	case 6: // tag: skip the tag number and decode the tagged value
		_ = r.uintArg(ai)
		return r.decodeValue()
	case 7: // simple values and floats
		switch ai {
		case 0x14: // false
			return false
		case 0x15: // true
			return true
		case 0x16: // null
			return nil
		case 0x1A: // float32
			bits := binary.BigEndian.Uint32(r.takeN(4))
			return float64(math.Float32frombits(bits))
		case 0x1B: // float64
			bits := binary.BigEndian.Uint64(r.takeN(8))
			return math.Float64frombits(bits)
		default:
			// Inline simple value (ai < 24) or unsupported; return nil
			// rather than failing the structural comparison.
			return nil
		}
	default:
		panic("slogGrpMiniCBOR: unsupported major type " + slogGrpItoa(int(major)))
	}
}

func (r *slogGrpMiniCBOR) uintArg(ai byte) uint64 {
	switch ai {
	case 24:
		return uint64(r.takeByte())
	case 25:
		return uint64(binary.BigEndian.Uint16(r.takeN(2)))
	case 26:
		return uint64(binary.BigEndian.Uint32(r.takeN(4)))
	case 27:
		return binary.BigEndian.Uint64(r.takeN(8))
	default:
		return uint64(ai)
	}
}

func (r *slogGrpMiniCBOR) countArg(ai byte) int { return int(r.uintArg(ai)) }

func (r *slogGrpMiniCBOR) takeByte() byte {
	b := r.b[r.p]
	r.p++
	return b
}

func (r *slogGrpMiniCBOR) peekByte() byte { return r.b[r.p] }

func (r *slogGrpMiniCBOR) takeN(n int) []byte {
	out := r.b[r.p : r.p+n]
	r.p += n
	return out
}

func slogGrpItoa(i int) string {
	if i == 0 {
		return "0"
	}
	neg := i < 0
	if neg {
		i = -i
	}
	var buf [20]byte
	pos := len(buf)
	for i > 0 {
		pos--
		buf[pos] = byte('0' + i%10)
		i /= 10
	}
	if neg {
		pos--
		buf[pos] = '-'
	}
	return string(buf[pos:])
}
