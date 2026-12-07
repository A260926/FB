package app

import (
	"bytes"
	"encoding/hex"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"testing"

	"taskapp/task_support/taskcheck"
)

// loadScenario parses the shipped read-only synthetic scenario document.
func loadScenario(t *testing.T) *Scenario {
	t.Helper()
	raw, err := os.ReadFile("../data/scenario.json")
	if err != nil {
		t.Fatal(err)
	}
	s, err := parseScenario(raw)
	if err != nil {
		t.Fatal(err)
	}
	return s
}

func mustJSON2(t *testing.T, v any) []byte {
	t.Helper()
	b, err := json.Marshal(v)
	if err != nil {
		t.Fatal(err)
	}
	return b
}

func docFromScenario(t *testing.T) map[string]any {
	t.Helper()
	raw, err := os.ReadFile("../data/scenario.json")
	if err != nil {
		t.Fatal(err)
	}
	var m map[string]any
	if err := json.Unmarshal(raw, &m); err != nil {
		t.Fatal(err)
	}
	return m
}

func postHandler(t *testing.T, h http.Handler, path string, body any) (int, map[string]any) {
	t.Helper()
	var rdr *bytes.Reader
	if s, ok := body.(string); ok {
		rdr = bytes.NewReader([]byte(s))
	} else {
		rdr = bytes.NewReader(mustJSON2(t, body))
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodPost, path, rdr))
	var out map[string]any
	_ = json.Unmarshal(rec.Body.Bytes(), &out)
	return rec.Code, out
}

// sampleV1 builds a 16-byte ILP32 v1 Packet sample with known field values.
func sampleV1() []byte {
	src := make([]byte, 16)
	src[0] = 0x11            // tag
	src[2] = 0x29            // flags=1, mode=5 in one u16 unit
	for i := 0; i < 8; i++ { // payload.wide = 0x8877665544332211 (LE)
		src[4+i] = byte(0x88 - i)
	}
	src[12], src[13], src[14], src[15] = 0xDD, 0xCC, 0xBB, 0xAA // ptr
	return src
}

// TestTaskNormal covers the two fixed manual ABI models, bitfields sharing one
// source byte, padding, union overlap and the flexible tail placement.
func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		s := loadScenario(t)

		_, ilp, err := s.buildLayout("ILP32", "v1", "Packet")
		c.Check(err == nil, "ILP32 layout builds: %v", err)
		_, lp64, err := s.buildLayout("LP64", "v1", "Packet")
		c.Check(err == nil, "LP64 layout builds: %v", err)

		// Contract anchor values.
		c.Check(ilp.root.size == 16, "ILP32 sizeof is 16, got %d", ilp.root.size)
		c.Check(ilp.root.align == 4, "ILP32 alignment is 4, got %d", ilp.root.align)
		c.Check(lp64.root.size == 24, "LP64 sizeof is 24, got %d", lp64.root.size)
		c.Check(lp64.root.align == 8, "LP64 alignment is 8, got %d", lp64.root.align)
		c.Check(ilp.fields["payload"].offset == 4, "ILP32 payload offset is 4, got %d", ilp.fields["payload"].offset)
		c.Check(lp64.fields["payload"].offset == 8, "LP64 payload offset is 8, got %d", lp64.fields["payload"].offset)
		c.Check(lp64.fields["ptr"].offset == 16 && lp64.fields["ptr"].size == 8, "LP64 ptr at 16 width 8")
		c.Check(ilp.fields["ptr"].offset == 12 && ilp.fields["ptr"].size == 4, "ILP32 ptr at 12 width 4")

		// Bitfields flags/mode share the exact same storage byte.
		flags, mode := ilp.fields["flags"], ilp.fields["mode"]
		c.Check(flags.kind == "bitfield" && mode.kind == "bitfield", "flags/mode are bitfields")
		c.Check(flags.offset == mode.offset && flags.size == mode.size, "flags/mode share one storage unit")
		c.Check(*flags.bitOff == 0 && *flags.bitW == 3, "flags is bits 0..2")
		c.Check(*mode.bitOff == 3 && *mode.bitW == 5, "mode is bits 3..7")
		c.Check(ilp.fields["barrier"] == nil, "zero-width barrier is not a readable field")

		// Union keeps every member with overlapping ranges.
		lo, wide := ilp.fields["payload.lo"], ilp.fields["payload.wide"]
		c.Check(lo.offset == wide.offset, "union members start at the same origin")
		c.Check(lo.size == 4 && wide.size == 8, "union member sizes preserved")
		groups := overlapGroups(ilp)
		var sawBit, sawUnion bool
		for _, g := range groups {
			if eqSet(g, "flags", "mode") {
				sawBit = true
			}
			if eqSet(g, "payload.lo", "payload.wide") {
				sawUnion = true
			}
		}
		c.Check(sawBit, "overlap groups include the shared-byte bitfields: %v", groups)
		c.Check(sawUnion, "overlap groups include overlapping union members: %v", groups)

		// Padding and flexible tail.
		c.Check(len(ilp.pads) == 1 && ilp.pads[0] == [2]int64{1, 2}, "ILP32 padding is [1,2): %v", ilp.pads)
		c.Check(len(lp64.pads) == 2, "LP64 has two padding ranges: %v", lp64.pads)
		tail := ilp.fields["tail"]
		c.Check(tail.flexible && tail.size == 0, "flexible tail excluded from sizeof")
		c.Check(tail.offset == 16 && *tail.stride == 1, "tail keeps offset 16 and element stride 1")
	})
}

