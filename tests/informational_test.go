package goproxy_test

// End-to-end checks for ProxyHttpServer.ForwardInformationalResponses.
//
// Every network hop is built from net.Pipe connections (the sandbox these
// tests run in forbids real port binding) and all ordering is driven by
// channels: there are no sleeps. The browser side speaks the wire protocol
// directly so the tests can assert the exact bytes/frames the proxy emits.

import (
	"bufio"
	"bytes"
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"errors"
	"fmt"
	"io"
	"math/big"
	"net"
	"net/http"
	"net/http/httptrace"
	"net/textproto"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/elazarl/goproxy"
	"golang.org/x/net/http2"
	"golang.org/x/net/http2/hpack"
)

const testDeadline = 30 * time.Second

// pipeAddr is a dummy net.Addr for in-memory listeners.
type pipeAddr struct{}

func (pipeAddr) Network() string { return "pipe" }
func (pipeAddr) String() string  { return "pipe" }

// pipeListener hands out net.Pipe server ends through Accept, while Dial
// returns the matching client end. A buffered channel lets Dial complete
// without waiting for an Accept goroutine.
type pipeListener struct {
	ch         chan net.Conn
	closed     chan struct{}
	once       sync.Once
	writeFault <-chan struct{}
}

func newPipeListener() *pipeListener {
	return &pipeListener{ch: make(chan net.Conn, 16), closed: make(chan struct{})}
}

// withWriteFault makes every server-end connection fail Write once fault is
// closed, while reads keep working until the underlying conn is closed. It is
// used to deterministically simulate a downstream write failure without
// depending on scheduling.
func (l *pipeListener) withWriteFault(fault <-chan struct{}) *pipeListener {
	l.writeFault = fault
	return l
}

func (l *pipeListener) Accept() (net.Conn, error) {
	select {
	case c := <-l.ch:
		if l.writeFault != nil {
			wc := &writeFaultConn{Conn: c, fault: l.writeFault}
			// A write already blocked on the pipe when fault fires cannot
			// re-check the fault itself, so close the underlying connection
			// to unblock it with a real error.
			go func() {
				select {
				case <-l.writeFault:
					_ = c.Close()
				case <-l.closed:
				}
			}()
			return wc, nil
		}
		return c, nil
	case <-l.closed:
		return nil, net.ErrClosed
	}
}

func (l *pipeListener) Close() error {
	l.once.Do(func() { close(l.closed) })
	return nil
}

func (l *pipeListener) Addr() net.Addr { return pipeAddr{} }

// dial is a DialContext-compatible function returning the client end of a
// fresh net.Pipe, whose server end is queued for Accept.
func (l *pipeListener) dial(_ context.Context, _, _ string) (net.Conn, error) {
	client, server := net.Pipe()
	_ = client.SetDeadline(time.Now().Add(testDeadline))
	_ = server.SetDeadline(time.Now().Add(testDeadline))
	select {
	case l.ch <- server:
	case <-l.closed:
		_ = client.Close()
		_ = server.Close()
		return nil, net.ErrClosed
	}
	return client, nil
}

// writeFaultConn fails writes after the fault channel closes, leaving reads
// and the underlying connection untouched.
type writeFaultConn struct {
	net.Conn
	fault <-chan struct{}
}

func (c *writeFaultConn) Write(p []byte) (int, error) {
	select {
	case <-c.fault:
		return 0, errors.New("simulated downstream write failure")
	default:
	}
	return c.Conn.Write(p)
}

// testCertificate builds a self-signed leaf certificate for example.test.
func testCertificate(t *testing.T) tls.Certificate {
	t.Helper()
	key, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatalf("generate key: %v", err)
	}
	template := &x509.Certificate{
		SerialNumber: big.NewInt(1),
		Subject:      pkix.Name{CommonName: "example.test"},
		NotBefore:    time.Now().Add(-time.Hour),
		NotAfter:     time.Now().Add(time.Hour),
		DNSNames:     []string{"example.test"},
		KeyUsage:     x509.KeyUsageDigitalSignature | x509.KeyUsageCertSign,
	}
	der, err := x509.CreateCertificate(rand.Reader, template, template, &key.PublicKey, key)
	if err != nil {
		t.Fatalf("create certificate: %v", err)
	}
	return tls.Certificate{Certificate: [][]byte{der}, PrivateKey: key}
}

// mitmClientTLS builds the browser-side TLS config, trusting the proxy MITM CA.
func mitmClientTLS(t *testing.T, nextProtos []string) *tls.Config {
	t.Helper()
	pool := x509.NewCertPool()
	if !pool.AppendCertsFromPEM(goproxy.CA_CERT) {
		t.Fatal("cannot append goproxy CA certificate")
	}
	return &tls.Config{RootCAs: pool, ServerName: "example.test", NextProtos: nextProtos}
}

// connectThroughProxy writes a CONNECT request over rawConn and waits for the
// proxy's 200 tunnel confirmation.
func connectThroughProxy(t *testing.T, rawConn net.Conn, host string) {
	t.Helper()
	fmt.Fprintf(rawConn, "CONNECT %s HTTP/1.1\r\nHost: %s\r\n\r\n", host, host)
	resp, err := http.ReadResponse(bufio.NewReader(rawConn), &http.Request{Method: http.MethodConnect})
	if err != nil {
		t.Fatalf("reading CONNECT response: %v", err)
	}
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("CONNECT status = %d, want 200", resp.StatusCode)
	}
}

// recordedResponse is one parsed response from the browser-side reader.
type recordedResponse struct {
	statusCode int
	header     http.Header
	body       []byte
	raw        []byte
}

// readHTTP1Responses parses every complete HTTP/1 response (1xx and final)
// available on conn until a final response is read. A TeeReader captures the
// exact wire bytes (including the final body) while a single buffered reader
// drives parsing, so bytes already buffered are never lost.
func readHTTP1Responses(t *testing.T, conn net.Conn, req *http.Request) []recordedResponse {
	t.Helper()
	var wire bytes.Buffer
	br := bufio.NewReader(io.TeeReader(conn, &wire))
	var recorded []recordedResponse
	for {
		mark := wire.Len()
		resp, err := http.ReadResponse(br, req)
		if err != nil {
			t.Fatalf("parsing response: %v (wire so far: %q)", err, strings.ReplaceAll(wire.String(), "\r\n", " | "))
		}
		entry := recordedResponse{statusCode: resp.StatusCode, header: resp.Header.Clone()}
		if resp.Body != nil && resp.Body != http.NoBody {
			body, err := io.ReadAll(resp.Body)
			if err != nil {
				t.Fatalf("reading response body: %v", err)
			}
			entry.body = body
		}
		entry.raw = append([]byte(nil), wire.Bytes()[mark:]...)
		recorded = append(recorded, entry)
		if resp.StatusCode >= 200 {
			return recorded
		}
	}
}

