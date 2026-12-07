package gziphandler // import "github.com/NYTimes/gziphandler"

import (
	"bufio"
	"compress/gzip"
	"fmt"
	"io"
	"mime"
	"net"
	"net/http"
	"strconv"
	"strings"
	"sync"
)

const (
	vary            = "Vary"
	acceptEncoding  = "Accept-Encoding"
	contentEncoding = "Content-Encoding"
	contentType     = "Content-Type"
	contentLength   = "Content-Length"
	contentRange    = "Content-Range"
	etagHeader      = "ETag"
	ifNoneMatch     = "If-None-Match"
)

type codings map[string]float64

const (
	// DefaultQValue is the default qvalue to assign to an encoding if no explicit qvalue is set.
	// This is actually kind of ambiguous in RFC 2616, so hopefully it's correct.
	// The examples seem to indicate that it is.
	DefaultQValue = 1.0

	// DefaultMinSize is the default minimum size until we enable gzip compression.
	// 1500 bytes is the MTU size for the internet since that is the largest size allowed at the network layer.
	// If you take a file that is 1300 bytes and compress it to 800 bytes, it’s still transmitted in that same 1500 byte packet regardless, so you’ve gained nothing.
	// That being the case, you should restrict the gzip compression to files with a size greater than a single packet, 1400 bytes (1.4KB) is a safe value.
	DefaultMinSize = 1400
)

// gzipWriterPools stores a sync.Pool for each compression level for reuse of
// gzip.Writers. Use poolIndex to covert a compression level to an index into
// gzipWriterPools.
var gzipWriterPools [gzip.BestCompression - gzip.BestSpeed + 2]*sync.Pool

func init() {
	for i := gzip.BestSpeed; i <= gzip.BestCompression; i++ {
		addLevelPool(i)
	}
	addLevelPool(gzip.DefaultCompression)
}

// poolIndex maps a compression level to its index into gzipWriterPools. It
// assumes that level is a valid gzip compression level.
func poolIndex(level int) int {
	// gzip.DefaultCompression == -1, so we need to treat it special.
	if level == gzip.DefaultCompression {
		return gzip.BestCompression - gzip.BestSpeed + 1
	}
	return level - gzip.BestSpeed
}

func addLevelPool(level int) {
	gzipWriterPools[poolIndex(level)] = &sync.Pool{
		New: func() interface{} {
			// NewWriterLevel only returns error on a bad level, we are guaranteeing
			// that this will be a valid level so it is okay to ignore the returned
			// error.
			w, _ := gzip.NewWriterLevel(nil, level)
			return w
		},
	}
}

// GzipResponseWriter provides an http.ResponseWriter interface, which gzips
// bytes before writing them to the underlying response. This doesn't close the
// writers, so don't forget to do that.
// It can be configured to skip response smaller than minSize.
type GzipResponseWriter struct {
	http.ResponseWriter
	index int // Index for gzipWriterPools.
	gw    *gzip.Writer

	code int // Saves the WriteHeader value.

	minSize int    // Specifies the minimum response size to gzip. If the response length is bigger than this value, it is compressed.
	buf     []byte // Holds the first part of the write before reaching the minSize or the end of the write.
	ignore  bool   // If true, then we immediately passthru writes to the underlying ResponseWriter.

	contentTypes []parsedContentType // Only compress if the response is one of these content-types. All are accepted if empty.

	// Representation-aware mode (optional, enabled by DerivedGzipETag or
	// WeakGzipETag). All of these fields are inert in the default mode.
	aware      bool              // representation-aware mode is enabled.
	etagMode   etagStrategy      // how to rewrite the identity ETag for gzip responses.
	etagSuffix string            // suffix inserted by the etagDeriveStrong strategy.
	method     string            // request method, gates conditional evaluation.
	inm        string            // request If-None-Match header.
	isHead     bool              // the request is HEAD: swallow the body, decide from meta.
	headDone   bool              // the HEAD response has been finalized.
	discard    bool              // a middleware-generated 304 was sent; swallow the body.
	closed     bool              // Close has finalized the response.
	meta       *ResponseMetadata // application-supplied identity metadata for HEAD.
}

type GzipResponseWriterWithCloseNotify struct {
	*GzipResponseWriter
}

func (w GzipResponseWriterWithCloseNotify) CloseNotify() <-chan bool {
	return w.ResponseWriter.(http.CloseNotifier).CloseNotify()
}

