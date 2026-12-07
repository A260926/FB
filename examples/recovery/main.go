// Command recovery demonstrates partial delivery, an uncertain delivery and
// explicit operator resolution through the real HTTP handler and a loopback
// SMTP peer. It writes reports/recovery.json from the actual responses.
package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"log"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"

	"example.com/mailoutbox/internal/outbox"
	"example.com/mailoutbox/internal/smtptest"
)

type recipient struct {
	Address string `json:"address"`
	State   string `json:"state"`
}
type snapshot struct {
	State      string      `json:"state"`
	Revision   uint64      `json:"revision"`
	Recipients []recipient `json:"recipients"`
}
type stage struct {
	Name   string   `json:"name"`
	States []string `json:"states"`
}
type report struct {
	Stages []stage `json:"stages"`
}

var client = &http.Client{}

func start(relay string) (*outbox.Service, *httptest.Server, func()) {
	dir, err := os.MkdirTemp("", "outbox-recovery-example-")
	if err != nil {
		log.Fatal(err)
	}
	store, err := outbox.OpenStore(dir)
	if err != nil {
		log.Fatal(err)
	}
	service, err := outbox.New(store, relay)
	if err != nil {
		log.Fatal(err)
	}
	server := httptest.NewServer(service)
	return service, server, func() {
		server.Close()
		os.RemoveAll(dir)
	}
}

func do(base, method, path string, body any, want int) snapshot {
	var reader *bytes.Reader
	if body != nil {
		data, err := json.Marshal(body)
		if err != nil {
			log.Fatal(err)
		}
		reader = bytes.NewReader(data)
	} else {
		reader = bytes.NewReader(nil)
	}
	req, err := http.NewRequest(method, base+path, reader)
	if err != nil {
		log.Fatal(err)
	}
	resp, err := client.Do(req)
	if err != nil {
		log.Fatal(err)
	}
	defer resp.Body.Close()
	var s snapshot
	if resp.StatusCode < 300 {
		if err := json.NewDecoder(resp.Body).Decode(&s); err != nil {
			log.Fatalf("%s %s: %v", method, path, err)
		}
	}
	if resp.StatusCode != want {
		log.Fatalf("%s %s: status %d want %d", method, path, resp.StatusCode, want)
	}
	return s
}

func create(base, id string, to []string, raw []byte) {
	do(base, "POST", "/jobs", outbox.Job{
		ID:      id,
		From:    "orders@example.test",
		To:      to,
		Message: string(raw),
	}, 201)
}

func states(s snapshot) []string {
	out := make([]string, len(s.Recipients))
	for i, r := range s.Recipients {
		out[i] = r.State
	}
	return out
}

func main() {
	raw, err := os.ReadFile("fixtures/order.eml")
	if err != nil {
		log.Fatal(err)
	}

	// Stage 1: partial acceptance. bob is deferred (4xx), carol is refused
	// permanently (5xx), alice is accepted.
	partialRelay, err := smtptest.Start(smtptest.Plan{Rcpt: map[string]int{
		"bob@example.test":   450,
		"carol@example.test": 550,
	}})
	if err != nil {
		log.Fatal(err)
	}
	defer partialRelay.Close()
	_, partialServer, closePartial := start(partialRelay.Addr())
	defer closePartial()
	create(partialServer.URL, "order41", []string{"alice@example.test", "bob@example.test", "carol@example.test"}, raw)
	partial := do(partialServer.URL, "POST", "/jobs/order41/attempt", nil, 200)

	// Stage 2: the final acknowledgement after DATA is lost, so the accepted
	// set is uncertain rather than resent.
	uncertainRelay, err := smtptest.Start(smtptest.Plan{DropAfterBody: true})
	if err != nil {
		log.Fatal(err)
	}
	defer uncertainRelay.Close()
	_, uncertainServer, closeUncertain := start(uncertainRelay.Addr())
	defer closeUncertain()
	create(uncertainServer.URL, "uncertain", []string{"dana@example.test"}, raw)
	unknown := do(uncertainServer.URL, "POST", "/jobs/uncertain/attempt", nil, 200)

	// Stage 3: the operator accepts the uncertain delivery through the
	// documented endpoint.
	resolved := do(uncertainServer.URL, "POST", "/jobs/uncertain/resolve", map[string]any{
		"revision": unknown.Revision,
		"decisions": []map[string]string{
			{"address": "dana@example.test", "action": "accept"},
		},
	}, 200)

	report := report{Stages: []stage{
		{Name: "partial", States: states(partial)},
		{Name: "unknown", States: states(unknown)},
		{Name: "resolved", States: states(resolved)},
	}}
	if err := os.MkdirAll("reports", 0700); err != nil {
		log.Fatal(err)
	}
	data, err := json.MarshalIndent(report, "", "  ")
	if err != nil {
		log.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join("reports", "recovery.json"), append(data, '\n'), 0600); err != nil {
		log.Fatal(err)
	}
	fmt.Printf("RECOVERY_EXAMPLE partial=%v unknown=%v resolved=%v\n",
		report.Stages[0].States, report.Stages[1].States, report.Stages[2].States)
}
