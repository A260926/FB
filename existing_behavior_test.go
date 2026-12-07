package gzipped_test

import (
	"bytes"
	"compress/gzip"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"

	gzipped "github.com/lpar/gzipped/v2"
)

func TestBaseline(t *testing.T) {
	dir := t.TempDir()
	data := strings.Repeat("manual-static-content\n", 200)
	if err := os.WriteFile(filepath.Join(dir, "guide.txt"), []byte(data), 0600); err != nil {
		t.Fatal(err)
	}
	var compressed bytes.Buffer
	zw := gzip.NewWriter(&compressed)
	if _, err := zw.Write([]byte(data)); err != nil {
		t.Fatal(err)
	}
	if err := zw.Close(); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dir, "guide.txt.gz"), compressed.Bytes(), 0600); err != nil {
		t.Fatal(err)
	}
	for _, tc := range []struct {
		name string
		fs   gzipped.FileSystem
	}{
		{"Dir", gzipped.Dir(dir)}, {"FS", gzipped.FS(os.DirFS(dir))},
	} {
		t.Run(tc.name, func(t *testing.T) {
			handler := http.StripPrefix("/help", gzipped.FileServer(tc.fs))
			r := httptest.NewRequest("GET", "/help/guide.txt", nil)
			r.Header.Set("Accept-Encoding", "gzip")
			w := httptest.NewRecorder()
			handler.ServeHTTP(w, r)
			if w.Code != 200 || w.Header().Get("Content-Encoding") != "gzip" {
				t.Fatalf("gzip response: %d %v", w.Code, w.Header())
			}
			gr, err := gzip.NewReader(bytes.NewReader(w.Body.Bytes()))
			if err != nil {
				t.Fatal(err)
			}
			decoded, err := io.ReadAll(gr)
			if err != nil {
				t.Fatal(err)
			}
			if err = gr.Close(); err != nil {
				t.Fatal(err)
			}
			if string(decoded) != data {
				t.Fatal("gzip decoded bytes differ")
			}
			r = httptest.NewRequest("GET", "/help/guide.txt", nil)
			r.Header.Set("Range", "bytes=3-7")
			w = httptest.NewRecorder()
			handler.ServeHTTP(w, r)
			if w.Code != 206 || w.Body.String() != data[3:8] || !strings.HasPrefix(w.Header().Get("Content-Range"), "bytes 3-7/") {
				t.Fatalf("identity range: %d %q %v", w.Code, w.Body.String(), w.Header())
			}
			r = httptest.NewRequest("HEAD", "/help/guide.txt", nil)
			w = httptest.NewRecorder()
			handler.ServeHTTP(w, r)
			if w.Code != 200 || w.Body.Len() != 0 {
				t.Fatalf("HEAD: %d %q", w.Code, w.Body.String())
			}
			r = httptest.NewRequest("GET", "/help/", nil)
			w = httptest.NewRecorder()
			handler.ServeHTTP(w, r)
			if w.Code != 404 {
				t.Fatalf("existing directory behavior: %d", w.Code)
			}
		})
	}
	t.Log("BASELINE_OK Dir FS StripPrefix gzip-bytes identity-range HEAD directory-404")
}