// Write appends data to the gzip writer.
func (w *GzipResponseWriter) Write(b []byte) (int, error) {
	// A 304 was already sent by the middleware: swallow whatever the
	// application still writes.
	if w.discard {
		return len(b), nil
	}

	// The response was finalized by Close; in representation-aware mode
	// further writes go nowhere.
	if w.aware && w.closed {
		return len(b), nil
	}

	// HEAD requests never carry a body. The representation decision is made
	// from the ResponseMetadata at Flush/Close time.
	if w.isHead {
		return len(b), nil
	}

	// GZIP responseWriter is initialized. Use the GZIP responseWriter.
	if w.gw != nil {
		return w.gw.Write(b)
	}

	// If we have already decided not to use GZIP, immediately passthrough.
	if w.ignore {
		return w.ResponseWriter.Write(b)
	}

	// Save the write into a buffer for later use in GZIP responseWriter (if content is long enough) or at close with regular responseWriter.
	// On the first write, w.buf changes from nil to a valid slice
	w.buf = append(w.buf, b...)

	if w.aware {
		// Representation-aware mode: classify decides which representation
		// the response gets, and the ETag/conditional handling happens at
		// the moment that decision becomes final.
		switch w.classify() {
		case decideGzip:
			if err := w.startGzipAware(); err != nil {
				return 0, err
			}
		case decideIdentity:
			if err := w.commitIdentity(); err != nil {
				return 0, err
			}
		case decidePassthrough:
			if err := w.commitPassthrough(); err != nil {
				return 0, err
			}
		}
		return len(b), nil
	}

	var (
		cl, _ = strconv.Atoi(w.Header().Get(contentLength))
		ct    = w.Header().Get(contentType)
		ce    = w.Header().Get(contentEncoding)
	)
	// Only continue if they didn't already choose an encoding or a known unhandled content length or type.
	if ce == "" && (cl == 0 || cl >= w.minSize) && (ct == "" || handleContentType(w.contentTypes, ct)) {
		// If the current buffer is less than minSize and a Content-Length isn't set, then wait until we have more data.
		if len(w.buf) < w.minSize && cl == 0 {
			return len(b), nil
		}
		// If the Content-Length is larger than minSize or the current buffer is larger than minSize, then continue.
		if cl >= w.minSize || len(w.buf) >= w.minSize {
			// If a Content-Type wasn't specified, infer it from the current buffer.
			if ct == "" {
				ct = http.DetectContentType(w.buf)
				w.Header().Set(contentType, ct)
			}
			// If the Content-Type is acceptable to GZIP, initialize the GZIP writer.
			if handleContentType(w.contentTypes, ct) {
				if err := w.startGzip(); err != nil {
					return 0, err
				}
				return len(b), nil
			}
		}
	}
	// If we got here, we should not GZIP this response.
	if err := w.startPlain(); err != nil {
		return 0, err
	}
	return len(b), nil
}

// startGzip initializes a GZIP writer and writes the buffer.
func (w *GzipResponseWriter) startGzip() error {
	// Set the GZIP header.
	w.Header().Set(contentEncoding, "gzip")

	// if the Content-Length is already set, then calls to Write on gzip
	// will fail to set the Content-Length header since its already set
	// See: https://github.com/golang/go/issues/14975.
	w.Header().Del(contentLength)

	// Write the header to gzip response.
	if w.code != 0 {
		w.ResponseWriter.WriteHeader(w.code)
		// Ensure that no other WriteHeader's happen
		w.code = 0
	}

	// Initialize and flush the buffer into the gzip response if there are any bytes.
	// If there aren't any, we shouldn't initialize it yet because on Close it will
	// write the gzip header even if nothing was ever written.
	if len(w.buf) > 0 {
		// Initialize the GZIP response.
		w.init()
		n, err := w.gw.Write(w.buf)

		// This should never happen (per io.Writer docs), but if the write didn't
		// accept the entire buffer but returned no specific error, we have no clue
		// what's going on, so abort just to be safe.
		if err == nil && n < len(w.buf) {
			err = io.ErrShortWrite
		}
		return err
	}
	return nil
}

