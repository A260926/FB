package scs

import (
	"context"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"
	"time"
)

var errTestResolver = errors.New("resolver boom")

// recordedCall captures a single underlying store invocation.
type recordedCall struct {
	op     string // "find", "commit", "delete" or "all"
	token  string
	hasCtx bool
	ctx    context.Context
}

// recordingStore is a plain Store (and IterableStore) that records every key
// it is asked to touch.
type recordingStore struct {
	mu    sync.Mutex
	calls []recordedCall
	data  map[string][]byte
}

func newRecordingStore() *recordingStore {
	return &recordingStore{data: make(map[string][]byte)}
}

func (r *recordingStore) record(op, token string, hasCtx bool, ctx context.Context) {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.calls = append(r.calls, recordedCall{op: op, token: token, hasCtx: hasCtx, ctx: ctx})
}

func (r *recordingStore) Find(token string) ([]byte, bool, error) {
	r.record("find", token, false, nil)
	r.mu.Lock()
	defer r.mu.Unlock()
	b, ok := r.data[token]
	return b, ok, nil
}

func (r *recordingStore) Commit(token string, b []byte, expiry time.Time) error {
	r.record("commit", token, false, nil)
	r.mu.Lock()
	defer r.mu.Unlock()
	r.data[token] = b
	return nil
}

func (r *recordingStore) Delete(token string) error {
	r.record("delete", token, false, nil)
	r.mu.Lock()
	defer r.mu.Unlock()
	delete(r.data, token)
	return nil
}

func (r *recordingStore) All() (map[string][]byte, error) {
	r.record("all", "", false, nil)
	r.mu.Lock()
	defer r.mu.Unlock()
	out := make(map[string][]byte, len(r.data))
	for k, v := range r.data {
		out[k] = v
	}
	return out, nil
}

func (r *recordingStore) snapshotCalls() []recordedCall {
	r.mu.Lock()
	defer r.mu.Unlock()
	out := make([]recordedCall, len(r.calls))
	copy(out, r.calls)
	return out
}

func (r *recordingStore) snapshotKeys() []string {
	r.mu.Lock()
	defer r.mu.Unlock()
	out := make([]string, 0, len(r.data))
	for k := range r.data {
		out = append(out, k)
	}
	return out
}

func (r *recordingStore) callsSince(n int) []recordedCall {
	all := r.snapshotCalls()
	if n > len(all) {
		n = len(all)
	}
	return all[n:]
}

// recordingCtxStore is a CtxStore (and IterableCtxStore) using the same
// in-memory map, additionally recording the context it received.
type recordingCtxStore struct {
	recordingStore
}

func newRecordingCtxStore() *recordingCtxStore {
	return &recordingCtxStore{recordingStore: *newRecordingStore()}
}

func (r *recordingCtxStore) FindCtx(ctx context.Context, token string) ([]byte, bool, error) {
	r.record("find", token, true, ctx)
	r.mu.Lock()
	defer r.mu.Unlock()
	b, ok := r.data[token]
	return b, ok, nil
}

func (r *recordingCtxStore) CommitCtx(ctx context.Context, token string, b []byte, expiry time.Time) error {
	r.record("commit", token, true, ctx)
	r.mu.Lock()
	defer r.mu.Unlock()
	r.data[token] = b
	return nil
}

func (r *recordingCtxStore) DeleteCtx(ctx context.Context, token string) error {
	r.record("delete", token, true, ctx)
	r.mu.Lock()
	defer r.mu.Unlock()
	delete(r.data, token)
	return nil
}

func (r *recordingCtxStore) AllCtx(ctx context.Context) (map[string][]byte, error) {
	r.record("all", "", true, ctx)
	return r.recordingStore.All()
}

func testScope(tenant string) SessionScope {
	return SessionScope{
		Namespace: tenant,
		Cookie: SessionCookie{
			Name:     "session_" + tenant,
			Domain:   tenant + ".example",
			Path:     "/" + tenant,
			HttpOnly: true,
			SameSite: http.SameSiteLaxMode,
			Persist:  true,
		},
	}
}

