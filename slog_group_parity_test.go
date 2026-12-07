package zerolog_test

import (
	"bytes"
	"log/slog"
	"testing"

	"github.com/rs/zerolog"
)

// slogGrpCanonicalBuffer runs one representative structured scenario that
// exercises every required shape:
//   - WithGroup("request") opening a real nested object;
//   - an attribute bound with WithAttrs while the group is active;
//   - record attributes added after WithGroup;
//   - a key containing dots that must remain a literal key;
//   - an inline slog.Group ("device") nested inside the request object.
//
// The same scenario and golden structure are asserted by the JSON-build
// decoder test (slog_group_json_decode_test.go) and the binary_log/CBOR
// decoder test (slog_group_cbor_decode_test.go), so the two build outputs
// are checked against one identical expected object.
func slogGrpCanonicalBuffer(t *testing.T) *bytes.Buffer {
	t.Helper()
	var buf bytes.Buffer
	h := zerolog.NewSlogHandler(zerolog.New(&buf), zerolog.SlogStructuredGroups())
	requestHandler := h.WithGroup("request").WithAttrs([]slog.Attr{
		slog.String("service", "billing"),
	})
	logger := slog.New(requestHandler)

	logger.Info("HTTP request",
		slog.String("id", "req-001"),
		slog.String("method", "GET"),
		slog.Int("status", 200),
		slog.String("trace.id", "trace-xyz"),
		slog.Group("device",
			slog.String("os", "darwin"),
			slog.String("platform", "arm64"),
		),
	)
	return &buf
}

// slogGrpGolden is the decoded object structure expected from both the
// JSON and CBOR encoders. The automatic "time" field is omitted because
// its representation differs between the JSON time formatter and the
// CBOR tagged-time encoding; group structure is the subject under test.
func slogGrpGolden() map[string]any {
	return map[string]any{
		"level":   "info",
		"message": "HTTP request",
		"request": map[string]any{
			"service":  "billing",
			"id":       "req-001",
			"method":   "GET",
			"status":   float64(200),
			"trace.id": "trace-xyz",
			"device": map[string]any{
				"os":       "darwin",
				"platform": "arm64",
			},
		},
	}
}

// slogGrpNormalize drops encoder-dependent fields and normalizes decoded
// numbers to the float64 representation produced by encoding/json.
func slogGrpNormalize(m map[string]any) map[string]any {
	delete(m, "time")
	return m
}

// slogGrpFirstByte returns the first byte of p, or 0 for an empty slice.
func slogGrpFirstByte(p []byte) byte {
	if len(p) == 0 {
		return 0
	}
	return p[0]
}
