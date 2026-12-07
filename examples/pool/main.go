// Example: two segment-download handlers sharing one bounded compression
// pool. Both endpoints draw from the same encoder budget, and every response
// is decoded again to prove the bytes round-trip.
//
// Run from the module root: go run ./examples/pool
package main

import (
	"bytes"
	"compress/flate"
	"compress/gzip"
	"fmt"
	"io"
	"log"
	"net/http"
	"net/http/httptest"
	"os"

	"github.com/gorilla/handlers"
)

func main() {
	segments, err := os.ReadFile("fixtures/segments.txt")
	if err != nil {
		log.Fatalf("read fixture: %v", err)
	}

	// At most two encoders active at once, at most two kept idle. The pool
	// is shared by every handler created from it.
	pool, err := handlers.NewCompressionPool(2, 2)
	if err != nil {
		log.Fatalf("new compression pool: %v", err)
	}

	newDownload := func(name string, level int) http.Handler {
		app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			w.Header().Set("Content-Type", "text/plain; charset=utf-8")
			fmt.Printf("handler %s serving %s\n", name, r.URL.Path)
			_, _ = w.Write(segments)
		})
		return pool.Handler(app, level)
	}
	alpha := newDownload("alpha", gzip.BestSpeed)
	beta := newDownload("beta", flate.BestCompression)

	fetch := func(h http.Handler, path, encoding string) []byte {
		req := httptest.NewRequest(http.MethodGet, path, nil)
		req.Header.Set("Accept-Encoding", encoding)
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, req)

		// identity requests bypass compression and carry no Content-Encoding,
		// exactly like CompressHandlerLevel.
		wantEncoding := encoding
		if encoding == "identity" {
			wantEncoding = ""
		}
		if got := rec.Header().Get("Content-Encoding"); got != wantEncoding {
			log.Fatalf("%s: Content-Encoding = %q, want %q", path, got, wantEncoding)
		}

		var reader io.ReadCloser
		switch encoding {
		case "gzip":
			reader, err = gzip.NewReader(bytes.NewReader(rec.Body.Bytes()))
		case "deflate":
			reader = flate.NewReader(bytes.NewReader(rec.Body.Bytes()))
		default:
			reader = io.NopCloser(bytes.NewReader(rec.Body.Bytes()))
		}
		if err != nil {
			log.Fatalf("%s: build decoder: %v", path, err)
		}
		body, err := io.ReadAll(reader)
		if err != nil {
			log.Fatalf("%s: decode: %v", path, err)
		}
		if err := reader.Close(); err != nil {
			log.Fatalf("%s: close decoder: %v", path, err)
		}
		return body
	}

	// Two different download handlers, two different encodings at once.
	gzBody := fetch(alpha, "/download/alpha", "gzip")
	dfBody := fetch(beta, "/download/beta", "deflate")
	// A third request reuses the idle gzip encoder from the first one.
	gzAgain := fetch(alpha, "/download/alpha?part=2", "gzip")
	// An identity request never touches the pool or the compressor.
	rawBody := fetch(beta, "/download/beta/raw", "identity")

	for name, body := range map[string][]byte{
		"gzip #1":  gzBody,
		"deflate":  dfBody,
		"gzip #2":  gzAgain,
		"identity": rawBody,
	} {
		if !bytes.Equal(body, segments) {
			log.Fatalf("%s response does not match the fixture", name)
		}
	}
	fmt.Printf("decoded %d bytes for all four responses, matching fixtures/segments.txt\n", len(segments))
	fmt.Printf("pool stats: %+v\n", pool.Stats())
}
