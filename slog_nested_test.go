package zerolog_test

import (
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"log/slog"
	"net/http"
	"net/http/httptest"
	"reflect"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/rs/zerolog"
	"github.com/rs/zerolog/internal/cbor"
)

// decodeAllOutput decodes a buffer that may hold several log records. Under
// the binary_log build the whole CBOR stream is converted to JSON, otherwise
// the raw JSON text is returned unchanged.
func decodeAllOutput(buf *bytes.Buffer) string {
	p := buf.Bytes()
	if len(p) == 0 || p[0] < 0x7F {
		return buf.String()
	}
	return cbor.DecodeIfBinaryToString(p)
}

func decodeLineMaps(t *testing.T, buf *bytes.Buffer) []map[string]any {
	t.Helper()
	var out []map[string]any
	for _, line := range strings.Split(strings.TrimRight(decodeAllOutput(buf), "\n"), "\n") {
		if line == "" {
			continue
		}
		var m map[string]any
		if err := json.Unmarshal([]byte(line), &m); err != nil {
			t.Fatalf("failed to decode %q: %v", line, err)
		}
		out = append(out, m)
	}
	return out
}

func nestedHandler(buf *bytes.Buffer) *zerolog.SlogHandler {
	return zerolog.NewSlogHandler(zerolog.New(buf),
		zerolog.WithSlogGroupMode(zerolog.SlogGroupNested))
}

func asMap(t *testing.T, v any, name string) map[string]any {
	t.Helper()
	m, ok := v.(map[string]any)
	if !ok {
		t.Fatalf("expected %s to be a nested object, got %T (%v)", name, v, v)
	}
	return m
}

// countingValuer is a slog.LogValuer that records how many times LogValue ran.
type countingValuer struct {
	calls atomic.Int32
	host  string
	port  int
}

func (v *countingValuer) LogValue() slog.Value {
	v.calls.Add(1)
	return slog.GroupValue(
		slog.String("host", v.host),
		slog.Int("port", v.port),
	)
}

type scalarValuer struct {
	calls atomic.Int32
}

func (v *scalarValuer) LogValue() slog.Value {
	v.calls.Add(1)
	return slog.StringValue("starting")
}

func TestSlogHandler_NestedGroups(t *testing.T) {
	var buf bytes.Buffer
	handler := nestedHandler(&buf).
		WithGroup("request").
		WithAttrs([]slog.Attr{slog.String("id", "req-1")}).
		WithGroup("device")
	logger := slog.New(handler)

	logger.Info("handled", "os", "linux", slog.Int("cores", 8))

	m := decodeJSON(t, &buf)
	if _, ok := m["request.id"]; ok {
		t.Fatal("flatten mode key leaked into nested output")
	}
	request := asMap(t, m["request"], "request")
	if request["id"] != "req-1" {
		t.Errorf("expected request.id=req-1, got %v", request["id"])
	}
	device := asMap(t, request["device"], "request.device")
	if device["os"] != "linux" {
		t.Errorf("expected request.device.os=linux, got %v", device["os"])
	}
	if device["cores"] != float64(8) {
		t.Errorf("expected request.device.cores=8, got %v", device["cores"])
	}
}

func TestSlogHandler_NestedAttrsBoundBeforeGroupStayAtRoot(t *testing.T) {
	var buf bytes.Buffer
	logger := slog.New(nestedHandler(&buf)).
		With("root", "value").
		WithGroup("group")

	logger.Info("handled", "nested", "value")

	m := decodeJSON(t, &buf)
	if m["root"] != "value" {
		t.Errorf("expected root=value at top level, got %v", m["root"])
	}
	group := asMap(t, m["group"], "group")
	if group["nested"] != "value" {
		t.Errorf("expected group.nested=value, got %v", group["nested"])
	}
}

