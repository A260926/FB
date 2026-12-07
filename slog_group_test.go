package zerolog_test

import (
	"bytes"
	"context"
	"encoding/json"
	"log/slog"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/rs/zerolog"
	"github.com/rs/zerolog/internal/cbor"
)

// This file covers the optional structured (nested-object) group mode of
// zerolog's slog adapter and the slog resolution-timing contract. All
// helpers are self-contained and uniquely prefixed so the file can be
// compiled alongside any other slog test files.

// slogGrpSyncBuffer is a mutex-protected bytes.Buffer used by the
// concurrent child-handler test.
type slogGrpSyncBuffer struct {
	mu sync.Mutex
	b  bytes.Buffer
}

func (b *slogGrpSyncBuffer) Write(p []byte) (int, error) {
	b.mu.Lock()
	defer b.mu.Unlock()
	return b.b.Write(p)
}

func (b *slogGrpSyncBuffer) Bytes() []byte {
	b.mu.Lock()
	defer b.mu.Unlock()
	return append([]byte(nil), b.b.Bytes()...)
}

// slogGrpIsCBOR reports whether p looks like a CBOR log object produced
// with the binary_log build (the first byte is a CBOR major-type marker
// above 0x7F; JSON objects start with '{').
func slogGrpIsCBOR(p []byte) bool {
	return len(p) > 0 && p[0] > 0x7F
}

// slogGrpDecodeOne decodes a single JSON or CBOR log object into a generic
// map, using encoding/json for JSON and the repository's own CBOR decoder
// for binary builds.
func slogGrpDecodeOne(t *testing.T, p []byte) map[string]any {
	t.Helper()
	var text string
	if slogGrpIsCBOR(p) {
		text = cbor.DecodeObjectToStr(p)
	} else {
		text = string(p)
	}
	var m map[string]any
	if err := json.Unmarshal([]byte(text), &m); err != nil {
		t.Fatalf("decode log object %q: %v", text, err)
	}
	return m
}

// slogGrpDecodeAll decodes a stream of JSON lines or concatenated CBOR
// objects into one map per record.
func slogGrpDecodeAll(t *testing.T, p []byte) []map[string]any {
	t.Helper()
	var text string
	if slogGrpIsCBOR(p) {
		var b bytes.Buffer
		if err := cbor.Cbor2JsonManyObjects(bytes.NewReader(p), &b); err != nil {
			t.Fatalf("decode CBOR stream: %v", err)
		}
		text = b.String()
	} else {
		text = string(p)
	}
	var out []map[string]any
	for _, line := range strings.Split(text, "\n") {
		line = strings.TrimSpace(line)
		if line == "" {
			continue
		}
		var m map[string]any
		if err := json.Unmarshal([]byte(line), &m); err != nil {
			t.Fatalf("decode log line %q: %v", line, err)
		}
		out = append(out, m)
	}
	return out
}

// slogGrpCountingValuer is a LogValuer that counts how often LogValue is
// evaluated and resolves to a small group.
type slogGrpCountingValuer struct {
	calls atomic.Int64
}

func (v *slogGrpCountingValuer) LogValue() slog.Value {
	v.calls.Add(1)
	return slog.GroupValue(
		slog.String("host", "example.com"),
		slog.Int("port", 443),
	)
}

func (v *slogGrpCountingValuer) CallCount() int64 { return v.calls.Load() }

// slogGrpNestedMap extracts a nested object map from a decoded record.
func slogGrpNestedMap(t *testing.T, m map[string]any, key string) map[string]any {
	t.Helper()
	raw, ok := m[key]
	if !ok {
		t.Fatalf("expected nested object %q in %#v", key, m)
	}
	mm, ok := raw.(map[string]any)
	if !ok {
		t.Fatalf("expected %q to be a nested object, got %T (%v)", key, raw, raw)
	}
	return mm
}

