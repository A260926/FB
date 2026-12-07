package gziphandler

import (
	"bytes"
	"compress/gzip"
	"io"
	"io/ioutil"
	"net/http"
	"net/http/httptest"
	"sync/atomic"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
)

// identityETag is the application's strong validator for the identity
// representation used throughout these tests.
const identityETag = `"v1"`

// awareWrapper builds a middleware in representation-aware mode.
func awareWrapper(t *testing.T, opts ...option) func(http.Handler) http.Handler {
	wrapper, err := GzipHandlerWithOpts(opts...)
	if !assert.NoError(t, err) {
		t.FailNow()
	}
	return wrapper
}

// etagHandler writes the given body with the identity ETag set.
func etagHandler(body string) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, body)
	})
}

// gzipRequest performs a request with Accept-Encoding: gzip against the
// handler and returns the recorder.
func gzipRequest(h http.Handler, method string) *httptest.ResponseRecorder {
	r := httptest.NewRequest(method, "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r)
	return w
}

// gunzip decompresses b and fails the test if b is not valid gzip.
func gunzip(t *testing.T, b []byte) []byte {
	zr, err := gzip.NewReader(bytes.NewReader(b))
	if !assert.NoError(t, err, "response body must be valid gzip") {
		t.FailNow()
	}
	out, err := ioutil.ReadAll(zr)
	assert.NoError(t, err)
	assert.NoError(t, zr.Close())
	return out
}

func varyValues(res *http.Response) []string {
	return res.Header["Vary"]
}

func TestDerivedGzipETag(t *testing.T) {
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(testBody))

	// gzip response: the identity tag is derived into a gzip-specific one.
	res := gzipRequest(handler, "GET").Result()
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Equal(t, []string{"Accept-Encoding"}, varyValues(res))

	// identity request: the application's tag is passed through untouched.
	res = func() *http.Response {
		r := httptest.NewRequest("GET", "/whatever", nil)
		w := httptest.NewRecorder()
		handler.ServeHTTP(w, r)
		return w.Result()
	}()
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
}

func TestDerivedGzipETagCustomSuffix(t *testing.T) {
	handler := awareWrapper(t, DerivedGzipETag(), GzipETagSuffix(".gz"))(etagHandler(testBody))
	res := gzipRequest(handler, "GET").Result()
	assert.Equal(t, `"v1.gz"`, res.Header.Get("ETag"))
}

func TestWeakGzipETag(t *testing.T) {
	handler := awareWrapper(t, WeakGzipETag())(etagHandler(testBody))

	res := gzipRequest(handler, "GET").Result()
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `W/"v1"`, res.Header.Get("ETag"))

	// identity fallback keeps the strong tag.
	res = gzipRequest(awareWrapper(t, WeakGzipETag())(etagHandler(smallTestBody)), "GET").Result()
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
}

func TestAwareIdentityFallbackSmallBody(t *testing.T) {
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(smallTestBody))

	rec := gzipRequest(handler, "GET")
	res := rec.Result()
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Equal(t, smallTestBody, rec.Body.String())
}

func TestAwareIfNoneMatchIdentityTagDoesNotMatchGzip(t *testing.T) {
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(testBody))

	// A strong If-None-Match naming the identity tag must not hit the
	// gzip-specific tag: the full gzip response is sent.
	r := httptest.NewRequest("GET", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", identityETag)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	res := w.Result()

	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Equal(t, testBody, string(gunzip(t, w.Body.Bytes())))
}

