//go:build taskfeature

// Independent HTTP consumer, not an implementation of the rotation feature.
package main

import (
	"bytes"
	"fmt"
	"github.com/alexedwards/scs/v2"
	"github.com/alexedwards/scs/v2/app"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"time"
)

func must(ok bool, v ...interface{}) {
	if !ok {
		panic(fmt.Sprint(v...))
	}
}
func main() {
	watchdog := time.AfterFunc(15*time.Second, func() { fmt.Fprintln(os.Stderr, "PROBE_TIMEOUT"); os.Exit(1) })
	defer watchdog.Stop()
	old := bytes.Repeat([]byte{0x21}, 32)
	next := bytes.Repeat([]byte{0x42}, 32)
	c, e := scs.NewRotatingCodec("amber", map[string][]byte{"amber": old}, true)
	must(e == nil, e)
	d := app.NewDemo(c)
	s := httptest.NewServer(d.Handler)
	defer s.Close()
	client := s.Client()
	request := func(route, cookie string) (string, *http.Response) {
		r, _ := http.NewRequest("GET", s.URL+route, nil)
		if cookie != "" {
			r.Header.Set("Cookie", cookie)
		}
		resp, e := client.Do(r)
		must(e == nil, e)
		b, e := io.ReadAll(resp.Body)
		resp.Body.Close()
		must(e == nil && resp.StatusCode == 200, resp.Status, string(b), e)
		return string(b), resp
	}
	_, r := request("/login", "")
	cs := r.Cookies()
	must(len(cs) == 1, cs)
	token := cs[0].Value
	cookie := cs[0].Name + "=" + token
	before, found, e := d.Store.Find(token)
	must(e == nil && found, found, e)
	deadline, _, e := c.Decode(before)
	must(e == nil, e)
	e = c.ReplaceKeys("blue", map[string][]byte{"amber": old, "blue": next})
	must(e == nil, e)
	text, r := request("/profile", cookie)
	must(text == "mira:1" && len(r.Cookies()) == 0, text, r.Header)
	after, found, e := d.Store.Find(token)
	must(e == nil && found && !bytes.Equal(before, after), "no persisted migration", e)
	prefix := append([]byte("SCSENC1\x00"), 4)
	prefix = append(prefix, []byte("blue")...)
	must(bytes.HasPrefix(after, prefix), "wrong primary")
	expiry2, values, e := c.Decode(after)
	must(e == nil && expiry2.Equal(deadline) && values["user"] == "mira", expiry2, deadline, values, e)
	// The migrated record remains usable after the old key is retired.
	must(c.ReplaceKeys("blue", map[string][]byte{"blue": next}) == nil, "retire")
	text, _ = request("/profile", cookie)
	must(text == "mira:1", text)
	text, _ = request("/visit", cookie)
	must(text == "2", text)
	_, _ = request("/logout", cookie)
	_, found, e = d.Store.Find(token)
	must(!found && e == nil, "logout", e)
	// Verify the optional store capability is atomic and preserves expired state.
	cas, ok := interface{}(d.Store).(interface {
		CompareAndSwap(string, []byte, []byte) (bool, error)
	})
	must(ok, "memstore CAS missing")
	must(d.Store.Commit("expired", []byte("before"), time.Now().Add(-time.Second)) == nil, "expired fixture")
	swapped, e := cas.CompareAndSwap("expired", []byte("before"), []byte("after"))
	must(!swapped && e == nil, "expired revived", e)
	fmt.Println("PRODUCTION_ROTATION profile=mira:1 token_unchanged=true set_cookie_on_read=0 stored_primary=blue visits_after_write=2 logout_deleted=true")
}