func newScopedTestManager(store Store) *SessionManager {
	s := New()
	s.Store = store
	s.ResolveScope = func(r *http.Request) (SessionScope, error) {
		tenant := r.Header.Get("X-Tenant")
		if tenant == "resolver-error" {
			return SessionScope{}, errTestResolver
		}
		return testScope(tenant), nil
	}
	return s
}

// serve runs one request through LoadAndSave for the given tenant. handler is
// invoked as the business handler and may be nil.
func serve(s *SessionManager, tenant string, cookie *http.Cookie, handler http.HandlerFunc) *httptest.ResponseRecorder {
	r := httptest.NewRequest("GET", "http://multi.example/"+tenant, nil)
	if tenant != "" {
		r.Header.Set("X-Tenant", tenant)
	}
	if cookie != nil {
		r.AddCookie(cookie)
	}
	w := httptest.NewRecorder()
	h := s.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if handler != nil {
			handler(w, r)
		}
		w.Write([]byte("ok"))
	}))
	h.ServeHTTP(w, r)
	return w
}

func cookieFromResponse(t *testing.T, w *httptest.ResponseRecorder) *http.Cookie {
	t.Helper()
	cookies := w.Result().Cookies()
	if len(cookies) != 1 {
		t.Fatalf("expected exactly 1 Set-Cookie, got %d (%v)", len(cookies), w.Header().Values("Set-Cookie"))
	}
	return cookies[0]
}

func TestScopeSameTokenIsolatedAcrossTenants(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)

	// Tenant A creates a session.
	wA := serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "user", "alice")
	})
	cA := cookieFromResponse(t, wA)
	if cA.Name != "session_a" || cA.Domain != "a.example" || cA.Path != "/a" {
		t.Fatalf("tenant A cookie not written from scope snapshot: %+v", cA)
	}
	token := cA.Value

	keys := store.snapshotKeys()
	if len(keys) != 1 {
		t.Fatalf("expected 1 stored key, got %v", keys)
	}
	if !strings.HasPrefix(keys[0], "1:a\x1f") || !strings.HasSuffix(keys[0], token) {
		t.Fatalf("store key %q is not an unambiguous namespace/token key", keys[0])
	}
	keyA := keys[0]

	// Tenant B presents the exact same browser token.
	cB := &http.Cookie{Name: "session_b", Value: token}
	callsBefore := len(store.snapshotCalls())
	wB := serve(s, "b", cB, func(w http.ResponseWriter, r *http.Request) {
		if got := s.GetString(r.Context(), "user"); got != "" {
			t.Fatalf("tenant B saw tenant A data: %q", got)
		}
		s.Put(r.Context(), "user", "bob")
	})
	cookieFromResponse(t, wB)

	for _, call := range store.callsSince(callsBefore) {
		// No global-token lookup: every key must be tenant B namespaced.
		if !strings.HasPrefix(call.token, "1:b\x1f") {
			t.Fatalf("tenant B request touched non-B key %q (op %s)", call.token, call.op)
		}
		if call.token == token {
			t.Fatalf("raw global token %q used as store key", token)
		}
	}

	keys = store.snapshotKeys()
	if len(keys) != 2 {
		t.Fatalf("expected 2 isolated keys, got %v", keys)
	}
	if _, ok := store.data[keyA]; !ok {
		t.Fatal("tenant A session disappeared after tenant B request")
	}

	// Tenant A still resolves its own data with the same token.
	wA2 := serve(s, "a", cA, func(w http.ResponseWriter, r *http.Request) {
		if got := s.GetString(r.Context(), "user"); got != "alice" {
			t.Fatalf("tenant A lost its data: %q", got)
		}
	})
	if len(wA2.Result().Cookies()) != 0 {
		t.Fatal("unmodified tenant A session should not rewrite the cookie")
	}
}