func TestSlogHandler_NestedDottedKeyIsLiteral(t *testing.T) {
	var buf bytes.Buffer
	logger := slog.New(nestedHandler(&buf))

	// A dotted attribute name is an ordinary key, not a path to split.
	logger.Info("test", slog.String("service.name", "api"))
	m := decodeJSON(t, &buf)
	if m["service.name"] != "api" {
		t.Errorf("expected literal key service.name=api, got %v", m["service.name"])
	}
	if _, ok := m["service"]; ok {
		t.Error("dotted key must not be split into a nested object")
	}

	// The same rule applies inside a group.
	buf.Reset()
	grouped := slog.New(nestedHandler(&buf).WithGroup("request"))
	grouped.Info("test", slog.String("trace.id", "t-1"))
	m = decodeJSON(t, &buf)
	request := asMap(t, m["request"], "request")
	if request["trace.id"] != "t-1" {
		t.Errorf("expected literal request[\"trace.id\"]=t-1, got %v", request["trace.id"])
	}
	if _, ok := request["trace"]; ok {
		t.Error("dotted key inside a group must not be split")
	}
}

func TestSlogHandler_FlatModeKeepsDottedGroupPrefix(t *testing.T) {
	var buf bytes.Buffer
	// Default constructor: flatten mode, historical behavior.
	logger := slog.New(zerolog.NewSlogHandler(zerolog.New(&buf))).
		WithGroup("request")

	logger.Info("handled", "id", "req-1", slog.String("service.name", "api"))

	m := decodeJSON(t, &buf)
	if m["request.id"] != "req-1" {
		t.Errorf("expected flat request.id=req-1, got %v", m["request.id"])
	}
	// Dots in the original attribute name survive untouched; only group
	// separators are introduced by the handler.
	if m["request.service.name"] != "api" {
		t.Errorf("expected request.service.name=api, got %v", m["request.service.name"])
	}
	if _, ok := m["request"]; ok {
		t.Error("flatten mode must not emit nested objects")
	}
}

func TestSlogHandler_NestedEmptyGroupsOmitted(t *testing.T) {
	var buf bytes.Buffer
	handler := nestedHandler(&buf)

	// WithGroup that never receives an attribute must not appear.
	empty := slog.New(handler.WithGroup("ghost").WithGroup("phantom"))
	empty.Info("nothing grouped")

	// Empty slog.Group attributes (including nested ones) are omitted too.
	logger := slog.New(handler)
	logger.Info("with empty groups",
		slog.Group("empty"),
		slog.Group("outer", slog.Group("inner")),
		slog.String("kept", "yes"),
	)

	lines := decodeLineMaps(t, &buf)
	if len(lines) != 2 {
		t.Fatalf("expected 2 records, got %d", len(lines))
	}
	for i, m := range lines {
		for _, key := range []string{"ghost", "phantom", "empty", "outer"} {
			if _, ok := m[key]; ok {
				t.Errorf("record %d: empty group %q was emitted", i, key)
			}
		}
	}
	if lines[1]["kept"] != "yes" {
		t.Errorf("expected kept=yes, got %v", lines[1]["kept"])
	}
}

func TestSlogHandler_NestedEmptyNameGroupExpands(t *testing.T) {
	var buf bytes.Buffer
	handler := nestedHandler(&buf)

	if handler.WithGroup("") != handler {
		t.Error("WithGroup(\"\") should return the same handler")
	}

	logger := slog.New(handler.WithGroup("request"))
	logger.Info("test",
		slog.Group("",
			slog.String("inline", "v1"),
			slog.Int("n", 2),
		),
	)

	m := decodeJSON(t, &buf)
	request := asMap(t, m["request"], "request")
	if request["inline"] != "v1" {
		t.Errorf("expected request.inline=v1 from expanded group, got %v", request["inline"])
	}
	if request["n"] != float64(2) {
		t.Errorf("expected request.n=2, got %v", request["n"])
	}
}