// readUntil reads from br up to and including delim, buffering only this head.
func readUntil(br *bufio.Reader, delim []byte) ([]byte, error) {
	var out bytes.Buffer
	for {
		line, err := br.ReadString('\n')
		out.WriteString(line)
		if err != nil {
			return out.Bytes(), err
		}
		if bytes.HasSuffix(out.Bytes(), delim) {
			return out.Bytes(), nil
		}
	}
}

// readOneResponse reads a single complete response head (1xx or final) from br.
func readOneResponse(t *testing.T, br *bufio.Reader) *http.Response {
	t.Helper()
	head, err := readUntil(br, []byte("\r\n\r\n"))
	if err != nil {
		t.Fatalf("reading response head: %v", err)
	}
	resp, err := http.ReadResponse(bufio.NewReader(bytes.NewReader(head)), mustProxiedRequest(t))
	if err != nil {
		t.Fatalf("parsing response: %v", err)
	}
	return resp
}

// assertNoInformationalLeak fails if hint-only headers appear elsewhere.
func assertNoInformationalLeak(t *testing.T, where string, h http.Header) {
	t.Helper()
	for _, key := range []string{"Link", "X-Nominated", "X-Evil"} {
		if values := h.Values(key); len(values) != 0 {
			t.Errorf("%s: informational header %s leaked: %v", where, key, values)
		}
	}
}

// assertFramingHeadersStripped fails when a forwarded informational block
// still carries hop-by-hop, Connection-nominated or framing headers.
func assertFramingHeadersStripped(t *testing.T, where string, h http.Header) {
	t.Helper()
	for _, key := range []string{
		"Connection", "Proxy-Connection", "Keep-Alive", "Proxy-Authenticate",
		"Proxy-Authorization", "Te", "Trailer", "Transfer-Encoding",
		"Upgrade", "Content-Length", "X-Nominated",
	} {
		if values := h.Values(key); len(values) != 0 {
			t.Errorf("%s: forbidden header %s present: %v", where, key, values)
		}
	}
}

// newH1Proxy builds a proxy whose default transport dials the in-memory
// upstream listener. TLS verification is disabled for the self-signed test
// certs, and ExpectContinueTimeout is positive so Expect: 100-continue
// uploads actually wait for the upstream's 100 Continue.
func newH1Proxy(listener *pipeListener) *goproxy.ProxyHttpServer {
	proxy := goproxy.NewProxyHttpServer()
	proxy.Tr = &http.Transport{
		DialContext:           listener.dial,
		TLSClientConfig:       &tls.Config{InsecureSkipVerify: true},
		ExpectContinueTimeout: testDeadline,
	}
	return proxy
}

// upstreamScript is a scripted upstream conversation. It runs in its own
// goroutine, so it returns errors instead of calling t.Fatal/t.Errorf.
type upstreamScript func(conn net.Conn, br *bufio.Reader) error

// serveH1Upstream accepts one connection and drives it with script, returning
// a channel that carries the script error and is closed when it finishes.
func serveH1Upstream(listener *pipeListener, script upstreamScript) <-chan error {
	errCh := make(chan error, 1)
	go func() {
		defer close(errCh)
		conn, err := listener.Accept()
		if err != nil {
			return
		}
		defer conn.Close()
		if err := script(conn, bufio.NewReader(conn)); err != nil {
			errCh <- err
		}
	}()
	return errCh
}

// serveH1MITMUpstream accepts one connection, completes the TLS handshake the
// MITM transport initiates, then runs script over decrypted HTTP/1.
func serveH1MITMUpstream(t *testing.T, listener *pipeListener, script upstreamScript) <-chan error {
	errCh := make(chan error, 1)
	go func() {
		defer close(errCh)
		raw, err := listener.Accept()
		if err != nil {
			return
		}
		// Closing the raw pipe directly (instead of tlsConn.Close) avoids the
		// TLS close_notify round-trip, which cannot complete on net.Pipe and
		// would stall teardown for the TLS timeout.
		defer raw.Close()
		tlsConn := tls.Server(raw, &tls.Config{
			Certificates: []tls.Certificate{testCertificate(t)},
			NextProtos:   []string{"http/1.1"},
		})
		if err := tlsConn.HandshakeContext(context.Background()); err != nil {
			return
		}
		if err := script(tlsConn, bufio.NewReader(tlsConn)); err != nil {
			errCh <- err
		}
	}()
	return errCh
}

// readRequestOrError reads one upstream request for use inside a script.
func readRequestOrError(br *bufio.Reader) (*http.Request, error) {
	return http.ReadRequest(br)
}

// startProxyServer serves proxy over an in-memory listener.
func startProxyServer(t *testing.T, proxy *goproxy.ProxyHttpServer) (*pipeListener, func()) {
	t.Helper()
	return startProxyServerAt(t, proxy, newPipeListener())
}

// startProxyServerAt serves proxy over a caller-provided listener, allowing
// the test to pre-arm connection-level faults before any dial happens.
func startProxyServerAt(t *testing.T, proxy *goproxy.ProxyHttpServer, listener *pipeListener) (*pipeListener, func()) {
	t.Helper()
	srv := &http.Server{Handler: proxy}
	go func() { _ = srv.Serve(listener) }()
	return listener, func() {
		_ = srv.Close()
		listener.Close()
	}
}

// browserDial returns a fresh browser-to-proxy pipe connection.
func browserDial(t *testing.T, listener *pipeListener) net.Conn {
	t.Helper()
	conn, err := listener.dial(context.Background(), "tcp", "proxy:8080")
	if err != nil {
		t.Fatalf("browser dial: %v", err)
	}
	return conn
}

// tlsUpstreamDialer returns a DialTLSContext function connecting to an
// in-memory TLS upstream negotiating nextProtos.
func tlsUpstreamDialer(listener *pipeListener, nextProtos []string) func(context.Context, string, string) (net.Conn, error) {
	return func(ctx context.Context, _, _ string) (net.Conn, error) {
		raw, err := listener.dial(ctx, "tcp", "example.test:443")
		if err != nil {
			return nil, err
		}
		tlsConn := tls.Client(raw, &tls.Config{
			InsecureSkipVerify: true,
			ServerName:         "example.test",
			NextProtos:         nextProtos,
		})
		if err := tlsConn.HandshakeContext(ctx); err != nil {
			_ = raw.Close()
			return nil, err
		}
		return tlsConn, nil
	}
}

// writeHint writes one informational/final response with the given headers.
func writeHint(conn io.Writer, code int, header http.Header) error {
	var builder strings.Builder
	fmt.Fprintf(&builder, "HTTP/1.1 %03d %s\r\n", code, http.StatusText(code))
	if err := header.Write(&builder); err != nil {
		return err
	}
	builder.WriteString("\r\n")
	_, err := io.WriteString(conn, builder.String())
	return err
}