// TestSlogGrp_StructuredNestedObject is the headline requirement: in
// structured mode WithGroup("request") makes later attributes members of
// a real request object.
func TestSlogGrp_StructuredNestedObject(t *testing.T) {
	var buf bytes.Buffer
	h := zerolog.NewSlogHandler(zerolog.New(&buf), zerolog.SlogStructuredGroups())
	logger := slog.New(h.WithGroup("request"))

	logger.Info("handled", "id", "req-42", "method", "GET", "status", 200)

	m := slogGrpDecodeOne(t, buf.Bytes())
	req := slogGrpNestedMap(t, m, "request")
	if req["id"] != "req-42" {
		t.Errorf("request.id = %v, want req-42", req["id"])
	}
	if req["method"] != "GET" {
		t.Errorf("request.method = %v, want GET", req["method"])
	}
	if req["status"] != float64(200) {
		t.Errorf("request.status = %v, want 200", req["status"])
	}
	if _, flat := m["request.id"]; flat {
		t.Error("structured mode must not emit dot-joined key request.id")
	}
	if _, flat := m["request.method"]; flat {
		t.Error("structured mode must not emit dot-joined key request.method")
	}

	// The dedicated constructor and the mode option alias must behave the
	// same way.
	for _, make := range []func(*bytes.Buffer) *zerolog.SlogHandler{
		func(b *bytes.Buffer) *zerolog.SlogHandler {
			return zerolog.NewStructuredSlogHandler(zerolog.New(b))
		},
		func(b *bytes.Buffer) *zerolog.SlogHandler {
			return zerolog.NewSlogHandler(zerolog.New(b), zerolog.WithSlogStructuredGroups())
		},
		func(b *bytes.Buffer) *zerolog.SlogHandler {
			return zerolog.NewSlogHandlerWithOptions(zerolog.New(b), zerolog.SlogHandlerOptions{
				GroupMode: zerolog.SlogGroupNested,
			})
		},
	} {
		b := &bytes.Buffer{}
		l := slog.New(make(b).WithGroup("device"))
		l.Info("x", slog.String("os", "linux"))
		mm := slogGrpDecodeOne(t, b.Bytes())
		dev := slogGrpNestedMap(t, mm, "device")
		if dev["os"] != "linux" {
			t.Errorf("alias constructor produced device=%v", dev)
		}
	}
}

// TestSlogGrp_DottedKeysStayLiteral verifies that attribute keys containing
// dots are emitted as single literal keys and never split into paths in
// structured mode.
func TestSlogGrp_DottedKeysStayLiteral(t *testing.T) {
	var buf bytes.Buffer
	logger := slog.New(zerolog.NewStructuredSlogHandler(zerolog.New(&buf)).WithGroup("request"))
	logger.Info("x",
		slog.String("trace.id", "trace-xyz"),
		slog.String("a.b.c", "deep-dot"),
		slog.String("plain", "p"),
	)

	m := slogGrpDecodeOne(t, buf.Bytes())
	req := slogGrpNestedMap(t, m, "request")
	if req["trace.id"] != "trace-xyz" {
		t.Errorf("literal dotted key request.trace.id = %v", req["trace.id"])
	}
	if req["a.b.c"] != "deep-dot" {
		t.Errorf("literal dotted key request.a.b.c = %v", req["a.b.c"])
	}
	if req["plain"] != "p" {
		t.Errorf("plain key = %v", req["plain"])
	}
	if _, split := req["trace"]; split {
		t.Error("dotted key 'trace.id' was split into a nested trace object")
	}
	if _, split := req["a"]; split {
		t.Error("dotted key 'a.b.c' was split into nested objects")
	}

	// A dotted key at the root (no active group) is likewise literal.
	var rootBuf bytes.Buffer
	rootLogger := slog.New(zerolog.NewStructuredSlogHandler(zerolog.New(&rootBuf)))
	rootLogger.Info("x",
		slog.String("top.dot", "v"),
		slog.Group("group.dot", slog.String("inner", "w")),
	)
	rm := slogGrpDecodeOne(t, rootBuf.Bytes())
	if rm["top.dot"] != "v" {
		t.Errorf("root dotted key = %v, want v", rm["top.dot"])
	}
	if _, ok := rm["top"]; ok {
		t.Error("root dotted key was split into a top object")
	}
	dottedGroup := slogGrpNestedMap(t, rm, "group.dot")
	if dottedGroup["inner"] != "w" {
		t.Errorf("dotted group key 'group.dot' must be a literal object key, got %#v", dottedGroup)
	}
	if _, split := rm["group"]; split {
		t.Error("dotted group name 'group.dot' was split into nested group objects")
	}
}