func TestAwareIfNoneMatchGzipTag(t *testing.T) {
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(testBody))

	for _, inm := range []string{`"v1-gzip"`, `W/"v1-gzip"`, `"other", "v1-gzip"`} {
		r := httptest.NewRequest("GET", "/whatever", nil)
		r.Header.Set("Accept-Encoding", "gzip")
		r.Header.Set("If-None-Match", inm)
		w := httptest.NewRecorder()
		handler.ServeHTTP(w, r)
		res := w.Result()

		assert.Equal(t, 304, res.StatusCode, "If-None-Match: %s", inm)
		assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"), "If-None-Match: %s", inm)
		assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"), "If-None-Match: %s", inm)
		assert.Equal(t, []string{"Accept-Encoding"}, varyValues(res), "If-None-Match: %s", inm)
		assert.Empty(t, w.Body.Bytes(), "304 must not carry a body (If-None-Match: %s)", inm)
	}
}

func TestAwareIfNoneMatchIdentityFallback(t *testing.T) {
	// The body is too small to compress, so the identity representation is
	// selected and the conditional request is evaluated against the
	// identity tag: 304 with the identity tag, not the gzip one.
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(smallTestBody))

	r := httptest.NewRequest("GET", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", identityETag)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	res := w.Result()

	assert.Equal(t, 304, res.StatusCode)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Empty(t, w.Body.Bytes())
}

func TestAwareWeakModeIfNoneMatch(t *testing.T) {
	handler := awareWrapper(t, WeakGzipETag())(etagHandler(testBody))

	// Weak comparison per GET semantics: the identity tag matches the
	// weakened gzip tag.
	for _, inm := range []string{identityETag, `W/"v1"`} {
		r := httptest.NewRequest("GET", "/whatever", nil)
		r.Header.Set("Accept-Encoding", "gzip")
		r.Header.Set("If-None-Match", inm)
		w := httptest.NewRecorder()
		handler.ServeHTTP(w, r)
		res := w.Result()

		assert.Equal(t, 304, res.StatusCode, "If-None-Match: %s", inm)
		assert.Equal(t, `W/"v1"`, res.Header.Get("ETag"), "If-None-Match: %s", inm)
		assert.Empty(t, w.Body.Bytes(), "If-None-Match: %s", inm)
	}
}

func TestAwareDiscardAfter304(t *testing.T) {
	// The first write triggers the gzip commit and the 304; everything the
	// application writes afterwards must be swallowed.
	handler := awareWrapper(t, DerivedGzipETag())(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, testBody)
		io.WriteString(w, testBody)
		io.WriteString(w, testBody)
	}))

	r := httptest.NewRequest("GET", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", `"v1-gzip"`)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	res := w.Result()

	assert.Equal(t, 304, res.StatusCode)
	assert.Empty(t, w.Body.Bytes())
}

func TestAwareVaryMerge(t *testing.T) {
	tests := []struct {
		name     string
		appVary  map[string][]string // header operations applied by the app
		expected []string
	}{
		{"no app vary", nil, []string{"Accept-Encoding"}},
		{"app adds another token", map[string][]string{"Add": {"Origin"}}, []string{"Accept-Encoding", "Origin"}},
		{"app sets vary, middleware re-merges", map[string][]string{"Set": {"Origin"}}, []string{"Origin", "Accept-Encoding"}},
		{"app sets accept-encoding, no duplicate", map[string][]string{"Set": {"Accept-Encoding"}}, []string{"Accept-Encoding"}},
		{"vary star left alone", map[string][]string{"Set": {"*"}}, []string{"*"}},
	}

	for _, tt := range tests {
		app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			for method, values := range tt.appVary {
				for _, v := range values {
					if method == "Set" {
						w.Header().Set("Vary", v)
					} else {
						w.Header().Add("Vary", v)
					}
				}
			}
			w.Header().Set("ETag", identityETag)
			io.WriteString(w, testBody)
		})
		handler := awareWrapper(t, DerivedGzipETag())(app)

		res := gzipRequest(handler, "GET").Result()
		assert.Equal(t, tt.expected, varyValues(res), tt.name)
	}
}