// startPlain writes to sent bytes and buffer the underlying ResponseWriter without gzip.
func (w *GzipResponseWriter) startPlain() error {
	if w.code != 0 {
		w.ResponseWriter.WriteHeader(w.code)
		// Ensure that no other WriteHeader's happen
		w.code = 0
	}
	w.ignore = true
	// If Write was never called then don't call Write on the underlying ResponseWriter.
	if w.buf == nil {
		return nil
	}
	n, err := w.ResponseWriter.Write(w.buf)
	w.buf = nil
	// This should never happen (per io.Writer docs), but if the write didn't
	// accept the entire buffer but returned no specific error, we have no clue
	// what's going on, so abort just to be safe.
	if err == nil && n < len(w.buf) {
		err = io.ErrShortWrite
	}
	return err
}

// Representation decisions returned by classify.
const (
	// decideUndecided means not enough data has been buffered yet; keep waiting.
	decideUndecided = iota
	// decideGzip selects the gzip representation.
	decideGzip
	// decideIdentity selects the identity representation; conditional
	// requests are evaluated against the application's ETag.
	decideIdentity
	// decidePassthrough leaves the response completely to the application:
	// it already chose a Content-Encoding, sent a range response, or used a
	// status code which must not carry a body.
	decidePassthrough
)

// classify applies the minSize-delayed decision to the currently buffered
// state. It is the single place where Write, Flush and Close look up which
// representation a response will get, so all three stay consistent: the
// decision is made by whichever of them runs first, from the same rules.
func (w *GzipResponseWriter) classify() int {
	if w.code != 0 && (!bodyAllowedForStatus(w.code) || w.code == http.StatusPartialContent) {
		return decidePassthrough
	}
	h := w.Header()
	if h.Get(contentRange) != "" {
		// Range responses are never compressed: the application's
		// Content-Range refers to the identity bytes.
		return decidePassthrough
	}
	if h.Get(contentEncoding) != "" {
		return decidePassthrough
	}

	cl, _ := strconv.Atoi(h.Get(contentLength))
	ct := h.Get(contentType)
	if cl > 0 && cl < w.minSize {
		// A known length below minSize can never become gzip.
		return decideIdentity
	}
	if ct != "" && !handleContentType(w.contentTypes, ct) {
		return decideIdentity
	}
	if cl >= w.minSize || len(w.buf) >= w.minSize {
		// If a Content-Type wasn't specified, infer it from the current buffer.
		if ct == "" {
			ct = http.DetectContentType(w.buf)
			h.Set(contentType, ct)
		}
		if handleContentType(w.contentTypes, ct) {
			return decideGzip
		}
		return decideIdentity
	}
	return decideUndecided
}

// startGzipAware commits to the gzip representation in representation-aware
// mode: the application's identity ETag is rewritten according to the
// configured strategy, If-None-Match is evaluated against the resulting
// gzip-specific tag, and only then are the headers and the buffered bytes
// written out.
func (w *GzipResponseWriter) startGzipAware() error {
	h := w.Header()
	addVary(h)
	if et := h.Get(etagHeader); et != "" {
		h.Set(etagHeader, transformETag(et, w.etagMode, w.etagSuffix))
	}
	h.Set(contentEncoding, "gzip")
	// The Content-Length, if set, describes the identity bytes and no
	// longer applies.
	h.Del(contentLength)

	// The conditional request is evaluated against the final, gzip-specific
	// ETag: an identity tag must not match it with strong comparison, while
	// weak comparison keeps working per GET/HEAD semantics.
	if w.evalIfNoneMatch() {
		w.send304()
		return nil
	}

	if w.code != 0 {
		w.ResponseWriter.WriteHeader(w.code)
		// Ensure that no other WriteHeader's happen
		w.code = 0
	}

	// Initialize the gzip writer even if the buffer is empty: the decision
	// is final now and later writes must be compressed.
	w.init()
	if len(w.buf) > 0 {
		buf := w.buf
		w.buf = nil
		n, err := w.gw.Write(buf)
		if err == nil && n < len(buf) {
			err = io.ErrShortWrite
		}
		return err
	}
	return nil
}

// commitIdentity commits to the identity representation in
// representation-aware mode. The application's ETag is left untouched and
// If-None-Match is evaluated against it, so a response which falls back to
// identity (too small, unhandled content type, ...) still produces the
// conditional result for the identity tag.
func (w *GzipResponseWriter) commitIdentity() error {
	addVary(w.Header())
	if w.evalIfNoneMatch() {
		w.send304()
		return nil
	}
	return w.startPlain()
}

