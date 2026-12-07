package zerolog_test

import (
	"bytes"
	"log/slog"
	"net/http"
	"net/http/httptest"
	"testing"
	"time"

	"github.com/rs/zerolog"
)

// slogGrpStatusRecorder wraps an http.ResponseWriter to capture the status
// code written by the handler under test.
type slogGrpStatusRecorder struct {
	http.ResponseWriter
	status int
}

func (r *slogGrpStatusRecorder) WriteHeader(code int) {
	r.status = code
	r.ResponseWriter.WriteHeader(code)
}

// slogGrpHTTPMiddleware is the HTTP application logging example: it installs
// a per-request slog logger backed by a structured-group zerolog handler.
// The "request" group is a real nested object (opened with WithGroup and
// populated with bound attributes and record fields), and the "device"
// group is an inline slog.Group nested inside it. The header-derived key
// "trace.id" contains a dot but stays a single literal key.
//
// It uses only the standard library plus zerolog; no external logging
// system or extra dependency is involved. The same pattern is shipped as
// a runnable program in examples/sloghttp.
func slogGrpHTTPMiddleware(base *slog.Logger) func(http.Handler) http.Handler {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			rec := &slogGrpStatusRecorder{ResponseWriter: w, status: http.StatusOK}

			reqID := r.Header.Get("X-Request-ID")
			if reqID == "" {
				reqID = "req-demo-0001"
			}

			// WithGroup("request") switches the adapter into the nested
			// object path for this request; With (i.e. WithAttrs) binds
			// the request metadata into that group at binding time.
			reqLogger := base.WithGroup("request").With(
				"id", reqID,
				"method", r.Method,
				"path", r.URL.Path,
				"remote", r.RemoteAddr,
			)

			start := time.Now()
			next.ServeHTTP(rec, r)

			reqLogger.InfoContext(r.Context(), "http request completed",
				slog.Int("status", rec.status),
				slog.Int64("latency_ms", time.Since(start).Milliseconds()),
				// Dotted name: emitted as the literal key "trace.id"
				// inside request, never split into {"trace":{"id":...}}.
				slog.String("trace.id", r.Header.Get("X-Trace-ID")),
				slog.Group("device",
					slog.String("ua", r.UserAgent()),
					slog.String("os", r.Header.Get("X-Device-OS")),
					slog.String("platform", r.Header.Get("X-Device-Platform")),
				),
			)
		})
	}
}

// TestSlogGrp_HTTPApplicationExample exercises the middleware through
// httptest (no network socket is bound) and verifies the decoded JSON/CBOR
// structure in both build modes.
func TestSlogGrp_HTTPApplicationExample(t *testing.T) {
	var buf slogGrpSyncBuffer
	zl := zerolog.New(&buf)
	handler := zerolog.NewSlogHandler(zl, zerolog.SlogStructuredGroups())
	base := slog.New(handler)

	mux := http.NewServeMux()
	mux.HandleFunc("/orders", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("X-Result", "ok")
		w.WriteHeader(http.StatusCreated)
		_, _ = w.Write([]byte("created"))
	})
	server := slogGrpHTTPMiddleware(base)(mux)

	req := httptest.NewRequest(http.MethodPost, "/orders?expand=items", nil)
	req.RemoteAddr = "192.0.2.10:54321"
	req.Header.Set("X-Request-ID", "req-http-42")
	req.Header.Set("X-Trace-ID", "trace-http-7")
	req.Header.Set("User-Agent", "slog-grp-example/1.0")
	req.Header.Set("X-Device-OS", "ios")
	req.Header.Set("X-Device-Platform", "arm64")

	rec := httptest.NewRecorder()
	server.ServeHTTP(rec, req)

	if rec.Code != http.StatusCreated {
		t.Fatalf("upstream handler status = %d, want %d", rec.Code, http.StatusCreated)
	}
	if body := rec.Body.String(); body != "created" {
		t.Fatalf("upstream body = %q, want %q", body, "created")
	}
	if rec.Header().Get("X-Result") != "ok" {
		t.Errorf("upstream header X-Result = %q", rec.Header().Get("X-Result"))
	}

	m := slogGrpDecodeOne(t, buf.Bytes())
	if m["message"] != "http request completed" {
		t.Errorf("message = %v", m["message"])
	}
	reqObj := slogGrpNestedMap(t, m, "request")
	if reqObj["id"] != "req-http-42" {
		t.Errorf("request.id = %v", reqObj["id"])
	}
	if reqObj["method"] != "POST" {
		t.Errorf("request.method = %v", reqObj["method"])
	}
	if reqObj["path"] != "/orders" {
		t.Errorf("request.path = %v", reqObj["path"])
	}
	if reqObj["remote"] != "192.0.2.10:54321" {
		t.Errorf("request.remote = %v", reqObj["remote"])
	}
	if reqObj["status"] != float64(http.StatusCreated) {
		t.Errorf("request.status = %v, want 201", reqObj["status"])
	}
	if _, ok := reqObj["latency_ms"].(float64); !ok {
		t.Errorf("request.latency_ms should be a number, got %T (%v)", reqObj["latency_ms"], reqObj["latency_ms"])
	}
	if reqObj["trace.id"] != "trace-http-7" {
		t.Errorf("literal request['trace.id'] = %v", reqObj["trace.id"])
	}
	if _, split := reqObj["trace"]; split {
		t.Error("dotted trace key was split into a nested trace object")
	}
	device := slogGrpNestedMap(t, reqObj, "device")
	if device["ua"] != "slog-grp-example/1.0" {
		t.Errorf("device.ua = %v", device["ua"])
	}
	if device["os"] != "ios" {
		t.Errorf("device.os = %v", device["os"])
	}
	if device["platform"] != "arm64" {
		t.Errorf("device.platform = %v", device["platform"])
	}

	// The compatibility (dot) mode must still render the same HTTP scenario
	// as flat dot-joined keys, proving the two modes coexist and the
	// legacy behavior is untouched. This runs under both builds; the
	// decoder helper handles JSON or CBOR bytes.
	var dotBuf bytes.Buffer
	dotBase := slog.New(zerolog.NewSlogHandler(zerolog.New(&dotBuf)))
	dotNext := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
	})
	dotServer := slogGrpHTTPMiddleware(dotBase)(dotNext)
	dotReq := httptest.NewRequest(http.MethodGet, "/health", nil)
	dotReq.Header.Set("X-Request-ID", "req-dot-1")
	dotReq.Header.Set("X-Trace-ID", "trace-dot-1")
	dotReq.Header.Set("X-Device-OS", "linux")
	dotRec := httptest.NewRecorder()
	dotServer.ServeHTTP(dotRec, dotReq)

	dm := slogGrpDecodeOne(t, dotBuf.Bytes())
	if dm["request.id"] != "req-dot-1" {
		t.Errorf("dot mode request.id = %v", dm["request.id"])
	}
	if dm["request.method"] != "GET" {
		t.Errorf("dot mode request.method = %v", dm["request.method"])
	}
	if dm["request.trace.id"] != "trace-dot-1" {
		t.Errorf("dot mode joined key request.trace.id = %v", dm["request.trace.id"])
	}
	if dm["request.device.os"] != "linux" {
		t.Errorf("dot mode joined key request.device.os = %v", dm["request.device.os"])
	}
	if _, nested := dm["request"]; nested {
		t.Error("dot compat mode must not produce a nested request object")
	}
}
