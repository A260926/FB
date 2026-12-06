package goproxy

import (
	"fmt"
	"io"
	"net/http"
	"net/http/httptrace"
	"net/textproto"
	"strings"
	"sync"
)

// informationalStatusCodeSet is the range of 1xx status codes the proxy
// forwards downstream when ForwardInformationalResponses is enabled.
//
// 100 Continue is deliberately excluded: it is produced locally by the
// Expect/100-continue flow (continueOnRead in HTTP/1 MITM and the net/http
// server in plain HTTP mode), while the transport only surfaces an upstream
// 100 through Got100Continue. Copying it as a response would send the client
// a second, unsolicited Continue.
//
// 101 Switching Protocols is excluded as well: it is handled by the protocol
// upgrade/websocket relay, which takes over the connection after the final
// response is written.
func isForwardableInformationalCode(code int) bool {
	return code == http.StatusProcessing || code == http.StatusEarlyHints
}

// standardInformationalHopByHopHeaders are the RFC 9111 §7.6.1 hop-by-hop
// headers that must never be sent on an informational response, together
// with the framing headers (Content-Length, Transfer-Encoding, Trailer),
// which are meaningless on a response that carries no body and must not
// establish framing for the final response.
var standardInformationalHopByHopHeaders = []string{
	"Connection",
	"Proxy-Connection",
	"Keep-Alive",
	"Proxy-Authenticate",
	"Proxy-Authorization",
	"Te",
	"Trailer",
	"Transfer-Encoding",
	"Upgrade",
	"Content-Length",
}

// sanitizeInformationalHeader returns an independent header map containing
// only the headers that may be forwarded with one informational response.
//
// The returned map is a fresh allocation, so observers mutating it (for
// example a Got1xxResponse hook) cannot change what the proxy forwards.
// Header values and their order are preserved as received, including
// repeated values such as multiple Link headers.
//
// Besides the standard hop-by-hop and framing headers, every header named by
// a Connection token (RFC 9111 §7.6.1) is dropped. The lookup is
// case-insensitive to stay compatible with PreventCanonicalization.
func sanitizeInformationalHeader(src http.Header) http.Header {
	dst := make(http.Header, len(src))

	connectionTokens := connectionHeaderTokens(src)
	for k, vs := range src {
		if isForbiddenInformationalHeader(k, connectionTokens) {
			continue
		}
		copied := make([]string, len(vs))
		copy(copied, vs)
		dst[k] = copied
	}
	return dst
}

func isForbiddenInformationalHeader(key string, connectionTokens map[string]struct{}) bool {
	for _, forbidden := range standardInformationalHopByHopHeaders {
		if strings.EqualFold(key, forbidden) {
			return true
		}
	}
	_, nominated := connectionTokens[strings.ToLower(key)]
	return nominated
}

// connectionHeaderTokens collects the lower-cased header names listed in any
// Connection header value. Connection itself is removed separately by the
// standard header filter.
func connectionHeaderTokens(header http.Header) map[string]struct{} {
	tokens := make(map[string]struct{})
	for key, values := range header {
		if !strings.EqualFold(key, "Connection") {
			continue
		}
		for _, value := range values {
			for token := range strings.SplitSeq(value, ",") {
				token = strings.TrimSpace(token)
				if token == "" {
					continue
				}
				tokens[strings.ToLower(token)] = struct{}{}
			}
		}
	}
	return tokens
}

// InformationalWriter receives upstream 1xx informational responses that the
// proxy decided to forward. Each implementation owns the framing of its own
// proxy path (http.ResponseWriter for plain HTTP and HTTP/2 MITM, a raw
// hijacked connection for HTTP/1 MITM).
//
// WriteInformational is called in arrival order, strictly before the final
// response is written and while the request may still be uploading its body,
// so implementations must be safe for concurrent use with request body
// handling.
type InformationalWriter interface {
	WriteInformational(code int, header http.Header) error
}