func TestSlogHandler_NestedConsecutiveGroupsAndHandlerReuse(t *testing.T) {
	var buf bytes.Buffer
	parent := nestedHandler(&buf)

	// Two independent children derived from the same parent, plus a deeper
	// chain exercising consecutive WithGroup calls.
	childA := parent.WithGroup("request").
		WithAttrs([]slog.Attr{slog.String("id", "req-1")})
	childB := parent.WithGroup("request").
		WithAttrs([]slog.Attr{slog.String("id", "req-2")})
	device := parent.WithGroup("request").
		WithAttrs([]slog.Attr{slog.String("id", "req-3")}).
		WithGroup("device").
		WithAttrs([]slog.Attr{slog.String("os", "linux")})

	slog.New(childA).Info("one")
	slog.New(childB).Info("two")
	slog.New(device).Info("three", "cores", 4)
	// The parent handler must not see attributes or groups added on children.
	slog.New(parent).Info("parent record", "plain", "root")

	lines := decodeLineMaps(t, &buf)
	if len(lines) != 4 {
		t.Fatalf("expected 4 records, got %d", len(lines))
	}

	checkRequest := func(idx int, wantID string, withDevice bool) {
		t.Helper()
		request := asMap(t, lines[idx]["request"], "request")
		if request["id"] != wantID {
			t.Errorf("record %d: expected request.id=%s, got %v", idx, wantID, request["id"])
		}
		if !withDevice {
			if _, ok := request["device"]; ok {
				t.Errorf("record %d: leaked device group", idx)
			}
			return
		}
		d := asMap(t, request["device"], "request.device")
		if d["os"] != "linux" {
			t.Errorf("record %d: expected device.os=linux, got %v", idx, d["os"])
		}
		if d["cores"] != float64(4) {
			t.Errorf("record %d: expected device.cores=4, got %v", idx, d["cores"])
		}
	}
	checkRequest(0, "req-1", false)
	checkRequest(1, "req-2", false)
	checkRequest(2, "req-3", true)

	parentLine := lines[3]
	if parentLine["plain"] != "root" {
		t.Errorf("parent lost its own attribute: %v", parentLine)
	}
	if _, ok := parentLine["request"]; ok {
		t.Error("parent handler was polluted by a child's group attributes")
	}
}

func TestSlogHandler_NestedConcurrentChildren(t *testing.T) {
	var out lockedBuffer
	// zerolog.New takes the locked writer so concurrent records serialize.
	parent := zerolog.NewSlogHandler(zerolog.New(&out),
		zerolog.WithSlogGroupMode(zerolog.SlogGroupNested))

	var wg sync.WaitGroup
	for i := 0; i < 2; i++ {
		idx := i
		wg.Add(1)
		go func() {
			defer wg.Done()
			child := parent.
				WithGroup("request").
				WithAttrs([]slog.Attr{slog.Int("child", idx)}).
				WithGroup("device")
			logger := slog.New(child)
			for j := 0; j < 50; j++ {
				logger.Info("concurrent", "seq", j)
			}
		}()
	}
	wg.Wait()

	count := 0
	out.Visit(func(m map[string]any) {
		count++
		request := asMap(t, m["request"], "request")
		d := asMap(t, request["device"], "request.device")
		child, ok := request["child"].(float64)
		if !ok || (child != 0 && child != 1) {
			t.Errorf("bad child marker: %v", request["child"])
		}
		if _, ok := d["seq"]; !ok {
			t.Error("device.seq missing")
		}
	})
	if count != 100 {
		t.Errorf("expected 100 records from two concurrent children, got %d", count)
	}
}

// lockedBuffer serializes writes from concurrent handlers and lets tests parse
// every emitted record under the same lock.
type lockedBuffer struct {
	bytes.Buffer
	mu sync.Mutex
}

func (b *lockedBuffer) Write(p []byte) (int, error) {
	b.mu.Lock()
	defer b.mu.Unlock()
	return b.Buffer.Write(p)
}

func (b *lockedBuffer) Visit(visit func(map[string]any)) {
	b.mu.Lock()
	defer b.mu.Unlock()
	for _, line := range strings.Split(strings.TrimRight(decodeAllOutput(&b.Buffer), "\n"), "\n") {
		if line == "" {
			continue
		}
		var m map[string]any
		if err := json.Unmarshal([]byte(line), &m); err != nil {
			panic(err)
		}
		visit(m)
	}
}