func TestAwareHeadWithMetadataGzip(t *testing.T) {
	var metaOK bool
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		metaOK = SetResponseMetadata(w, ResponseMetadata{
			Size:        5000,
			ContentType: "text/html; charset=utf-8",
			ETag:        identityETag,
		})
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	res := gzipRequest(handler, "HEAD").Result()
	assert.True(t, metaOK, "SetResponseMetadata must report success on the aware writer")
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Equal(t, "text/html; charset=utf-8", res.Header.Get("Content-Type"))
	assert.Equal(t, "", res.Header.Get("Content-Length"), "compressed length is unknown")
	assert.Equal(t, []string{"Accept-Encoding"}, varyValues(res))
}

func TestAwareHeadWithMetadataIdentity(t *testing.T) {
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		SetResponseMetadata(w, ResponseMetadata{
			Size:        100, // below minSize: GET would not compress either
			ContentType: "text/html",
			ETag:        identityETag,
		})
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "HEAD")
	res := rec.Result()
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Equal(t, "100", res.Header.Get("Content-Length"))
	assert.Empty(t, rec.Body.Bytes())
}

func TestAwareHeadWithMetadataConditional(t *testing.T) {
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		SetResponseMetadata(w, ResponseMetadata{Size: 5000, ContentType: "text/html", ETag: identityETag})
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	// The gzip tag matches: 304 for the gzip representation.
	r := httptest.NewRequest("HEAD", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", `"v1-gzip"`)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	res := w.Result()
	assert.Equal(t, 304, res.StatusCode)
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Empty(t, w.Body.Bytes())

	// The identity tag does not match the gzip representation.
	r = httptest.NewRequest("HEAD", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", identityETag)
	w = httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	assert.Equal(t, 200, w.Result().StatusCode)
}

func TestAwareHeadMetadataHonorsContentTypes(t *testing.T) {
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		SetResponseMetadata(w, ResponseMetadata{Size: 5000, ContentType: "text/html", ETag: identityETag})
	})
	handler := awareWrapper(t, DerivedGzipETag(), ContentTypes([]string{"application/json"}))(app)

	res := gzipRequest(handler, "HEAD").Result()
	assert.Equal(t, "", res.Header.Get("Content-Encoding"), "unhandled content type must stay identity")
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Equal(t, "5000", res.Header.Get("Content-Length"))
}

func TestAwareHeadWithoutMetadata(t *testing.T) {
	// Without metadata the middleware must not guess whether GET would
	// compress: conservative identity, application headers untouched.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		w.Header().Set("Content-Length", "5000")
		w.Write([]byte(testBody)) // swallowed: HEAD has no body
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "HEAD")
	res := rec.Result()
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Equal(t, "5000", res.Header.Get("Content-Length"))
	assert.Empty(t, rec.Body.Bytes())
}

func TestSetResponseMetadataOnPlainWriter(t *testing.T) {
	var metaOK = true
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		metaOK = SetResponseMetadata(w, ResponseMetadata{Size: 5000})
		io.WriteString(w, testBody)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	// Without Accept-Encoding the application sees the plain writer.
	r := httptest.NewRequest("HEAD", "/whatever", nil)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	assert.False(t, metaOK, "SetResponseMetadata must report failure on a plain writer")
}

func TestAwareRangeResponseNotCompressed(t *testing.T) {
	partial := testBody[:2000]
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		w.Header().Set("Content-Range", "bytes 0-1999/5000")
		w.WriteHeader(http.StatusPartialContent)
		io.WriteString(w, partial)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "GET")
	res := rec.Result()
	assert.Equal(t, 206, res.StatusCode)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, "bytes 0-1999/5000", res.Header.Get("Content-Range"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Equal(t, partial, rec.Body.String())
}

func TestAwareContentRangeHeaderNotCompressed(t *testing.T) {
	// A Content-Range header alone (even without 206) also keeps the
	// response untouched.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Range", "bytes 0-1999/5000")
		io.WriteString(w, testBody)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	res := gzipRequest(handler, "GET").Result()
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, "bytes 0-1999/5000", res.Header.Get("Content-Range"))
}

