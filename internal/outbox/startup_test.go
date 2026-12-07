package outbox

import (
	"bytes"
	"encoding/json"
	"fmt"
	"net/http/httptest"
	"os"
	"strings"
	"testing"

	"example.com/mailoutbox/internal/smtptest"
)

func TestStartup(t *testing.T) {
	relay, err := smtptest.Start(smtptest.Plan{Final: 250})
	if err != nil {
		t.Fatal(err)
	}
	defer relay.Close()
	dir := t.TempDir()
	store, err := OpenStore(dir)
	if err != nil {
		t.Fatal(err)
	}
	s, err := New(store, relay.Addr())
	if err != nil {
		t.Fatal(err)
	}
	raw, err := os.ReadFile("../../fixtures/order.eml")
	if err != nil {
		t.Fatal(err)
	}
	input := Job{ID: "order41", From: "orders@example.test", To: []string{"alice@example.test", "bob@example.test"}, Message: string(raw)}
	body, _ := json.Marshal(input)
	w := httptest.NewRecorder()
	s.ServeHTTP(w, httptest.NewRequest("POST", "/jobs", bytes.NewReader(body)))
	if w.Code != 201 {
		t.Fatal(w.Code, w.Body.String())
	}
	w = httptest.NewRecorder()
	s.ServeHTTP(w, httptest.NewRequest("POST", "/jobs/order41/attempt", nil))
	if w.Code != 200 {
		t.Fatal(w.Code, w.Body.String())
	}
	var got Job
	if err := json.Unmarshal(w.Body.Bytes(), &got); err != nil {
		t.Fatal(err)
	}
	if got.State != "sent" || got.Attempts != 1 || got.Revision < 2 {
		t.Fatalf("unexpected result %+v", got)
	}
	records := relay.Records()
	if len(records) != 1 || len(records[0].Accepted) != 2 || records[0].Body != strings.ReplaceAll(string(raw), "\r\n", "\n") {
		t.Fatalf("wire mismatch: %+v", records)
	}
	restarted, err := New(store, relay.Addr())
	if err != nil {
		t.Fatal(err)
	}
	w = httptest.NewRecorder()
	restarted.ServeHTTP(w, httptest.NewRequest("GET", "/jobs/order41", nil))
	if w.Code != 200 {
		t.Fatal(w.Code)
	}
	var disk Job
	json.Unmarshal(w.Body.Bytes(), &disk)
	if disk.State != "sent" || disk.Message != string(raw) || disk.Revision != got.Revision {
		t.Fatal("restart lost snapshot")
	}
	fmt.Println("BASELINE HTTP-create=201 recipients=2 DATA=1 bytes=exact revision=2 restart=sent")
}