// installInformationalTrace arranges for upstream informational responses on
// req to reach sink, while preserving every other trace hook and the original
// Got1xxResponse observer. It returns the request to send through the actual
// RoundTripper, so a request filter that selected a custom RoundTripper or
// installed a trace is fully respected. Custom RoundTrippers that emit 1xx
// events the standard way, by invoking the request's Got1xxResponse hook, are
// supported without further glue.
//
// The observer is invoked exactly once per informational response with its
// own independent header copy. Returning an error rejects that response: it
// is not forwarded and, per the httptrace contract, the RoundTripper aborts
// RoundTrip with that error and the request takes its existing error path. A
// write failure on a hijacked HTTP/1 connection is returned the same way so
// it reaches the RoundTripper instead of being masked by an observer that
// returns nil.
//
// Implementation note: httptrace.WithClientTrace does not replace the trace.
// It composes the new trace with the one already on the context, and for
// Got1xxResponse the composed function returns only the OLDER trace's error,
// discarding any error from a freshly layered trace (and would also invoke an
// existing observer twice). To keep both observer rejections and sink write
// errors on the RoundTripper's error path, the Got1xxResponse hook of the
// request's existing outer trace is wrapped in place. The request keeps
// resolving to that same trace object, so the wrapped hook is the single
// function the RoundTripper calls and its error is propagated unchanged.
func installInformationalTrace(req *http.Request, sink InformationalWriter) *http.Request {
	existing := httptrace.ContextClientTrace(req.Context())

	wrapped := func(previous func(int, textproto.MIMEHeader) error) func(int, textproto.MIMEHeader) error {
		return func(code int, header textproto.MIMEHeader) error {
			// Two independent copies: the observer gets one it may mutate
			// freely; the headers actually forwarded are derived from the
			// other, so observer changes can never alter what is sent.
			observerHeader := cloneMIMEHeader(header)
			forwardHeader := sanitizeInformationalHeader(http.Header(cloneMIMEHeader(header)))

			if previous != nil {
				if err := previous(code, observerHeader); err != nil {
					return err
				}
			}
			if !isForwardableInformationalCode(code) {
				return nil
			}
			return sink.WriteInformational(code, forwardHeader)
		}
	}

	if existing == nil {
		// No prior trace: this is the sole trace on the request, so its
		// Got1xxResponse error is returned to the RoundTripper as-is.
		fresh := &httptrace.ClientTrace{Got1xxResponse: wrapped(nil)}
		return req.WithContext(httptrace.WithClientTrace(req.Context(), fresh))
	}

	// Wrap the hook on the trace object the request already carries. No new
	// WithClientTrace layer is introduced, hence no composition that would
	// swallow the sink error or double-invoke the existing observer.
	existing.Got1xxResponse = wrapped(existing.Got1xxResponse)
	return req
}

func cloneMIMEHeader(src textproto.MIMEHeader) textproto.MIMEHeader {
	dst := make(textproto.MIMEHeader, len(src))
	for k, vs := range src {
		copied := make([]string, len(vs))
		copy(copied, vs)
		dst[k] = copied
	}
	return dst
}

// prepareInformationalRoundTrip enables informational forwarding for req when
// the proxy option is on and sink is available. It returns the (possibly
// replaced) request and whether the trace hook was installed. When disabled,
// it returns the request unchanged so behavior is byte-identical to the
// previous implementation.
func (proxy *ProxyHttpServer) prepareInformationalRoundTrip(req *http.Request, sink InformationalWriter) *http.Request {
	if !proxy.ForwardInformationalResponses || sink == nil {
		return req
	}
	return installInformationalTrace(req, sink)
}

// mutexWriter serializes writes onto an underlying io.Writer. In HTTP/1 MITM
// the local 100 Continue (written from the goroutine reading the request
// body), the forwarded 102/103 header blocks and the final response head and
// body can be produced from different goroutines. Writing whole head blocks
// under one mutex guarantees the peer never observes interleaved status
// lines or header blocks, without buffering the upload or the final body.
type mutexWriter struct {
	mu sync.Mutex
	w  io.Writer
}

func (m *mutexWriter) Write(p []byte) (int, error) {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.w.Write(p)
}

// writeHTTP1Informational writes one informational response as a complete
// HTTP/1.1 message to dst. The whole message is assembled in one buffer and
// written in a single call (which the caller additionally serializes) so it
// reaches the client as one coherent head block rather than being spliced
// with another in-flight write.
func writeHTTP1Informational(dst io.Writer, code int, header http.Header) error {
	var builder strings.Builder
	fmt.Fprintf(&builder, "HTTP/1.1 %03d %s\r\n", code, http.StatusText(code))
	if err := http.Header(header).Write(&builder); err != nil {
		return err
	}
	builder.WriteString("\r\n")

	written, err := io.WriteString(dst, builder.String())
	if err != nil {
		return err
	}
	if written != builder.Len() {
		return io.ErrShortWrite
	}
	return nil
}

// http1InformationalWriter forwards informational responses onto a hijacked
// HTTP/1 MITM connection.
type http1InformationalWriter struct {
	writer *mutexWriter
}

func (w *http1InformationalWriter) WriteInformational(code int, header http.Header) error {
	return writeHTTP1Informational(w.writer, code, header)
}