func TestAwareExistingContentEncodingPassthrough(t *testing.T) {
	// The application encoded the response itself: hands off, its ETag
	// already describes those bytes.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Encoding", "br")
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, testBody)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "GET")
	res := rec.Result()
	assert.Equal(t, "br", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Equal(t, testBody, rec.Body.String())
}

func TestAwareAppGenerated304Passthrough(t *testing.T) {
	// The application evaluated the conditional request itself; the
	// middleware must not compress or rewrite its 304.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		w.WriteHeader(http.StatusNotModified)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "GET")
	res := rec.Result()
	assert.Equal(t, 304, res.StatusCode)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Empty(t, rec.Body.Bytes())
}

func TestAwareFlushForcesIdentityCommit(t *testing.T) {
	// Less than minSize buffered and no Content-Length: the flush commits
	// the identity representation and later writes stay uncompressed.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, smallTestBody)
		w.(http.Flusher).Flush()
		io.WriteString(w, smallTestBody)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "GET")
	res := rec.Result()
	assert.True(t, rec.Flushed)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
	assert.Equal(t, smallTestBody+smallTestBody, rec.Body.String())
}

func TestAwareFlushAfterGzipCommit(t *testing.T) {
	// Once enough data is buffered the flush commits gzip and the stream is
	// flushed through to the client.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, testBody)
		w.(http.Flusher).Flush()
		io.WriteString(w, testBody)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "GET")
	res := rec.Result()
	assert.True(t, rec.Flushed)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Equal(t, testBody+testBody, string(gunzip(t, rec.Body.Bytes())))
}

func TestAwareNoETag(t *testing.T) {
	// Without an application ETag there is nothing to derive; conditional
	// evaluation cannot match an explicit tag.
	handler := awareWrapper(t, DerivedGzipETag())(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		io.WriteString(w, testBody)
	}))

	r := httptest.NewRequest("GET", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", `"v1"`)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	res := w.Result()

	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, "", res.Header.Get("ETag"))
}

func TestAwareCloseForcesDecision(t *testing.T) {
	// A Content-Length at or above minSize with no body at all: Close makes
	// the same decision a write would have, committing an (empty) gzip body.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		w.Header().Set("Content-Length", "5000")
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "GET")
	res := rec.Result()
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Equal(t, "", res.Header.Get("Content-Length"))
	assert.Empty(t, gunzip(t, rec.Body.Bytes()))
}

func TestAwareNoContentStatusPassthrough(t *testing.T) {
	// Statuses without a body are never compressed.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		w.WriteHeader(http.StatusNoContent)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	res := gzipRequest(handler, "GET").Result()
	assert.Equal(t, 204, res.StatusCode)
	assert.Equal(t, "", res.Header.Get("Content-Encoding"))
	assert.Equal(t, identityETag, res.Header.Get("ETag"))
}

func TestAwareConditionalIgnoredForPost(t *testing.T) {
	// If-None-Match evaluation follows GET/HEAD semantics only.
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(testBody))

	r := httptest.NewRequest("POST", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", `"v1-gzip"`)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r)
	res := w.Result()

	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, testBody, string(gunzip(t, w.Body.Bytes())))
}

func TestAwareHeadFlushFinalizes(t *testing.T) {
	// A flush on a HEAD request finalizes the representation decision.
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		SetResponseMetadata(w, ResponseMetadata{Size: 5000, ContentType: "text/html", ETag: identityETag})
		w.(http.Flusher).Flush()
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	rec := gzipRequest(handler, "HEAD")
	res := rec.Result()
	assert.True(t, rec.Flushed)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
}

// mockCloseNotifyRW is a recording ResponseWriter implementing
// http.CloseNotifier, so the CloseNotify-wrapped gzip writer is exercised.
type mockCloseNotifyRW struct {
	header http.Header
	code   int
}