// hintHeader builds headers for a scripted hint, including hop-by-hop,
// Connection-nominated and framing headers that must be stripped downstream.
func hintHeader(links ...string) http.Header {
	h := http.Header{}
	h["Link"] = append([]string(nil), links...)
	h.Set("Connection", "X-Nominated")
	h.Set("X-Nominated", "drop-me")
	h.Set("Keep-Alive", "timeout=5")
	h.Set("Proxy-Authenticate", "Basic")
	h.Set("Te", "trailers")
	h.Set("Trailer", "X-Trailer")
	h.Set("Transfer-Encoding", "chunked")
	h.Set("Content-Length", "7")
	h.Set("Upgrade", "h2c")
	return h
}

// h2Upstream serves HTTP/2 over queued connections using serverTLS.
func h2Upstream(listener *pipeListener, serverTLS *tls.Config, handler http.HandlerFunc) {
	go func() {
		for {
			raw, err := listener.Accept()
			if err != nil {
				return
			}
			tlsConn := tls.Server(raw, serverTLS)
			go func(conn net.Conn) {
				defer conn.Close()
				if err := tlsConn.HandshakeContext(context.Background()); err != nil {
					return
				}
				srv := http2.Server{}
				srv.ServeConn(conn, &http2.ServeConnOpts{Handler: handler})
			}(tlsConn)
		}
	}()
}

// mustProxiedRequest builds a request template for http.ReadResponse.
func mustProxiedRequest(t *testing.T) *http.Request {
	t.Helper()
	req, err := http.NewRequest(http.MethodGet, "http://example.test/", nil)
	if err != nil {
		t.Fatal(err)
	}
	return req
}

// h2FieldValues returns the values of a named (lower-case) h2 header field.
func h2FieldValues(fields []hpack.HeaderField, name string) []string {
	var out []string
	for _, f := range fields {
		if !f.IsPseudo() && f.Name == name {
			out = append(out, f.Value)
		}
	}
	return out
}

// recordingConn tees every byte read off the underlying connection into a
// buffer, capturing the actual HTTP/2 wire received from the proxy.
type recordingConn struct {
	net.Conn
	wire *bytes.Buffer
}

func (c *recordingConn) Read(p []byte) (int, error) {
	n, err := c.Conn.Read(p)
	if n > 0 {
		c.wire.Write(p[:n])
	}
	return n, err
}

// wireResponse is the decoded HEADERS/DATA content of one recorded wire.
type wireResponse struct {
	status int
	fields []hpack.HeaderField
}

// decodeWireResponse parses captured HTTP/2 wire bytes and returns every
// HEADERS frame (in wire order) plus the concatenated DATA payload.
func decodeWireResponse(t *testing.T, wire []byte) ([]wireResponse, []byte) {
	t.Helper()
	var headers []wireResponse
	var data bytes.Buffer
	framer := http2.NewFramer(io.Discard, bytes.NewReader(wire))
	framer.ReadMetaHeaders = hpack.NewDecoder(4096, nil)
	for {
		frame, err := framer.ReadFrame()
		if err != nil {
			if errors.Is(err, io.EOF) {
				return headers, data.Bytes()
			}
			t.Fatalf("parsing recorded wire frame: %v", err)
		}
		switch f := frame.(type) {
		case *http2.MetaHeadersFrame:
			status := 0
			fmt.Sscanf(f.PseudoValue("status"), "%d", &status)
			headers = append(headers, wireResponse{
				status: status,
				fields: append([]hpack.HeaderField(nil), f.Fields...),
			})
		case *http2.DataFrame:
			data.Write(f.Data())
		}
	}
}

// TestInformationalPlainHTTPTwoHints drives the plain HTTP proxy path against
// a scripted upstream that emits two distinct 103 responses, each with its own
// Link values and a full set of headers that must be stripped, followed by a
// normal 200 body. The browser side parses the exact wire bytes.
func TestInformationalPlainHTTPTwoHints(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.ForwardInformationalResponses = true

	var responseFilters atomic.Int32
	proxy.OnResponse().DoFunc(func(resp *http.Response, ctx *goproxy.ProxyCtx) *http.Response {
		responseFilters.Add(1)
		return resp
	})

	upstreamErr := serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		_ = req.Body.Close()
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</a.css>; rel=preload", "</a2.css>; rel=preload")); err != nil {
			return err
		}
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</b.js>; rel=preload")); err != nil {
			return err
		}
		finalHeader := http.Header{}
		finalHeader.Set("Content-Type", "text/plain")
		finalHeader.Set("Content-Length", "2")
		finalHeader.Set("X-Final", "yes")
		if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
			return err
		}
		_, err = io.WriteString(conn, "42")
		return err
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()
	browser := browserDial(t, browserListener)
	defer browser.Close()
	fmt.Fprint(browser, "GET http://example.test/page HTTP/1.1\r\nHost: example.test\r\n\r\n")

	recorded := readHTTP1Responses(t, browser, mustProxiedRequest(t))
	if err := <-upstreamErr; err != nil {
		t.Fatalf("upstream script: %v", err)
	}
	if len(recorded) != 3 {
		t.Fatalf("response count = %d, want 3 (two 103 + final)", len(recorded))
	}

	first, second, final := recorded[0], recorded[1], recorded[2]
	if first.statusCode != 103 || second.statusCode != 103 || final.statusCode != 200 {
		t.Fatalf("status codes = %d, %d, %d", first.statusCode, second.statusCode, final.statusCode)
	}
	if got := first.header.Values("Link"); len(got) != 2 || got[0] != "</a.css>; rel=preload" || got[1] != "</a2.css>; rel=preload" {
		t.Fatalf("first hint Link values/order = %v", got)
	}
	if got := second.header.Values("Link"); len(got) != 1 || got[0] != "</b.js>; rel=preload" {
		t.Fatalf("second hint Link = %v", got)
	}
	assertFramingHeadersStripped(t, "first hint", first.header)
	assertFramingHeadersStripped(t, "second hint", second.header)
	if !bytes.HasPrefix(first.raw, []byte("HTTP/1.1 103 Early Hints\r\n")) {
		t.Fatalf("first hint wire block malformed: %q", strings.ReplaceAll(string(first.raw), "\r\n", " | "))
	}
	if string(final.body) != "42" {
		t.Fatalf("final body = %q, want 42", string(final.body))
	}
	if final.header.Get("X-Final") != "yes" {
		t.Fatalf("final X-Final = %q", final.header.Get("X-Final"))
	}
	assertNoInformationalLeak(t, "final response", final.header)
	if responseFilters.Load() != 1 {
		t.Fatalf("OnResponse invoked %d times, want exactly 1", responseFilters.Load())
	}
}

