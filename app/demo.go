// application context, not part of upstream SCS.
package app

import (
	"fmt"
	"github.com/alexedwards/scs/v2"
	"github.com/alexedwards/scs/v2/memstore"
	"net/http"
)

type Demo struct {
	Manager *scs.SessionManager
	Store   *memstore.MemStore
	Handler http.Handler
}

func NewDemo(codec scs.Codec) *Demo {
	store := memstore.NewWithCleanupInterval(0)
	s := scs.New()
	s.Store.(*memstore.MemStore).StopCleanup()
	s.Store = store
	if codec != nil {
		s.Codec = codec
	}
	mux := http.NewServeMux()
	mux.HandleFunc("/login", func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "user", "mira")
		s.Put(r.Context(), "visits", 1)
		fmt.Fprint(w, "signed in")
	})
	mux.HandleFunc("/profile", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "%s:%d", s.GetString(r.Context(), "user"), s.GetInt(r.Context(), "visits"))
	})
	mux.HandleFunc("/visit", func(w http.ResponseWriter, r *http.Request) {
		n := s.GetInt(r.Context(), "visits") + 1
		s.Put(r.Context(), "visits", n)
		fmt.Fprintf(w, "%d", n)
	})
	mux.HandleFunc("/logout", func(w http.ResponseWriter, r *http.Request) {
		if e := s.Destroy(r.Context()); e != nil {
			http.Error(w, e.Error(), 500)
			return
		}
		fmt.Fprint(w, "signed out")
	})
	return &Demo{s, store, s.LoadAndSave(mux)}
}
