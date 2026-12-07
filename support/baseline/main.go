package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"reflect"
	"time"

	scs "github.com/alexedwards/scs/v2"
	"github.com/alexedwards/scs/v2/memstore"
)

type observedStore struct {
	*memstore.MemStore
	finds, commits, deletes int
	failure                 error
}

func (s *observedStore) Find(token string) ([]byte, bool, error) {
	s.finds++
	if s.failure != nil {
		return nil, false, s.failure
	}
	return s.MemStore.Find(token)
}
func (s *observedStore) Commit(token string, b []byte, expiry time.Time) error {
	s.commits++
	return s.MemStore.Commit(token, b, expiry)
}
func (s *observedStore) Delete(token string) error { s.deletes++; return s.MemStore.Delete(token) }

type observedCodec struct {
	scs.Codec
	decodes int
	failure error
}

func (c *observedCodec) Decode(b []byte) (time.Time, map[string]interface{}, error) {
	c.decodes++
	if c.failure != nil {
		return time.Time{}, nil, c.failure
	}
	return c.Codec.Decode(b)
}

type observation struct {
	Name    string `json:"name"`
	Finds   int    `json:"finds"`
	Decodes int    `json:"decodes"`
	Commits int    `json:"commits"`
	Deletes int    `json:"deletes"`
	Handler bool   `json:"handler"`
	Errors  int    `json:"errors"`
	Status  int    `json:"status"`
	Body    string `json:"body"`
	Cookie  bool   `json:"cookie"`
}

func check(ok bool, message string) {
	if !ok {
		panic(message)
	}
}
func main() {
	m := scs.New()
	m.Store.(*memstore.MemStore).StopCleanup()
	store := &observedStore{MemStore: memstore.NewWithCleanupInterval(0)}
	codec := &observedCodec{Codec: scs.GobCodec{}}
	m.Store = store
	m.Codec = codec
	ctx, err := m.Load(context.Background(), "")
	check(err == nil, "seed load")
	m.Put(ctx, "user", "alice")
	token, _, err := m.Commit(ctx)
	check(err == nil, "seed commit")
	failure := errors.New("baseline store unavailable")
	var results []observation
	run := func(name string, idle time.Duration, storeFail, codecFail error, cookie bool, handler func(http.ResponseWriter, *http.Request)) observation {
		store.finds, store.commits, store.deletes = 0, 0, 0
		store.failure, codec.failure, codec.decodes, m.IdleTimeout = storeFail, codecFail, 0, idle
		called, errorsSeen := false, 0
		m.ErrorFunc = func(w http.ResponseWriter, r *http.Request, got error) {
			errorsSeen++
			check(errors.Is(got, failure), "original error identity")
			w.WriteHeader(http.StatusServiceUnavailable)
			_, _ = w.Write([]byte("unavailable"))
		}
		r := httptest.NewRequest("GET", "http://example.invalid/public", nil)
		if cookie {
			r.AddCookie(&http.Cookie{Name: m.Cookie.Name, Value: token})
		}
		w := httptest.NewRecorder()
		m.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { called = true; handler(w, r) })).ServeHTTP(w, r)
		result := observation{name, store.finds, codec.decodes, store.commits, store.deletes, called, errorsSeen, w.Code, w.Body.String(), w.Header().Get("Set-Cookie") != ""}
		results = append(results, result)
		return result
	}
	public := func(w http.ResponseWriter, r *http.Request) { _, _ = w.Write([]byte("public")) }
	a := run("untouched-cookie", 0, nil, nil, true, public)
	check(a.Finds == 1 && a.Decodes == 1 && a.Commits == 0 && a.Body == "public" && !a.Cookie, "eager lookup without access")
	b := run("untouched-cookie-idle", time.Minute, nil, nil, true, public)
	check(b.Finds == 1 && b.Decodes == 1 && b.Commits == 1 && b.Cookie, "eager idle renewal")
	c := run("read", 0, nil, nil, true, func(w http.ResponseWriter, r *http.Request) { _, _ = w.Write([]byte(m.GetString(r.Context(), "user"))) })
	check(c.Body == "alice" && c.Finds == 1 && c.Decodes == 1, "actual session getter")
	d := run("write-preserves-user", 0, nil, nil, true, func(w http.ResponseWriter, r *http.Request) {
		m.Put(r.Context(), "draft", "saved")
		_, _ = w.Write([]byte(m.GetString(r.Context(), "user")))
	})
	check(d.Body == "alice" && d.Commits == 1 && d.Cookie, "actual write and cookie")
	e := run("store-error-unused", 0, failure, nil, true, public)
	check(!e.Handler && e.Errors == 1 && e.Status == 503 && e.Body == "unavailable" && e.Commits == 0 && !e.Cookie, "eager store error abort")
	f := run("decode-error-unused", 0, nil, failure, true, public)
	check(!f.Handler && f.Decodes == 1 && f.Errors == 1 && f.Status == 503, "eager codec error abort")
	g := run("untouched-no-cookie", 0, nil, nil, false, public)
	check(g.Finds == 0 && g.Decodes == 0 && g.Commits == 0 && !g.Cookie, "empty token normal request")
	_, exists := reflect.TypeOf(m).MethodByName("LazyLoadAndSave")
	check(!exists, "lazy entry not yet implemented")
	raw, err := json.Marshal(struct {
		Cases      []observation `json:"cases"`
		LazyExists bool          `json:"lazyExists"`
	}{results, exists})
	check(err == nil, "marshal")
	fmt.Println("BASELINE_OK", string(raw))
}