func (m *mockCloseNotifyRW) CloseNotify() <-chan bool    { return make(chan bool) }
func (m *mockCloseNotifyRW) Header() http.Header         { return m.header }
func (m *mockCloseNotifyRW) Write(b []byte) (int, error) { return len(b), nil }
func (m *mockCloseNotifyRW) WriteHeader(code int)        { m.code = code }

func TestAwareHeadMetadataThroughCloseNotify(t *testing.T) {
	// SetResponseMetadata must also reach the writer when it is wrapped for
	// http.CloseNotifier support.
	var metaOK bool
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		metaOK = SetResponseMetadata(w, ResponseMetadata{Size: 5000, ETag: identityETag})
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	r := httptest.NewRequest("HEAD", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	rw := &mockCloseNotifyRW{header: http.Header{}}
	handler.ServeHTTP(rw, r)

	assert.True(t, metaOK)
	assert.Equal(t, "gzip", rw.header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, rw.header.Get("ETag"))
}

func TestAwareDoubleClose(t *testing.T) {
	// A second Close must not re-run the representation decision (which
	// could, e.g., emit a spurious 304 after the 200 already went out).
	handler := awareWrapper(t, DerivedGzipETag())(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, testBody)
		w.(io.Closer).Close()
	}))

	r := httptest.NewRequest("GET", "/whatever", nil)
	r.Header.Set("Accept-Encoding", "gzip")
	r.Header.Set("If-None-Match", `"v1-gzip"`)
	w := httptest.NewRecorder()
	handler.ServeHTTP(w, r) // the deferred Close runs again
	res := w.Result()

	assert.Equal(t, 304, res.StatusCode) // first close sent the 304
	assert.Empty(t, w.Body.Bytes())
}

func TestAwareDoubleCloseAfterGzipCommit(t *testing.T) {
	// Closing twice after a gzip commit must not disturb the response.
	handler := awareWrapper(t, DerivedGzipETag())(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, testBody)
		w.(io.Closer).Close()
	}))

	rec := gzipRequest(handler, "GET") // the deferred Close runs again
	res := rec.Result()
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Equal(t, testBody, string(gunzip(t, rec.Body.Bytes())))
}

func TestTransformETag(t *testing.T) {
	assert.Equal(t, `"v1-gzip"`, transformETag(`"v1"`, etagDeriveStrong, "-gzip"))
	assert.Equal(t, `W/"v1-gzip"`, transformETag(`W/"v1"`, etagDeriveStrong, "-gzip"))
	assert.Equal(t, `W/"v1"`, transformETag(`"v1"`, etagWeak, "-gzip"))
	assert.Equal(t, `W/"v1"`, transformETag(`W/"v1"`, etagWeak, "-gzip"))
	assert.Equal(t, "garbage", transformETag("garbage", etagDeriveStrong, "-gzip"))
	assert.Equal(t, `"v1"`, transformETag(`"v1"`, etagPassthrough, "-gzip"))
}

func TestMatchIfNoneMatch(t *testing.T) {
	assert.True(t, matchIfNoneMatch(`"a"`, `"a"`))
	assert.True(t, matchIfNoneMatch(`W/"a"`, `"a"`))
	assert.True(t, matchIfNoneMatch(`"a"`, `W/"a"`))
	assert.True(t, matchIfNoneMatch(`"x", "a"`, `"a"`))
	assert.True(t, matchIfNoneMatch(`*`, `"a"`))
	assert.True(t, matchIfNoneMatch(`*`, ``))
	assert.False(t, matchIfNoneMatch(`"a"`, `"a-gzip"`))
	assert.False(t, matchIfNoneMatch(`"a-gzip"`, `"a"`))
	assert.False(t, matchIfNoneMatch(`"a"`, ``))
}