// TestInformationalPlainHTTPGatedTiming holds the upstream at the first 103
// until the browser has read that complete informational response, and only
// then releases the final response.
func TestInformationalPlainHTTPGatedTiming(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.ForwardInformationalResponses = true

	hintWritten := make(chan struct{})
	allowFinal := make(chan struct{})

	upstreamErr := serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		_ = req.Body.Close()
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</gated.css>; rel=preload")); err != nil {
			return err
		}
		close(hintWritten)
		<-allowFinal
		finalHeader := http.Header{}
		finalHeader.Set("Content-Length", "2")
		finalHeader.Set("Content-Type", "text/plain")
		if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
			return err
		}
		_, err = io.WriteString(conn, "ok")
		return err
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()
	browser := browserDial(t, browserListener)
	defer browser.Close()
	fmt.Fprint(browser, "GET http://example.test/gated HTTP/1.1\r\nHost: example.test\r\n\r\n")

	browserReader := bufio.NewReader(browser)

	// The complete 103 must be readable while the final response is withheld.
	hint := readOneResponse(t, browserReader)
	if hint.StatusCode != http.StatusEarlyHints {
		t.Fatalf("hint status = %d, want 103", hint.StatusCode)
	}
	if got := hint.Header.Values("Link"); len(got) != 1 || got[0] != "</gated.css>; rel=preload" {
		t.Fatalf("gated hint Link = %v", got)
	}
	assertFramingHeadersStripped(t, "gated hint", hint.Header)

	select {
	case <-hintWritten:
	case <-time.After(testDeadline):
		t.Fatal("upstream never confirmed the hint write")
	}

	close(allowFinal)
	final, err := http.ReadResponse(browserReader, mustProxiedRequest(t))
	if err != nil {
		t.Fatalf("reading final response: %v", err)
	}
	body, _ := io.ReadAll(final.Body)
	if final.StatusCode != http.StatusOK || string(body) != "ok" {
		t.Fatalf("final = %d %q", final.StatusCode, string(body))
	}
	assertNoInformationalLeak(t, "gated final response", final.Header)
	if err := <-upstreamErr; err != nil {
		t.Fatalf("upstream script: %v", err)
	}
}

// TestInformationalPlainHTTPStalledAfterHint covers an upstream that stops
// after a 102 forever: the browser still reads the complete informational
// response before the chain is torn down.
func TestInformationalPlainHTTPStalledAfterHint(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.ForwardInformationalResponses = true

	serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		_ = req.Body.Close()
		if err := writeHint(conn, http.StatusProcessing, hintHeader("</processing.css>; rel=preload")); err != nil {
			return err
		}
		_, _ = io.Copy(io.Discard, conn) // stall until cleanup closes the pipe
		return nil
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()
	browser := browserDial(t, browserListener)
	defer browser.Close()
	fmt.Fprint(browser, "GET http://example.test/stall HTTP/1.1\r\nHost: example.test\r\n\r\n")

	hint := readOneResponse(t, bufio.NewReader(browser))
	if hint.StatusCode != http.StatusProcessing {
		t.Fatalf("status = %d, want 102", hint.StatusCode)
	}
	if got := hint.Header.Values("Link"); len(got) != 1 || got[0] != "</processing.css>; rel=preload" {
		t.Fatalf("102 Link = %v", got)
	}
}

// TestInformationalPlainHTTPExpectUpload verifies that a 103 emitted while an
// Expect: 100-continue upload is gated is forwarded immediately, exactly one
// local 100 Continue is sent, and the body arrives intact with coherent,
// non-interleaved framing.
func TestInformationalPlainHTTPExpectUpload(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.ForwardInformationalResponses = true

	const payload = "upload-payload-12345"
	bodyReceived := make(chan string, 1)

	upstreamErr := serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</preload.css>; rel=preload")); err != nil {
			return err
		}
		if _, err := io.WriteString(conn, "HTTP/1.1 100 Continue\r\n\r\n"); err != nil {
			return err
		}
		body, err := io.ReadAll(req.Body)
		if err != nil {
			return err
		}
		bodyReceived <- string(body)
		finalHeader := http.Header{}
		finalHeader.Set("Content-Length", "2")
		if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
			return err
		}
		_, err = io.WriteString(conn, "ok")
		return err
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()
	browser := browserDial(t, browserListener)
	defer browser.Close()
	fmt.Fprintf(browser,
		"POST http://example.test/upload HTTP/1.1\r\nHost: example.test\r\n"+
			"Expect: 100-continue\r\nContent-Length: %d\r\n\r\n", len(payload))

	browserReader := bufio.NewReader(browser)

	// First block must be the complete forwarded 103, while the upload is
	// still gated by Expect.
	hint := readOneResponse(t, browserReader)
	if hint.StatusCode != http.StatusEarlyHints {
		t.Fatalf("first block status = %d, want 103", hint.StatusCode)
	}
	assertFramingHeadersStripped(t, "upload hint", hint.Header)

	// Then exactly one local 100 Continue authorizing the body.
	continueResp := readOneResponse(t, browserReader)
	if continueResp.StatusCode != http.StatusContinue {
		t.Fatalf("second block status = %d, want 100 Continue", continueResp.StatusCode)
	}

	// Now the browser sends the request body.
	if _, err := io.WriteString(browser, payload); err != nil {
		t.Fatalf("writing upload body: %v", err)
	}
	select {
	case got := <-bodyReceived:
		if got != payload {
			t.Fatalf("upstream body = %q, want %q", got, payload)
		}
	case <-time.After(testDeadline):
		t.Fatal("upstream never received the upload body")
	}

	final, err := http.ReadResponse(browserReader, mustProxiedRequest(t))
	if err != nil {
		t.Fatalf("reading upload final response: %v", err)
	}
	if final.StatusCode != http.StatusOK {
		t.Fatalf("final status = %d", final.StatusCode)
	}
	body, _ := io.ReadAll(final.Body)
	if string(body) != "ok" {
		t.Fatalf("final body = %q", string(body))
	}
	assertNoInformationalLeak(t, "upload final response", final.Header)
	if err := <-upstreamErr; err != nil {
		t.Fatalf("upstream script: %v", err)
	}
}

