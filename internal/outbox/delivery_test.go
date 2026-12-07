package outbox_test

import (
	"bytes"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"sync"
	"testing"
	"time"

	"example.com/mailoutbox/internal/outbox"
	"example.com/mailoutbox/internal/smtptest"
	"example.com/mailoutbox/task_support/taskcheck"
)

const orderFrom = "orders@example.test"

var httpClient = &http.Client{Timeout: 10 * time.Second}

func loadFixture(t *testing.T) string {
	t.Helper()
	raw, err := os.ReadFile("../../fixtures/order.eml")
	if err != nil {
		t.Fatal(err)
	}
	return string(raw)
}

// snap mirrors the wire shape, independent of the service struct.
type snapRecipient struct {
	Address string `json:"address"`
	State   string `json:"state"`
}
type snap struct {
	State      string          `json:"state"`
	Revision   uint64          `json:"revision"`
	Recipients []snapRecipient `json:"recipients"`
}

func doJSON(t *testing.T, base, method, path string, body any) (*http.Response, snap) {
	t.Helper()
	var reader io.Reader
	if body != nil {
		data, err := json.Marshal(body)
		if err != nil {
			t.Fatal(err)
		}
		reader = bytes.NewReader(data)
	}
	req, err := http.NewRequest(method, base+path, reader)
	if err != nil {
		t.Fatal(err)
	}
	resp, err := httpClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	data, _ := io.ReadAll(resp.Body)
	resp.Body.Close()
	var s snap
	if resp.StatusCode < 300 && len(data) > 0 {
		if err := json.Unmarshal(data, &s); err != nil {
			t.Fatal(err)
		}
	}
	return resp, s
}

func postAsync(base, path string) {
	req, err := http.NewRequest("POST", base+path, nil)
	if err != nil {
		return
	}
	resp, err := httpClient.Do(req)
	if err == nil {
		resp.Body.Close()
	}
}

func startService(t *testing.T, dir, relay string) *httptest.Server {
	t.Helper()
	store, err := outbox.OpenStore(dir)
	if err != nil {
		t.Fatal(err)
	}
	return startFromStore(t, store, relay)
}

func startFromStore(t *testing.T, store outbox.Store, relay string) *httptest.Server {
	t.Helper()
	s, err := outbox.New(store, relay)
	if err != nil {
		t.Fatal(err)
	}
	srv := httptest.NewServer(s)
	t.Cleanup(srv.Close)
	return srv
}

func createJob(t *testing.T, base, id string, to []string, raw string) {
	t.Helper()
	resp, _ := doJSON(t, base, "POST", "/jobs", outbox.Job{ID: id, From: orderFrom, To: to, Message: raw})
	if resp.StatusCode != 201 {
		t.Fatalf("create %s: %d", id, resp.StatusCode)
	}
}

func assertStates(t *testing.T, s snap, want ...string) {
	t.Helper()
	if len(s.Recipients) != len(want) {
		t.Fatalf("recipient count=%d want=%d %+v", len(s.Recipients), len(want), s)
	}
	for i, w := range want {
		if s.Recipients[i].State != w {
			t.Fatalf("recipient %d %q=%s want=%s (full %+v)", i, s.Recipients[i].Address, s.Recipients[i].State, w, s)
		}
	}
}