// pipeResponseWriter is a streaming ResponseWriter backed by an io.Pipe:
// every Write blocks until the client reads it, like a real connection.
type pipeResponseWriter struct {
	w      *io.PipeWriter
	header http.Header
	code   int
}

func newPipeResponseWriter(w *io.PipeWriter) *pipeResponseWriter {
	return &pipeResponseWriter{w: w, header: http.Header{}}
}

func (p *pipeResponseWriter) Header() http.Header { return p.header }

func (p *pipeResponseWriter) WriteHeader(code int) { p.code = code }

func (p *pipeResponseWriter) Write(b []byte) (int, error) { return p.w.Write(b) }

func (p *pipeResponseWriter) Flush() {}

func TestAwareStreamingFlushPipe(t *testing.T) {
	// Socket-free streaming check: the first flushed chunk must reach the
	// client before the handler writes the second one.
	chunk1 := testBody[:2000]
	chunk2 := testBody[2000:4000]
	proceed := make(chan struct{})
	var chunk2Written int32

	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, chunk1)
		w.(http.Flusher).Flush()
		select {
		case <-proceed:
		case <-time.After(5 * time.Second):
		}
		atomic.StoreInt32(&chunk2Written, 1)
		io.WriteString(w, chunk2)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)

	pr, pw := io.Pipe()
	pipeRW := newPipeResponseWriter(pw)
	done := make(chan struct{})
	go func() {
		r := httptest.NewRequest("GET", "/whatever", nil)
		r.Header.Set("Accept-Encoding", "gzip")
		handler.ServeHTTP(pipeRW, r)
		pw.Close()
		close(done)
	}()

	zr, err := gzip.NewReader(pr)
	assert.NoError(t, err)
	buf := make([]byte, len(chunk1))
	_, err = io.ReadFull(zr, buf)
	assert.NoError(t, err, "first chunk must arrive before the handler finishes")
	assert.Equal(t, chunk1, string(buf))
	// The pipe read above synchronizes with the handler's writes, so the
	// committed header and the not-yet-written second chunk are safely
	// observable now.
	assert.Equal(t, "gzip", pipeRW.Header().Get("Content-Encoding"))
	assert.Equal(t, int32(0), atomic.LoadInt32(&chunk2Written), "chunk1 must be flushed before chunk2 is written")

	close(proceed)
	rest, err := ioutil.ReadAll(zr)
	assert.NoError(t, err)
	assert.Equal(t, chunk2, string(rest))
	<-done
}

// --------------------------------------------------------------------
// httptest client tests: real server, real client, real bytes on the wire.
// They skip in environments where binding a local listener is not allowed.
// --------------------------------------------------------------------

// newTestServerOrSkip starts an httptest server, skipping the test when the
// environment does not permit binding a local listener.
func newTestServerOrSkip(t *testing.T, h http.Handler) (srv *httptest.Server) {
	t.Helper()
	defer func() {
		if r := recover(); r != nil {
			t.Skipf("skipping httptest client test: %v", r)
		}
	}()
	srv = httptest.NewServer(h)
	return srv
}

// gzipClientRequest issues a request with an explicit Accept-Encoding: gzip
// so the transport returns the raw, still-compressed body.
func gzipClientRequest(t *testing.T, client *http.Client, method, url, ifNoneMatch string) *http.Response {
	req, err := http.NewRequest(method, url, nil)
	assert.NoError(t, err)
	req.Header.Set("Accept-Encoding", "gzip")
	if ifNoneMatch != "" {
		req.Header.Set("If-None-Match", ifNoneMatch)
	}
	res, err := client.Do(req)
	assert.NoError(t, err)
	return res
}

func TestAwareClientGetDecompressETagVary(t *testing.T) {
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(testBody))
	srv := newTestServerOrSkip(t, handler)
	defer srv.Close()

	res := gzipClientRequest(t, srv.Client(), "GET", srv.URL, "")
	defer res.Body.Close()

	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	assert.Equal(t, []string{"Accept-Encoding"}, res.Header["Vary"])

	// The actual bytes on the wire must be gzip and decompress to the body.
	raw, err := ioutil.ReadAll(res.Body)
	assert.NoError(t, err)
	assert.NotEqual(t, testBody, string(raw), "wire bytes must be compressed")
	assert.Equal(t, testBody, string(gunzip(t, raw)))
}

