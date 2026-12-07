package rest

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
)

// JsonStreamWriter is an optional capability of a ResponseWriter chain that
// sends a sequence of business progress values as a stream of independent
// JSON records (NDJSON, http://ndjson.org/).
//
// When the ResponseWriter handed to a HandlerFunc also implements
// JsonStreamWriter, the handler can push progress events through the
// caller-owned values channel instead of sending a single WriteJson
// document:
//
//	sw, ok := w.(rest.JsonStreamWriter)
//	if !ok {
//		// fallback to the regular single-document response
//		w.WriteJson(progress)
//		return
//	}
//	values := make(chan interface{})
//	go func() {
//		defer close(values)
//		for _, step := range steps {
//			select {
//			case values <- step:
//			case <-r.Context().Done():
//				return
//			}
//		}
//	}()
//	if err := sw.WriteJsonStream(r.Context(), values); err != nil {
//		// the records already sent stay on the wire
//		...
//	}
//
// Contract:
//
//   - The channel is owned by the caller. WriteJsonStream never closes it
//     and never receives from it after returning. It does not start any
//     background goroutine; the producer is the caller's responsibility and
//     should observe ctx.
//   - Every value is fully encoded with compact JSON before anything is
//     written for it. Each record is one compact JSON document followed by
//     a single LF and is written in one Write call. JsonIndentMiddleware
//     does not indent stream records.
//   - The response media type is "application/x-ndjson; charset=utf-8".
//   - Every record is flushed to the client as soon as it has been written,
//     so the first record is visible before the next value is available
//     and before the channel is closed.
//   - Only the first successfully encoded record commits the response.
//     An empty stream, a failure while encoding the first value and a
//     context already canceled before the call write neither status nor
//     body.
//   - A context canceled while waiting for the next value makes
//     WriteJsonStream return the corresponding context error. Values are
//     no longer consumed once cancellation is observed.
//   - A failure encoding a later value, or an underlying write/short-write
//     error, is returned as-is (wrapped only by the caller's own handling)
//     while the already complete records remain sent. No error JSON is
//     appended. On abort, wrapping middlewares must not finalize the
//     underlying stream (for example the gzip trailer is not written).
//   - A JSONP request carrying a callback cannot be turned into NDJSON;
//     WriteJsonStream returns an error wrapping http.ErrNotSupported
//     before reading the channel or committing the response.
//
// The regular ResponseWriter interface is unchanged: custom writers that
// do not implement JsonStreamWriter keep working with WriteJson.
type JsonStreamWriter interface {
	WriteJsonStream(ctx context.Context, values <-chan interface{}) error
}

// jsonStreamContentType is the media type used for every NDJSON stream.
// json.Marshal produces UTF-8, hence the charset parameter.
const jsonStreamContentType = "application/x-ndjson; charset=utf-8"

// jsonpStreamUnsupportedError reports that NDJSON streaming cannot be
// combined with a JSONP callback. It wraps http.ErrNotSupported so that
// errors.Is(err, http.ErrNotSupported) works.
func jsonpStreamUnsupportedError() error {
	return fmt.Errorf("rest: WriteJsonStream is not supported on a JSONP response: %w", http.ErrNotSupported)
}

// streamAbortAware is implemented by writer wrappers that own a
// finalization step which must be suppressed when a stream terminates
// abnormally. GzipMiddleware uses it to skip writing the gzip trailer after
// a cancellation or a write failure.
type streamAbortAware interface {
	markStreamAborted()
}

// responseChainUnwrapper allows the stream setup to inspect the writers
// further down the response chain (towards the connection), so that a
// JSONP wrapper placed outside the writer the handler received can still
// reject the stream before any channel read or response commit.
type responseChainUnwrapper interface {
	UnwrapResponseWriter() ResponseWriter
}

