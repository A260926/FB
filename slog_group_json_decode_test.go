//go:build !binary_log
// +build !binary_log

package zerolog_test

import (
	"encoding/json"
	"reflect"
	"testing"
)

// TestSlogGrp_JSONIndependentDecode decodes the structured scenario with
// encoding/json directly (no CBOR helper) and compares the resulting
// object structure with the shared golden. This runs in the default JSON
// build; the matching CBOR test runs under -tags binary_log.
func TestSlogGrp_JSONIndependentDecode(t *testing.T) {
	buf := slogGrpCanonicalBuffer(t)
	raw := buf.Bytes()
	if len(raw) == 0 || raw[0] != '{' {
		t.Fatalf("expected a JSON object starting with '{', got first byte 0x%02x", slogGrpFirstByte(raw))
	}

	var got map[string]any
	if err := json.Unmarshal(raw, &got); err != nil {
		t.Fatalf("encoding/json failed to decode handler output: %v\nraw: %s", err, raw)
	}
	slogGrpNormalize(got)

	if !reflect.DeepEqual(got, slogGrpGolden()) {
		t.Errorf("JSON decoded structure does not match golden\ngot:  %#v\nwant: %#v", got, slogGrpGolden())
	}

	// Explicit nesting assertions so a regression that flattens groups
	// or string-patches braces is caught even if the golden comparison
	// is loosened later.
	req := got["request"].(map[string]any)
	if _, ok := req["device"].(map[string]any); !ok {
		t.Errorf("request.device must be a nested JSON object, got %T", req["device"])
	}
	if _, ok := req["trace.id"]; !ok {
		t.Error("literal dotted key 'trace.id' missing inside request")
	}
}