// TestSlogGrp_ConsecutiveGroupsAndRepeatedNames covers chained WithGroup
// calls, including a group chain that repeats the same name.
func TestSlogGrp_ConsecutiveGroupsAndRepeatedNames(t *testing.T) {
	var buf bytes.Buffer
	chain := zerolog.NewStructuredSlogHandler(zerolog.New(&buf)).
		WithGroup("http").WithGroup("request")
	slog.New(chain).Info("handled", "method", "POST")

	m := slogGrpDecodeOne(t, buf.Bytes())
	httpObj := slogGrpNestedMap(t, m, "http")
	reqObj := slogGrpNestedMap(t, httpObj, "request")
	if reqObj["method"] != "POST" {
		t.Errorf("http.request.method = %v, want POST", reqObj["method"])
	}
	if _, flat := m["http.request.method"]; flat {
		t.Error("nested chain must not be emitted as dot keys")
	}

	// Repeated group name: request.request is a real two-level object and
	// a plain attribute named "request" inside it stays a plain key.
	var dupBuf bytes.Buffer
	dupChain := zerolog.NewStructuredSlogHandler(zerolog.New(&dupBuf)).
		WithGroup("request").WithGroup("request")
	slog.New(dupChain).Info("dup",
		slog.String("id", "1"),
		slog.String("request", "plain-value"),
	)
	dm := slogGrpDecodeOne(t, dupBuf.Bytes())
	outer := slogGrpNestedMap(t, dm, "request")
	inner := slogGrpNestedMap(t, outer, "request")
	if inner["id"] != "1" {
		t.Errorf("request.request.id = %v", inner["id"])
	}
	if inner["request"] != "plain-value" {
		t.Errorf("plain attribute sharing the group name = %v, want plain-value", inner["request"])
	}
}

// TestSlogGrp_EmptyGroupsAndEmptyNameExpansion covers omission of empty
// groups and flattening of empty-named group attributes.
func TestSlogGrp_EmptyGroupsAndEmptyNameExpansion(t *testing.T) {
	var buf bytes.Buffer
	h := zerolog.NewStructuredSlogHandler(zerolog.New(&buf))
	slog.New(h).Info("m",
		slog.Group("empty"),
		slog.Group("", slog.String("inside", "x")),
		slog.Group("outer", slog.Group("inner-empty")),
	)

	m := slogGrpDecodeOne(t, buf.Bytes())
	if _, ok := m["empty"]; ok {
		t.Error("empty slog.Group must be omitted")
	}
	if m["inside"] != "x" {
		t.Errorf("empty-name group must expand its attrs into the current object, inside=%v", m["inside"])
	}
	if _, ok := m["outer"]; ok {
		t.Error("group containing only an empty group must be omitted")
	}
	if _, ok := m[""]; ok {
		t.Error("an empty group name must not produce an empty-key object")
	}

	// An active WithGroup scope that receives no usable field is omitted.
	var scopeBuf bytes.Buffer
	scoped := zerolog.NewStructuredSlogHandler(zerolog.New(&scopeBuf)).WithGroup("request")
	slog.New(scoped).Info("m", slog.Group("nothing"))
	sm := slogGrpDecodeOne(t, scopeBuf.Bytes())
	if _, ok := sm["request"]; ok {
		t.Error("empty WithGroup scope must be omitted")
	}
	if _, ok := sm["nothing"]; ok {
		t.Error("empty inline group must be omitted")
	}
}

// TestSlogGrp_BoundAttrsKeepBindTimePath verifies the slog ordering
// contract in structured mode: attrs bound before WithGroup stay at root,
// attrs bound after it land in the group.
func TestSlogGrp_BoundAttrsKeepBindTimePath(t *testing.T) {
	var buf bytes.Buffer
	h := zerolog.NewStructuredSlogHandler(zerolog.New(&buf))

	pre := h.WithAttrs([]slog.Attr{slog.String("root-bound", "r")}).WithGroup("group")
	slog.New(pre).Info("before", slog.String("record", "v"))

	post := h.WithGroup("group").WithAttrs([]slog.Attr{slog.String("host", "localhost")})
	slog.New(post).Info("after", slog.Int("port", 8080))

	ms := slogGrpDecodeAll(t, buf.Bytes())
	if len(ms) != 2 {
		t.Fatalf("expected 2 records, got %d: %#v", len(ms), ms)
	}

	first := ms[0]
	if first["root-bound"] != "r" {
		t.Errorf("pre-group bound attr must stay at root, got %v", first["root-bound"])
	}
	g1 := slogGrpNestedMap(t, first, "group")
	if g1["record"] != "v" {
		t.Errorf("record attr should be in group, got %v", g1["record"])
	}
	if _, leaked := g1["root-bound"]; leaked {
		t.Error("attribute bound before WithGroup leaked into the group")
	}

	second := ms[1]
	g2 := slogGrpNestedMap(t, second, "group")
	if g2["host"] != "localhost" {
		t.Errorf("post-group bound attr should be in group, got %v", g2["host"])
	}
	if g2["port"] != float64(8080) {
		t.Errorf("record attr should be in group, got %v", g2["port"])
	}
}