func TestDeliveryPartition(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		raw := loadFixture(t)
		relay, err := smtptest.Start(
			smtptest.Plan{Rcpt: map[string]int{"bob@example.test": 450, "carol@example.test": 550}},
			smtptest.Plan{},
			smtptest.Plan{Final: 550},
		)
		if err != nil {
			t.Fatal(err)
		}
		defer relay.Close()
		dir := t.TempDir()
		srv := startService(t, dir, relay.Addr())

		createJob(t, srv.URL, "partial", []string{"alice@example.test", "bob@example.test", "carol@example.test"}, raw)
		resp, initial := doJSON(t, srv.URL, "GET", "/jobs/partial", nil)
		c.Check(resp.StatusCode == 200, "initial GET status %d", resp.StatusCode)
		assertStates(t, initial, outbox.StatePending, outbox.StatePending, outbox.StatePending)
		c.Check(initial.Revision == 1, "initial revision %d want 1", initial.Revision)

		// First attempt: alice delivered, bob retryable (4xx), carol rejected
		// (5xx). Only alice's successful RCPT set enters DATA.
		resp, first := doJSON(t, srv.URL, "POST", "/jobs/partial/attempt", nil)
		c.Check(resp.StatusCode == 200, "attempt status %d", resp.StatusCode)
		assertStates(t, first, outbox.StateDelivered, outbox.StateRetryable, outbox.StateRejected)
		c.Check(first.State == "partial", "aggregate state %q", first.State)
		c.Check(first.Revision > initial.Revision, "attempt revision unchanged")

		records := relay.Records()
		c.Check(len(records) == 1, "DATA count after first attempt %d", len(records))
		if len(records) == 1 {
			c.Check(strings.Join(records[0].Recipients, ",") == "alice@example.test", "first envelope %q", records[0].Recipients)
			c.Check(records[0].Body == strings.ReplaceAll(raw, "\r\n", "\n"), "first body not original")
		}

		// Second attempt retries only bob; delivered alice and rejected carol
		// must not be re-sent.
		resp, second := doJSON(t, srv.URL, "POST", "/jobs/partial/attempt", nil)
		c.Check(resp.StatusCode == 200, "second attempt status %d", resp.StatusCode)
		assertStates(t, second, outbox.StateDelivered, outbox.StateDelivered, outbox.StateRejected)
		c.Check(second.State == "partial", "aggregate state after second %q", second.State)
		records = relay.Records()
		c.Check(len(records) == 2, "DATA count after second attempt %d", len(records))
		if len(records) == 2 {
			c.Check(strings.Join(records[1].Recipients, ",") == "bob@example.test", "retry envelope %q", records[1].Recipients)
			c.Check(records[0].Body == records[1].Body, "retry body differs")
		}

		// Explicit final DATA 5xx is a permanent rejection.
		createJob(t, srv.URL, "finalreject", []string{"frank@example.test"}, raw)
		resp, fr := doJSON(t, srv.URL, "POST", "/jobs/finalreject/attempt", nil)
		c.Check(resp.StatusCode == 200, "final reject status %d", resp.StatusCode)
		assertStates(t, fr, outbox.StateRejected)
		c.Check(fr.State == "rejected", "final reject aggregate %q", fr.State)

		// A no-op attempt returns the snapshot and does not dial SMTP.
		before := len(relay.Records())
		resp, noop := doJSON(t, srv.URL, "POST", "/jobs/finalreject/attempt", nil)
		c.Check(resp.StatusCode == 200, "noop status %d", resp.StatusCode)
		assertStates(t, noop, outbox.StateRejected)
		c.Check(noop.Revision == fr.Revision, "noop attempt changed revision %d->%d", noop.Revision, fr.Revision)
		c.Check(len(relay.Records()) == before, "noop attempt dialed SMTP")

		// All delivered keeps the legacy sent label.
		createJob(t, srv.URL, "allsent", []string{"gina@example.test", "hank@example.test"}, raw)
		resp, all := doJSON(t, srv.URL, "POST", "/jobs/allsent/attempt", nil)
		c.Check(resp.StatusCode == 200, "all status %d", resp.StatusCode)
		assertStates(t, all, outbox.StateDelivered, outbox.StateDelivered)
		c.Check(all.State == "sent", "all-delivered aggregate %q", all.State)

		// Immutable body and Message-ID are reused across submissions.
		records = relay.Records()
		c.Check(len(records) == 4, "total DATA submissions %d", len(records))
		for i := 1; i < len(records); i++ {
			c.Check(records[i].Body == records[0].Body, "submission %d body changed", i)
		}
	})
}