// TestInformationalPlainHTTPTraceRejectAndIsolation installs a trace whose
// Got1xxResponse mutates its own header copy and rejects the second 103. The
// mutation must not affect forwarded headers, and the rejection must suppress
// that hint and end the request on the normal RoundTrip error path.
func TestInformationalPlainHTTPTraceRejectAndIsolation(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.ForwardInformationalResponses = true

	rejectErr := errors.New("observer rejected the second hint")
	var hookCalls atomic.Int32

	proxy.OnRequest().DoFunc(func(req *http.Request, ctx *goproxy.ProxyCtx) (*http.Request, *http.Response) {
		trace := &httptrace.ClientTrace{
			Got1xxResponse: func(code int, header textproto.MIMEHeader) error {
				hookCalls.Add(1)
				header.Set("Link", "MUTATED-BY-OBSERVER")
				header.Set("X-Evil", "observer-only")
				if code == http.StatusEarlyHints && hookCalls.Load() == 2 {
					return rejectErr
				}
				return nil
			},
		}
		return req.WithContext(httptrace.WithClientTrace(req.Context(), trace)), nil
	})

	serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		_ = req.Body.Close()
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</keep.css>; rel=preload")); err != nil {
			return err
		}
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</rejected.js>; rel=preload")); err != nil {
			return err
		}
		_, _ = io.Copy(io.Discard, conn) // transport aborts; drain until close
		return nil
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()
	browser := browserDial(t, browserListener)
	defer browser.Close()
	fmt.Fprint(browser, "GET http://example.test/reject HTTP/1.1\r\nHost: example.test\r\n\r\n")

	browserReader := bufio.NewReader(browser)
	hint := readOneResponse(t, browserReader)
	if hint.StatusCode != http.StatusEarlyHints {
		t.Fatalf("first hint status = %d", hint.StatusCode)
	}
	if got := hint.Header.Values("Link"); len(got) != 1 || got[0] != "</keep.css>; rel=preload" {
		t.Fatalf("first hint Link mutated or wrong: %v", got)
	}
	if hint.Header.Get("X-Evil") != "" {
		t.Fatalf("observer-only header leaked into forwarded hint: %v", hint.Header)
	}

	final, err := http.ReadResponse(browserReader, mustProxiedRequest(t))
	if err != nil {
		t.Fatalf("reading error response: %v", err)
	}
	if final.StatusCode != http.StatusInternalServerError {
		t.Fatalf("rejection final status = %d, want 500", final.StatusCode)
	}
	if hookCalls.Load() != 2 {
		t.Fatalf("Got1xxResponse called %d times, want 2", hookCalls.Load())
	}
	assertNoInformationalLeak(t, "error response", final.Header)
}

// eventRoundTripper is a custom RoundTripper that emits an informational
// response through the request's Got1xxResponse trace hook (the standard
// httptrace convention), recording whatever error the hook returns.
type eventRoundTripper struct {
	hintCode int
	hint     textproto.MIMEHeader
	started  chan struct{}
	emit     chan struct{}
	hookErr  chan error
}

func (rt *eventRoundTripper) RoundTrip(req *http.Request, ctx *goproxy.ProxyCtx) (*http.Response, error) {
	trace := httptrace.ContextClientTrace(req.Context())
	if trace == nil || trace.Got1xxResponse == nil {
		return nil, errors.New("no Got1xxResponse hook on request")
	}
	close(rt.started)
	<-rt.emit
	err := trace.Got1xxResponse(rt.hintCode, rt.hint)
	rt.hookErr <- err
	if err != nil {
		return nil, err
	}
	return nil, errors.New("eventRoundTripper: test stub has no final response")
}

// TestInformationalMitmH1DownstreamWriteFailure deterministically fails the
// hijacked HTTP/1 MITM connection while the proxy writes a forwarded 103 and
// confirms the write error propagates back through the trace hook to the
// custom RoundTripper, even though the installed observer always returns nil.
func TestInformationalMitmH1DownstreamWriteFailure(t *testing.T) {
	fault := make(chan struct{})
	browserListener := newPipeListener().withWriteFault(fault)

	proxy := goproxy.NewProxyHttpServer()
	proxy.ForwardInformationalResponses = true
	proxy.OnRequest().HandleConnect(goproxy.AlwaysMitm)

	rt := &eventRoundTripper{
		hintCode: http.StatusEarlyHints,
		hint:     textproto.MIMEHeader{"Link": []string{"</fail.css>; rel=preload"}},
		started:  make(chan struct{}),
		emit:     make(chan struct{}),
		hookErr:  make(chan error, 1),
	}
	emit := rt.emit
	proxy.OnRequest().DoFunc(func(req *http.Request, ctx *goproxy.ProxyCtx) (*http.Request, *http.Response) {
		ctx.RoundTripper = goproxy.RoundTripperFunc(rt.RoundTrip)
		// Observer always returns nil; it must not mask the sink's error.
		trace := &httptrace.ClientTrace{Got1xxResponse: func(int, textproto.MIMEHeader) error { return nil }}
		return req.WithContext(httptrace.WithClientTrace(req.Context(), trace)), nil
	})

	_, cleanup := startProxyServerAt(t, proxy, browserListener)
	defer cleanup()
	raw := browserDial(t, browserListener)
	defer raw.Close()

	connectThroughProxy(t, raw, "example.test:443")
	tlsConn := tls.Client(raw, mitmClientTLS(t, []string{"http/1.1"}))
	if err := tlsConn.HandshakeContext(context.Background()); err != nil {
		t.Fatalf("MITM TLS handshake: %v", err)
	}
	if _, err := fmt.Fprintf(tlsConn, "GET /page HTTP/1.1\r\nHost: example.test\r\nConnection: close\r\n\r\n"); err != nil {
		t.Fatalf("inner request write: %v", err)
	}

	// Wait until the request has reached the custom RoundTripper, then break
	// downstream writes before allowing the hint to be forwarded.
	select {
	case <-rt.started:
	case <-time.After(testDeadline):
		t.Fatal("custom RoundTripper was never invoked")
	}
	close(fault)
	close(emit)

	select {
	case err := <-rt.hookErr:
		if err == nil {
			t.Fatal("downstream write failure was swallowed by the trace hook")
		}
	case <-time.After(testDeadline):
		t.Fatal("custom RoundTripper never observed the forwarded hint")
	}
}

