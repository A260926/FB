// This executable is a fixed HTTP consumer of the delivery workflow.
// It deliberately contains no recipient-state implementation.
package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"

	"example.com/mailoutbox/internal/outbox"
	"example.com/mailoutbox/internal/smtptest"
)

type Recipient struct {
	Address string `json:"address"`
	State   string `json:"state"`
}
type Snapshot struct {
	Recipients []Recipient `json:"recipients"`
	Revision   uint64      `json:"revision"`
}
type Stage struct {
	Name   string   `json:"name"`
	States []string `json:"states"`
}
type Report struct {
	Stages []Stage `json:"stages"`
}

type finalSaveFailure struct {
	outbox.Store
	fail bool
}

func (f *finalSaveFailure) Save(j outbox.Job) error {
	raw, _ := json.Marshal(j)
	var snapshot Snapshot
	json.Unmarshal(raw, &snapshot)
	if f.fail && j.ID == "lostsave" {
		for _, r := range snapshot.Recipients {
			if r.State == "delivered" {
				return errors.New("controlled final snapshot failure")
			}
		}
	}
	return f.Store.Save(j)
}

var client = &http.Client{Timeout: 4 * time.Second}

func must(ok bool, msg string) {
	if !ok {
		panic(msg)
	}
}
func request(base, method, path string, body any, status int) Snapshot {
	var reader io.Reader
	if body != nil {
		data, e := json.Marshal(body)
		must(e == nil, "encode request")
		reader = bytes.NewReader(data)
	}
	req, e := http.NewRequest(method, base+path, reader)
	must(e == nil, "request creation")
	resp, e := client.Do(req)
	must(e == nil, fmt.Sprintf("HTTP %s: %v", path, e))
	defer resp.Body.Close()
	data, e := io.ReadAll(resp.Body)
	must(e == nil, "read response")
	must(resp.StatusCode == status, fmt.Sprintf("%s status=%d want=%d body=%s", path, resp.StatusCode, status, data))
	var snap Snapshot
	if status < 300 {
		must(json.Unmarshal(data, &snap) == nil, "decode snapshot")
	}
	return snap
}
func states(s Snapshot, expected ...string) []string {
	must(len(s.Recipients) == len(expected), fmt.Sprintf("recipients=%+v expected=%v", s.Recipients, expected))
	result := []string{}
	for i, r := range s.Recipients {
		must(r.State == expected[i], fmt.Sprintf("recipient %d=%s want %s", i, r.State, expected[i]))
		result = append(result, r.State)
	}
	return result
}
func create(base, id string, to []string, raw string) {
	request(base, "POST", "/jobs", outbox.Job{ID: id, From: "orders@example.test", To: to, Message: raw}, 201)
}
func launch(binary, dir, relay string) (string, *exec.Cmd) {
	ln, e := net.Listen("tcp", "127.0.0.1:0")
	must(e == nil, "reserve address")
	addr := ln.Addr().String()
	ln.Close()
	cmd := exec.Command(binary, "-addr", addr, "-data", dir, "-relay", relay)
	cmd.Stdout = os.Stderr
	cmd.Stderr = os.Stderr
	must(cmd.Start() == nil, "start maild")
	base := "http://" + addr
	deadline := time.Now().Add(4 * time.Second)
	for time.Now().Before(deadline) {
		resp, e := client.Get(base + "/jobs/nonexistent")
		if e == nil {
			resp.Body.Close()
			return base, cmd
		}
		time.Sleep(15 * time.Millisecond)
	}
	cmd.Process.Kill()
	cmd.Wait()
	panic("maild readiness timeout")
}
func stop(cmd *exec.Cmd) { cmd.Process.Kill(); cmd.Wait() }
func checkExample() {
	data, e := os.ReadFile("reports/recovery.json")
	must(e == nil && len(data) > 0, "missing fresh recovery report")
	var report Report
	must(json.Unmarshal(data, &report) == nil, "example report JSON")
	expected := []Stage{{"partial", []string{"delivered", "retryable", "rejected"}}, {"unknown", []string{"unknown"}}, {"resolved", []string{"delivered"}}}
	must(len(report.Stages) == 3, "example stage count")
	for i, s := range report.Stages {
		must(s.Name == expected[i].Name && strings.Join(s.States, ",") == strings.Join(expected[i].States, ","), "example stage contents")
	}
	fmt.Println("EXAMPLE_REPORT stages=3 fresh=true")
}
func main() {
	binary := flag.String("maild", "", "built production server")
	verify := flag.Bool("check-example", false, "validate example report")
	flag.Parse()
	if *verify {
		checkExample()
		return
	}
	must(*binary != "", "missing -maild")
	raw, e := os.ReadFile("fixtures/order.eml")
	must(e == nil, "fixture")
	relay, e := smtptest.Start(smtptest.Plan{Rcpt: map[string]int{"bob@example.test": 450, "carol@example.test": 550}}, smtptest.Plan{})
	must(e == nil, "relay")
	defer relay.Close()
	dir, e := os.MkdirTemp("", "outbox-consumer-")
	must(e == nil, "temp store")
	defer os.RemoveAll(dir)
	store, e := outbox.OpenStore(dir)
	must(e == nil, "store")
	service, e := outbox.New(store, relay.Addr())
	must(e == nil, "service")
	httpd := httptest.NewServer(service)
	defer httpd.Close()
	create(httpd.URL, "partial", []string{"alice@example.test", "bob@example.test", "carol@example.test"}, string(raw))
	initial := request(httpd.URL, "GET", "/jobs/partial", nil, 200)
	states(initial, "pending", "pending", "pending")
	partial := request(httpd.URL, "POST", "/jobs/partial/attempt", nil, 200)
	pstates := states(partial, "delivered", "retryable", "rejected")
	must(partial.Revision > initial.Revision, "attempt revision")
	done := request(httpd.URL, "POST", "/jobs/partial/attempt", nil, 200)
	states(done, "delivered", "delivered", "rejected")
	wire := relay.Records()
	must(len(wire) == 2, "two DATA submissions")
	must(strings.Join(wire[1].Recipients, ",") == "bob@example.test", "retry envelope repeated known recipient")
	must(wire[0].Body == wire[1].Body && wire[0].Body == strings.ReplaceAll(string(raw), "\r\n", "\n"), "immutable MIME bytes")

	// An acknowledged SMTP submission followed by a failed snapshot save must
	// recover the prior durable checkpoint rather than return to pending.
	failureRelay, e := smtptest.Start(smtptest.Plan{})
	must(e == nil, "failure relay")
	defer failureRelay.Close()
	failureDir, e := os.MkdirTemp("", "outbox-save-failure-")
	must(e == nil, "failure directory")
	defer os.RemoveAll(failureDir)
	fileStore, e := outbox.OpenStore(failureDir)
	must(e == nil, "failure store")
	faultStore := &finalSaveFailure{Store: fileStore, fail: true}
	faultService, e := outbox.New(faultStore, failureRelay.Addr())
	must(e == nil, "failure service")
	faultHTTP := httptest.NewServer(faultService)
	defer faultHTTP.Close()
	create(faultHTTP.URL, "lostsave", []string{"erin@example.test"}, string(raw))
	request(faultHTTP.URL, "POST", "/jobs/lostsave/attempt", nil, 500)
	reopened, e := outbox.New(fileStore, failureRelay.Addr())
	must(e == nil, "recovery after final save failure")
	reopenedHTTP := httptest.NewServer(reopened)
	defer reopenedHTTP.Close()
	states(request(reopenedHTTP.URL, "GET", "/jobs/lostsave", nil, 200), "unknown")
	request(reopenedHTTP.URL, "POST", "/jobs/lostsave/attempt", nil, 200)
	must(len(failureRelay.Records()) == 1, "acknowledged but unrecorded delivery resent")

	// Kill the actual server after the peer has consumed DATA but before replying.
	bodyRead := make(chan struct{})
	release := make(chan struct{})
	crashRelay, e := smtptest.Start(smtptest.Plan{BodyRead: bodyRead, Continue: release}, smtptest.Plan{})
	must(e == nil, "crash relay")
	defer crashRelay.Close()
	defer close(release)
	crashDir, e := os.MkdirTemp("", "outbox-crash-")
	must(e == nil, "crash store")
	defer os.RemoveAll(crashDir)
	base, process := launch(*binary, crashDir, crashRelay.Addr())
	running := true
	defer func() {
		if running {
			stop(process)
		}
	}()
	create(base, "crash", []string{"dana@example.test"}, string(raw))
	responseDone := make(chan struct{})
	go func() {
		resp, err := client.Post(base+"/jobs/crash/attempt", "application/json", nil)
		if err == nil {
			resp.Body.Close()
		}
		close(responseDone)
	}()
	select {
	case <-bodyRead:
	case <-time.After(5 * time.Second):
		panic("DATA did not arrive")
	}
	// GET and a different job must stay responsive while this submission waits;
	// competing mutators of this same job must be rejected.
	active := request(base, "GET", "/jobs/crash", nil, 200)
	states(active, "in_flight")
	request(base, "POST", "/jobs/crash/attempt", nil, 409)
	request(base, "POST", "/jobs/crash/resolve", map[string]any{"revision": active.Revision, "decisions": []map[string]string{{"address": "dana@example.test", "action": "retry"}}}, 409)
	create(base, "parallel", []string{"frank@example.test"}, string(raw))
	states(request(base, "POST", "/jobs/parallel/attempt", nil, 200), "delivered")
	// The durable checkpoint must precede any DATA bytes.
	disk, e := os.ReadFile(filepath.Join(crashDir, "crash.json"))
	must(e == nil, "checkpoint file")
	var checkpoint Snapshot
	must(json.Unmarshal(disk, &checkpoint) == nil, "checkpoint JSON")
	states(checkpoint, "in_flight")
	stop(process)
	running = false
	<-responseDone
	base, process = launch(*binary, crashDir, crashRelay.Addr())
	running = true
	unknown := request(base, "GET", "/jobs/crash", nil, 200)
	ustates := states(unknown, "unknown")
	request(base, "POST", "/jobs/crash/attempt", nil, 200)
	must(len(crashRelay.Records()) == 2, "unknown automatically resent")
	resolve := func(revision uint64, decisions []map[string]string, status int) Snapshot {
		return request(base, "POST", "/jobs/crash/resolve", map[string]any{"revision": revision, "decisions": decisions}, status)
	}
	resolve(unknown.Revision-1, []map[string]string{{"address": "dana@example.test", "action": "retry"}}, 409)
	resolve(unknown.Revision, []map[string]string{{"address": "dana@example.test", "action": "retry"}, {"address": "absent@example.test", "action": "accept"}}, 400)
	unchanged := request(base, "GET", "/jobs/crash", nil, 200)
	states(unchanged, "unknown")
	must(unchanged.Revision == unknown.Revision, "invalid decisions changed revision")
	retriable := resolve(unknown.Revision, []map[string]string{{"address": "dana@example.test", "action": "retry"}}, 200)
	states(retriable, "retryable")
	must(retriable.Revision > unknown.Revision, "resolution revision")
	recovered := request(base, "POST", "/jobs/crash/attempt", nil, 200)
	rstates := states(recovered, "delivered")
	stop(process)
	running = false
	base, process = launch(*binary, crashDir, crashRelay.Addr())
	running = true
	states(request(base, "GET", "/jobs/crash", nil, 200), "delivered")
	report := Report{Stages: []Stage{{"partial", pstates}, {"unknown", ustates}, {"resolved", rstates}}}
	data, _ := json.MarshalIndent(report, "", "  ")
	must(os.MkdirAll("reports", 0700) == nil, "report directory")
	must(os.WriteFile("reports/probe.json", data, 0600) == nil, "probe report")
	fmt.Println("PRODUCTION_CONSUMER partial=3 retry-envelope=bob crash=in_flight restart=unknown explicit-retry=delivered final-save=unknown parallel=responsive")
}