func TestScopeRenewTokenRotateAndDestroy(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)

	w := serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "k", "v")
	})
	oldCookie := cookieFromResponse(t, w)
	oldKey := store.snapshotKeys()[0]

	// Renewal rotates within the tenant A namespace only.
	callsBefore := len(store.snapshotCalls())
	w = serve(s, "a", oldCookie, func(w http.ResponseWriter, r *http.Request) {
		if err := s.RenewToken(r.Context()); err != nil {
			t.Fatal(err)
		}
	})
	newCookie := cookieFromResponse(t, w)
	if newCookie.Value == oldCookie.Value {
		t.Fatal("token was not rotated")
	}
	var sawDeleteOld, sawCommitNew bool
	for _, call := range store.callsSince(callsBefore) {
		if !strings.HasPrefix(call.token, "1:a\x1f") {
			t.Fatalf("renewal touched foreign key %q", call.token)
		}
		if call.op == "delete" && call.token == oldKey {
			sawDeleteOld = true
		}
		if call.op == "commit" && strings.HasSuffix(call.token, newCookie.Value) {
			sawCommitNew = true
		}
	}
	if !sawDeleteOld || !sawCommitNew {
		t.Fatalf("renewal did not delete old / commit new key: %v", store.callsSince(callsBefore))
	}

	// Destroy deletes only the current tenant key and writes a scoped
	// deletion cookie.
	callsBefore = len(store.snapshotCalls())
	w = serve(s, "a", newCookie, func(w http.ResponseWriter, r *http.Request) {
		if err := s.Destroy(r.Context()); err != nil {
			t.Fatal(err)
		}
	})
	del := cookieFromResponse(t, w)
	if del.Name != "session_a" || del.Domain != "a.example" || del.Path != "/a" || del.MaxAge >= 0 {
		t.Fatalf("destroy cookie not scoped correctly: %+v", del)
	}
	for _, call := range store.callsSince(callsBefore) {
		if call.op == "delete" && !strings.HasPrefix(call.token, "1:a\x1f") {
			t.Fatalf("destroy touched foreign key %q", call.token)
		}
	}
}

func TestScopeMergeSessionStaysInsideNamespace(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)

	// Seed a tenant A session carrying mergeable data.
	w := serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "shared", "from-a")
	})
	sourceCookie := cookieFromResponse(t, w)
	sourceToken := sourceCookie.Value

	// Tenant B merging the same raw token must not find or delete it.
	callsBefore := len(store.snapshotCalls())
	serve(s, "b", &http.Cookie{Name: "session_b", Value: sourceToken}, func(w http.ResponseWriter, r *http.Request) {
		if err := s.MergeSession(r.Context(), sourceToken); err != nil {
			t.Fatal(err)
		}
		if got := s.GetString(r.Context(), "shared"); got != "" {
			t.Fatalf("tenant B merged tenant A data: %q", got)
		}
	})
	for _, call := range store.callsSince(callsBefore) {
		if !strings.HasPrefix(call.token, "1:b\x1f") {
			t.Fatalf("tenant B merge escaped its namespace: %+v", call)
		}
		if call.op == "delete" {
			t.Fatal("tenant B merge deleted a key it cannot see")
		}
	}

	// Tenant A can merge its own namespaced token into a fresh session.
	serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		if err := s.MergeSession(r.Context(), sourceToken); err != nil {
			t.Fatal(err)
		}
		if got := s.GetString(r.Context(), "shared"); got != "from-a" {
			t.Fatalf("tenant A merge failed, got %q", got)
		}
	})
}

func TestScopeSetTokenUsesNamespacedKey(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)

	serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		s.SetToken(r.Context(), "fixed-token")
		s.Put(r.Context(), "k", "v")
	})
	for _, key := range store.snapshotKeys() {
		if key == "fixed-token" || !strings.HasPrefix(key, "1:a\x1f") {
			t.Fatalf("SetToken stored under non-namespaced key %q", key)
		}
		if !strings.HasSuffix(key, "fixed-token") {
			t.Fatalf("namespaced key %q lost the token", key)
		}
	}
}

