// Copyright 2016 Qiang Xue. All rights reserved.
// Use of this source code is governed by a MIT-style
// license that can be found in the LICENSE file.

package routing

import (
	"bytes"
	"net/http"
	"strings"
)

// responseTransaction buffers an HTTP response while the request processing
// chain is running. Status code, headers and body are staged instead of being
// forwarded to the underlying ResponseWriter immediately, so a response that
// turns out to be an error can be discarded and recomposed before commitment.
//
// It is limited to non-streaming responses: it intentionally does not
// implement http.Flusher or http.Hijacker.
type responseTransaction struct {
	real      http.ResponseWriter
	header    http.Header
	body      bytes.Buffer
	status    int
	headerSet bool
	committed bool
}

func newResponseTransaction(real http.ResponseWriter) *responseTransaction {
	return &responseTransaction{real: real, header: make(http.Header)}
}

// Header returns the buffered response headers.
func (t *responseTransaction) Header() http.Header {
	return t.header
}

// WriteHeader stages the status code. The first status code wins, matching
// the behavior of http.ResponseWriter.
func (t *responseTransaction) WriteHeader(statusCode int) {
	if !t.headerSet {
		t.status = statusCode
		t.headerSet = true
	}
}

// Write stages response body bytes. A Write performed before WriteHeader
// implies the 200 status code.
func (t *responseTransaction) Write(p []byte) (int, error) {
	if !t.headerSet {
		t.status = http.StatusOK
		t.headerSet = true
	}
	return t.body.Write(p)
}

// discardFailure drops the staged success payload and the headers that
// describe that payload. Headers set by business handlers (for example custom
// headers) are retained.
func (t *responseTransaction) discardFailure() {
	t.body.Reset()
	t.headerSet = false
	t.status = 0
	t.header.Del("Content-Length")
	t.header.Del("Content-Encoding")
	t.header.Del("ETag")
}

// clearRepresentationHeaders removes headers describing the response
// representation when an error document itself cannot be encoded.
func (t *responseTransaction) clearRepresentationHeaders() {
	t.header.Del("Content-Type")
	t.header.Del("Content-Length")
}

// mergeVaryAccept makes sure the Vary header lists the Accept token while
// preserving every existing Vary token. A wildcard "Vary: *" is kept as-is.
func (t *responseTransaction) mergeVaryAccept() {
	values := t.header.Values("Vary")
	for _, v := range values {
		for _, token := range strings.Split(v, ",") {
			if strings.EqualFold(strings.TrimSpace(token), "*") {
				return
			}
		}
	}

	tokens := make([]string, 0, len(values)+1)
	seen := make(map[string]bool)
	add := func(token string) {
		token = strings.TrimSpace(token)
		if token == "" {
			return
		}
		key := strings.ToLower(token)
		if seen[key] {
			return
		}
		seen[key] = true
		tokens = append(tokens, token)
	}
	for _, v := range values {
		for _, token := range strings.Split(v, ",") {
			add(token)
		}
	}
	add("Accept")
	t.header.Set("Vary", strings.Join(tokens, ", "))
}

// commit flushes the staged response to the underlying ResponseWriter exactly
// once. Write order and the first staged status code are preserved.
func (t *responseTransaction) commit() {
	if t.committed {
		return
	}
	t.committed = true

	dst := t.real.Header()
	for key, vals := range t.header {
		for _, v := range vals {
			dst.Add(key, v)
		}
	}
	if t.headerSet {
		t.real.WriteHeader(t.status)
	}
	if t.body.Len() > 0 {
		_, _ = t.real.Write(t.body.Bytes())
	}
}

// BeginBufferedResponse installs a buffering response transaction as c.Response
// and returns the buffered writer. Every subsequent write made through
// c.Response, c.Write/c.WriteWithStatus, a DataWriter or nested middleware and
// error handlers is staged until CommitBufferedResponse is called after the
// whole processing chain has finished.
func (c *Context) BeginBufferedResponse() http.ResponseWriter {
	tx := newResponseTransaction(c.Response)
	c.tx = tx
	c.Response = tx
	return tx
}

// BufferedResponseActive reports whether a buffered response transaction is
// active for the current request.
func (c *Context) BufferedResponseActive() bool {
	return c.tx != nil
}

// CommitBufferedResponse merges the required Vary: Accept marker and flushes
// the staged response to the original ResponseWriter. It is a no-op when no
// transaction is active, so routes not using the negotiated-response feature
// keep the legacy direct-write flow.
func (c *Context) CommitBufferedResponse() {
	tx := c.tx
	if tx == nil {
		return
	}
	tx.mergeVaryAccept()
	tx.commit()
}

// ComposeError discards any staged successful response (including partial
// writes and an earlier success status) and writes a status/message error
// representation through the DataWriter configured on the context into the
// active transaction. HTTPError values contribute their status code and
// Error() message; every other error is rendered as 500 with its Error()
// message.
//
// If encoding the error representation fails, the staged fragments are
// discarded and an empty 500 response with representation-related headers
// cleared is staged instead. Encoding is not retried recursively.
func (c *Context) ComposeError(err error) {
	tx := c.tx
	if tx == nil {
		// Defensive fallback: without a transaction there is no staged
		// response to recompose; use the legacy error rendering.
		if httpErr, ok := err.(HTTPError); ok {
			c.Response.WriteHeader(httpErr.StatusCode())
		} else {
			c.Response.WriteHeader(http.StatusInternalServerError)
		}
		_ = c.Write(err)
		return
	}

	tx.discardFailure()

	status := http.StatusInternalServerError
	message := http.StatusText(http.StatusInternalServerError)
	if err != nil {
		message = err.Error()
	}
	if httpErr, ok := err.(HTTPError); ok && httpErr.StatusCode() > 0 {
		status = httpErr.StatusCode()
	}

	writer := c.writer
	if writer == nil {
		writer = DefaultDataWriter
	}
	// Re-apply the representation headers of the negotiated format so the
	// error document advertises the same media type as the success response.
	writer.SetHeader(tx)
	tx.WriteHeader(status)

	envelope := &httpError{Status: status, Message: message}
	if writeErr := writer.Write(tx, envelope); writeErr != nil {
		// The error representation itself cannot be encoded: send only an
		// empty 500 and clear representation headers. Do not retry.
		tx.discardFailure()
		tx.clearRepresentationHeaders()
		tx.WriteHeader(http.StatusInternalServerError)
	}
}