func eqSet(g []string, want ...string) bool {
	if len(g) != len(want) {
		return false
	}
	have := map[string]bool{}
	for _, x := range g {
		have[x] = true
	}
	for _, x := range want {
		if !have[x] {
			return false
		}
	}
	return true
}

// TestTaskInteraction drives the full HTTP stack: layout, diff across versions,
// explicit union active paths, byte-exact round trip and cross-ABI migration.
func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		raw, err := os.ReadFile("../data/scenario.json")
		c.Check(err == nil, "scenario readable: %v", err)
		h := NewHandler(raw)

		code, out := postHandler(t, h, "/api/layout", map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"})
		c.Check(code == http.StatusOK, "layout HTTP 200, got %d", code)
		c.Check(out["size"].(float64) == 16, "HTTP ILP32 size 16")

		// Read-only raw material endpoint preserves the document verbatim.
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/input", nil))
		c.Check(rec.Code == http.StatusOK && bytes.Equal(rec.Body.Bytes(), raw), "/input returns raw read-only bytes")

		// Diff v1 -> v2: sequence added, bitfields moved, overlap retained.
		code, diff := postHandler(t, h, "/api/diff", map[string]any{
			"from": map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":   map[string]string{"abi": "ILP32", "version": "v2", "type": "Packet"},
		})
		c.Check(code == http.StatusOK, "diff HTTP 200, got %d", code)
		fields := diff["fields"].(map[string]any)
		c.Check(fields["sequence"].(map[string]any)["status"] == "added", "v2 sequence is added")
		c.Check(fields["tag"].(map[string]any)["status"] == "unchanged", "tag unchanged across versions")
		c.Check(fields["flags"].(map[string]any)["status"] == "moved", "flags moved in v2")
		ov := diff["overlap"].(map[string]any)
		c.Check(len(ov["old"].([]any)) == 2 && len(ov["new"].([]any)) == 2, "both sides report two overlap groups")

		srcHex := hex.EncodeToString(sampleV1())

		// Byte-exact round trip on the identical layout keeps every byte.
		code, rt := postHandler(t, h, "/api/migrate", map[string]any{
			"from":      map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":        map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"sourceHex": srcHex,
			"fromUnion": map[string]string{"payload": "wide"},
			"toUnion":   map[string]string{"payload": "wide"},
		})
		c.Check(code == http.StatusOK, "round-trip migrate HTTP 200, got %d %v", code, rt)
		c.Check(rt["targetHex"] == srcHex, "round trip preserves every source byte")
		moved := rt["fields"].([]any)
		c.Check(contains(moved, "payload.wide") && !contains(moved, "payload.lo"), "only the active union member migrates")

		// Active member "lo": the high half of the union must stay zero.
		code, loOut := postHandler(t, h, "/api/migrate", map[string]any{
			"from":      map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":        map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"sourceHex": srcHex,
			"fromUnion": map[string]string{"payload": "lo"},
			"toUnion":   map[string]string{"payload": "lo"},
		})
		c.Check(code == http.StatusOK, "lo migrate HTTP 200")
		loBytes, _ := hex.DecodeString(loOut["targetHex"].(string))
		c.Check(loBytes[8]|loBytes[9]|loBytes[10]|loBytes[11] == 0, "inactive union high half is zero")
		c.Check(loBytes[4] == 0x88 && loBytes[7] == 0x85, "active lo carries the low u32")

		// Cross-ABI migration ILP32 -> LP64: pointer widens with zero fill and
		// padding is cleared; the source sample is never modified.
		code, lp := postHandler(t, h, "/api/migrate", map[string]any{
			"from":      map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":        map[string]string{"abi": "LP64", "version": "v1", "type": "Packet"},
			"sourceHex": srcHex,
			"fromUnion": map[string]string{"payload": "wide"},
			"toUnion":   map[string]string{"payload": "wide"},
		})
		c.Check(code == http.StatusOK, "cross-ABI migrate HTTP 200, got %v", lp)
		tb, _ := hex.DecodeString(lp["targetHex"].(string))
		c.Check(len(tb) == 24, "target is LP64 sizeof 24")
		c.Check(tb[8] == 0x88 && tb[15] == 0x81, "union payload moved to offset 8")
		c.Check(tb[16] == 0xDD && tb[19] == 0xAA && tb[20]|tb[21]|tb[22]|tb[23] == 0, "pointer widened zero-extended")
		c.Check(tb[4]|tb[5]|tb[6]|tb[7] == 0, "LP64 pre-union padding zeroed")
		c.Check(hex.EncodeToString(sampleV1()) == srcHex, "source sample remains untouched")

		// Flexible tail: three source elements, explicit two-element target.
		code, tail := postHandler(t, h, "/api/migrate", map[string]any{
			"from":      map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":        map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"sourceHex": srcHex + "010203",
			"fromUnion": map[string]string{"payload": "wide"},
			"toUnion":   map[string]string{"payload": "wide"},
			"tailCount": 2,
		})
		c.Check(code == http.StatusOK, "tail migrate HTTP 200")
		c.Check(len(tail["targetHex"].(string)) == 36 && tail["targetHex"].(string)[32:36] == "0102", "tail length follows explicit tailCount")
	})
}

