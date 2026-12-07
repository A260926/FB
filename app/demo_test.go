package app

import (
	"bytes"
	"github.com/alexedwards/scs/v2"
	"io"
	"net/http/httptest"
	"testing"
	"time"
)

func TestExistingSession(t *testing.T) {
	d := NewDemo(nil)
	request := func(route, cookie string) (string, *httptest.ResponseRecorder) {
		r := httptest.NewRequest("GET", route, nil)
		if cookie != "" {
			r.Header.Set("Cookie", cookie)
		}
		w := httptest.NewRecorder()
		d.Handler.ServeHTTP(w, r)
		b, e := io.ReadAll(w.Result().Body)
		if e != nil {
			t.Fatal(e)
		}
		if w.Code != 200 {
			t.Fatal(w.Code, string(b))
		}
		return string(b), w
	}
	text, w := request("/login", "")
	if text != "signed in" {
		t.Fatal(text)
	}
	cookies := w.Result().Cookies()
	if len(cookies) != 1 {
		t.Fatal(cookies)
	}
	token := cookies[0].Value
	cookie := cookies[0].Name + "=" + token
	before, found, e := d.Store.Find(token)
	if e != nil || !found {
		t.Fatal(found, e)
	}
	deadline, values, e := (scs.GobCodec{}).Decode(before)
	if e != nil || !deadline.After(time.Now()) || values["user"] != "mira" {
		t.Fatal(values, e)
	}
	text, w = request("/profile", cookie)
	if text != "mira:1" || len(w.Result().Cookies()) != 0 {
		t.Fatal(text, w.Header())
	}
	after, found, e := d.Store.Find(token)
	if e != nil || !found || !bytes.Equal(before, after) {
		t.Fatal("read-only rewrote record", e)
	}
	text, _ = request("/visit", cookie)
	if text != "2" {
		t.Fatal(text)
	}
	text, _ = request("/profile", cookie)
	if text != "mira:2" {
		t.Fatal(text)
	}
	text, w = request("/logout", cookie)
	if text != "signed out" || len(w.Result().Cookies()) != 1 || w.Result().Cookies()[0].MaxAge != -1 {
		t.Fatal(text, w.Header())
	}
	_, found, e = d.Store.Find(token)
	if e != nil || found {
		t.Fatal("logout retained session", e)
	}
	t.Log("BASELINE_SESSION login=mira visits=2 readonly_unchanged=true logout_deleted=true")
}
