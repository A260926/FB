package goproxy

import (
	"io"
	"net/http"
	"strings"
	"sync/atomic"
)

func (proxy *ProxyHttpServer) handleHttp(w http.ResponseWriter, r *http.Request) {
	ctx := &ProxyCtx{Req: r, Session: atomic.AddInt64(&proxy.sess, 1), Proxy: proxy}

	ctx.Logf("Got request %v %v %v %v", r.URL.Path, r.Host, r.Method, r.URL.String())
	if !r.URL.IsAbs() {
		proxy.NonproxyHandler.ServeHTTP(w, r)
		return
	}
	r, resp := proxy.filterRequest(r, ctx)

	if resp == nil {
		if !proxy.KeepHeader {
			RemoveProxyHeaders(ctx, r)
		}

		// Expect: 100-continue uploads cannot use the ResponseWriter sink
		// without a race: the server writes the local 100 Continue from the
		// body-reading goroutine while a forwarded 103 is written from the
		// serving goroutine. Take over the connection and serialize every
		// write instead. Falls through to the pump when hijacking is
		// unavailable.
		if proxy.ForwardInformationalResponses && expectsContinue(r) {
			if proxy.serveHijackedInformational(w, r, ctx) {
				return
			}
		}
	}

	// When informational forwarding is enabled, every upstream 102/103
	// arriving inside the RoundTripper is written straight to the client via
	// the response writer. The snapshot keeps the final response header map
	// free of informational-only headers and preserves any headers middleware
	// set before the handler ran.
	var infoSink *responseWriterInformationalSink
	if proxy.ForwardInformationalResponses {
		infoSink = newResponseWriterInformationalSink(w)
	}

	if resp == nil {
		if infoSink != nil {
			// The trace hook follows the actual request chain: the default
			// Transport, a custom ProxyCtx.RoundTripper, and any
			// Got1xxResponse observer already installed on the request. The
			// pump keeps every ResponseWriter call on this serving goroutine.
			r = proxy.prepareInformationalRoundTrip(r, infoSink)
			var err error
			resp, err = infoSink.pumpRoundTrip(func() (*http.Response, error) {
				return ctx.RoundTrip(r)
			})
			if err != nil {
				ctx.Error = err
			}
		} else {
			var err error
			resp, err = ctx.RoundTrip(r)
			if err != nil {
				ctx.Error = err
			}
		}
	}

	// Informational responses never leak into the final response headers or
	// into an error response: restore the header map to its pre-hint state
	// before any response filter or final write runs.
	if infoSink != nil {
		infoSink.restore()
	}

	var origBody io.ReadCloser

	if resp != nil {
		origBody = resp.Body
		defer origBody.Close()
	}

	resp = proxy.filterResponse(resp, ctx)

	if resp == nil {
		var errorString string
		if ctx.Error != nil {
			errorString = "error read response " + r.URL.Host + " : " + ctx.Error.Error()
			ctx.Logf(errorString)
			http.Error(w, ctx.Error.Error(), http.StatusInternalServerError)
		} else {
			errorString = "error read response " + r.URL.Host
			ctx.Logf(errorString)
			http.Error(w, errorString, http.StatusInternalServerError)
		}
		return
	}
	ctx.Logf("Copying response to client %v [%d]", resp.Status, resp.StatusCode)

	// A 101 without a valid Upgrade/Connection handshake cannot be framed as a
	// tunnel. Forwarding it would leave the client waiting on a stream the proxy
	// will never relay, so report it as a bad gateway instead.
	if resp.StatusCode == http.StatusSwitchingProtocols && !isProtocolSwitchResponse(resp) {
		ctx.Warnf("Ignoring invalid 101 Switching Protocols response without a valid Upgrade handshake")
		_ = resp.Body.Close()
		http.Error(w, "invalid protocol switch response", http.StatusBadGateway)
		return
	}

	// http.ResponseWriter will take care of filling the correct response length
	// Setting it now, might impose wrong value, contradicting the actual new
	// body the user returned.
	// We keep the original body to remove the header only if things changed.
	// This will prevent problems with HEAD requests where there's no body, yet,
	// the Content-Length header should be set.
	if origBody != resp.Body {
		resp.Header.Del("Content-Length")
	}
	copyHeaders(w.Header(), resp.Header, proxy.KeepDestinationHeaders)

	// Announce trailers known at this point (HTTP/1.1 with pre-announced
	// Trailer header). Setting "Trailer" before WriteHeader makes
	// http.Server commit to chunked encoding (h1) or a trailing HEADERS
	// frame (h2), which is required for any trailers to be forwarded.
	// Mirrors net/http/httputil.ReverseProxy.
	announcedTrailers := len(resp.Trailer)
	if announcedTrailers > 0 {
		trailerKeys := make([]string, 0, announcedTrailers)
		for k := range resp.Trailer {
			trailerKeys = append(trailerKeys, k)
		}
		w.Header().Add("Trailer", strings.Join(trailerKeys, ", "))
	}
	w.WriteHeader(resp.StatusCode)

	if isProtocolSwitchResponse(resp) {
		ctx.Logf("Response looks like protocol upgrade.")

		// We have already written the "101 Switching Protocols" response,
		// now we hijack the connection to relay upgraded stream data.
		if clientConn, clientReader, err := proxy.hijackConnection(ctx, w); err == nil {
			defer clientConn.Close()
			upgConn, ok := resp.Body.(io.ReadWriter)
			if !ok {
				ctx.Warnf("Unable to use upgraded connection")
				return
			}
			proxy.proxyUpgradedConn(ctx, upgConn, bufferedClientReader(clientReader, clientConn), clientConn)
		}
		return
	}

	var copyWriter io.Writer = w
	if shouldFlushStreaming(resp) {
		// Release the headers before reading the body: a streaming backend may
		// send 200 OK and stay idle until its first event. Mirrors the initial
		// flush timer in ReverseProxy.copyResponse; bodiless responses are
		// skipped so they are not forced into chunked framing.
		if responseBodyAllowed(r, resp) && resp.Body != http.NoBody {
			_ = http.NewResponseController(w).Flush()
		}
		copyWriter = &flushWriter{w: w}
	}

	nr, err := io.Copy(copyWriter, resp.Body)
	if err := resp.Body.Close(); err != nil {
		ctx.Warnf("Can't close response body %v", err)
	}

	// Forward upstream response trailers. Two cases:
	//   1. resp.Trailer count == announcedTrailers: every trailer was
	//      pre-announced, so http.Server is already looking for them
	//      under the unprefixed names — write values there.
	//   2. resp.Trailer count > announcedTrailers (HTTP/2 servers, or
	//      late additions): use http.TrailerPrefix so http.Server emits
	//      them as trailers without needing the leading announcement.
	//      We still need a Flush below to force chunked encoding for
	//      bodies short enough that http.Server would otherwise inline
	//      them with Content-Length and silently drop trailers.
	if len(resp.Trailer) > 0 {
		// Force chunking even when the body is small / fully buffered.
		if rc := http.NewResponseController(w); rc != nil {
			_ = rc.Flush()
		}
		if len(resp.Trailer) == announcedTrailers {
			copyHeaders(w.Header(), resp.Trailer, proxy.KeepDestinationHeaders)
		} else {
			for k, vs := range resp.Trailer {
				k = http.TrailerPrefix + k
				for _, v := range vs {
					w.Header().Add(k, v)
				}
			}
		}
	}
	ctx.Logf("Copied %v bytes to client error=%v", nr, err)
}
