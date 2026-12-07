// taskdemo runs the future example against an observed production HTTP handler.
// It contains fixture checks, not a suggestions implementation.
package main

import (
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"mime"
	"net/http"
	"net/http/httptest"
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"sync"
	"time"

	"github.com/teambition/rrule-go/app"
)

const requestJSON = `{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}`
const normalJSON = `[{"start":"2025-03-10T13:30:00Z","end":"2025-03-10T14:00:00Z","place":"A"},{"start":"2025-03-10T14:00:00Z","end":"2025-03-10T14:30:00Z","place":"A"}]`
const occupiedJSON = `[{"start":"2025-03-10T14:00:00Z","end":"2025-03-10T14:30:00Z","place":"A"}]`

func sameJSON(a, b []byte) bool {
	var x, y interface{}
	return json.Unmarshal(a, &x) == nil && json.Unmarshal(b, &y) == nil && reflect.DeepEqual(x, y)
}

// observe owns the server, records the actual production response, and compares
// it to the newly written artifact after the example process has exited.
func observe(handler http.Handler, run func(string) error) ([]byte, error) {
	if err := os.RemoveAll("output"); err != nil {
		return nil, err
	}
	var mu sync.Mutex
	calls := 0
	var response []byte
	var observationErr error
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		mu.Lock()
		defer mu.Unlock()
		calls++
		body, err := io.ReadAll(r.Body)
		if err != nil || r.Method != "POST" || r.URL.RequestURI() != "/api/suggestions" || !sameJSON(body, []byte(requestJSON)) {
			observationErr = fmt.Errorf("example must POST the documented request to /api/suggestions")
		}
		r.Body = io.NopCloser(bytes.NewReader(body))
		rec := httptest.NewRecorder()
		handler.ServeHTTP(rec, r)
		response = append([]byte(nil), rec.Body.Bytes()...)
		mediaType, _, mediaErr := mime.ParseMediaType(rec.Header().Get("Content-Type"))
		if rec.Code != http.StatusOK || mediaErr != nil || mediaType != "application/json" || !json.Valid(response) {
			observationErr = fmt.Errorf("production response: status=%d content-type=%q body=%s", rec.Code, rec.Header().Get("Content-Type"), response)
		}
		for key, values := range rec.Header() {
			for _, value := range values {
				w.Header().Add(key, value)
			}
		}
		w.WriteHeader(rec.Code)
		_, _ = w.Write(response)
	}))
	defer server.Close()
	if err := run(server.URL + "/api/suggestions"); err != nil {
		return nil, fmt.Errorf("example process: %w", err)
	}
	mu.Lock()
	defer mu.Unlock()
	if calls != 1 {
		return nil, fmt.Errorf("observed production POST count=%d, want 1", calls)
	}
	if observationErr != nil {
		return nil, observationErr
	}
	info, err := os.Lstat("output/suggestions.json")
	if err != nil {
		return nil, err
	}
	if !info.Mode().IsRegular() || info.Size() == 0 {
		return nil, fmt.Errorf("example output must be a nonempty regular file")
	}
	artifact, err := os.ReadFile("output/suggestions.json")
	if err != nil {
		return nil, err
	}
	if !sameJSON(artifact, response) {
		return nil, fmt.Errorf("example output differs from the observed production response")
	}
	return response, nil
}

func drive(binary string) error {
	for _, occupied := range []bool{true, false} {
		file, err := os.Open("fixtures/catalog.json")
		if err != nil {
			return err
		}
		catalog, err := app.Load(file)
		_ = file.Close()
		if err != nil {
			return err
		}
		expected := normalJSON
		if occupied {
			catalog.Meetings = append(catalog.Meetings, app.Meeting{
				ID: "example-observation-occupied", People: []string{"alice"}, Place: "A", Minutes: 30,
				Recurrence: []string{"RDATE:20250310T133000Z"},
			})
			expected = occupiedJSON
		}
		response, err := observe(app.Handler(catalog), func(endpoint string) error {
			ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
			defer cancel()
			cmd := exec.CommandContext(ctx, binary)
			cmd.Env = append(os.Environ(), "SUGGESTIONS_URL="+endpoint)
			cmd.Stdout, cmd.Stderr = os.Stdout, os.Stderr
			return cmd.Run()
		})
		if err != nil {
			return fmt.Errorf("occupied=%t: %w", occupied, err)
		}
		if !sameJSON(response, []byte(expected)) {
			return fmt.Errorf("occupied=%t: production candidates differ from fixture: %s", occupied, response)
		}
	}
	fmt.Println("SUGGESTIONS_EXAMPLE_OK runs=2 rows=2 observed_POST=2")
	return nil
}

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: taskdemo <compiled-example>")
		os.Exit(2)
	}
	binary, err := filepath.Abs(os.Args[1])
	if err == nil {
		err = drive(binary)
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