func contains(xs []any, want string) bool {
	for _, x := range xs {
		if x == want {
			return true
		}
	}
	return false
}

// TestTaskFailure verifies that every malformed input is diagnosed up front
// with HTTP 400 and never yields a partial layout or half-applied migration.
func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		s := loadScenario(t)
		raw, _ := os.ReadFile("../data/scenario.json")
		h := NewHandler(raw)

		// Request-level rejections.
		badRefs := []map[string]string{
			{"abi": "Nope", "version": "v1", "type": "Packet"},
			{"abi": "ILP32", "version": "v9", "type": "Packet"},
			{"abi": "ILP32", "version": "v1", "type": "Ghost"},
		}
		for _, ref := range badRefs {
			code, out := postHandler(t, h, "/api/layout", ref)
			c.Check(code == http.StatusBadRequest && out["error"] != "", "bad ref rejected 400: %v -> %v", ref, out)
		}
		code, out := postHandler(t, h, "/api/layout", "{broken")
		c.Check(code == http.StatusBadRequest, "malformed JSON rejected 400")

		srcHex := hex.EncodeToString(sampleV1())
		// Missing union active-member selection.
		code, out = postHandler(t, h, "/api/migrate", map[string]any{
			"from":      map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":        map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"sourceHex": srcHex,
		})
		c.Check(code == http.StatusBadRequest, "missing union selection rejected: %v", out)

		// Source buffer shorter than sizeof.
		code, out = postHandler(t, h, "/api/migrate", map[string]any{
			"from":      map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":        map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"sourceHex": srcHex[:len(srcHex)-2],
			"fromUnion": map[string]string{"payload": "lo"},
			"toUnion":   map[string]string{"payload": "lo"},
		})
		c.Check(code == http.StatusBadRequest, "short source sample rejected: %v", out)

		// Narrowing overflow: shrink mode to 2 bits while the sample holds 5.
		doc := docFromScenario(t)
		v3 := map[string]any{}
		dec := json.Unmarshal(mustJSON2(t, doc["versions"].(map[string]any)["v1"]), &v3)
		c.Check(dec == nil, "clone v1 for narrowing case")
		for _, f := range v3["Packet"].(map[string]any)["fields"].([]any) {
			fm := f.(map[string]any)
			if fm["id"] == "mode" {
				fm["bits"] = float64(2)
			}
		}
		doc["versions"].(map[string]any)["v3"] = v3
		narrowHandler := NewHandler(mustJSON2(t, doc))
		code, out = postHandler(t, narrowHandler, "/api/migrate", map[string]any{
			"from":      map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"},
			"to":        map[string]string{"abi": "ILP32", "version": "v3", "type": "Packet"},
			"sourceHex": srcHex,
			"fromUnion": map[string]string{"payload": "lo"},
			"toUnion":   map[string]string{"payload": "lo"},
		})
		c.Check(code == http.StatusBadRequest, "narrowing overflow rejects the whole migration: %v", out)

		// Document-level diagnostics: nothing may produce a half layout.
		docCases := []struct {
			name   string
			mutate func(map[string]any)
		}{
			{"unknown type", func(d map[string]any) {
				d["versions"].(map[string]any)["v1"].(map[string]any)["Packet"].(map[string]any)["fields"].([]any)[0].(map[string]any)["type"] = "Ghost"
			}},
			{"duplicate field id", func(d map[string]any) {
				pkt := d["versions"].(map[string]any)["v1"].(map[string]any)["Packet"].(map[string]any)
				fs := pkt["fields"].([]any)
				pkt["fields"] = append([]any{fs[0], fs[0]}, fs[1:]...)
			}},
			{"illegal bit width", func(d map[string]any) {
				d["versions"].(map[string]any)["v1"].(map[string]any)["Packet"].(map[string]any)["fields"].([]any)[1].(map[string]any)["bits"] = float64(99)
			}},
			{"illegal array count", func(d map[string]any) {
				d["versions"].(map[string]any)["v1"].(map[string]any)["Packet"].(map[string]any)["fields"].([]any)[0].(map[string]any)["count"] = float64(99)
			}},
			{"by-value recursion", func(d map[string]any) {
				d["types"].(map[string]any)["Payload"].(map[string]any)["fields"].([]any)[0].(map[string]any)["type"] = "Payload"
			}},
			{"illegal alignment pack", func(d map[string]any) {
				d["versions"].(map[string]any)["v1"].(map[string]any)["Packet"].(map[string]any)["pack"] = float64(3)
			}},
			{"flexible inside union", func(d map[string]any) {
				d["types"].(map[string]any)["Payload"].(map[string]any)["fields"].([]any)[0].(map[string]any)["flexible"] = true
			}},
		}
		for _, tc := range docCases {
			d := docFromScenario(t)
			tc.mutate(d)
			_, err := parseScenario(mustJSON2(t, d))
			c.Check(err != nil, "%s must fail validation before layout", tc.name)
			badHandler := NewHandler(mustJSON2(t, d))
			code, _ := postHandler(t, badHandler, "/api/layout", map[string]string{"abi": "ILP32", "version": "v1", "type": "Packet"})
			c.Check(code == http.StatusInternalServerError, "%s handler never serves a partial layout", tc.name)
		}

		// Engine-level guard: unknown reference through the public builder.
		_, _, err := s.buildLayout("ILP32", "v1", "Packet")
		c.Check(err == nil, "control layout still builds after failure cases")
	})
}