// commitPassthrough hands the response to the underlying writer untouched:
// the application already chose an encoding, sent a range response, or used
// a status code without a body, so its ETag and conditional result stand.
func (w *GzipResponseWriter) commitPassthrough() error {
	addVary(w.Header())
	return w.startPlain()
}

// send304 emits a 304 Not Modified for the representation selected so far
// and discards any body the application may still write. The ETag header
// must already hold the final validator for the selected representation.
func (w *GzipResponseWriter) send304() {
	h := w.Header()
	h.Del(contentLength)
	h.Del(contentType)
	w.ResponseWriter.WriteHeader(http.StatusNotModified)
	w.code = 0
	w.discard = true
	w.buf = nil
}

// evalIfNoneMatch reports whether the request's If-None-Match header matches
// the ETag currently set on the response, using the weak comparison GET and
// HEAD require. It only applies to successful (200) responses.
func (w *GzipResponseWriter) evalIfNoneMatch() bool {
	if w.inm == "" {
		return false
	}
	if w.method != http.MethodGet && w.method != http.MethodHead {
		return false
	}
	if w.code != 0 && w.code != http.StatusOK {
		return false
	}
	return matchIfNoneMatch(w.inm, w.Header().Get(etagHeader))
}

// finalizeHead resolves a HEAD request in representation-aware mode. With
// application-supplied ResponseMetadata it selects the same representation a
// GET would have selected, without emitting a body. Without metadata it
// falls back to a conservative identity response and does not guess whether
// GET would have compressed.
func (w *GzipResponseWriter) finalizeHead() {
	if w.headDone {
		return
	}
	w.headDone = true
	w.ignore = true

	m := w.meta
	if m == nil {
		// No metadata: conservative identity. Pass the application's
		// headers through untouched.
		if w.code != 0 {
			w.ResponseWriter.WriteHeader(w.code)
			w.code = 0
		}
		return
	}

	h := w.Header()
	addVary(h)

	// Explicit response headers win over the supplied metadata.
	et := h.Get(etagHeader)
	if et == "" {
		if et = m.ETag; et != "" {
			h.Set(etagHeader, et)
		}
	}
	ct := h.Get(contentType)
	if ct == "" {
		if ct = m.ContentType; ct != "" {
			h.Set(contentType, ct)
		}
	}

	code := w.code
	if code == 0 {
		code = http.StatusOK
	}
	compressible := bodyAllowedForStatus(code) &&
		code != http.StatusPartialContent &&
		h.Get(contentRange) == "" &&
		h.Get(contentEncoding) == "" &&
		m.Size >= int64(w.minSize) &&
		(ct == "" || handleContentType(w.contentTypes, ct))

	if compressible {
		if et != "" {
			h.Set(etagHeader, transformETag(et, w.etagMode, w.etagSuffix))
		}
		h.Set(contentEncoding, "gzip")
		// The compressed length is unknown; do not advertise the identity length.
		h.Del(contentLength)
	} else {
		// Identity HEAD: advertise the identity length when the application
		// didn't provide one and the response really is the plain identity
		// body (not the application's own encoding or a range response).
		plain := h.Get(contentEncoding) == "" &&
			h.Get(contentRange) == "" &&
			code != http.StatusPartialContent &&
			bodyAllowedForStatus(code)
		if plain && h.Get(contentLength) == "" && m.Size >= 0 {
			h.Set(contentLength, strconv.FormatInt(m.Size, 10))
		}
	}

	if w.evalIfNoneMatch() {
		w.send304()
		return
	}
	w.ResponseWriter.WriteHeader(code)
	w.code = 0
}

// WriteHeader just saves the response code until close or GZIP effective writes.
func (w *GzipResponseWriter) WriteHeader(code int) {
	if w.code == 0 {
		w.code = code
	}
}

// init graps a new gzip writer from the gzipWriterPool and writes the correct
// content encoding header.
func (w *GzipResponseWriter) init() {
	// Bytes written during ServeHTTP are redirected to this gzip writer
	// before being written to the underlying response.
	gzw := gzipWriterPools[w.index].Get().(*gzip.Writer)
	gzw.Reset(w.ResponseWriter)
	w.gw = gzw
}