func TestScopeHashingHidesRawTokenAndStaysIsolated(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)
	s.HashTokenInStore = true

	w := serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "k", "v")
	})
	cA := cookieFromResponse(t, w)

	serve(s, "b", &http.Cookie{Name: "session_b", Value: cA.Value}, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "k", "b")
	})

	keys := store.snapshotKeys()
	if len(keys) != 2 {
		t.Fatalf("expected 2 isolated hashed keys, got %v", keys)
	}
	for _, key := range keys {
		if strings.Contains(key, cA.Value) {
			t.Fatalf("raw token exposed in store key %q", key)
		}
	}
	if keys[0] == keys[1] {
		t.Fatal("namespaces collapsed to the same hashed key")
	}

	// Unscoped hashing keeps the original hashToken behavior.
	unscoped := New()
	unscoped.Store = newRecordingStore()
	unscoped.HashTokenInStore = true
	ctx, err := unscoped.Load(context.Background(), "")
	if err != nil {
		t.Fatal(err)
	}
	unscoped.SetToken(ctx, "raw")
	if _, _, err := unscoped.Commit(ctx); err != nil {
		t.Fatal(err)
	}
	us := unscoped.Store.(*recordingStore).snapshotKeys()
	if len(us) != 1 || us[0] != hashToken("raw") {
		t.Fatalf("unscoped hashed key changed: %v", us)
	}
}

func TestScopeInvalidConfigAndResolverErrorsHaveZeroSideEffects(t *testing.T) {
	badScopes := []struct {
		name  string
		scope SessionScope
	}{
		{"empty namespace", SessionScope{Namespace: "", Cookie: testScope("x").Cookie}},
		{"empty cookie name", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Name = ""; return c }()}},
		{"space in cookie name", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Name = "bad name"; return c }()}},
		{"semicolon in cookie name", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Name = "bad;name"; return c }()}},
		{"equals in cookie name", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Name = "bad=name"; return c }()}},
		{"control char in cookie name", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Name = "bad\x07name"; return c }()}},
		{"path without leading slash", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Path = "relative"; return c }()}},
		{"semicolon in path", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Path = "/a;b"; return c }()}},
		{"control char in path", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Path = "/a\tb"; return c }()}},
		{"domain as URL", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Domain = "https://x.example"; return c }()}},
		{"domain with port", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Domain = "x.example:8080"; return c }()}},
		{"domain with semicolon", SessionScope{Namespace: "x", Cookie: func() SessionCookie { c := testScope("x").Cookie; c.Domain = "x.example;evil"; return c }()}},
	}

	for _, tc := range badScopes {
		t.Run(tc.name, func(t *testing.T) {
			store := newRecordingStore()
			s := New()
			s.Store = store
			var gotErr error
			s.ErrorFunc = func(w http.ResponseWriter, r *http.Request, err error) {
				gotErr = err
				http.Error(w, err.Error(), http.StatusInternalServerError)
			}
			s.ResolveScope = func(r *http.Request) (SessionScope, error) {
				return tc.scope, nil
			}

			handlerRan := false
			w := serve(s, "x", nil, func(w http.ResponseWriter, r *http.Request) {
				handlerRan = true
			})

			if gotErr == nil {
				t.Fatal("expected validation error through ErrorFunc")
			}
			if w.Code != http.StatusInternalServerError {
				t.Fatalf("expected 500, got %d", w.Code)
			}
			if handlerRan {
				t.Fatal("business handler ran for invalid scope")
			}
			if len(store.snapshotCalls()) != 0 {
				t.Fatalf("store was touched: %v", store.snapshotCalls())
			}
			if vals := w.Header().Values("Set-Cookie"); len(vals) != 0 {
				t.Fatalf("Set-Cookie written for invalid scope: %v", vals)
			}
		})
	}

	t.Run("resolver error", func(t *testing.T) {
		store := newRecordingStore()
		s := newScopedTestManager(store)
		var gotErr error
		s.ErrorFunc = func(w http.ResponseWriter, r *http.Request, err error) {
			gotErr = err
			http.Error(w, err.Error(), http.StatusInternalServerError)
		}
		handlerRan := false
		w := serve(s, "resolver-error", nil, func(w http.ResponseWriter, r *http.Request) {
			handlerRan = true
		})
		if !errors.Is(gotErr, errTestResolver) {
			t.Fatalf("resolver error not propagated: %v", gotErr)
		}
		if handlerRan || w.Code != 500 || len(store.snapshotCalls()) != 0 || len(w.Header().Values("Set-Cookie")) != 0 {
			t.Fatal("resolver error had side effects")
		}
	})
}