// TestSlogGrp_LogValuerResolutionTiming encodes the required evaluation
// contract for both group modes:
//   - WithAttrs-bound LogValuers are resolved once at binding time;
//   - record LogValuers are resolved at Handle time, once per record;
//   - bound values are not re-evaluated on subsequent records.
func TestSlogGrp_LogValuerResolutionTiming(t *testing.T) {
	cases := []struct {
		name    string
		options []zerolog.SlogHandlerOption
		nested  bool
	}{
		{name: "dot-compat", options: nil, nested: false},
		{name: "structured", options: []zerolog.SlogHandlerOption{zerolog.SlogStructuredGroups()}, nested: true},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			var buf bytes.Buffer
			h := zerolog.NewSlogHandler(zerolog.New(&buf), tc.options...)

			bound := &slogGrpCountingValuer{}
			child := h.WithAttrs([]slog.Attr{slog.Any("bound", bound)})
			if got := bound.CallCount(); got != 1 {
				t.Fatalf("bound LogValuer evaluated %d times during WithAttrs, want 1", got)
			}

			logger := slog.New(child)
			recordV := &slogGrpCountingValuer{}
			logger.Info("one", slog.Any("dyn", recordV))
			if got := recordV.CallCount(); got != 1 {
				t.Fatalf("record LogValuer evaluated %d times after first record, want 1", got)
			}
			if got := bound.CallCount(); got != 1 {
				t.Fatalf("bound LogValuer re-evaluated during Handle: %d calls", got)
			}

			logger.Info("two", slog.Any("dyn2", recordV))
			if got := recordV.CallCount(); got != 2 {
				t.Fatalf("record LogValuer evaluated %d times after two records, want 2", got)
			}
			if got := bound.CallCount(); got != 1 {
				t.Fatalf("bound LogValuer re-evaluated across records: %d calls", got)
			}

			ms := slogGrpDecodeAll(t, buf.Bytes())
			if len(ms) != 2 {
				t.Fatalf("expected 2 output records, got %d", len(ms))
			}
			for i, m := range ms {
				if tc.nested {
					boundObj := slogGrpNestedMap(t, m, "bound")
					if boundObj["host"] != "example.com" || boundObj["port"] != float64(443) {
						t.Errorf("record %d: resolved bound group = %#v", i, boundObj)
					}
				} else {
					if m["bound.host"] != "example.com" || m["bound.port"] != float64(443) {
						t.Errorf("record %d: resolved bound dot keys = %v / %v", i, m["bound.host"], m["bound.port"])
					}
				}
			}
			firstDyn := ms[0]
			if tc.nested {
				d := slogGrpNestedMap(t, firstDyn, "dyn")
				if d["host"] != "example.com" {
					t.Errorf("record dyn group = %#v", d)
				}
			} else if firstDyn["dyn.host"] != "example.com" {
				t.Errorf("record dyn dot key = %v", firstDyn["dyn.host"])
			}
			secondDyn := ms[1]
			if tc.nested {
				d := slogGrpNestedMap(t, secondDyn, "dyn2")
				if d["port"] != float64(443) {
					t.Errorf("record dyn2 group = %#v", d)
				}
			} else if secondDyn["dyn2.port"] != float64(443) {
				t.Errorf("record dyn2 dot key = %v", secondDyn["dyn2.port"])
			}
		})
	}
}

