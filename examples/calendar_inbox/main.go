// Command calendar_inbox drives the production app.NewHandler("calendar")
// HTTP handler through the documented two-fixture round trip: receive the
// request and its reply over the handler, export the merged state, rebuild a
// fresh handler from that state via PUT /state, read the effective events and
// write output/calendar-inbox.json. The result is derived from the handler
// responses, never hard-coded.
package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"runtime"

	"github.com/emersion/go-ical/app"
)

func main() {
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, "calendar_inbox:", err)
		os.Exit(1)
	}
}

func run() error {
	root := repoRoot()
	requestBody, err := os.ReadFile(filepath.Join(root, "fixtures", "request.ics"))
	if err != nil {
		return err
	}
	replyBody, err := os.ReadFile(filepath.Join(root, "fixtures", "reply.ics"))
	if err != nil {
		return err
	}

	// First independent inbox: receive both letters through the production
	// HTTP handler (httptest recorder, no network socket needed).
	h, err := app.NewHandler("calendar")
	if err != nil {
		return err
	}
	if _, err := serveJSON(h, http.MethodPost, "/receive", requestBody, http.StatusOK); err != nil {
		return fmt.Errorf("receive request.ics: %w", err)
	}
	if _, err := serveJSON(h, http.MethodPost, "/receive", replyBody, http.StatusOK); err != nil {
		return fmt.Errorf("receive reply.ics: %w", err)
	}

	// Export the complete decision state.
	stateBody, err := serveJSON(h, http.MethodGet, "/state", nil, http.StatusOK)
	if err != nil {
		return fmt.Errorf("export state: %w", err)
	}
	var version struct {
		Version int `json:"version"`
	}
	if err := json.Unmarshal(stateBody, &version); err != nil {
		return err
	}
	if version.Version != 1 {
		return fmt.Errorf("exported state version = %d, want 1", version.Version)
	}

	// A brand-new handler must rebuild the same decisions from the export.
	rebuilt, err := app.NewHandler("calendar")
	if err != nil {
		return err
	}
	if _, err := serveJSON(rebuilt, http.MethodPut, "/state", stateBody, http.StatusOK); err != nil {
		return fmt.Errorf("restore state: %w", err)
	}
	eventsBody, err := serveJSON(rebuilt, http.MethodGet, "/events", nil, http.StatusOK)
	if err != nil {
		return fmt.Errorf("read events after restore: %w", err)
	}

	var events []app.EventView
	if err := json.Unmarshal(eventsBody, &events); err != nil {
		return fmt.Errorf("decode events: %w", err)
	}
	if events == nil {
		return fmt.Errorf("events must be a JSON array")
	}
	if len(events) == 0 {
		return fmt.Errorf("expected the two fixture arrangements after rebuild, got none")
	}

	outDir := filepath.Join(root, "output")
	if err := os.MkdirAll(outDir, 0o755); err != nil {
		return err
	}
	var pretty bytes.Buffer
	if err := json.Indent(&pretty, eventsBody, "", "  "); err != nil {
		return err
	}
	outPath := filepath.Join(outDir, "calendar-inbox.json")
	if err := os.WriteFile(outPath, append(pretty.Bytes(), '\n'), 0o644); err != nil {
		return err
	}
	fmt.Printf("CALENDAR_INBOX_EXAMPLE wrote %s events=%d\n", outPath, len(events))
	return nil
}

// serveJSON invokes the handler through httptest and verifies the status code.
// It returns the response body.
func serveJSON(h http.Handler, method, target string, body []byte, wantStatus int) ([]byte, error) {
	rec := httptest.NewRecorder()
	var reader io.Reader
	if body != nil {
		reader = bytes.NewReader(body)
	}
	req := httptest.NewRequest(method, target, reader)
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
		if target == "/receive" {
			req.Header.Set("Content-Type", "text/calendar")
		}
	}
	h.ServeHTTP(rec, req)
	if rec.Code != wantStatus {
		return nil, fmt.Errorf("%s %s: status %d, want %d: %s", method, target, rec.Code, wantStatus, rec.Body.String())
	}
	return rec.Body.Bytes(), nil
}

// repoRoot locates the module root: when run from the repository root the
// fixtures directory is relative to the working directory; otherwise derive
// it from this source file's location (go run keeps the original file path).
func repoRoot() string {
	if _, err := os.Stat(filepath.Join("fixtures", "request.ics")); err == nil {
		return "."
	}
	_, file, _, ok := runtime.Caller(0)
	if !ok {
		return "."
	}
	return filepath.Clean(filepath.Join(filepath.Dir(file), "..", ".."))
}