// Close will close the gzip.Writer and will put it back in the gzipWriterPool.
// It is idempotent: the response is finalized by the first call only.
func (w *GzipResponseWriter) Close() error {
	if w.closed {
		return nil
	}
	w.closed = true

	if w.discard {
		// A middleware-generated 304 already ended the response.
		return nil
	}

	if w.isHead {
		w.finalizeHead()
		return nil
	}

	if w.ignore {
		return nil
	}

	if w.gw == nil {
		if w.aware {
			// The end of the response forces the pending decision, just
			// like a flush would: anything still undecided is sent as
			// identity.
			switch w.classify() {
			case decideGzip:
				if err := w.startGzipAware(); err != nil {
					return err
				}
			case decidePassthrough:
				return w.commitPassthrough()
			default:
				return w.commitIdentity()
			}
			if w.gw == nil {
				// The commit above answered 304; nothing left to close.
				return nil
			}
		} else {
			// GZIP not triggered yet, write out regular response.
			err := w.startPlain()
			// Returns the error if any at write.
			if err != nil {
				err = fmt.Errorf("gziphandler: write to regular responseWriter at close gets error: %q", err.Error())
			}
			return err
		}
	}

	err := w.gw.Close()
	gzipWriterPools[w.index].Put(w.gw)
	w.gw = nil
	return err
}

// Flush flushes the underlying *gzip.Writer and then the underlying
// http.ResponseWriter if it is an http.Flusher. This makes GzipResponseWriter
// an http.Flusher.
//
// In representation-aware mode a flush forces the pending representation
// decision: the response is committed with whatever has been buffered so
// far. If less than minSize bytes are buffered and no Content-Length
// promises more, the identity representation is committed and later writes
// pass through uncompressed.
func (w *GzipResponseWriter) Flush() {
	if w.aware {
		if w.isHead {
			w.finalizeHead()
		} else if !w.closed && !w.discard && w.gw == nil && !w.ignore {
			switch w.classify() {
			case decideGzip:
				w.startGzipAware()
			case decidePassthrough:
				w.commitPassthrough()
			default:
				w.commitIdentity()
			}
		}
	} else if w.gw == nil && !w.ignore {
		// Only flush once startGzip or startPlain has been called.
		//
		// Flush is thus a no-op until we're certain whether a plain
		// or gzipped response will be served.
		return
	}

	if w.gw != nil {
		w.gw.Flush()
	}

	if fw, ok := w.ResponseWriter.(http.Flusher); ok {
		fw.Flush()
	}
}

// Hijack implements http.Hijacker. If the underlying ResponseWriter is a
// Hijacker, its Hijack method is returned. Otherwise an error is returned.
func (w *GzipResponseWriter) Hijack() (net.Conn, *bufio.ReadWriter, error) {
	if hj, ok := w.ResponseWriter.(http.Hijacker); ok {
		return hj.Hijack()
	}
	return nil, nil, fmt.Errorf("http.Hijacker interface is not supported")
}

// verify Hijacker interface implementation
var _ http.Hijacker = &GzipResponseWriter{}

// MustNewGzipLevelHandler behaves just like NewGzipLevelHandler except that in
// an error case it panics rather than returning an error.
func MustNewGzipLevelHandler(level int) func(http.Handler) http.Handler {
	wrap, err := NewGzipLevelHandler(level)
	if err != nil {
		panic(err)
	}
	return wrap
}

// NewGzipLevelHandler returns a wrapper function (often known as middleware)
// which can be used to wrap an HTTP handler to transparently gzip the response
// body if the client supports it (via the Accept-Encoding header). Responses will
// be encoded at the given gzip compression level. An error will be returned only
// if an invalid gzip compression level is given, so if one can ensure the level
// is valid, the returned error can be safely ignored.
func NewGzipLevelHandler(level int) (func(http.Handler) http.Handler, error) {
	return NewGzipLevelAndMinSize(level, DefaultMinSize)
}

// NewGzipLevelAndMinSize behave as NewGzipLevelHandler except it let the caller
// specify the minimum size before compression.
func NewGzipLevelAndMinSize(level, minSize int) (func(http.Handler) http.Handler, error) {
	return GzipHandlerWithOpts(CompressionLevel(level), MinSize(minSize))
}