// TestInformationalMitmH1WireData runs the full CONNECT -> TLS MITM -> HTTP/1
// path and asserts the exact downstream wire: two distinct informational
// blocks, correct status lines, stripped headers, no mixing, clean final.
func TestInformationalMitmH1WireData(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.AllowHTTP2 = false
	proxy.ForwardInformationalResponses = true
	proxy.OnRequest().HandleConnect(goproxy.AlwaysMitm)

	upstreamErr := serveH1MITMUpstream(t, upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		_ = req.Body.Close()
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</m1.css>; rel=preload")); err != nil {
			return err
		}
		if err := writeHint(conn, http.StatusProcessing, hintHeader("</m2.css>; rel=preload")); err != nil {
			return err
		}
		finalHeader := http.Header{}
		finalHeader.Set("Content-Length", "4")
		finalHeader.Set("Content-Type", "text/plain")
		finalHeader.Set("X-Final", "mitm")
		if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
			return err
		}
		_, err = io.WriteString(conn, "body")
		return err
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()
	raw := browserDial(t, browserListener)
	defer raw.Close()
	connectThroughProxy(t, raw, "example.test:443")

	tlsConn := tls.Client(raw, mitmClientTLS(t, []string{"http/1.1"}))
	if err := tlsConn.HandshakeContext(context.Background()); err != nil {
		t.Fatalf("browser MITM handshake: %v", err)
	}
	fmt.Fprintf(tlsConn, "GET /mitm HTTP/1.1\r\nHost: example.test\r\nConnection: close\r\n\r\n")

	recorded := readHTTP1Responses(t, tlsConn, mustProxiedRequest(t))
	if err := <-upstreamErr; err != nil {
		t.Fatalf("upstream script: %v", err)
	}
	if len(recorded) != 3 {
		t.Fatalf("MITM h1 response count = %d, want 3", len(recorded))
	}
	hint1, hint2, final := recorded[0], recorded[1], recorded[2]
	if hint1.statusCode != 103 || hint2.statusCode != 102 {
		t.Fatalf("MITM hint statuses = %d, %d", hint1.statusCode, hint2.statusCode)
	}
	if got := hint1.header.Values("Link"); len(got) != 1 || got[0] != "</m1.css>; rel=preload" {
		t.Fatalf("MITM hint1 Link = %v", got)
	}
	if got := hint2.header.Values("Link"); len(got) != 1 || got[0] != "</m2.css>; rel=preload" {
		t.Fatalf("MITM hint2 Link = %v", got)
	}
	assertFramingHeadersStripped(t, "MITM hint1", hint1.header)
	assertFramingHeadersStripped(t, "MITM hint2", hint2.header)
	if !bytes.HasPrefix(hint1.raw, []byte("HTTP/1.1 103 Early Hints\r\n")) {
		t.Fatalf("MITM hint1 bad status line: %q", strings.ReplaceAll(string(hint1.raw), "\r\n", " | "))
	}
	if !bytes.HasPrefix(hint2.raw, []byte("HTTP/1.1 102 Processing\r\n")) {
		t.Fatalf("MITM hint2 bad status line: %q", strings.ReplaceAll(string(hint2.raw), "\r\n", " | "))
	}
	if final.statusCode != 200 || string(final.body) != "body" || final.header.Get("X-Final") != "mitm" {
		t.Fatalf("MITM final = %d body=%q xfinal=%q", final.statusCode, string(final.body), final.header.Get("X-Final"))
	}
	assertNoInformationalLeak(t, "MITM final response", final.header)
}

// TestInformationalMitmH1ExpectUpload exercises concurrent local 100 Continue
// (request-body reader goroutine) and a forwarded 103 (response goroutine):
// the blocks must arrive whole and in a valid order.
func TestInformationalMitmH1ExpectUpload(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.AllowHTTP2 = false
	proxy.ForwardInformationalResponses = true
	proxy.OnRequest().HandleConnect(goproxy.AlwaysMitm)

	const payload = "mitm-upload-body-67890"
	bodyGot := make(chan string, 1)

	upstreamErr := serveH1MITMUpstream(t, upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</e.css>; rel=preload")); err != nil {
			return err
		}
		if _, err := io.WriteString(conn, "HTTP/1.1 100 Continue\r\n\r\n"); err != nil {
			return err
		}
		body, err := io.ReadAll(req.Body)
		if err != nil {
			return err
		}
		bodyGot <- string(body)
		finalHeader := http.Header{}
		finalHeader.Set("Content-Length", "2")
		if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
			return err
		}
		_, err = io.WriteString(conn, "ok")
		return err
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()
	raw := browserDial(t, browserListener)
	defer raw.Close()
	connectThroughProxy(t, raw, "example.test:443")

	tlsConn := tls.Client(raw, mitmClientTLS(t, []string{"http/1.1"}))
	if err := tlsConn.HandshakeContext(context.Background()); err != nil {
		t.Fatalf("browser MITM handshake: %v", err)
	}
	fmt.Fprintf(tlsConn, "POST /upload HTTP/1.1\r\nHost: example.test\r\n"+
		"Expect: 100-continue\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", len(payload))

	tlsReader := bufio.NewReader(tlsConn)
	hint := readOneResponse(t, tlsReader)
	if hint.StatusCode != http.StatusEarlyHints {
		t.Fatalf("first block status = %d, want 103", hint.StatusCode)
	}
	assertFramingHeadersStripped(t, "MITM upload hint", hint.Header)

	continueResp := readOneResponse(t, tlsReader)
	if continueResp.StatusCode != http.StatusContinue {
		t.Fatalf("second block status = %d, want 100 Continue", continueResp.StatusCode)
	}

	if _, err := io.WriteString(tlsConn, payload); err != nil {
		t.Fatalf("MITM upload body write: %v", err)
	}
	select {
	case got := <-bodyGot:
		if got != payload {
			t.Fatalf("MITM upstream body = %q, want %q", got, payload)
		}
	case <-time.After(testDeadline):
		t.Fatal("upstream never got the MITM upload body")
	}

	final, err := http.ReadResponse(tlsReader, mustProxiedRequest(t))
	if err != nil {
		t.Fatalf("MITM upload final: %v", err)
	}
	if final.StatusCode != 200 {
		t.Fatalf("MITM upload final status = %d", final.StatusCode)
	}
	finalBody, err := io.ReadAll(final.Body)
	if err != nil {
		t.Fatalf("MITM upload final body: %v", err)
	}
	if string(finalBody) != "ok" {
		t.Fatalf("MITM upload final body = %q, want ok", string(finalBody))
	}
	if err := <-upstreamErr; err != nil {
		t.Fatalf("upstream script: %v", err)
	}
}