func TestSlogHandler_NestedDuplicateGroupNamesAndPlainAttrs(t *testing.T) {
	var buf bytes.Buffer
	handler := nestedHandler(&buf).
		WithGroup("g").
		WithAttrs([]slog.Attr{slog.String("plain", "outer")}).
		WithGroup("g").
		WithAttrs([]slog.Attr{slog.String("deep", "inner")})

	slog.New(handler).Info("test", slog.String("name", "deep-name"))

	m := decodeJSON(t, &buf)
	outer := asMap(t, m["g"], "g")
	if outer["plain"] != "outer" {
		t.Errorf("expected g.plain=outer, got %v", outer["plain"])
	}
	inner := asMap(t, outer["g"], "g.g")
	if inner["deep"] != "inner" {
		t.Errorf("expected g.g.deep=inner, got %v", inner["deep"])
	}
	// Record attrs always land in the innermost open group.
	if inner["name"] != "deep-name" {
		t.Errorf("expected g.g.name=deep-name, got %v", inner["name"])
	}
}

func TestSlogHandler_NestedGroupAttrAndLogValuer(t *testing.T) {
	var buf bytes.Buffer
	addr := &countingValuer{host: "example.com", port: 443}
	phase := &scalarValuer{}
	logger := slog.New(nestedHandler(&buf).WithGroup("request"))

	logger.Info("test",
		slog.Any("addr", addr),
		slog.Any("phase", phase),
		slog.Group("device", slog.String("os", "linux")),
	)

	m := decodeJSON(t, &buf)
	request := asMap(t, m["request"], "request")
	gotAddr := asMap(t, request["addr"], "request.addr")
	if gotAddr["host"] != "example.com" || gotAddr["port"] != float64(443) {
		t.Errorf("unexpected resolved addr group: %v", gotAddr)
	}
	if request["phase"] != "starting" {
		t.Errorf("expected scalar LogValuer to resolve inside group, got %v", request["phase"])
	}
	device := asMap(t, request["device"], "request.device")
	if device["os"] != "linux" {
		t.Errorf("expected request.device.os=linux, got %v", device["os"])
	}
}

func TestSlogHandler_LogValuerBoundOnceResolvedPerRecord(t *testing.T) {
	var buf bytes.Buffer
	bound := &countingValuer{host: "bound.example", port: 1}
	live := &countingValuer{host: "live.example", port: 2}

	handler := nestedHandler(&buf)
	if got := bound.calls.Load(); got != 0 {
		t.Fatalf("expected no evaluation before WithAttrs, got %d", got)
	}
	child := handler.WithAttrs([]slog.Attr{slog.Any("server", bound)})
	if got := bound.calls.Load(); got != 1 {
		t.Fatalf("WithAttrs must resolve LogValuer once at bind time, got %d calls", got)
	}

	// Two records reuse the same bound value: it must not be re-resolved.
	for i := 0; i < 2; i++ {
		rec := slog.NewRecord(time.Now(), slog.LevelInfo, "msg", 0)
		rec.Add(slog.Any("live", live))
		if err := child.Handle(context.Background(), rec); err != nil {
			t.Fatal(err)
		}
	}
	if got := bound.calls.Load(); got != 1 {
		t.Errorf("bound LogValuer re-evaluated per record: %d calls", got)
	}
	if got := live.calls.Load(); got != 2 {
		t.Errorf("record LogValuer should resolve once per handled record, got %d calls", got)
	}

	lines := decodeLineMaps(t, &buf)
	if len(lines) != 2 {
		t.Fatalf("expected 2 records, got %d", len(lines))
	}
	for i, m := range lines {
		server := asMap(t, m["server"], "server")
		if server["host"] != "bound.example" {
			t.Errorf("record %d: bound value missing, got %v", i, server)
		}
		gotLive := asMap(t, m["live"], "live")
		if gotLive["host"] != "live.example" {
			t.Errorf("record %d: live value wrong, got %v", i, gotLive)
		}
	}
}