func GzipHandlerWithOpts(opts ...option) (func(http.Handler) http.Handler, error) {
	c := &config{
		level:   gzip.DefaultCompression,
		minSize: DefaultMinSize,
	}

	for _, o := range opts {
		o(c)
	}

	if err := c.validate(); err != nil {
		return nil, err
	}

	return func(h http.Handler) http.Handler {
		index := poolIndex(c.level)

		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			addVary(w.Header())
			if acceptsGzip(r) {
				gw := &GzipResponseWriter{
					ResponseWriter: w,
					index:          index,
					minSize:        c.minSize,
					contentTypes:   c.contentTypes,
				}
				if c.etag != etagPassthrough {
					gw.aware = true
					gw.etagMode = c.etag
					gw.etagSuffix = c.etagSuffix
					gw.method = r.Method
					gw.inm = r.Header.Get(ifNoneMatch)
					gw.isHead = r.Method == http.MethodHead
				}
				defer gw.Close()

				if _, ok := w.(http.CloseNotifier); ok {
					gwcn := GzipResponseWriterWithCloseNotify{gw}
					h.ServeHTTP(gwcn, r)
				} else {
					h.ServeHTTP(gw, r)
				}

			} else {
				h.ServeHTTP(w, r)
			}
		})
	}, nil
}

// Parsed representation of one of the inputs to ContentTypes.
// See https://golang.org/pkg/mime/#ParseMediaType
type parsedContentType struct {
	mediaType string
	params    map[string]string
}

// equals returns whether this content type matches another content type.
func (pct parsedContentType) equals(mediaType string, params map[string]string) bool {
	if pct.mediaType != mediaType {
		return false
	}
	// if pct has no params, don't care about other's params
	if len(pct.params) == 0 {
		return true
	}

	// if pct has any params, they must be identical to other's.
	if len(pct.params) != len(params) {
		return false
	}
	for k, v := range pct.params {
		if w, ok := params[k]; !ok || v != w {
			return false
		}
	}
	return true
}

// etagStrategy describes how the middleware rewrites the application's
// identity ETag when it selects the gzip representation.
type etagStrategy int

const (
	// etagPassthrough leaves ETag handling to the application (default,
	// legacy behavior).
	etagPassthrough etagStrategy = iota
	// etagDeriveStrong derives a gzip-specific strong ETag from the
	// identity ETag by inserting a suffix before the closing quote.
	etagDeriveStrong
	// etagWeak downgrades the identity ETag to a weak validator.
	etagWeak
)

// defaultGzipETagSuffix is the suffix DerivedGzipETag inserts into the
// application's identity ETag unless GzipETagSuffix says otherwise.
const defaultGzipETagSuffix = "-gzip"

// Used for functional configuration.
type config struct {
	minSize      int
	level        int
	contentTypes []parsedContentType
	etag         etagStrategy
	etagSuffix   string
}

func (c *config) validate() error {
	if c.level != gzip.DefaultCompression && (c.level < gzip.BestSpeed || c.level > gzip.BestCompression) {
		return fmt.Errorf("invalid compression level requested: %d", c.level)
	}

	if c.minSize < 0 {
		return fmt.Errorf("minimum size must be more than zero")
	}

	if c.etag == etagDeriveStrong && c.etagSuffix == "" {
		c.etagSuffix = defaultGzipETagSuffix
	}
	if strings.ContainsRune(c.etagSuffix, '"') {
		return fmt.Errorf("gzip ETag suffix must not contain a double quote")
	}

	return nil
}

type option func(c *config)

func MinSize(size int) option {
	return func(c *config) {
		c.minSize = size
	}
}

func CompressionLevel(level int) option {
	return func(c *config) {
		c.level = level
	}
}

// ContentTypes specifies a list of content types to compare
// the Content-Type header to before compressing. If none
// match, the response will be returned as-is.
//
// Content types are compared in a case-insensitive, whitespace-ignored
// manner.
//
// A MIME type without any other directive will match a content type
// that has the same MIME type, regardless of that content type's other
// directives. I.e., "text/html" will match both "text/html" and
// "text/html; charset=utf-8".
//
// A MIME type with any other directive will only match a content type
// that has the same MIME type and other directives. I.e.,
// "text/html; charset=utf-8" will only match "text/html; charset=utf-8".
//
// By default, responses are gzipped regardless of
// Content-Type.
func ContentTypes(types []string) option {
	return func(c *config) {
		c.contentTypes = []parsedContentType{}
		for _, v := range types {
			mediaType, params, err := mime.ParseMediaType(v)
			if err == nil {
				c.contentTypes = append(c.contentTypes, parsedContentType{mediaType, params})
			}
		}
	}
}

