package goproxy

import (
	"bufio"
	"errors"
	"io"
	"net/http"
)

// expectsContinue reports whether r is an HTTP/1.1 request with a body that
// asks for a 100 Continue before uploading it.
func expectsContinue(r *http.Request) bool {
	return r.ProtoAtLeast(1, 1) &&
		r.Body != nil && r.Body != http.NoBody &&
		headerContains(r.Header, "Expect", "100-continue")
}

// serveHijackedInformational handles one plain-HTTP proxy request over a
// hijacked connection so that the local 100 Continue, the forwarded 102/103
// header blocks and the final response all go through one serialized writer.
//
// It is only used when ForwardInformationalResponses is enabled and the
// request uses Expect: 100-continue. With a normal ResponseWriter the
// net/http server writes the local 100 Continue from the goroutine that reads
// the request body (the outbound transport's writeLoop), while a forwarded
// 103 is written from the request-serving goroutine. Both touch the server's
// internal buffered writer without a shared lock, which is a data race and
// could interleave the two head blocks. Taking over the connection makes the
// proxy the sole writer: a mutexWriter serializes every write, the local 100
// is produced by a continueOnRead and the 103 by the informational sink,
// reusing the same primitives as the HTTP/1 MITM path. The upload is not
// pre-read and the final body is not buffered.
//
// It returns false (without taking over) when the ResponseWriter cannot be
// hijacked, so the caller can fall back to the ResponseWriter pump.
func (proxy *ProxyHttpServer) serveHijackedInformational(w http.ResponseWriter, r *http.Request, ctx *ProxyCtx) bool {
	hj, ok := w.(http.Hijacker)
	if !ok {
		return false
	}
	clientConn, buffered, err := hj.Hijack()
	if err != nil {
		ctx.Warnf("Cannot hijack connection for informational exchange: %v", err)
		return false
	}
	defer clientConn.Close()

	// Every write to the client shares this lock: the local 100 Continue
	// (body reader goroutine), forwarded informational blocks (RoundTripper
	// readLoop goroutine) and the final response (this goroutine).
	connWriter := &mutexWriter{w: clientConn}

	var continueBody *continueOnRead
	if expectsContinue(r) {
		continueBody = &continueOnRead{ReadCloser: r.Body, client: connWriter, canWrite: true}
		r.Body = continueBody
	}

	sink := InformationalWriter(&http1InformationalWriter{writer: connWriter})
	r = proxy.prepareInformationalRoundTrip(r, sink)

	resp, err := ctx.RoundTrip(r)
	if err != nil {
		ctx.Error = err
		httpError(clientConn, ctx, err)
		return true
	}
	if continueBody != nil {
		continueBody.stop()
	}

	origBody := resp.Body
	resp = proxy.filterResponse(resp, ctx)
	bodyModified := resp.Body != origBody
	if responseBodyAllowed(ctx.Req, resp) && resp.Body != http.NoBody && (bodyModified ||
		(resp.ContentLength <= 0 && resp.Header.Get("Content-Length") == "")) {
		// Unknown or replaced length: frame the final response as chunked.
		resp.ContentLength = -1
		resp.Header.Del("Content-Length")
		resp.TransferEncoding = []string{"chunked"}
	}

	// The client speaks HTTP/1.1 even if the upstream answered over HTTP/2.
	resp.Proto = "HTTP/1.1"
	resp.ProtoMajor = 1
	resp.ProtoMinor = 1

	if resp.StatusCode == http.StatusSwitchingProtocols && !isProtocolSwitchResponse(resp) {
		ctx.Warnf("Ignoring invalid 101 Switching Protocols response without a valid Upgrade handshake")
		_ = resp.Body.Close()
		httpError(clientConn, ctx, errors.New("invalid protocol switch response"))
		return true
	}

	if isProtocolSwitchResponse(resp) {
		defer resp.Body.Close()
		ctx.Logf("Response looks like protocol upgrade.")
		upgConn, ok := resp.Body.(io.ReadWriter)
		if !ok {
			ctx.Warnf("Unable to use upgraded connection")
			return true
		}
		resp.Body = nil
		bw := bufio.NewWriter(connWriter)
		if err := writeProtocolSwitchHead(bw, resp); err != nil {
			ctx.Warnf("Cannot write protocol switch header: %v", err)
			return true
		}
		if err := bw.Flush(); err != nil {
			ctx.Warnf("Cannot flush protocol switch header: %v", err)
			return true
		}
		// Replay any request bytes the HTTP server had already buffered,
		// e.g. the first frames of an upgraded protocol.
		proxy.proxyUpgradedConn(ctx, upgConn, bufferedClientReader(buffered.Reader, clientConn), clientConn)
		return true
	}

	if ctx.Req.Close || headerContains(resp.Header, "Connection", "close") ||
		(continueBody != nil && !continueBody.sentContinue()) {
		resp.Close = true
	}

	resp.Body = &onceCloseBody{ReadCloser: resp.Body}
	defer resp.Body.Close()
	if err := resp.Write(&responseHeadWriter{writer: connWriter}); err != nil {
		ctx.Warnf("Cannot write response from hijacked client: %v", err)
	}
	return true
}