func TestScopeCookieValidationAcceptanceTable(t *testing.T) {
	valid := []SessionCookie{
		{Name: "session", Path: "/", Domain: ""},
		{Name: "session", Path: "/", Domain: "example.com"},
		{Name: "session", Path: "/", Domain: ".example.com"},
		{Name: "session", Path: "/", Domain: "a-b.example"},
		{Name: "session", Path: "/", Domain: "127.0.0.1"},
		{Name: "session", Path: "/a/b", Domain: "tenant.example"},
	}
	for i, c := range valid {
		if err := validateSessionScope(SessionScope{Namespace: "ns", Cookie: c}); err != nil {
			t.Errorf("case %d: expected valid cookie %+v, got %v", i, c, err)
		}
	}
}

func TestScopeCookieValuesUsedVerbatim(t *testing.T) {
	store := newRecordingStore()
	s := New()
	s.Store = store
	s.ResolveScope = func(r *http.Request) (SessionScope, error) {
		return SessionScope{
			Namespace: "custom",
			Cookie: SessionCookie{
				Name:        "totally_custom",
				Domain:      "custom.example",
				Path:        "/custom",
				HttpOnly:    false,
				SameSite:    http.SameSiteStrictMode,
				Secure:      true,
				Partitioned: true,
				Persist:     false,
			},
		}, nil
	}

	// No RememberMe: non-persistent scoped cookie carries no Max-Age/Expires.
	w := serve(s, "custom", nil, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "k", "v")
	})
	sc := w.Header().Get("Set-Cookie")
	for _, want := range []string{"totally_custom=", "Domain=custom.example", "Path=/custom", "SameSite=Strict", "Secure", "Partitioned"} {
		if !strings.Contains(sc, want) {
			t.Fatalf("cookie %q missing %q", sc, want)
		}
	}
	if strings.Contains(sc, "HttpOnly") {
		t.Fatalf("scope HttpOnly=false was merged with default: %q", sc)
	}
	if strings.Contains(sc, "Max-Age") || strings.Contains(sc, "Expires") {
		t.Fatalf("non-persistent scope cookie got expiry attributes: %q", sc)
	}

	// RememberMe still works with the scoped snapshot.
	w = serve(s, "custom", nil, func(w http.ResponseWriter, r *http.Request) {
		s.RememberMe(r.Context(), true)
		s.Put(r.Context(), "k", "v2")
	})
	sc = w.Header().Get("Set-Cookie")
	if !strings.Contains(sc, "Max-Age=") || !strings.Contains(sc, "Expires=") || !strings.Contains(sc, "totally_custom=") {
		t.Fatalf("RememberMe did not work with scoped cookie: %q", sc)
	}
}