// TestInformationalMitmH2Frames drives the HTTP/2 MITM path with a real
// HTTP/2 client through the CONNECT tunnel, recording the actual downstream
// HTTP/2 wire. It asserts separate HEADERS frames for each 103 and the final
// 200, each carrying only its own headers, with framing headers stripped and
// no leakage, plus the DATA payload.
func TestInformationalMitmH2Frames(t *testing.T) {
	cert := testCertificate(t)
	upstreamServerTLS := &tls.Config{Certificates: []tls.Certificate{cert}, NextProtos: []string{"h2"}}
	upstream := newPipeListener()
	h2Upstream(upstream, upstreamServerTLS, func(w http.ResponseWriter, r *http.Request) {
		// Framing headers are attached to the hints only and removed before
		// the final response, so they do not alter the final stream framing
		// (e.g. by declaring a trailer that is never actually written).
		w.Header()["Link"] = []string{"</h2a.css>; rel=preload", "</h2b.css>; rel=preload"}
		w.Header().Set("Trailer", "X-T")
		w.Header().Set("Transfer-Encoding", "chunked")
		w.WriteHeader(http.StatusEarlyHints)
		w.Header()["Link"] = []string{"</h2c.js>; rel=preload"}
		w.WriteHeader(http.StatusEarlyHints)
		w.Header().Del("Link")
		w.Header().Del("Trailer")
		w.Header().Del("Transfer-Encoding")
		w.Header().Set("X-Final", "h2")
		w.WriteHeader(http.StatusOK)
		_, _ = io.WriteString(w, "h2body")
	})

	proxy := goproxy.NewProxyHttpServer()
	proxy.AllowHTTP2 = true
	proxy.ForwardInformationalResponses = true
	proxy.OnRequest().HandleConnect(goproxy.AlwaysMitm)
	proxy.Tr = &http.Transport{DialTLSContext: tlsUpstreamDialer(upstream, []string{"h2"})}
	if err := http2.ConfigureTransport(proxy.Tr); err != nil {
		t.Fatalf("configure upstream h2 transport: %v", err)
	}

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()

	// The browser-side h2 transport dials the proxy, performs the CONNECT
	// tunnel handshake, then negotiates h2 with the MITM certificate. Its
	// plaintext h2 reads are recorded for frame-level assertions.
	var wire bytes.Buffer
	h2Client := &http2.Transport{
		AllowHTTP: true,
		DialTLSContext: func(ctx context.Context, _, _ string, _ *tls.Config) (net.Conn, error) {
			raw, err := browserListener.dial(ctx, "tcp", "proxy:8080")
			if err != nil {
				return nil, err
			}
			fmt.Fprintf(raw, "CONNECT example.test:443 HTTP/1.1\r\nHost: example.test:443\r\n\r\n")
			connectResp, err := http.ReadResponse(bufio.NewReader(raw), &http.Request{Method: http.MethodConnect})
			if err != nil {
				_ = raw.Close()
				return nil, err
			}
			if connectResp.StatusCode != http.StatusOK {
				_ = raw.Close()
				return nil, fmt.Errorf("CONNECT status = %d", connectResp.StatusCode)
			}
			tlsConn := tls.Client(raw, mitmClientTLS(t, []string{"h2"}))
			if err := tlsConn.HandshakeContext(ctx); err != nil {
				_ = raw.Close()
				return nil, err
			}
			return &recordingConn{Conn: tlsConn, wire: &wire}, nil
		},
	}

	var hintCodes atomic.Int32
	reqCtx := httptrace.WithClientTrace(context.Background(), &httptrace.ClientTrace{
		Got1xxResponse: func(code int, _ textproto.MIMEHeader) error {
			if code == http.StatusEarlyHints {
				hintCodes.Add(1)
			}
			return nil
		},
	})
	req, err := http.NewRequestWithContext(reqCtx, http.MethodGet, "https://example.test/h2", nil)
	if err != nil {
		t.Fatal(err)
	}
	resp, err := h2Client.RoundTrip(req)
	if err != nil {
		t.Fatalf("h2 RoundTrip: %v", err)
	}
	body, err := io.ReadAll(resp.Body)
	if err != nil {
		t.Fatalf("h2 body: %v", err)
	}
	if string(body) != "h2body" {
		t.Fatalf("h2 body = %q, want h2body", string(body))
	}
	if hintCodes.Load() != 2 {
		t.Fatalf("browser observed %d 103 events, want 2", hintCodes.Load())
	}

	frames, dataPayload := decodeWireResponse(t, wire.Bytes())
	if len(frames) < 3 {
		t.Fatalf("h2 wire HEADERS frames = %d, want at least 3 (two 103 + final)", len(frames))
	}
	first, second, finalFrame := frames[0], frames[1], frames[len(frames)-1]
	if first.status != 103 || second.status != 103 || finalFrame.status != 200 {
		t.Fatalf("h2 frame statuses = %d, %d, %d", first.status, second.status, finalFrame.status)
	}
	if got := h2FieldValues(first.fields, "link"); len(got) != 2 ||
		got[0] != "</h2a.css>; rel=preload" || got[1] != "</h2b.css>; rel=preload" {
		t.Fatalf("h2 first hint Link = %v", got)
	}
	if got := h2FieldValues(second.fields, "link"); len(got) != 1 || got[0] != "</h2c.js>; rel=preload" {
		t.Fatalf("h2 second hint Link = %v", got)
	}
	for _, bad := range []string{"trailer", "transfer-encoding", "content-length", "connection", "upgrade"} {
		if len(h2FieldValues(first.fields, bad)) != 0 || len(h2FieldValues(second.fields, bad)) != 0 {
			t.Errorf("h2 hint carries forbidden header %q", bad)
		}
	}
	if got := h2FieldValues(finalFrame.fields, "x-final"); len(got) != 1 || got[0] != "h2" {
		t.Fatalf("h2 final x-final = %v", got)
	}
	if len(h2FieldValues(finalFrame.fields, "link")) != 0 {
		t.Fatal("h2 hint Link headers leaked into final response")
	}
	if string(dataPayload) != "h2body" {
		t.Fatalf("h2 wire DATA payload = %q, want h2body", string(dataPayload))
	}
}

// TestInformationalDisabledAndLocalAnswerPreserved proves that with the
// switch off, upstream 103 responses stay invisible, and a request answered
// directly by a request filter never reaches the upstream.
func TestInformationalDisabledAndLocalAnswerPreserved(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream) // ForwardInformationalResponses left false

	proxy.OnRequest().DoFunc(func(req *http.Request, ctx *goproxy.ProxyCtx) (*http.Request, *http.Response) {
		if req.URL.Path == "/local" {
			return req, goproxy.NewResponse(req, goproxy.ContentTypeText, http.StatusTeapot, "local-answer")
		}
		return req, nil
	})

	upstreamHits := make(chan struct{}, 1)
	serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		upstreamHits <- struct{}{}
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		_ = req.Body.Close()
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</nope.css>; rel=preload")); err != nil {
			return err
		}
		finalHeader := http.Header{}
		finalHeader.Set("Content-Length", "2")
		if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
			return err
		}
		_, err = io.WriteString(conn, "ok")
		return err
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()

	localConn := browserDial(t, browserListener)
	defer localConn.Close()
	fmt.Fprint(localConn, "GET http://example.test/local HTTP/1.1\r\nHost: example.test\r\n\r\n")
	localResp, err := http.ReadResponse(bufio.NewReader(localConn), mustProxiedRequest(t))
	if err != nil {
		t.Fatalf("local answer read: %v", err)
	}
	body, _ := io.ReadAll(localResp.Body)
	if localResp.StatusCode != http.StatusTeapot || string(body) != "local-answer" {
		t.Fatalf("local answer = %d %q", localResp.StatusCode, string(body))
	}
	select {
	case <-upstreamHits:
		t.Fatal("locally answered request reached the upstream")
	default:
		// No dial can be pending: dials queue synchronously into this buffer.
	}

	forwardConn := browserDial(t, browserListener)
	defer forwardConn.Close()
	fmt.Fprint(forwardConn, "GET http://example.test/forward HTTP/1.1\r\nHost: example.test\r\n\r\n")
	forwardResp, err := http.ReadResponse(bufio.NewReader(forwardConn), mustProxiedRequest(t))
	if err != nil {
		t.Fatalf("forwarded response read: %v", err)
	}
	if forwardResp.StatusCode != http.StatusOK {
		t.Fatalf("forwarded status = %d", forwardResp.StatusCode)
	}
	if len(forwardResp.Header.Values("Link")) != 0 {
		t.Fatal("103 Link header leaked into final response while feature disabled")
	}
	fbody, _ := io.ReadAll(forwardResp.Body)
	if string(fbody) != "ok" {
		t.Fatalf("forwarded body = %q", string(fbody))
	}
}