// DerivedGzipETag enables representation-aware mode and makes gzip responses
// carry a strong ETag derived from the application's identity ETag by
// inserting a suffix before the closing quote: "v1" becomes "v1-gzip"
// (override the suffix with GzipETagSuffix). The derived tag is specific to
// the gzip bytes, so an If-None-Match naming the identity tag does not match
// it with strong comparison, while weak comparison still works per GET/HEAD
// semantics.
//
// In representation-aware mode the middleware also:
//   - merges Accept-Encoding into Vary without overwriting existing values;
//   - evaluates If-None-Match against the finally selected representation
//     (identity fallback keeps the application's tag and its conditional
//     result), and never emits a 304 before that selection is final;
//   - resolves HEAD requests from ResponseMetadata supplied through
//     SetResponseMetadata, falling back to a conservative identity response
//     when no metadata is provided;
//   - never compresses range responses, preserving the application's
//     Content-Range;
//   - lets Flush force the pending representation decision.
func DerivedGzipETag() option {
	return func(c *config) {
		c.etag = etagDeriveStrong
	}
}

// GzipETagSuffix sets the suffix DerivedGzipETag inserts into the
// application's identity ETag to build the gzip-specific tag. The default is
// "-gzip". It has no effect without DerivedGzipETag.
func GzipETagSuffix(suffix string) option {
	return func(c *config) {
		c.etagSuffix = suffix
	}
}

// WeakGzipETag enables representation-aware mode (see DerivedGzipETag for
// the full list of behaviors) and downgrades the application's strong
// identity ETag to a weak validator on gzip responses: "v1" becomes
// W/"v1". The gzip bytes are no longer strongly comparable, but If-None-Match
// on GET/HEAD keeps matching the identity tag through weak comparison.
func WeakGzipETag() option {
	return func(c *config) {
		c.etag = etagWeak
	}
}

// ResponseMetadata carries precomputed facts about the identity
// representation of a response. Applications serving HEAD requests through a
// representation-aware handler supply it via SetResponseMetadata so the
// middleware can select the same representation a GET would have selected,
// without seeing the body.
type ResponseMetadata struct {
	// Size is the length of the identity (uncompressed) body in bytes.
	Size int64
	// ContentType is the Content-Type of the identity representation.
	ContentType string
	// ETag is the application's validator for the identity representation.
	ETag string
}

// SetResponseMetadata attaches precomputed identity-representation metadata
// to the response. It reports whether w is a representation-aware gzip
// response writer; for any other writer it does nothing and returns false,
// so applications can call it unconditionally.
//
// The metadata is only consulted for HEAD requests; GET responses are
// described by the headers and body the application actually writes.
func SetResponseMetadata(w http.ResponseWriter, m ResponseMetadata) bool {
	if s, ok := w.(interface{ setResponseMetadata(ResponseMetadata) }); ok {
		s.setResponseMetadata(m)
		return true
	}
	return false
}

// setResponseMetadata implements the internal interface SetResponseMetadata
// looks for. GzipResponseWriterWithCloseNotify inherits it through embedding.
func (w *GzipResponseWriter) setResponseMetadata(m ResponseMetadata) {
	w.meta = &m
}

// addVary merges Accept-Encoding into the Vary header without overwriting or
// duplicating existing values. A Vary of "*" already covers everything.
func addVary(h http.Header) {
	for _, v := range h[vary] {
		for _, tok := range strings.Split(v, ",") {
			tok = strings.TrimSpace(tok)
			if tok == "*" || strings.EqualFold(tok, acceptEncoding) {
				return
			}
		}
	}
	h.Add(vary, acceptEncoding)
}

// transformETag rewrites an application ETag for the gzip representation
// according to the configured strategy. Malformed ETags are returned
// unchanged.
func transformETag(etag string, strategy etagStrategy, suffix string) string {
	t := strings.TrimSpace(etag)
	weak := false
	if len(t) >= 2 && (t[0] == 'W' || t[0] == 'w') && t[1] == '/' {
		weak = true
		t = t[2:]
	}
	if len(t) < 2 || t[0] != '"' || t[len(t)-1] != '"' {
		return etag
	}
	if strategy == etagDeriveStrong {
		t = `"` + t[1:len(t)-1] + suffix + `"`
	}
	if weak || strategy == etagWeak {
		return "W/" + t
	}
	return t
}