func TestDeliveryRecovery(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		raw := loadFixture(t)

		// A lost final acknowledgement makes the accepted set unknown and a
		// later attempt must not resend it automatically.
		dropRelay, err := smtptest.Start(smtptest.Plan{DropAfterBody: true}, smtptest.Plan{})
		if err != nil {
			t.Fatal(err)
		}
		defer dropRelay.Close()
		dir := t.TempDir()
		srv := startService(t, dir, dropRelay.Addr())
		createJob(t, srv.URL, "lost", []string{"ivy@example.test"}, raw)
		resp, lost := doJSON(t, srv.URL, "POST", "/jobs/lost/attempt", nil)
		c.Check(resp.StatusCode == 200, "lost-reply status %d", resp.StatusCode)
		assertStates(t, lost, outbox.StateUnknown)
		c.Check(lost.State == "unknown", "aggregate %q", lost.State)
		records := dropRelay.Records()
		c.Check(len(records) == 1, "lost reply DATA count %d", len(records))

		resp, again := doJSON(t, srv.URL, "POST", "/jobs/lost/attempt", nil)
		c.Check(resp.StatusCode == 200, "unknown resend status %d", resp.StatusCode)
		assertStates(t, again, outbox.StateUnknown)
		c.Check(again.Revision == lost.Revision, "unknown attempt changed revision")
		c.Check(len(dropRelay.Records()) == 1, "unknown was automatically resent")

		// Operator resolution: accept -> delivered.
		resp, resolved := doJSON(t, srv.URL, "POST", "/jobs/lost/resolve", outbox.ResolveRequest{
			Revision:  lost.Revision,
			Decisions: []outbox.Decision{{Address: "ivy@example.test", Action: "accept"}},
		})
		c.Check(resp.StatusCode == 200, "resolve status %d", resp.StatusCode)
		assertStates(t, resolved, outbox.StateDelivered)
		c.Check(resolved.State == "sent", "resolved aggregate %q", resolved.State)
		c.Check(resolved.Revision > lost.Revision, "resolve revision did not increase")

		// Restart preserves the operator decision.
		store, err := outbox.OpenStore(dir)
		if err != nil {
			t.Fatal(err)
		}
		rsrv := startFromStore(t, store, dropRelay.Addr())
		_, after := doJSON(t, rsrv.URL, "GET", "/jobs/lost", nil)
		assertStates(t, after, outbox.StateDelivered)
		c.Check(after.Revision == resolved.Revision, "restart revision %d want %d", after.Revision, resolved.Revision)

		// Final 250 acknowledged but the complete delivered snapshot write
		// fails: 500 is returned, the durable in_flight checkpoint recovers to
		// unknown, and no automatic resend happens.
		failRelay, err := smtptest.Start(smtptest.Plan{})
		if err != nil {
			t.Fatal(err)
		}
		defer failRelay.Close()
		failDir := t.TempDir()
		files, err := outbox.OpenStore(failDir)
		if err != nil {
			t.Fatal(err)
		}
		fault := &failFinalStore{Store: files, fail: true}
		faultSrv := startFromStore(t, fault, failRelay.Addr())
		createJob(t, faultSrv.URL, "acked", []string{"jane@example.test"}, raw)
		resp, _ = doJSON(t, faultSrv.URL, "POST", "/jobs/acked/attempt", nil)
		c.Check(resp.StatusCode == 500, "acked final-save status %d want 500", resp.StatusCode)
		c.Check(len(failRelay.Records()) == 1, "acked attempt DATA count %d", len(failRelay.Records()))

		reopenFiles, err := outbox.OpenStore(failDir)
		if err != nil {
			t.Fatal(err)
		}
		reopenedSrv := startFromStore(t, reopenFiles, failRelay.Addr())
		_, recovered := doJSON(t, reopenedSrv.URL, "GET", "/jobs/acked", nil)
		assertStates(t, recovered, outbox.StateUnknown)
		resp, noop := doJSON(t, reopenedSrv.URL, "POST", "/jobs/acked/attempt", nil)
		c.Check(resp.StatusCode == 200, "unknown attempt status %d", resp.StatusCode)
		assertStates(t, noop, outbox.StateUnknown)
		c.Check(len(failRelay.Records()) == 1, "acknowledged delivery was resent: DATA=%d", len(failRelay.Records()))

		// A durable in_flight checkpoint written before DATA must become
		// unknown on restart even though no DATA was ever sent.
		crashRelay, err := smtptest.Start(smtptest.Plan{})
		if err != nil {
			t.Fatal(err)
		}
		defer crashRelay.Close()
		crashDir := t.TempDir()
		crashFiles, err := outbox.OpenStore(crashDir)
		if err != nil {
			t.Fatal(err)
		}
		pre := outbox.Job{
			ID:       "inflight",
			From:     orderFrom,
			To:       []string{"kyle@example.test"},
			Message:  raw,
			State:    "partial",
			Revision: 7,
			Recipients: []outbox.Recipient{
				{Address: "kyle@example.test", State: outbox.StateInFlight},
			},
		}
		if err := crashFiles.Save(pre); err != nil {
			t.Fatal(err)
		}
		rs := startFromStore(t, crashFiles, crashRelay.Addr())
		_, recoveredSnap := doJSON(t, rs.URL, "GET", "/jobs/inflight", nil)
		assertStates(t, recoveredSnap, outbox.StateUnknown)
		c.Check(recoveredSnap.Revision > 7, "recovery did not advance revision: %d", recoveredSnap.Revision)
		c.Check(len(crashRelay.Records()) == 0, "recovery dialed SMTP")
	})
}

