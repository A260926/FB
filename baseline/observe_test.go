package baseline_test

import (
	"bytes"
	"compress/gzip"
	"context"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"github.com/ant0ine/go-json-rest/rest"
)

type flushRecorder struct {
	*httptest.ResponseRecorder
	snapshots [][]byte
}

func (w *flushRecorder) Flush() {
	w.snapshots = append(w.snapshots, append([]byte(nil), w.Body.Bytes()...))
	w.ResponseRecorder.Flush()
}

func observer(out *map[string]interface{}) rest.Middleware {
	return rest.MiddlewareSimple(func(h rest.HandlerFunc) rest.HandlerFunc {
		return func(w rest.ResponseWriter, r *rest.Request) { h(w, r); *out = r.Env }
	})
}

func TestBaselineJSONAndRecorder(t *testing.T) {
	var env map[string]interface{}
	api := rest.NewApi()
	api.Use(observer(&env), &rest.RecorderMiddleware{}, &rest.JsonIndentMiddleware{})
	api.SetApp(rest.AppSimple(func(w rest.ResponseWriter, r *rest.Request) {
		if err := w.WriteJson(map[string]int{"step": 1}); err != nil {
			t.Fatal(err)
		}
	}))
	out := httptest.NewRecorder()
	api.MakeHandler().ServeHTTP(out, httptest.NewRequest("GET", "/progress", nil))
	want := "{\n  \"step\": 1\n}"
	if out.Code != 200 || out.Body.String() != want || env["STATUS_CODE"] != 200 || env["BYTES_WRITTEN"] != int64(len(want)) {
		t.Fatalf("code=%d body=%q env=%v", out.Code, out.Body.String(), env)
	}
	t.Log("BASELINE indented JSON status=200 body_bytes=15 recorder_bytes=15")
}

func TestBaselineGzipManualChunks(t *testing.T) {
	var env map[string]interface{}
	api := rest.NewApi()
	api.Use(observer(&env), &rest.RecorderMiddleware{}, &rest.GzipMiddleware{})
	api.SetApp(rest.AppSimple(func(w rest.ResponseWriter, r *rest.Request) {
		w.Header().Set("Content-Type", "text/plain")
		for _, part := range []string{"first\n", "second\n"} {
			if _, err := w.(http.ResponseWriter).Write([]byte(part)); err != nil {
				t.Fatal(err)
			}
			w.(http.Flusher).Flush()
		}
	}))
	req := httptest.NewRequest("GET", "/chunks", nil)
	req.Header.Set("Accept-Encoding", "gzip")
	out := &flushRecorder{ResponseRecorder: httptest.NewRecorder()}
	api.MakeHandler().ServeHTTP(out, req)
	if out.Code != 200 || out.Header().Get("Content-Encoding") != "gzip" || len(out.snapshots) != 2 {
		t.Fatalf("code=%d headers=%v flushes=%d", out.Code, out.Header(), len(out.snapshots))
	}
	z, err := gzip.NewReader(bytes.NewReader(out.snapshots[0]))
	if err != nil {
		t.Fatal(err)
	}
	first, err := io.ReadAll(z)
	z.Close()
	if string(first) != "first\n" || !errors.Is(err, io.ErrUnexpectedEOF) {
		t.Fatalf("first=%q err=%v", first, err)
	}
	z, err = gzip.NewReader(bytes.NewReader(out.Body.Bytes()))
	if err != nil {
		t.Fatal(err)
	}
	full, err := io.ReadAll(z)
	z.Close()
	if err != nil || string(full) != "first\nsecond\n" || env["BYTES_WRITTEN"] != int64(out.Body.Len()) {
		t.Fatalf("body=%q err=%v count=%v wire=%d", full, err, env["BYTES_WRITTEN"], out.Body.Len())
	}
	t.Logf("BASELINE manual gzip first chunk visible before close; final body=first+second recorder_bytes=%v wire_bytes=%d", env["BYTES_WRITTEN"], out.Body.Len())
}

func TestBaselineJSONPAndStreamObservation(t *testing.T) {
	api := rest.NewApi()
	api.Use(&rest.JsonpMiddleware{})
	present := false
	api.SetApp(rest.AppSimple(func(w rest.ResponseWriter, r *rest.Request) {
		_, present = w.(interface {
			WriteJsonStream(context.Context, <-chan interface{}) error
		})
		if err := w.WriteJson(map[string]int{"step": 1}); err != nil {
			t.Fatal(err)
		}
	}))
	out := httptest.NewRecorder()
	api.MakeHandler().ServeHTTP(out, httptest.NewRequest("GET", "/progress?callback=cb", nil))
	if out.Body.String() != "/**/cb({\"step\":1})" || !strings.HasPrefix(out.Header().Get("Content-Type"), "text/javascript") {
		t.Fatalf("body=%q headers=%v", out.Body.String(), out.Header())
	}
	t.Logf("BASELINE JSONP callback retained; OBSERVATION WriteJsonStream present=%v", present)
}