// writeJsonStream runs the NDJSON protocol against w. The writes and
// flushes go through w itself, so every middleware in the chain
// (Recorder, Gzip, JsonIndent, ...) observes the records through its
// existing Write/Flush implementation.
func writeJsonStream(ctx context.Context, w ResponseWriter, values <-chan interface{}) error {
	// Cancellation before the call wins over everything else: no header,
	// no status and no body are written.
	if err := ctx.Err(); err != nil {
		return err
	}

	// A JSONP callback anywhere in the chain forbids NDJSON. This is
	// checked before the channel is read.
	if err := rejectJSONPStream(w); err != nil {
		return err
	}

	headerSet := false

	for {
		// Re-check cancellation at the top of each iteration so that a
		// cancellation observed after the previous record stops the loop
		// before any further value is consumed.
		if err := ctx.Err(); err != nil {
			markStreamAborted(w)
			return err
		}

		var value interface{}
		var ok bool
		select {
		case <-ctx.Done():
			markStreamAborted(w)
			return ctx.Err()
		case value, ok = <-values:
		}

		if !ok {
			// The caller closed the channel: the stream completed normally.
			// Middlewares may finalize their own state (e.g. write the gzip
			// trailer) as they unwind.
			return nil
		}

		// Fully encode the value first. A failure here writes nothing for
		// this value and leaves any previously sent records intact.
		line, err := encodeJSONStreamLine(value)
		if err != nil {
			// Encoding failures are not stream aborts: if the connection is
			// still writable the chain can still be finalized normally over
			// the records already written (a gzip body stays complete).
			return err
		}

		if !headerSet {
			// Set the NDJSON media type only after the first value encoded
			// successfully, so a failed first encoding never commits a
			// response. The header map is shared by the whole chain.
			w.Header().Set("Content-Type", jsonStreamContentType)
			headerSet = true
		}

		// One Write per record: the compact JSON document plus its LF.
		// ResponseWriter does not include Write; every framework writer
		// (and the net/http writer it wraps) implements http.ResponseWriter.
		httpWriter, ok := w.(http.ResponseWriter)
		if !ok {
			markStreamAborted(w)
			return errors.New("rest: WriteJsonStream requires a ResponseWriter implementing http.ResponseWriter")
		}
		n, err := httpWriter.Write(line)
		if err != nil {
			markStreamAborted(w)
			return err
		}
		if n != len(line) {
			// A Writer must return a non-nil error when n < len(p); a
			// short write without error is treated as io.ErrShortWrite.
			markStreamAborted(w)
			return io.ErrShortWrite
		}

		// Push the record (and, for gzip, the per-write flushed compressor
		// blocks) to the client immediately.
		if flusher, ok := w.(http.Flusher); ok {
			flusher.Flush()
		}
	}
}

// encodeJSONStreamLine compactly encodes one value and appends the record
// terminator LF. JsonIndentMiddleware is intentionally bypassed here: stream
// records are always compact single-line documents.
func encodeJSONStreamLine(value interface{}) ([]byte, error) {
	b, err := json.Marshal(value)
	if err != nil {
		return nil, err
	}
	line := make([]byte, 0, len(b)+1)
	line = append(line, b...)
	line = append(line, '\n')
	return line, nil
}

// rejectJSONPStream walks the wrapper chain towards the underlying
// ResponseWriter and reports ErrNotSupported when a JSONP writer with a
// callback is present.
func rejectJSONPStream(w ResponseWriter) error {
	current := w
	for {
		if jsonpWriter, ok := current.(*jsonpResponseWriter); ok && jsonpWriter.callbackName != "" {
			return jsonpStreamUnsupportedError()
		}
		unwrapper, ok := current.(responseChainUnwrapper)
		if !ok {
			return nil
		}
		current = unwrapper.UnwrapResponseWriter()
	}
}

// markStreamAborted propagates the abort signal through the wrapper chain so
// that resource-owning layers (currently GzipMiddleware) skip finalization.
func markStreamAborted(w ResponseWriter) {
	if aware, ok := w.(streamAbortAware); ok {
		aware.markStreamAborted()
	}
}