// failFinalStore simulates a store whose final delivered snapshot write fails
// after the in_flight checkpoint reached disk. The checkpoint itself (no
// delivered recipient) still persists.
type failFinalStore struct {
	outbox.Store
	mu   sync.Mutex
	fail bool
}

func (f *failFinalStore) Save(j outbox.Job) error {
	f.mu.Lock()
	fail := f.fail
	f.mu.Unlock()
	if fail {
		for _, r := range j.Recipients {
			if r.State == outbox.StateDelivered {
				return errors.New("controlled final snapshot failure")
			}
		}
	}
	return f.Store.Save(j)
}

func TestDeliveryHTTP(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		raw := loadFixture(t)

		// Concurrent attempt/resolve on the same job conflicts; another job and
		// GET stay responsive while SMTP is blocked.
		bodyRead := make(chan struct{})
		release := make(chan struct{})
		relay, err := smtptest.Start(smtptest.Plan{BodyRead: bodyRead, Continue: release}, smtptest.Plan{})
		if err != nil {
			t.Fatal(err)
		}
		defer relay.Close()
		var releaseOnce sync.Once
		defer releaseOnce.Do(func() { close(release) })
		dir := t.TempDir()
		srv := startService(t, dir, relay.Addr())
		createJob(t, srv.URL, "active", []string{"lee@example.test"}, raw)

		attemptDone := make(chan struct{})
		go func() {
			postAsync(srv.URL, "/jobs/active/attempt")
			close(attemptDone)
		}()
		select {
		case <-bodyRead:
		case <-time.After(5 * time.Second):
			t.Fatal("DATA never reached the peer")
		}

		resp, active := doJSON(t, srv.URL, "GET", "/jobs/active", nil)
		c.Check(resp.StatusCode == 200, "GET during SMTP status %d", resp.StatusCode)
		assertStates(t, active, outbox.StateInFlight)

		resp, _ = doJSON(t, srv.URL, "POST", "/jobs/active/attempt", nil)
		c.Check(resp.StatusCode == 409, "overlapping attempt status %d", resp.StatusCode)
		resp, _ = doJSON(t, srv.URL, "POST", "/jobs/active/resolve", outbox.ResolveRequest{
			Revision:  active.Revision,
			Decisions: []outbox.Decision{{Address: "lee@example.test", Action: "retry"}},
		})
		c.Check(resp.StatusCode == 409, "overlapping resolve status %d", resp.StatusCode)

		createJob(t, srv.URL, "parallel", []string{"mona@example.test"}, raw)
		resp, parallel := doJSON(t, srv.URL, "POST", "/jobs/parallel/attempt", nil)
		c.Check(resp.StatusCode == 200, "parallel attempt status %d", resp.StatusCode)
		assertStates(t, parallel, outbox.StateDelivered)

		releaseOnce.Do(func() { close(release) })
		<-attemptDone
		resp, done := doJSON(t, srv.URL, "POST", "/jobs/active/attempt", nil)
		c.Check(resp.StatusCode == 200, "attempt after release status %d", resp.StatusCode)
		assertStates(t, done, outbox.StateDelivered)
		resp, noop := doJSON(t, srv.URL, "POST", "/jobs/active/attempt", nil)
		c.Check(resp.StatusCode == 200, "noop status %d", resp.StatusCode)
		c.Check(noop.Revision == done.Revision, "noop changed revision %d->%d", done.Revision, noop.Revision)

		// Resolve validation and revision rules against unknown recipients.
		unknownRelay, err := smtptest.Start(smtptest.Plan{DropAfterBody: true})
		if err != nil {
			t.Fatal(err)
		}
		defer unknownRelay.Close()
		usrv := startService(t, t.TempDir(), unknownRelay.Addr())
		createJob(t, usrv.URL, "resolve", []string{"ned@example.test", "olga@example.test"}, raw)
		_, unknown := doJSON(t, usrv.URL, "POST", "/jobs/resolve/attempt", nil)
		assertStates(t, unknown, outbox.StateUnknown, outbox.StateUnknown)

		bad := []struct {
			payload any
			status  int
		}{
			{map[string]any{"revision": unknown.Revision - 1, "decisions": []map[string]string{{"address": "ned@example.test", "action": "accept"}}}, 409},
			{map[string]any{"revision": unknown.Revision, "decisions": []map[string]string{}}, 400},
			{map[string]any{"revision": unknown.Revision, "decisions": []map[string]string{{"address": "absent@example.test", "action": "accept"}}}, 400},
			{map[string]any{"revision": unknown.Revision, "decisions": []map[string]string{{"address": "ned@example.test", "action": "explode"}}}, 400},
			{map[string]any{"revision": unknown.Revision, "decisions": []map[string]string{{"address": "ned@example.test", "action": "accept"}, {"address": "ned@example.test", "action": "retry"}}}, 400},
		}
		for i, b := range bad {
			resp, _ := doJSON(t, usrv.URL, "POST", "/jobs/resolve/resolve", b.payload)
			c.Check(resp.StatusCode == b.status, "bad resolve %d status %d want %d", i, resp.StatusCode, b.status)
		}
		_, unchanged := doJSON(t, usrv.URL, "GET", "/jobs/resolve", nil)
		assertStates(t, unchanged, outbox.StateUnknown, outbox.StateUnknown)
		c.Check(unchanged.Revision == unknown.Revision, "invalid resolves changed revision")

		// One atomic decision covering both unknown addresses.
		resp, resolved := doJSON(t, usrv.URL, "POST", "/jobs/resolve/resolve", map[string]any{
			"revision": unknown.Revision,
			"decisions": []map[string]string{
				{"address": "ned@example.test", "action": "accept"},
				{"address": "olga@example.test", "action": "abandon"},
			},
		})
		c.Check(resp.StatusCode == 200, "resolve status %d", resp.StatusCode)
		assertStates(t, resolved, outbox.StateDelivered, outbox.StateRejected)
		c.Check(resolved.Revision > unknown.Revision, "resolve revision did not grow")

		// Missing job gives 404.
		resp, _ = doJSON(t, usrv.URL, "POST", "/jobs/nope/resolve", outbox.ResolveRequest{Revision: 1, Decisions: []outbox.Decision{{Address: "x@example.test", Action: "accept"}}})
		c.Check(resp.StatusCode == 404, "missing job resolve status %d", resp.StatusCode)

		// A persistence failure during resolve is 500 and applies no partial
		// decision set.
		failDir := t.TempDir()
		files, err := outbox.OpenStore(failDir)
		if err != nil {
			t.Fatal(err)
		}
		seed := outbox.Job{
			ID:       "rfail",
			From:     orderFrom,
			To:       []string{"pia@example.test", "quinn@example.test"},
			Message:  raw,
			State:    "unknown",
			Revision: 9,
			Recipients: []outbox.Recipient{
				{Address: "pia@example.test", State: outbox.StateUnknown},
				{Address: "quinn@example.test", State: outbox.StateUnknown},
			},
		}
		if err := files.Save(seed); err != nil {
			t.Fatal(err)
		}
		fault := &resolveFailStore{Store: files, fail: true}
		faultSrv := startFromStore(t, fault, unknownRelay.Addr())
		resp, _ = doJSON(t, faultSrv.URL, "POST", "/jobs/rfail/resolve", map[string]any{
			"revision": 9,
			"decisions": []map[string]string{
				{"address": "pia@example.test", "action": "accept"},
				{"address": "quinn@example.test", "action": "retry"},
			},
		})
		c.Check(resp.StatusCode == 500, "resolve save failure status %d", resp.StatusCode)

		checkFiles, err := outbox.OpenStore(failDir)
		if err != nil {
			t.Fatal(err)
		}
		checkSrv := startFromStore(t, checkFiles, unknownRelay.Addr())
		_, persisted := doJSON(t, checkSrv.URL, "GET", "/jobs/rfail", nil)
		assertStates(t, persisted, outbox.StateUnknown, outbox.StateUnknown)
		c.Check(persisted.Revision == 9, "failed resolve partially applied revision %d", persisted.Revision)
	})
}

// resolveFailStore fails any Save, simulating a persistence outage.
type resolveFailStore struct {
	outbox.Store
	mu   sync.Mutex
	fail bool
}

func (r *resolveFailStore) Save(j outbox.Job) error {
	r.mu.Lock()
	fail := r.fail
	r.mu.Unlock()
	if fail {
		return errors.New("controlled resolve save failure")
	}
	return r.Store.Save(j)
}