func TestScopeNestedLoadAndSaveReusesBinding(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)
	resolverCalls := 0
	base := s.ResolveScope
	s.ResolveScope = func(r *http.Request) (SessionScope, error) {
		resolverCalls++
		return base(r)
	}

	inner := s.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		binding, ok := s.scopeFromContext(r.Context())
		if !ok {
			t.Fatal("inner handler lost scope binding")
		}
		if binding.scope.Namespace != "a" {
			t.Fatalf("unexpected namespace %q", binding.scope.Namespace)
		}
		s.Put(r.Context(), "k", "v")
		w.Write([]byte("ok"))
	}))
	outer := s.LoadAndSave(inner)

	r := httptest.NewRequest("GET", "http://multi.example/a", nil)
	r.Header.Set("X-Tenant", "a")
	w := httptest.NewRecorder()
	outer.ServeHTTP(w, r)

	if resolverCalls != 1 {
		t.Fatalf("resolver invoked %d times, want 1", resolverCalls)
	}
	if w.Code != 200 || w.Body.String() != "ok" {
		t.Fatalf("nested middleware failed: %d %q", w.Code, w.Body.String())
	}
}

func TestScopeWithSessionScopeManualLoadAndCommit(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)
	scopeA := testScope("a")
	scopeB := testScope("b")

	ctxA, err := s.WithSessionScope(context.Background(), scopeA)
	if err != nil {
		t.Fatal(err)
	}
	loadedA, err := s.Load(ctxA, "shared-token")
	if err != nil {
		t.Fatal(err)
	}
	s.Put(loadedA, "k", "a")
	if _, _, err := s.Commit(loadedA); err != nil {
		t.Fatal(err)
	}

	// Rebinding the identical scope reuses the context.
	reused, err := s.WithSessionScope(loadedA, scopeA)
	if err != nil {
		t.Fatal(err)
	}
	if reused != loadedA {
		t.Fatal("identical scope rebinding did not reuse the context")
	}

	// A different scope after a session is loaded is a hard error and must not
	// take Load's existing-context fast path into another tenant.
	if _, err := s.WithSessionScope(loadedA, scopeB); !errors.Is(err, ErrScopeConflict) {
		t.Fatalf("expected ErrScopeConflict, got %v", err)
	}
	diffCookie := scopeA
	diffCookie.Cookie.Name = "session_a_renamed"
	if _, err := s.WithSessionScope(loadedA, diffCookie); !errors.Is(err, ErrScopeConflict) {
		t.Fatalf("cookie-only change expected ErrScopeConflict, got %v", err)
	}

	// The same raw token under tenant B is a different session and key.
	ctxB, err := s.WithSessionScope(context.Background(), scopeB)
	if err != nil {
		t.Fatal(err)
	}
	loadedB, err := s.Load(ctxB, "shared-token")
	if err != nil {
		t.Fatal(err)
	}
	if got := s.GetString(loadedB, "k"); got != "" {
		t.Fatalf("tenant B inherited tenant A session data: %q", got)
	}

	// Bindings are manager-scoped: another manager does not see this binding.
	other := New()
	other.Store = newRecordingStore()
	if _, ok := other.scopeFromContext(loadedA); ok {
		t.Fatal("scope binding leaked across SessionManager instances")
	}
}

func TestScopeIterateUnsupportedAndUnscopedIterateWorks(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)

	serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "k", "v")
	})

	ctx, err := s.WithSessionScope(context.Background(), testScope("a"))
	if err != nil {
		t.Fatal(err)
	}
	callsBefore := len(store.snapshotCalls())
	err = s.Iterate(ctx, func(context.Context) error {
		t.Fatal("Iterate callback must not run on a scoped context")
		return nil
	})
	if !errors.Is(err, ErrScopedIterationUnsupported) {
		t.Fatalf("expected ErrScopedIterationUnsupported, got %v", err)
	}
	if len(store.callsSince(callsBefore)) != 0 {
		t.Fatal("Store.All must not be called for scoped iteration")
	}

	// Without a scope, Iterate keeps working and does call All.
	if err := s.Iterate(context.Background(), func(ctx context.Context) error {
		return nil
	}); err != nil {
		t.Fatal(err)
	}
	foundAll := false
	for _, call := range store.snapshotCalls() {
		if call.op == "all" {
			foundAll = true
		}
	}
	if !foundAll {
		t.Fatal("unscoped Iterate did not call Store.All")
	}
}

