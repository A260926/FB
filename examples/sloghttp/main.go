// Command sloghttp is a self-contained HTTP application logging example
// for the optional structured-group mode of zerolog's log/slog adapter.
//
// It uses only the Go standard library and zerolog: logs are written to
// stdout as JSON in the default build (or as CBOR when the module is built
// with the binary_log tag). No external logging system is involved and no
// third-party dependency is added.
//
// Run it with:
//
//	go run ./examples/sloghttp
//
// then in another terminal:
//
//	curl -H 'X-Request-ID: req-1' -H 'X-Trace-ID: tr-1' \
//	     -H 'X-Device-OS: ios' -H 'User-Agent: demo/1.0' \
//	     http://localhost:8080/orders
//
// The emitted record keeps "request" and "device" as real nested objects
// (decoded as JSON objects / CBOR maps), while the dotted header key
// "trace.id" remains a single literal key inside the request object.
package main

import (
	"log/slog"
	"net/http"
	"os"
	"time"

	"github.com/rs/zerolog"
)

// statusRecorder captures the response status code for the access log.
type statusRecorder struct {
	http.ResponseWriter
	status int
}

func (r *statusRecorder) WriteHeader(code int) {
	r.status = code
	r.ResponseWriter.WriteHeader(code)
}

// loggingMiddleware builds a per-request slog logger backed by a
// structured-group zerolog handler and logs one completion record.
func loggingMiddleware(base *slog.Logger) func(http.Handler) http.Handler {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			rec := &statusRecorder{ResponseWriter: w, status: http.StatusOK}

			reqID := r.Header.Get("X-Request-ID")
			if reqID == "" {
				reqID = "req-" + time.Now().Format("150405.000")
			}

			// WithGroup("request") makes the following bound attributes
			// and record fields members of a real "request" object.
			reqLogger := base.WithGroup("request").With(
				"id", reqID,
				"method", r.Method,
				"path", r.URL.Path,
				"remote", r.RemoteAddr,
			)

			start := time.Now()
			next.ServeHTTP(rec, r)

			reqLogger.InfoContext(r.Context(), "http request completed",
				slog.Int("status", rec.status),
				slog.Int64("latency_ms", time.Since(start).Milliseconds()),
				// A key that originally contains a dot stays literal.
				slog.String("trace.id", r.Header.Get("X-Trace-ID")),
				// Sibling-ish nested group describing the client device.
				slog.Group("device",
					slog.String("ua", r.UserAgent()),
					slog.String("os", r.Header.Get("X-Device-OS")),
					slog.String("platform", r.Header.Get("X-Device-Platform")),
				),
			)
		})
	}
}

func main() {
	// A timestamp hook keeps the "time" field managed by zerolog; the
	// slog adapter detects it and avoids emitting a second timestamp.
	zl := zerolog.New(os.Stdout).With().Timestamp().Logger()

	// Opt in to structured nested groups. Omit the option (or use
	// zerolog.NewSlogHandler(zl)) to keep the historical dot-joined keys.
	handler := zerolog.NewSlogHandler(zl, zerolog.SlogStructuredGroups())
	logger := slog.New(handler)

	mux := http.NewServeMux()
	mux.HandleFunc("GET /orders", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write([]byte(`{"orders":[]}`))
	})
	mux.HandleFunc("GET /health", func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write([]byte("ok"))
	})

	addr := ":8080"
	logger.Info("sloghttp listening", slog.String("addr", addr))
	server := &http.Server{
		Addr:              addr,
		Handler:           loggingMiddleware(logger)(mux),
		ReadHeaderTimeout: 5 * time.Second,
	}
	if err := server.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		logger.Error("http server failed", slog.String("err", err.Error()))
		os.Exit(1)
	}
}