// TestInformationalConnectionReuseNoLeak sends two requests over one upstream
// connection and verifies the first request's hint headers never appear in
// the second request's response.
func TestInformationalConnectionReuseNoLeak(t *testing.T) {
	upstream := newPipeListener()
	tr := &http.Transport{
		DialContext:           upstream.dial,
		TLSClientConfig:       &tls.Config{InsecureSkipVerify: true},
		ExpectContinueTimeout: testDeadline,
		MaxConnsPerHost:       1,
	}
	proxy := goproxy.NewProxyHttpServer()
	proxy.Tr = tr
	proxy.ForwardInformationalResponses = true
	defer tr.CloseIdleConnections()

	upstreamErr := serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		for i := 1; i <= 2; i++ {
			req, err := readRequestOrError(br)
			if err != nil {
				return err
			}
			_ = req.Body.Close()
			if err := writeHint(conn, http.StatusEarlyHints, hintHeader(fmt.Sprintf("</req%d.css>; rel=preload", i))); err != nil {
				return err
			}
			finalHeader := http.Header{}
			finalHeader.Set("Content-Length", "1")
			finalHeader.Set("X-Request", fmt.Sprintf("%d", i))
			if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
				return err
			}
			if _, err := fmt.Fprintf(conn, "%d", i); err != nil {
				return err
			}
		}
		return nil
	})

	browserListener, cleanup := startProxyServer(t, proxy)
	defer cleanup()

	for i := 1; i <= 2; i++ {
		conn := browserDial(t, browserListener)
		fmt.Fprintf(conn, "GET http://example.test/reuse%d HTTP/1.1\r\nHost: example.test\r\n\r\n", i)
		recorded := readHTTP1Responses(t, conn, mustProxiedRequest(t))
		if len(recorded) != 2 || recorded[0].statusCode != 103 || recorded[1].statusCode != 200 {
			t.Fatalf("request %d frames = %+v", i, recorded)
		}
		hintLinks := recorded[0].header.Values("Link")
		if len(hintLinks) != 1 || hintLinks[0] != fmt.Sprintf("</req%d.css>; rel=preload", i) {
			t.Fatalf("request %d hint Link = %v", i, hintLinks)
		}
		final := recorded[1]
		if final.header.Get("X-Request") != fmt.Sprintf("%d", i) {
			t.Fatalf("request %d final X-Request = %q", i, final.header.Get("X-Request"))
		}
		assertNoInformationalLeak(t, fmt.Sprintf("reused request %d final", i), final.header)
		conn.Close()
	}
	if err := <-upstreamErr; err != nil {
		t.Fatalf("upstream script: %v", err)
	}
}

// startProxyServerHandler serves an arbitrary http.Handler (typically proxy
// wrapped by surrounding middleware) over an in-memory listener.
func startProxyServerHandler(t *testing.T, handler http.Handler) (*pipeListener, func()) {
	t.Helper()
	listener := newPipeListener()
	srv := &http.Server{Handler: handler}
	go func() { _ = srv.Serve(listener) }()
	return listener, func() {
		_ = srv.Close()
		listener.Close()
	}
}

// TestInformationalMiddlewareHeadersPreserved verifies that final response
// headers pre-set by surrounding middleware survive the forwarded 103
// exchange, while the informational response itself carries only its own
// headers (no middleware header mixed in).
func TestInformationalMiddlewareHeadersPreserved(t *testing.T) {
	upstream := newPipeListener()
	proxy := newH1Proxy(upstream)
	proxy.ForwardInformationalResponses = true
	// KeepDestinationHeaders makes copyHeaders retain headers already on
	// the ResponseWriter, i.e. the ones the surrounding middleware pre-set.
	proxy.KeepDestinationHeaders = true

	serveH1Upstream(upstream, func(conn net.Conn, br *bufio.Reader) error {
		req, err := readRequestOrError(br)
		if err != nil {
			return err
		}
		_ = req.Body.Close()
		if err := writeHint(conn, http.StatusEarlyHints, hintHeader("</mw.css>; rel=preload")); err != nil {
			return err
		}
		finalHeader := http.Header{}
		finalHeader.Set("Content-Length", "2")
		if err := writeHint(conn, http.StatusOK, finalHeader); err != nil {
			return err
		}
		_, err = io.WriteString(conn, "ok")
		return err
	})

	// Middleware pre-sets a final-response header before invoking the proxy.
	middleware := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("X-Middleware", "kept")
		proxy.ServeHTTP(w, r)
	})
	browserListener, cleanup := startProxyServerHandler(t, middleware)
	defer cleanup()

	conn := browserDial(t, browserListener)
	defer conn.Close()
	fmt.Fprint(conn, "GET http://example.test/mw HTTP/1.1\r\nHost: example.test\r\n\r\n")

	recorded := readHTTP1Responses(t, conn, mustProxiedRequest(t))
	if len(recorded) != 2 || recorded[0].statusCode != 103 || recorded[1].statusCode != 200 {
		t.Fatalf("frames = %+v", recorded)
	}
	hint, final := recorded[0], recorded[1]

	// The informational response must carry only its own Link header.
	if got := hint.header.Values("Link"); len(got) != 1 || got[0] != "</mw.css>; rel=preload" {
		t.Fatalf("hint Link = %v", got)
	}
	if hint.header.Get("X-Middleware") != "" {
		t.Fatalf("middleware header mixed into informational response: %v", hint.header)
	}
	assertFramingHeadersStripped(t, "middleware hint", hint.header)

	// The pre-set middleware header must survive on the final response.
	if final.header.Get("X-Middleware") != "kept" {
		t.Fatalf("middleware final header lost: %v", final.header)
	}
	assertNoInformationalLeak(t, "middleware final response", final.header)
}
