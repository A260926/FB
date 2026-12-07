// Command suggestions posts the documented alice+bob suggestion request to the
// production API (SUGGESTIONS_URL, default local agenda server) and writes the
// server-returned candidate array verbatim to output/suggestions.json.
//
// The example only performs the HTTP call and stores the response; it does not
// compute any candidates itself.
package main

import (
	"bytes"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"time"
)

// requestJSON is exactly the request documented in docs/suggestions.md.
const requestJSON = `{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}`

const defaultURL = "http://127.0.0.1:8080/api/suggestions"

func main() {
	endpoint := os.Getenv("SUGGESTIONS_URL")
	if endpoint == "" {
		endpoint = defaultURL
	}

	client := &http.Client{Timeout: 30 * time.Second}
	req, err := http.NewRequest(http.MethodPost, endpoint, bytes.NewBufferString(requestJSON))
	if err != nil {
		fmt.Fprintln(os.Stderr, "build request:", err)
		os.Exit(1)
	}
	req.Header.Set("Content-Type", "application/json")
	req.Header.Set("Accept", "application/json")

	resp, err := client.Do(req)
	if err != nil {
		fmt.Fprintln(os.Stderr, "POST", endpoint, "failed:", err)
		os.Exit(1)
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		fmt.Fprintln(os.Stderr, "read response:", err)
		os.Exit(1)
	}
	if resp.StatusCode != http.StatusOK {
		fmt.Fprintf(os.Stderr, "unexpected status %d from %s: %s\n", resp.StatusCode, endpoint, body)
		os.Exit(1)
	}

	if err := os.MkdirAll("output", 0o755); err != nil {
		fmt.Fprintln(os.Stderr, "create output directory:", err)
		os.Exit(1)
	}
	outPath := filepath.Join("output", "suggestions.json")
	if err := os.WriteFile(outPath, body, 0o644); err != nil {
		fmt.Fprintln(os.Stderr, "write", outPath, ":", err)
		os.Exit(1)
	}
	fmt.Printf("suggestions: POST %s -> %d bytes written to %s\n", endpoint, len(body), outPath)
}