// TestSlogGrp_DisabledLevelDoesNotEvaluateRecord proves that a record at a
// disabled level never triggers its LogValuer (whether Handle is called
// directly or through slog.Logger's Enabled gate) and produces no output.
func TestSlogGrp_DisabledLevelDoesNotEvaluateRecord(t *testing.T) {
	oldGlobal := zerolog.GlobalLevel()
	zerolog.SetGlobalLevel(zerolog.TraceLevel)
	defer zerolog.SetGlobalLevel(oldGlobal)

	for _, nested := range []bool{false, true} {
		t.Run(map[bool]string{false: "dot", true: "structured"}[nested], func(t *testing.T) {
			var buf bytes.Buffer
			zl := zerolog.New(&buf).Level(zerolog.ErrorLevel)
			var h *zerolog.SlogHandler
			if nested {
				h = zerolog.NewStructuredSlogHandler(zl)
			} else {
				h = zerolog.NewSlogHandler(zl)
			}

			v := &slogGrpCountingValuer{}
			record := slog.NewRecord(time.Now(), slog.LevelInfo, "disabled-direct", 0)
			record.AddAttrs(slog.Any("dyn", v))
			if err := h.Handle(context.Background(), record); err != nil {
				t.Fatalf("Handle returned error: %v", err)
			}
			if got := v.CallCount(); got != 0 {
				t.Errorf("disabled record evaluated its LogValuer %d times via direct Handle", got)
			}
			if buf.Len() != 0 {
				t.Errorf("expected no output for disabled record, got %q", buf.String())
			}

			v2 := &slogGrpCountingValuer{}
			slog.New(h).Info("disabled-via-logger", slog.Any("dyn", v2))
			if got := v2.CallCount(); got != 0 {
				t.Errorf("disabled record evaluated its LogValuer %d times via slog.Logger", got)
			}
			if buf.Len() != 0 {
				t.Errorf("expected no output via slog.Logger, got %q", buf.String())
			}
		})
	}
}

// TestSlogGrp_ConcurrentChildHandlers runs two derived child handlers
// concurrently (with extra goroutines per handler) and verifies that each
// line only contains its own group and that handlers do not share state.
func TestSlogGrp_ConcurrentChildHandlers(t *testing.T) {
	var buf slogGrpSyncBuffer
	parent := zerolog.NewStructuredSlogHandler(zerolog.New(&buf))

	hA := parent.WithGroup("requestA")
	hB := parent.WithGroup("requestB")

	const goroutines = 4
	const perGoroutine = 25
	var wg sync.WaitGroup
	for g := 0; g < goroutines; g++ {
		wg.Add(2)
		go func() {
			defer wg.Done()
			logger := slog.New(hA)
			for i := 0; i < perGoroutine; i++ {
				logger.Info("request-a",
					slog.Int("i", i),
					slog.String("dot.key", "A"),
				)
			}
		}()
		go func() {
			defer wg.Done()
			logger := slog.New(hB)
			for i := 0; i < perGoroutine; i++ {
				logger.Info("request-b",
					slog.Int("i", i),
					slog.String("dot.key", "B"),
				)
			}
		}()
	}
	wg.Wait()

	ms := slogGrpDecodeAll(t, buf.Bytes())
	want := 2 * goroutines * perGoroutine
	if len(ms) != want {
		t.Fatalf("expected %d records, decoded %d", want, len(ms))
	}
	seenA, seenB := 0, 0
	for i, m := range ms {
		switch m["message"] {
		case "request-a":
			seenA++
			a := slogGrpNestedMap(t, m, "requestA")
			if a["dot.key"] != "A" {
				t.Errorf("line %d: requestA.dot.key = %v", i, a["dot.key"])
			}
			if _, ok := m["requestB"]; ok {
				t.Errorf("line %d: child A output polluted by requestB", i)
			}
			if _, literal := a["dot.key"]; !literal {
				t.Errorf("line %d: dotted key inside group missing", i)
			}
		case "request-b":
			seenB++
			b := slogGrpNestedMap(t, m, "requestB")
			if b["dot.key"] != "B" {
				t.Errorf("line %d: requestB.dot.key = %v", i, b["dot.key"])
			}
			if _, ok := m["requestA"]; ok {
				t.Errorf("line %d: child B output polluted by requestA", i)
			}
		default:
			t.Errorf("line %d: unexpected message %v", i, m["message"])
		}
	}
	if seenA != goroutines*perGoroutine || seenB != goroutines*perGoroutine {
		t.Errorf("counts: seenA=%d seenB=%d, want %d/%d", seenA, seenB, goroutines*perGoroutine, goroutines*perGoroutine)
	}
}

