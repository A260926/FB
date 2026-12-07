package httprate

import (
	"context"
	"net/http"
	"net/http/httptest"
	"testing"
	"time"
)

func TestExistingAdmission(t *testing.T) {
	calls := 0
	rl := NewRateLimiter(3, time.Hour, WithKeyFuncs(func(r *http.Request) (string, error) { return r.Header.Get("X-Key"), nil }))
	h := rl.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { calls++; w.WriteHeader(200); w.Write([]byte("done")) }))
	request := func(key string) *httptest.ResponseRecorder {
		r := httptest.NewRequest("GET", "http://example.test/page", nil)
		r.Header.Set("X-Key", key)
		r = r.WithContext(WithIncrement(context.Background(), 2))
		w := httptest.NewRecorder()
		h.ServeHTTP(w, r)
		return w
	}
	w := request("alpha")
	if w.Code != 200 || w.Body.String() != "done" || w.Header().Get("X-RateLimit-Remaining") != "1" {
		t.Fatalf("alpha first: %d %q %v", w.Code, w.Body.String(), w.Header())
	}
	t.Log("OBS alpha weighted admission: 200 remaining=1")
	w = request("alpha")
	if w.Code != 429 || calls != 1 {
		t.Fatalf("alpha second: %d calls=%d", w.Code, calls)
	}
	t.Log("OBS alpha second weighted request: 429; business_calls=1")
	w = request("beta")
	if w.Code != 200 || w.Header().Get("X-RateLimit-Remaining") != "1" || calls != 2 {
		t.Fatalf("beta: %d calls=%d headers=%v", w.Code, calls, w.Header())
	}
	t.Log("OBS beta independent key: 200 remaining=1")
}