// matchIfNoneMatch reports whether an If-None-Match header value matches the
// given ETag under the weak comparison defined for GET and HEAD: opaque tags
// are compared character by character, ignoring weak prefixes. A lone "*"
// matches any selected representation.
func matchIfNoneMatch(inm, etag string) bool {
	for _, t := range strings.Split(inm, ",") {
		t = strings.TrimSpace(t)
		if t == "*" {
			return true
		}
		if etag == "" {
			continue
		}
		if o := opaqueTag(t); o != "" && o == opaqueTag(etag) {
			return true
		}
	}
	return false
}

// opaqueTag strips an optional weak prefix from an entity tag.
func opaqueTag(t string) string {
	t = strings.TrimSpace(t)
	if len(t) >= 2 && (t[0] == 'W' || t[0] == 'w') && t[1] == '/' {
		t = t[2:]
	}
	return t
}

// bodyAllowedForStatus mirrors the net/http rule for statuses which must not
// carry a message body.
func bodyAllowedForStatus(code int) bool {
	switch {
	case code >= 100 && code <= 199:
		return false
	case code == http.StatusNoContent:
		return false
	case code == http.StatusNotModified:
		return false
	}
	return true
}

// GzipHandler wraps an HTTP handler, to transparently gzip the response body if
// the client supports it (via the Accept-Encoding header). This will compress at
// the default compression level.
func GzipHandler(h http.Handler) http.Handler {
	wrapper, _ := NewGzipLevelHandler(gzip.DefaultCompression)
	return wrapper(h)
}

// acceptsGzip returns true if the given HTTP request indicates that it will
// accept a gzipped response.
func acceptsGzip(r *http.Request) bool {
	acceptedEncodings, _ := parseEncodings(r.Header.Get(acceptEncoding))
	return acceptedEncodings["gzip"] > 0.0
}

// returns true if we've been configured to compress the specific content type.
func handleContentType(contentTypes []parsedContentType, ct string) bool {
	// If contentTypes is empty we handle all content types.
	if len(contentTypes) == 0 {
		return true
	}

	mediaType, params, err := mime.ParseMediaType(ct)
	if err != nil {
		return false
	}

	for _, c := range contentTypes {
		if c.equals(mediaType, params) {
			return true
		}
	}

	return false
}

// parseEncodings attempts to parse a list of codings, per RFC 2616, as might
// appear in an Accept-Encoding header. It returns a map of content-codings to
// quality values, and an error containing the errors encountered. It's probably
// safe to ignore those, because silently ignoring errors is how the internet
// works.
//
// See: http://tools.ietf.org/html/rfc2616#section-14.3.
func parseEncodings(s string) (codings, error) {
	c := make(codings)
	var e []string

	for _, ss := range strings.Split(s, ",") {
		coding, qvalue, err := parseCoding(ss)

		if err != nil {
			e = append(e, err.Error())
		} else {
			c[coding] = qvalue
		}
	}

	// TODO (adammck): Use a proper multi-error struct, so the individual errors
	//                 can be extracted if anyone cares.
	if len(e) > 0 {
		return c, fmt.Errorf("errors while parsing encodings: %s", strings.Join(e, ", "))
	}

	return c, nil
}

// parseCoding parses a single conding (content-coding with an optional qvalue),
// as might appear in an Accept-Encoding header. It attempts to forgive minor
// formatting errors.
func parseCoding(s string) (coding string, qvalue float64, err error) {
	for n, part := range strings.Split(s, ";") {
		part = strings.TrimSpace(part)
		qvalue = DefaultQValue

		if n == 0 {
			coding = strings.ToLower(part)
		} else if strings.HasPrefix(part, "q=") {
			qvalue, err = strconv.ParseFloat(strings.TrimPrefix(part, "q="), 64)

			if qvalue < 0.0 {
				qvalue = 0.0
			} else if qvalue > 1.0 {
				qvalue = 1.0
			}
		}
	}

	if coding == "" {
		err = fmt.Errorf("empty content-coding")
	}

	return
}