func TestSlogHandler_DisabledRecordDoesNotEvaluate(t *testing.T) {
	for _, mode := range []zerolog.SlogGroupMode{
		zerolog.SlogGroupFlatten,
		zerolog.SlogGroupNested,
	} {
		t.Run(modeName(mode), func(t *testing.T) {
			var buf bytes.Buffer
			zl := zerolog.New(&buf).Level(zerolog.ErrorLevel)
			handler := zerolog.NewSlogHandler(zl, zerolog.WithSlogGroupMode(mode))

			live := &countingValuer{host: "x", port: 1}
			slog.New(handler).Info("filtered", slog.Any("live", live))

			if got := live.calls.Load(); got != 0 {
				t.Errorf("record LogValuer evaluated on disabled record: %d calls", got)
			}
			if buf.Len() != 0 {
				t.Errorf("disabled record wrote output: %q", decodeAllOutput(&buf))
			}

			// Bound attrs still resolve at bind time even when the level is off,
			// matching the slog contract (WithAttrs is not record handling).
			bound := &countingValuer{host: "y", port: 2}
			_ = handler.WithAttrs([]slog.Attr{slog.Any("bound", bound)})
			if got := bound.calls.Load(); got != 1 {
				t.Errorf("bound LogValuer should resolve at WithAttrs, got %d", got)
			}
		})
	}
}

func modeName(m zerolog.SlogGroupMode) string {
	if m == zerolog.SlogGroupNested {
		return "nested"
	}
	return "flatten"
}

func TestSlogHandler_NestedEncodingParity(t *testing.T) {
	var buf bytes.Buffer
	logger := slog.New(nestedHandler(&buf)).
		With(slog.String("service", "api")).
		WithGroup("request").
		WithGroup("device")

	logger.Info("handled",
		slog.String("trace.id", "t-9"),
		slog.Int("cores", 16),
		slog.Bool("mobile", true),
		slog.Group("screen", slog.Int("width", 390), slog.Int("height", 844)),
	)

	raw := buf.Bytes()
	// Both encodings are produced through the Event/encoder channels: under
	// binary_log the raw bytes must be CBOR, not a JSON string with braces
	// patched on; otherwise they must be a raw JSON object.
	if raw[0] == '{' {
		if cbor.DecodeIfBinaryToString(raw) != string(raw) {
			t.Fatal("JSON build produced bytes the CBOR decoder claims to own")
		}
	} else if raw[0] > 0x7F {
		if cbor.DecodeIfBinaryToString(raw) == string(raw) {
			t.Fatalf("binary_log build did not produce CBOR bytes: %x", raw[0])
		}
	} else {
		t.Fatalf("unrecognized wire format, first byte 0x%x", raw[0])
	}

	m := decodeJSON(t, &buf)
	delete(m, "time") // slog stamps records with the wall clock
	want := map[string]any{
		"level":   "info",
		"service": "api",
		"message": "handled",
		"request": map[string]any{
			"device": map[string]any{
				// Both groups were open when the record was emitted, so its
				// attributes land in the innermost group.
				"trace.id": "t-9",
				"cores":    float64(16),
				"mobile":   true,
				"screen": map[string]any{
					"width":  float64(390),
					"height": float64(844),
				},
			},
		},
	}
	if !reflect.DeepEqual(m, want) {
		t.Errorf("decoded structure mismatch:\n got: %#v\nwant: %#v", m, want)
	}
}

// TestSlogHandler_NestedJSONAndCBORDecodeToSameStructure pins the decoded
// shape of one fixed record. The same assertion runs under both build tags,
// so JSON output and CBOR (binary_log) output must decode byte-for-byte to
// the same JSON text, key order included — neither path may patch braces onto
// an already serialized string.
func TestSlogHandler_NestedJSONAndCBORDecodeToSameStructure(t *testing.T) {
	var buf bytes.Buffer
	handler := zerolog.NewSlogHandler(zerolog.New(&buf),
		zerolog.WithSlogGroupMode(zerolog.SlogGroupNested)).
		WithAttrs([]slog.Attr{slog.String("svc", "api")}).
		WithGroup("request").
		WithAttrs([]slog.Attr{slog.String("id", "req-1")}).
		WithGroup("device")

	rec := slog.NewRecord(
		time.Date(2026, 12, 7, 10, 0, 0, 0, time.UTC),
		slog.LevelInfo, "m", 0)
	rec.Add(
		slog.String("trace.id", "t-1"),
		slog.Int("cores", 8),
		slog.Group("screen", slog.Int("w", 1), slog.Int("h", 2)),
	)
	if err := handler.Handle(context.Background(), rec); err != nil {
		t.Fatal(err)
	}

	const golden = `{"level":"info","svc":"api","request":{"id":"req-1","device":{"trace.id":"t-1","cores":8,"screen":{"w":1,"h":2}}},"time":"2026-12-07T10:00:00Z","message":"m"}` + "\n"
	if got := decodeAllOutput(&buf); got != golden {
		t.Errorf("decoded output mismatch (build binary_log=%v):\n got: %s\nwant: %s",
			isBinaryBuild, got, golden)
	}
}