type testContextKey struct{}

func TestScopeCtxStoreReceivesPreservedContext(t *testing.T) {
	store := newRecordingCtxStore()
	s := newScopedTestManager(store)

	parent, cancel := context.WithTimeout(
		context.WithValue(context.Background(), testContextKey{}, "tenant-value"),
		time.Minute,
	)
	defer cancel()

	ctx, err := s.WithSessionScope(parent, testScope("a"))
	if err != nil {
		t.Fatal(err)
	}
	loaded, err := s.Load(ctx, "tok")
	if err != nil {
		t.Fatal(err)
	}
	s.Put(loaded, "k", "v")
	if _, _, err := s.Commit(loaded); err != nil {
		t.Fatal(err)
	}

	calls := store.snapshotCalls()
	if len(calls) == 0 {
		t.Fatal("CtxStore recorded no calls")
	}
	for _, call := range calls {
		if !call.hasCtx || call.ctx == nil {
			t.Fatalf("op %s did not receive a context", call.op)
		}
		if call.ctx.Value(testContextKey{}) != "tenant-value" {
			t.Fatalf("op %s lost business context value", call.op)
		}
		parentDeadline, parentOK := parent.Deadline()
		gotDeadline, gotOK := call.ctx.Deadline()
		if !gotOK || !parentOK || !gotDeadline.Equal(parentDeadline) {
			t.Fatalf("op %s lost deadline: %v vs %v", call.op, gotDeadline, parentDeadline)
		}
		if call.ctx.Done() != parent.Done() {
			t.Fatalf("op %s lost cancellation channel", call.op)
		}
	}

	cancel()
	select {
	case <-ctx.Done():
	default:
		t.Fatal("scoped context did not inherit parent cancellation")
	}
}

func TestScopeLifetimeAndIdleTimeoutStillApply(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)
	s.Lifetime = time.Hour
	s.IdleTimeout = 15 * time.Minute

	w := serve(s, "a", nil, func(w http.ResponseWriter, r *http.Request) {
		s.Put(r.Context(), "k", "v")
	})
	c := cookieFromResponse(t, w)

	// Absolute deadline encoded in the stored blob is ~Lifetime away.
	key := store.snapshotKeys()[0]
	deadline, _, err := s.Codec.Decode(store.data[key])
	if err != nil {
		t.Fatal(err)
	}
	if delta := time.Until(deadline); delta < 55*time.Minute || delta > 65*time.Minute {
		t.Fatalf("absolute deadline not based on Lifetime: %v", delta)
	}

	// The idle timeout forces a re-commit on the next request with a refreshed
	// expiry.
	callsBefore := len(store.snapshotCalls())
	serve(s, "a", c, func(w http.ResponseWriter, r *http.Request) {
		if got := s.GetString(r.Context(), "k"); got != "v" {
			t.Fatalf("idle request lost data: %q", got)
		}
	})
	var recommit bool
	for _, call := range store.callsSince(callsBefore) {
		if call.op == "commit" && strings.HasPrefix(call.token, "1:a\x1f") {
			recommit = true
		}
	}
	if !recommit {
		t.Fatal("idle timeout did not trigger a scoped re-commit")
	}
}