// TestSlogGrp_ChildReuseAndParentIsolation exercises reuse of a child
// handler across records, chained derivation, and proves the parent and
// sibling handlers are not mutated by child use.
func TestSlogGrp_ChildReuseAndParentIsolation(t *testing.T) {
	var buf bytes.Buffer
	parent := zerolog.NewStructuredSlogHandler(zerolog.New(&buf))
	mid := parent.WithGroup("svc")
	orders := mid.WithGroup("orders")
	users := mid.WithGroup("users")

	slog.New(orders).Info("order-1", "id", "o1")
	slog.New(orders).Info("order-2", "id", "o2") // reuse of same child
	slog.New(users).Info("user-1", "name", "alice")
	slog.New(mid).Info("mid-direct", "direct", "yes")
	slog.New(parent).Info("parent-direct", "root", "yes")

	ms := slogGrpDecodeAll(t, buf.Bytes())
	if len(ms) != 5 {
		t.Fatalf("expected 5 records, got %d", len(ms))
	}

	o1 := slogGrpNestedMap(t, slogGrpNestedMap(t, ms[0], "svc"), "orders")
	if o1["id"] != "o1" {
		t.Errorf("order-1 = %#v", o1)
	}
	o2 := slogGrpNestedMap(t, slogGrpNestedMap(t, ms[1], "svc"), "orders")
	if o2["id"] != "o2" {
		t.Errorf("order-2 = %#v", o2)
	}
	u1 := slogGrpNestedMap(t, slogGrpNestedMap(t, ms[2], "svc"), "users")
	if u1["name"] != "alice" {
		t.Errorf("user-1 = %#v", u1)
	}
	midObj := slogGrpNestedMap(t, ms[3], "svc")
	if midObj["direct"] != "yes" {
		t.Errorf("mid direct attr = %#v", midObj)
	}
	if _, leaked := midObj["orders"]; leaked {
		t.Error("mid handler output polluted by orders child group")
	}
	if _, leaked := midObj["users"]; leaked {
		t.Error("mid handler output polluted by users child group")
	}
	if ms[4]["root"] != "yes" {
		t.Errorf("parent direct attr = %v", ms[4]["root"])
	}
	if _, ok := ms[4]["svc"]; ok {
		t.Error("parent handler output polluted by svc group")
	}
}

// TestSlogGrp_WithLoggerContext verifies that structured groups compose
// with fields already attached to the underlying zerolog logger context
// (e.g. via zl.With().Str(...).Logger()), through the same Event buffer
// and encoder channel.
func TestSlogGrp_WithLoggerContext(t *testing.T) {
	var buf bytes.Buffer
	zl := zerolog.New(&buf).With().Str("service", "payments").Logger()
	h := zerolog.NewStructuredSlogHandler(zl)
	logger := slog.New(h.WithGroup("request"))

	logger.Info("ctx", slog.String("id", "r-9"))

	m := slogGrpDecodeOne(t, buf.Bytes())
	if m["service"] != "payments" {
		t.Errorf("logger context field service = %v, want payments", m["service"])
	}
	req := slogGrpNestedMap(t, m, "request")
	if req["id"] != "r-9" {
		t.Errorf("request.id = %v, want r-9", req["id"])
	}
}

// TestSlogGrp_ModeSwitchMethodDoesNotMutateReceiver verifies the
// WithStructuredGroups convenience derives an independent handler while
// the original stays in dot-compat mode.
func TestSlogGrp_ModeSwitchMethodDoesNotMutateReceiver(t *testing.T) {
	var buf bytes.Buffer
	base := zerolog.NewSlogHandler(zerolog.New(&buf)) // default dot mode
	structured := base.WithStructuredGroups()

	slog.New(base.WithGroup("g")).Info("dot", "k", "v")
	slog.New(structured.WithGroup("g")).Info("nested", "k", "v")

	ms := slogGrpDecodeAll(t, buf.Bytes())
	if len(ms) != 2 {
		t.Fatalf("expected 2 records, got %d", len(ms))
	}
	if ms[0]["g.k"] != "v" {
		t.Errorf("original handler must remain dot mode, got %#v", ms[0])
	}
	if _, ok := ms[0]["g"]; ok {
		t.Error("dot mode must not produce nested g object")
	}
	g := slogGrpNestedMap(t, ms[1], "g")
	if g["k"] != "v" {
		t.Errorf("derived handler must be structured, got %#v", g)
	}
	if _, flat := ms[1]["g.k"]; flat {
		t.Error("structured derived handler emitted dot key")
	}
}