// informationalEvent is one upstream 1xx response handed from the transport
// readLoop goroutine to the goroutine that owns the http.ResponseWriter.
type informationalEvent struct {
	code   int
	header http.Header
}

// responseWriterInformationalSink forwards informational responses through a
// regular http.ResponseWriter (plain HTTP proxy and HTTP/2 MITM).
//
// net/http and golang.org/x/net/http2 only allow ResponseWriter calls on the
// goroutine serving the request, while the Got1xxResponse trace hook runs on
// the RoundTripper's readLoop goroutine. Calling WriteHeader directly from
// the hook therefore races the server's own writes (e.g. the local 100
// Continue or the final finishRequest). To stay race-free, the hook only
// delivers events onto an unbuffered channel; the serving goroutine pumps
// them with deliver and performs every WriteHeader itself. The unbuffered
// channel also provides backpressure and guarantees that, once RoundTrip
// returns with the final response, every informational event has already
// been delivered.
//
// A 1xx WriteHeader does not reset the response writer's header map on either
// server, so the map is snapshotted when the sink is created and restored to
// that baseline before every informational response and before the final
// response. Headers from one 103 therefore can neither mix into the next 103
// nor linger on the 200, an error response, or a later request, and final
// headers pre-set by surrounding middleware are retained with the original
// KeepDestinationHeaders semantics.
//
// The sanitized per-response header already had hop-by-hop and
// Connection-nominated headers stripped; Content-Length, Transfer-Encoding
// and Trailer are removed defensively as well.
//
// http.ResponseWriter does not surface write errors on this interface, so
// WriteInformational reports none; the hijacked HTTP/1 path, which owns its
// writes, propagates them through the trace hook instead.
type responseWriterInformationalSink struct {
	w        http.ResponseWriter
	baseline http.Header
	events   chan informationalEvent
}

func newResponseWriterInformationalSink(w http.ResponseWriter) *responseWriterInformationalSink {
	return &responseWriterInformationalSink{
		w:        w,
		baseline: w.Header().Clone(),
		events:   make(chan informationalEvent),
	}
}

// WriteInformational is invoked from the RoundTripper readLoop goroutine. It
// merely hands the event to the serving goroutine, never touching the
// ResponseWriter itself.
func (s *responseWriterInformationalSink) WriteInformational(code int, header http.Header) error {
	s.events <- informationalEvent{code: code, header: header}
	return nil
}

// deliver writes one informational response through the ResponseWriter. It
// must run on the request's serving goroutine. The header map is cleared
// first so the informational response carries only its own headers; headers
// pre-set by surrounding middleware stay in the baseline snapshot and are
// re-established by restore before the final response.
func (s *responseWriterInformationalSink) deliver(event informationalEvent) {
	dst := s.w.Header()
	for k := range dst {
		delete(dst, k)
	}
	for k, vs := range event.header {
		copied := make([]string, len(vs))
		copy(copied, vs)
		dst[k] = copied
	}
	dst.Del("Content-Length")
	dst.Del("Transfer-Encoding")
	dst.Del("Trailer")
	s.w.WriteHeader(event.code)
}

// resetToBaseline replaces the whole content of the response writer header
// map with the snapshot taken before the first informational response.
func (s *responseWriterInformationalSink) resetToBaseline() {
	dst := s.w.Header()
	for k := range dst {
		delete(dst, k)
	}
	for k, vs := range s.baseline {
		copied := make([]string, len(vs))
		copy(copied, vs)
		dst[k] = copied
	}
}

// restore returns the response writer header map to its pre-informational
// state so the final response header handling runs as with the feature off.
func (s *responseWriterInformationalSink) restore() {
	s.resetToBaseline()
}

// pumpRoundTrip runs roundTrip on a worker goroutine while the calling
// (request-serving) goroutine forwards every informational event to the
// ResponseWriter itself. This keeps every ResponseWriter call on the single
// goroutine the HTTP server permits, even though the RoundTripper's trace
// hook fires on its own readLoop goroutine.
//
// The events channel is unbuffered: a hook cannot complete (and therefore
// RoundTrip cannot return) until its event has been handed to this
// goroutine, so by the time the roundTrip result arrives every informational
// response has already been written and none can be lost or reordered.
func (s *responseWriterInformationalSink) pumpRoundTrip(roundTrip func() (*http.Response, error)) (*http.Response, error) {
	type roundTripResult struct {
		resp *http.Response
		err  error
	}
	done := make(chan roundTripResult, 1)
	go func() {
		resp, err := roundTrip()
		done <- roundTripResult{resp: resp, err: err}
	}()
	for {
		select {
		case event := <-s.events:
			s.deliver(event)
		case result := <-done:
			return result.resp, result.err
		}
	}
}
