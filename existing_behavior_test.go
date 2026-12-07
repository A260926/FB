package scs

import (
	"context"
	"net/http"
	"net/http/httptest"
	"testing"
	"time"

	"github.com/alexedwards/scs/v2/memstore"
)

func TestSessionBaseline(t *testing.T) {
	s := New()
	s.Store.(*memstore.MemStore).StopCleanup()
	s.Store = memstore.NewWithCleanupInterval(0)
	s.Cookie.Secure = false
	h := s.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch r.URL.Path {
		case "/put":
			s.Put(r.Context(), "name", "alice")
		case "/get":
			if got := s.GetString(r.Context(), "name"); got != "alice" {
				t.Errorf("name=%q", got)
			}
		case "/renew":
			if err := s.RenewToken(r.Context()); err != nil {
				t.Error(err)
			}
		case "/destroy":
			if err := s.Destroy(r.Context()); err != nil {
				t.Error(err)
			}
		}
		w.Write([]byte("ok"))
	}))
	request := func(path string, cookie *http.Cookie) *httptest.ResponseRecorder {
		r := httptest.NewRequest("GET", "http://example.test"+path, nil)
		if cookie != nil {
			r.AddCookie(cookie)
		}
		w := httptest.NewRecorder()
		h.ServeHTTP(w, r)
		if w.Code != 200 || w.Body.String() != "ok" {
			t.Fatalf("response %d %q", w.Code, w.Body.String())
		}
		return w
	}
	cookies := request("/put", nil).Result().Cookies()
	if len(cookies) != 1 || cookies[0].Value == "" {
		t.Fatal("missing creation cookie")
	}
	old := cookies[0]
	request("/get", old)
	t.Log("OBS middleware cookie roundtrip: name=alice")
	newCookies := request("/renew", old).Result().Cookies()
	if len(newCookies) != 1 || newCookies[0].Value == old.Value {
		t.Fatal("token not renewed")
	}
	ctx, err := s.Load(context.Background(), old.Value)
	if err != nil || s.GetString(ctx, "name") != "" {
		t.Fatalf("old token retained: %v", err)
	}
	request("/get", newCookies[0])
	t.Log("OBS renewal: new token retains values; old token absent")
	deleted := request("/destroy", newCookies[0]).Result().Cookies()
	if len(deleted) != 1 || deleted[0].MaxAge >= 0 || deleted[0].Expires.After(time.Now()) {
		t.Fatal("missing deletion cookie")
	}
	ctx, err = s.Load(context.Background(), newCookies[0].Value)
	if err != nil || s.GetString(ctx, "name") != "" {
		t.Fatalf("destroy did not remove token: %v", err)
	}
	t.Log("OBS destroy: cookie deleted and token absent")
}