func TestScopeConcurrentRequestsIsolateCookieAndManagerMutation(t *testing.T) {
	store := newRecordingStore()
	s := newScopedTestManager(store)

	enteredA := make(chan struct{})
	releaseA := make(chan struct{})
	enteredB := make(chan struct{})
	releaseB := make(chan struct{})
	doneA := make(chan *httptest.ResponseRecorder, 1)
	doneB := make(chan *httptest.ResponseRecorder, 1)

	start := func(tenant string, entered, release chan struct{}, done chan *httptest.ResponseRecorder) {
		go func() {
			w := serve(s, tenant, nil, func(w http.ResponseWriter, r *http.Request) {
				close(entered)
				<-release
				s.Put(r.Context(), "tenant", tenant)
			})
			done <- w
		}()
	}

	start("a", enteredA, releaseA, doneA)
	<-enteredA
	start("b", enteredB, releaseB, doneB)
	<-enteredB

	// While both scoped requests are in flight, mutate the manager-wide cookie
	// config. Scoped requests must keep using their own snapshots.
	s.Cookie.Name = "global_renamed"
	s.Cookie.Path = "/global"
	s.Cookie.Domain = "global.example"

	close(releaseA)
	close(releaseB)

	wA := <-doneA
	wB := <-doneB

	cA := cookieFromResponse(t, wA)
	cB := cookieFromResponse(t, wB)
	if cA.Name != "session_a" || cA.Domain != "a.example" || cA.Path != "/a" {
		t.Fatalf("tenant A cookie corrupted by concurrent global mutation: %+v", cA)
	}
	if cB.Name != "session_b" || cB.Domain != "b.example" || cB.Path != "/b" {
		t.Fatalf("tenant B cookie corrupted by concurrent global mutation: %+v", cB)
	}

	keys := store.snapshotKeys()
	if len(keys) != 2 {
		t.Fatalf("expected 2 tenant keys, got %v", keys)
	}
	for _, key := range keys {
		if !strings.HasPrefix(key, "1:a\x1f") && !strings.HasPrefix(key, "1:b\x1f") {
			t.Fatalf("unexpected global key during concurrent scoped use: %q", key)
		}
	}
}

func TestScopeUnscopedManagerKeepsOriginalBehavior(t *testing.T) {
	store := newRecordingStore()
	s := New()
	s.Store = store // ResolveScope stays nil

	r := httptest.NewRequest("GET", "http://example.test/", nil)
	r.AddCookie(&http.Cookie{Name: "session", Value: "plain-token"})
	w := httptest.NewRecorder()
	s.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		s.SetToken(r.Context(), "plain-token")
		s.Put(r.Context(), "k", "v")
		w.Write([]byte("ok"))
	})).ServeHTTP(w, r)

	c := cookieFromResponse(t, w)
	if c.Name != "session" || c.Path != "/" || c.Domain != "" {
		t.Fatalf("default cookie config changed: %+v", c)
	}
	if _, ok := store.data["plain-token"]; !ok {
		t.Fatalf("unscoped store key should be the raw token, keys=%v", store.snapshotKeys())
	}
}

// ExampleSessionManager_scopeFromTrustedRouter shows a minimal trusted-router
// integration: authentication/tenant middleware establishes the tenant in the
// request context, and ResolveScope turns that identity into an isolated
// session namespace and cookie without the handler touching global config.
func ExampleSessionManager_scopeFromTrustedRouter() {
	type tenantContextKey struct{}

	sessionManager := New()
	sessionManager.ResolveScope = func(r *http.Request) (SessionScope, error) {
		tenant, ok := r.Context().Value(tenantContextKey{}).(string)
		if !ok || tenant == "" {
			return SessionScope{}, errors.New("no tenant in request context")
		}
		return SessionScope{
			Namespace: tenant,
			Cookie: SessionCookie{
				Name:     "session_" + tenant,
				Path:     "/",
				HttpOnly: true,
				SameSite: http.SameSiteLaxMode,
				Persist:  true,
			},
		}, nil
	}

	handler := sessionManager.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		sessionManager.Put(r.Context(), "user", "alice")
		w.Write([]byte("ok"))
	}))

	for _, tenant := range []string{"acme", "globex"} {
		r := httptest.NewRequest("GET", "/", nil)
		r = r.WithContext(context.WithValue(r.Context(), tenantContextKey{}, tenant))
		w := httptest.NewRecorder()
		handler.ServeHTTP(w, r)
		if cookies := w.Result().Cookies(); len(cookies) == 1 {
			fmt.Println(cookies[0].Name)
		}
	}
	// Output:
	// session_acme
	// session_globex
}