func TestAwareClientConditional304EmptyBody(t *testing.T) {
	handler := awareWrapper(t, DerivedGzipETag())(etagHandler(testBody))
	srv := newTestServerOrSkip(t, handler)
	defer srv.Close()
	client := srv.Client()

	// Seed the validator.
	res := gzipClientRequest(t, client, "GET", srv.URL, "")
	etag := res.Header.Get("ETag")
	io.Copy(ioutil.Discard, res.Body)
	res.Body.Close()
	assert.Equal(t, `"v1-gzip"`, etag)

	// Revalidate with the gzip tag: 304 with an empty body.
	res = gzipClientRequest(t, client, "GET", srv.URL, etag)
	defer res.Body.Close()
	assert.Equal(t, 304, res.StatusCode)
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	body, err := ioutil.ReadAll(res.Body)
	assert.NoError(t, err)
	assert.Empty(t, body, "304 must not carry a body")

	// Revalidate with the identity tag: full 200 again.
	res = gzipClientRequest(t, client, "GET", srv.URL, identityETag)
	defer res.Body.Close()
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	io.Copy(ioutil.Discard, res.Body)
}

func TestAwareClientHeadWithMetadata(t *testing.T) {
	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Method == "HEAD" {
			SetResponseMetadata(w, ResponseMetadata{Size: int64(len(testBody)), ContentType: "text/plain; charset=utf-8", ETag: identityETag})
			return
		}
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, testBody)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)
	srv := newTestServerOrSkip(t, handler)
	defer srv.Close()

	res := gzipClientRequest(t, srv.Client(), "HEAD", srv.URL, "")
	defer res.Body.Close()
	assert.Equal(t, 200, res.StatusCode)
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))
	assert.Equal(t, `"v1-gzip"`, res.Header.Get("ETag"))
	body, err := ioutil.ReadAll(res.Body)
	assert.NoError(t, err)
	assert.Empty(t, body, "HEAD must not carry a body")
}

func TestAwareClientStreamingFlush(t *testing.T) {
	chunk1 := testBody[:2000]
	chunk2 := testBody[2000:4000]
	proceed := make(chan struct{})
	var chunk2Written int32

	app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("ETag", identityETag)
		io.WriteString(w, chunk1)
		w.(http.Flusher).Flush()
		// Wait until the client confirms chunk1 arrived before writing more.
		select {
		case <-proceed:
		case <-time.After(5 * time.Second):
		}
		atomic.StoreInt32(&chunk2Written, 1)
		io.WriteString(w, chunk2)
	})
	handler := awareWrapper(t, DerivedGzipETag())(app)
	srv := newTestServerOrSkip(t, handler)
	defer srv.Close()

	res := gzipClientRequest(t, srv.Client(), "GET", srv.URL, "")
	defer res.Body.Close()
	assert.Equal(t, "gzip", res.Header.Get("Content-Encoding"))

	// Read the first chunk from the still-open stream.
	zr, err := gzip.NewReader(res.Body)
	assert.NoError(t, err)
	buf := make([]byte, len(chunk1))
	_, err = io.ReadFull(zr, buf)
	assert.NoError(t, err, "first chunk must arrive before the handler finishes")
	assert.Equal(t, chunk1, string(buf))
	assert.Equal(t, int32(0), atomic.LoadInt32(&chunk2Written), "chunk1 must be flushed before chunk2 is written")

	close(proceed)
	rest, err := ioutil.ReadAll(zr)
	assert.NoError(t, err)
	assert.Equal(t, chunk2, string(rest))
}