// TestSlogHandler_NestedValueKinds makes sure every slog value kind travels
// through the Event encoders correctly while nested inside dict objects, in
// both the JSON and CBOR builds.
func TestSlogHandler_NestedValueKinds(t *testing.T) {
	var buf bytes.Buffer
	logger := slog.New(nestedHandler(&buf).WithGroup("request"))

	logger.Info("kinds",
		slog.String("s", "v"),
		slog.Int("i", -7),
		slog.Uint64("u", 9),
		slog.Float64("f", 1.5),
		slog.Bool("b", true),
		slog.Time("at", time.Date(2026, 1, 2, 3, 4, 5, 0, time.UTC)),
		slog.Duration("d", 2500*time.Millisecond),
		slog.Any("raw", []byte("go")),
		slog.Any("missing", nil),
		slog.Any("obj", struct {
			Name string `json:"name"`
		}{Name: "alice"}),
		slog.Group("sub", slog.String("a.b", "literal")),
	)

	m := decodeJSON(t, &buf)
	request := asMap(t, m["request"], "request")
	checks := map[string]any{
		"s":       "v",
		"i":       float64(-7),
		"u":       float64(9),
		"f":       1.5,
		"b":       true,
		"at":      "2026-01-02T03:04:05Z",
		"d":       float64(2500), // zerolog DurationFieldUnit is milliseconds
		"raw":     "go",
		"missing": nil,
	}
	for key, want := range checks {
		if !reflect.DeepEqual(request[key], want) {
			t.Errorf("request[%q] = %#v, want %#v", key, request[key], want)
		}
	}
	obj := asMap(t, request["obj"], "request.obj")
	if obj["name"] != "alice" {
		t.Errorf("request.obj.name = %v, want alice", obj["name"])
	}
	sub := asMap(t, request["sub"], "request.sub")
	if sub["a.b"] != "literal" {
		t.Errorf("dotted key inside nested group must stay literal, got %v", sub)
	}
}

// ExampleNewSlogHandler_nestedHTTP shows an HTTP middleware keeping request
// and device groups as real nested objects, entirely in-process.
func ExampleNewSlogHandler_nestedHTTP() {
	var buf bytes.Buffer
	handler := zerolog.NewSlogHandler(zerolog.New(&buf),
		zerolog.WithSlogGroupMode(zerolog.SlogGroupNested))

	requestLogger := slog.New(handler).
		With(slog.String("service", "billing")).
		WithGroup("request")

	middleware := func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			rec := slog.NewRecord(
				time.Date(2026, 12, 7, 10, 0, 0, 0, time.UTC),
				slog.LevelInfo, "handled http request", 0)
			rec.Add(
				slog.String("trace.id", r.Header.Get("X-Request-Id")),
				slog.String("method", r.Method),
				slog.String("path", r.URL.Path),
				slog.Group("device",
					slog.String("os", "linux"),
					slog.String("id", "dev-7"),
				),
			)
			_ = requestLogger.Handler().Handle(r.Context(), rec)
			next.ServeHTTP(w, r)
		})
	}
	app := middleware(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusNoContent)
	}))
	app.ServeHTTP(httptest.NewRecorder(),
		httptest.NewRequest(http.MethodGet, "/v1/charges", nil))

	fmt.Println(strings.TrimRight(decodeOutput(&buf), "\n"))
	// Output: {"level":"info","service":"billing","request":{"trace.id":"","method":"GET","path":"/v1/charges","device":{"os":"linux","id":"dev-7"}},"time":"2026-12-07T10:00:00Z","message":"handled http request"}
}
