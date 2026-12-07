package scs_test

import (
 "context"
 "net/http"
 "net/http/httptest"
 "testing"
 "github.com/alexedwards/scs/v2"
 "github.com/alexedwards/scs/v2/memstore"
)

func TestBaselineSessionLifecycle(t *testing.T) {
 s := scs.New()
 s.Store = memstore.NewWithCleanupInterval(0)
 h := s.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
  s.Put(r.Context(), "workspace", "alpha")
  w.WriteHeader(http.StatusCreated)
  _, _ = w.Write([]byte("saved"))
 }))
 w := httptest.NewRecorder()
 h.ServeHTTP(w, httptest.NewRequest("POST", "/workspace", nil))
 if w.Code != 201 || w.Body.String() != "saved" { t.Fatal(w.Code, w.Body.String()) }
 cookies := w.Result().Cookies()
 if len(cookies) != 1 || cookies[0].Value == "" { t.Fatal("missing session cookie") }
 ctx, err := s.Load(context.Background(), cookies[0].Value)
 if err != nil { t.Fatal(err) }
 if s.GetString(ctx,"workspace") != "alpha" { t.Fatal("lost session") }
 if err = s.Destroy(ctx); err != nil { t.Fatal(err) }
 fresh, err := s.Load(context.Background(), cookies[0].Value)
 if err != nil || s.Exists(fresh,"workspace") { t.Fatal("destroy did not remove session",err) }
 t.Log("BASELINE lifecycle cookie reload destroy OK")
}

func TestBaselineLegacyLastWriterWins(t *testing.T) {
 s := scs.New()
 s.Store = memstore.NewWithCleanupInterval(0)
 ctx, _ := s.Load(context.Background(), "")
 s.Put(ctx,"workspace","initial")
 token, _, err := s.Commit(ctx)
 if err != nil { t.Fatal(err) }
 a, err := s.Load(context.Background(),token); if err != nil { t.Fatal(err) }
 b, err := s.Load(context.Background(),token); if err != nil { t.Fatal(err) }
 s.Put(a,"workspace","first")
 if _,_,err = s.Commit(a); err != nil { t.Fatal(err) }
 s.Put(b,"workspace","second")
 if _,_,err = s.Commit(b); err != nil { t.Fatal(err) }
 current, err := s.Load(context.Background(),token)
 if err != nil || s.GetString(current,"workspace") != "second" { t.Fatal("legacy store contract changed",err) }
 t.Log("BASELINE legacy last writer wins observed")
}
