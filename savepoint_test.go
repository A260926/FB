package scs

import (
	"context"
	"encoding/gob"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/alexedwards/scs/v2/memstore"
)

func init() {
	// Nested map[string]interface{} values stored as interface{} values must
	// be registered with gob for the default GobCodec to encode them.
	gob.Register(map[string]interface{}{})
}

// storeCall records a single invocation of a Store method.
type storeCall struct {
	op     string
	token  string
	b      []byte
	expiry time.Time
}

// recordingStore wraps an in-memory store and records every method call made
// against it, so tests can assert the exact store interaction sequence.
type recordingStore struct {
	*memstore.MemStore

	mu        sync.Mutex
	calls     []storeCall
	deleteErr error
}

func newRecordingStore() *recordingStore {
	return &recordingStore{MemStore: memstore.NewWithCleanupInterval(0)}
}

func (r *recordingStore) record(call storeCall) {
	r.mu.Lock()
	r.calls = append(r.calls, call)
	r.mu.Unlock()
}

func (r *recordingStore) Find(token string) ([]byte, bool, error) {
	r.record(storeCall{op: "find", token: token})
	return r.MemStore.Find(token)
}

func (r *recordingStore) Commit(token string, b []byte, expiry time.Time) error {
	r.record(storeCall{op: "commit", token: token, b: b, expiry: expiry})
	return r.MemStore.Commit(token, b, expiry)
}

func (r *recordingStore) Delete(token string) error {
	r.record(storeCall{op: "delete", token: token})
	if r.deleteErr != nil {
		return r.deleteErr
	}
	return r.MemStore.Delete(token)
}

// ops returns a compact, deterministic description of the recorded calls.
func (r *recordingStore) ops() []string {
	r.mu.Lock()
	defer r.mu.Unlock()

	ops := make([]string, 0, len(r.calls))
	for _, call := range r.calls {
		ops = append(ops, call.op+":"+call.token)
	}
	return ops
}

type failingCodec struct {
	err error
}

func (c failingCodec) Encode(deadline time.Time, values map[string]interface{}) ([]byte, error) {
	return nil, c.err
}

func (c failingCodec) Decode(b []byte) (time.Time, map[string]interface{}, error) {
	return time.Time{}, nil, c.err
}

func newTestContext(t *testing.T, sm *SessionManager) context.Context {
	t.Helper()
	return sm.addSessionDataToContext(context.Background(), newSessionData(sm.Lifetime, sm.IdleTimeout))
}

// TestSavepointOuterChangesRetained verifies that changes committed to the
// outermost savepoint survive and are eventually written to the store, and
// that ordinary Put/Get and the persistence setting work inside a savepoint.
func TestSavepointOuterChangesRetained(t *testing.T) {
	t.Parallel()

	sm := New()
	sm.Cookie.Persist = false
	ctx := newTestContext(t, sm)

	sp, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("BeginSavepoint returned error: %v", err)
	}

	sm.Put(ctx, "user", "alice")
	sm.Put(ctx, "tags", []string{"a", "b"})
	sm.Put(ctx, "nested", map[string]interface{}{"k": "v"})
	sm.RememberMe(ctx, true)

	if got := sm.GetString(ctx, "user"); got != "alice" {
		t.Fatalf("GetString inside savepoint = %q, want %q", got, "alice")
	}

	if err := sm.CommitSavepoint(ctx, sp); err != nil {
		t.Fatalf("CommitSavepoint returned error: %v", err)
	}

	if sm.Status(ctx) != Modified {
		t.Fatalf("status = %v, want Modified", sm.Status(ctx))
	}
	if !sm.GetBool(ctx, "__rememberMe") {
		t.Fatal("RememberMe setting did not survive the savepoint commit")
	}

	token, _, err := sm.Commit(ctx)
	if err != nil {
		t.Fatalf("Commit returned error: %v", err)
	}

	loaded, err := sm.Load(context.Background(), token)
	if err != nil {
		t.Fatalf("Load returned error: %v", err)
	}
	if got := sm.GetString(loaded, "user"); got != "alice" {
		t.Fatalf("loaded user = %q, want %q", got, "alice")
	}
	if got := sm.Get(loaded, "tags").([]string); !reflect.DeepEqual(got, []string{"a", "b"}) {
		t.Fatalf("loaded tags = %v, want [a b]", got)
	}
	if got := sm.Get(loaded, "nested").(map[string]interface{}); got["k"] != "v" {
		t.Fatalf("loaded nested map = %v, want k=v", got)
	}
}

// TestSavepointRollbackRestoresDeepValues verifies that a rollback restores
// the values present when the savepoint began, even when the caller mutated a
// slice or nested map retrieved through Get (a shallow map copy would fail
// this).
func TestSavepointRollbackRestoresDeepValues(t *testing.T) {
	t.Parallel()

	sm := New()
	ctx := newTestContext(t, sm)

	originalTags := []string{"a", "b"}
	originalNested := map[string]interface{}{"k": "v"}
	sm.Put(ctx, "tags", originalTags)
	sm.Put(ctx, "nested", originalNested)
	sm.Put(ctx, "keep", "me")

	sp, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("BeginSavepoint returned error: %v", err)
	}

	// Mutate the live slice and map returned by Get.
	tags := sm.Get(ctx, "tags").([]string)
	tags[0] = "MUTATED"
	nested := sm.Get(ctx, "nested").(map[string]interface{})
	nested["k"] = "MUTATED"

	// Exercise Pop, Clear and Put inside the savepoint too.
	sm.Put(ctx, "extra", "tmp")
	if got := sm.PopString(ctx, "keep"); got != "me" {
		t.Fatalf("PopString = %q, want %q", got, "me")
	}
	if err := sm.Clear(ctx); err != nil {
		t.Fatalf("Clear returned error: %v", err)
	}

	if err := sm.RollbackSavepoint(ctx, sp); err != nil {
		t.Fatalf("RollbackSavepoint returned error: %v", err)
	}

	// Rollback restores independent copies of the values from when the
	// savepoint began: the in-savepoint mutations must not be visible.
	if got := sm.Get(ctx, "tags").([]string); !reflect.DeepEqual(got, []string{"a", "b"}) {
		t.Fatalf("tags after rollback = %v, want [a b]", got)
	}
	if got := sm.Get(ctx, "nested").(map[string]interface{}); got["k"] != "v" {
		t.Fatalf("nested map after rollback = %v, want k=v", got)
	}
	if got := sm.GetString(ctx, "keep"); got != "me" {
		t.Fatalf("keep after rollback = %q, want %q", got, "me")
	}
	if sm.Exists(ctx, "extra") {
		t.Fatal("value added inside the rolled-back savepoint survived")
	}

	// The restored values must be independent copies: mutating the slice the
	// caller still holds must not affect the session data.
	tags[0] = "OUTSIDE"
	if got := sm.Get(ctx, "tags").([]string); got[0] != "a" {
		t.Fatalf("session slice aliases caller memory: %v", got)
	}
}

// TestSavepointNestedCommitOuterRollback verifies that an inner commit only
// merges into the outer savepoint, and that rolling the outer savepoint back
// discards both layers while keeping changes made before the outer savepoint.
func TestSavepointNestedCommitOuterRollback(t *testing.T) {
	t.Parallel()

	store := newRecordingStore()
	sm := New()
	sm.Store = store
	ctx := newTestContext(t, sm)

	sm.Put(ctx, "before", "1")

	outer, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("outer BeginSavepoint returned error: %v", err)
	}
	sm.Put(ctx, "outer", "2")

	inner, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("inner BeginSavepoint returned error: %v", err)
	}
	sm.Put(ctx, "inner", "3")

	if err := sm.CommitSavepoint(ctx, inner); err != nil {
		t.Fatalf("inner CommitSavepoint returned error: %v", err)
	}

	// The inner commit merges into the outer savepoint and must not touch the
	// store.
	if ops := store.ops(); len(ops) != 0 {
		t.Fatalf("store was written before the outermost savepoint ended: %v", ops)
	}
	if got := sm.GetString(ctx, "inner"); got != "3" {
		t.Fatalf("inner change not visible after inner commit: %q", got)
	}

	if err := sm.RollbackSavepoint(ctx, outer); err != nil {
		t.Fatalf("outer RollbackSavepoint returned error: %v", err)
	}

	if got := sm.GetString(ctx, "before"); got != "1" {
		t.Fatalf("change made before the savepoint lost: %q", got)
	}
	if sm.Exists(ctx, "outer") || sm.Exists(ctx, "inner") {
		t.Fatalf("rolled-back changes survived: keys=%v", sm.Keys(ctx))
	}
	if ops := store.ops(); len(ops) != 0 {
		t.Fatalf("store was written by a rolled-back savepoint: %v", ops)
	}
}

// TestSavepointCommitInsideDoesNotWriteStore verifies that the session Commit
// is refused while a savepoint is active, so no store write can happen early.
func TestSavepointCommitInsideDoesNotWriteStore(t *testing.T) {
	t.Parallel()

	store := newRecordingStore()
	sm := New()
	sm.Store = store
	ctx := newTestContext(t, sm)

	sp, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("BeginSavepoint returned error: %v", err)
	}
	sm.Put(ctx, "foo", "bar")

	if _, _, err := sm.Commit(ctx); err != ErrSavepointActive {
		t.Fatalf("Commit inside savepoint error = %v, want ErrSavepointActive", err)
	}
	if ops := store.ops(); len(ops) != 0 {
		t.Fatalf("store was written while savepoint active: %v", ops)
	}

	if err := sm.RollbackSavepoint(ctx, sp); err != nil {
		t.Fatalf("RollbackSavepoint returned error: %v", err)
	}
	if _, _, err := sm.Commit(ctx); err != nil {
		t.Fatalf("Commit after rollback returned error: %v", err)
	}
	if ops := store.ops(); len(ops) != 1 || ops[0] != "commit:"+sm.Token(ctx) {
		t.Fatalf("store calls = %v, want a single commit under the generated token", ops)
	}
}

// TestSavepointRenewToken verifies that the old-token deletion from
// RenewToken is deferred until the outermost savepoint is committed, and is
// cancelled entirely on rollback so the browser's token remains valid.
func TestSavepointRenewToken(t *testing.T) {
	t.Parallel()

	t.Run("rollback keeps the original token", func(t *testing.T) {
		store := newRecordingStore()
		sm := New()
		sm.Store = store

		setupCtx := newTestContext(t, sm)
		sm.SetToken(setupCtx, "orig-token")
		sm.Put(setupCtx, "user", "alice")
		if _, _, err := sm.Commit(setupCtx); err != nil {
			t.Fatalf("setup Commit returned error: %v", err)
		}

		ctx, err := sm.Load(context.Background(), "orig-token")
		if err != nil {
			t.Fatalf("Load returned error: %v", err)
		}

		sp, err := sm.BeginSavepoint(ctx)
		if err != nil {
			t.Fatalf("BeginSavepoint returned error: %v", err)
		}
		if err := sm.RenewToken(ctx); err != nil {
			t.Fatalf("RenewToken returned error: %v", err)
		}

		if sm.Token(ctx) == "orig-token" {
			t.Fatal("RenewToken did not rotate the in-request token")
		}
		for _, op := range store.ops() {
			if op == "delete:orig-token" {
				t.Fatal("old token was deleted before the savepoint was committed")
			}
		}

		if err := sm.RollbackSavepoint(ctx, sp); err != nil {
			t.Fatalf("RollbackSavepoint returned error: %v", err)
		}

		if sm.Token(ctx) != "orig-token" {
			t.Fatalf("token after rollback = %q, want orig-token", sm.Token(ctx))
		}
		if _, found, err := store.Find("orig-token"); err != nil || !found {
			t.Fatalf("original session missing from store after rollback: found=%v err=%v", found, err)
		}

		// A later commit writes under the original token and never deletes it.
		sm.Put(ctx, "after", "rollback")
		if _, _, err := sm.Commit(ctx); err != nil {
			t.Fatalf("Commit after rollback returned error: %v", err)
		}
		for _, op := range store.ops() {
			if op == "delete:orig-token" {
				t.Fatal("rollback still caused the original token to be deleted")
			}
		}
	})

	t.Run("commit flushes the deferred deletion", func(t *testing.T) {
		store := newRecordingStore()
		sm := New()
		sm.Store = store

		setupCtx := newTestContext(t, sm)
		sm.SetToken(setupCtx, "orig-token")
		if _, _, err := sm.Commit(setupCtx); err != nil {
			t.Fatalf("setup Commit returned error: %v", err)
		}

		ctx, err := sm.Load(context.Background(), "orig-token")
		if err != nil {
			t.Fatalf("Load returned error: %v", err)
		}

		sp, err := sm.BeginSavepoint(ctx)
		if err != nil {
			t.Fatalf("BeginSavepoint returned error: %v", err)
		}
		if err := sm.RenewToken(ctx); err != nil {
			t.Fatalf("RenewToken returned error: %v", err)
		}
		newToken := sm.Token(ctx)

		if err := sm.CommitSavepoint(ctx, sp); err != nil {
			t.Fatalf("CommitSavepoint returned error: %v", err)
		}

		ops := store.ops()
		last := ops[len(ops)-1]
		if last != "delete:orig-token" {
			t.Fatalf("last store call = %q, want delete:orig-token after outer commit", last)
		}
		if _, found, _ := store.Find("orig-token"); found {
			t.Fatal("old token still present after the savepoint was committed")
		}

		if _, _, err := sm.Commit(ctx); err != nil {
			t.Fatalf("Commit returned error: %v", err)
		}
		if _, found, _ := store.Find(newToken); !found {
			t.Fatal("new token was not committed to the store")
		}
	})
}

// TestSavepointDestroy verifies that Destroy inside a savepoint defers the
// token deletion and restores the live session on rollback.
func TestSavepointDestroy(t *testing.T) {
	t.Parallel()

	t.Run("rollback restores the destroyed session", func(t *testing.T) {
		store := newRecordingStore()
		sm := New()
		sm.Store = store

		setupCtx := newTestContext(t, sm)
		sm.SetToken(setupCtx, "orig-token")
		sm.Put(setupCtx, "user", "alice")
		if _, _, err := sm.Commit(setupCtx); err != nil {
			t.Fatalf("setup Commit returned error: %v", err)
		}

		ctx, err := sm.Load(context.Background(), "orig-token")
		if err != nil {
			t.Fatalf("Load returned error: %v", err)
		}

		sp, err := sm.BeginSavepoint(ctx)
		if err != nil {
			t.Fatalf("BeginSavepoint returned error: %v", err)
		}
		if err := sm.Destroy(ctx); err != nil {
			t.Fatalf("Destroy returned error: %v", err)
		}
		if sm.Status(ctx) != Destroyed {
			t.Fatalf("status = %v, want Destroyed", sm.Status(ctx))
		}
		for _, op := range store.ops() {
			if op == "delete:orig-token" {
				t.Fatal("token was deleted before the savepoint was committed")
			}
		}

		if err := sm.RollbackSavepoint(ctx, sp); err != nil {
			t.Fatalf("RollbackSavepoint returned error: %v", err)
		}

		if sm.Status(ctx) != Unmodified {
			t.Fatalf("status after rollback = %v, want Unmodified", sm.Status(ctx))
		}
		if sm.Token(ctx) != "orig-token" {
			t.Fatalf("token after rollback = %q, want orig-token", sm.Token(ctx))
		}
		if got := sm.GetString(ctx, "user"); got != "alice" {
			t.Fatalf("values after rollback = %q, want alice", got)
		}
		if _, found, _ := store.Find("orig-token"); !found {
			t.Fatal("original session was removed from the store by a rolled-back Destroy")
		}
	})

	t.Run("commit flushes the destroy deletion", func(t *testing.T) {
		store := newRecordingStore()
		sm := New()
		sm.Store = store

		setupCtx := newTestContext(t, sm)
		sm.SetToken(setupCtx, "orig-token")
		if _, _, err := sm.Commit(setupCtx); err != nil {
			t.Fatalf("setup Commit returned error: %v", err)
		}

		ctx, err := sm.Load(context.Background(), "orig-token")
		if err != nil {
			t.Fatalf("Load returned error: %v", err)
		}

		sp, err := sm.BeginSavepoint(ctx)
		if err != nil {
			t.Fatalf("BeginSavepoint returned error: %v", err)
		}
		if err := sm.Destroy(ctx); err != nil {
			t.Fatalf("Destroy returned error: %v", err)
		}
		if err := sm.CommitSavepoint(ctx, sp); err != nil {
			t.Fatalf("CommitSavepoint returned error: %v", err)
		}

		if _, found, _ := store.Find("orig-token"); found {
			t.Fatal("token still present after Destroy was committed")
		}
		if sm.Status(ctx) != Destroyed {
			t.Fatalf("status = %v, want Destroyed", sm.Status(ctx))
		}
	})
}

// TestSavepointCodecFailure verifies that a value the Codec cannot handle is
// reported when the savepoint starts, and that no partial savepoint is left
// behind.
func TestSavepointCodecFailure(t *testing.T) {
	t.Parallel()

	codecErr := errors.New("codec cannot encode value")

	t.Run("custom failing codec", func(t *testing.T) {
		sm := New()
		sm.Codec = failingCodec{err: codecErr}
		ctx := newTestContext(t, sm)
		sm.Put(ctx, "foo", "bar")

		id, err := sm.BeginSavepoint(ctx)
		if err != codecErr {
			t.Fatalf("BeginSavepoint error = %v, want %v", err, codecErr)
		}
		if id != 0 {
			t.Fatalf("savepoint ID = %d, want zero value on failure", id)
		}
		if err := sm.CommitSavepoint(ctx, SavepointID(1)); err != ErrNoSavepoint {
			t.Fatalf("CommitSavepoint after failure error = %v, want ErrNoSavepoint", err)
		}
		if sm.savepointsActive(ctx) {
			t.Fatal("an incomplete savepoint was created despite the codec error")
		}
		// The session itself remains usable.
		if got := sm.GetString(ctx, "foo"); got != "bar" {
			t.Fatalf("session data altered by failed BeginSavepoint: %q", got)
		}
	})

	t.Run("gob unsupported value", func(t *testing.T) {
		sm := New()
		ctx := newTestContext(t, sm)
		sm.Put(ctx, "ch", make(chan int))

		if _, err := sm.BeginSavepoint(ctx); err == nil {
			t.Fatal("BeginSavepoint did not report the gob encoding error")
		}
		if sm.savepointsActive(ctx) {
			t.Fatal("a savepoint exists even though gob rejected the value")
		}
	})
}

// TestSavepointInnerCommitOuterRollbackDefersDelete verifies that a token
// deletion deferred inside an inner savepoint (by RenewToken or Destroy) and
// merged into an outer savepoint via an inner commit is still cancelled when
// the outer savepoint is rolled back.
func TestSavepointInnerCommitOuterRollbackDefersDelete(t *testing.T) {
	t.Parallel()

	store := newRecordingStore()
	sm := New()
	sm.Store = store

	setupCtx := newTestContext(t, sm)
	sm.SetToken(setupCtx, "orig-token")
	sm.Put(setupCtx, "user", "alice")
	if _, _, err := sm.Commit(setupCtx); err != nil {
		t.Fatalf("setup Commit returned error: %v", err)
	}
	ctx, err := sm.Load(context.Background(), "orig-token")
	if err != nil {
		t.Fatalf("Load returned error: %v", err)
	}
	store.mu.Lock()
	store.calls = nil
	store.mu.Unlock()

	outer, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("outer BeginSavepoint returned error: %v", err)
	}

	inner, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("inner BeginSavepoint returned error: %v", err)
	}
	if err := sm.RenewToken(ctx); err != nil {
		t.Fatalf("RenewToken returned error: %v", err)
	}
	if err := sm.CommitSavepoint(ctx, inner); err != nil {
		t.Fatalf("inner CommitSavepoint returned error: %v", err)
	}

	// The inner commit merged into the outer savepoint without any store call.
	if ops := store.ops(); len(ops) != 0 {
		t.Fatalf("store was written after an inner commit: %v", ops)
	}

	if err := sm.RollbackSavepoint(ctx, outer); err != nil {
		t.Fatalf("outer RollbackSavepoint returned error: %v", err)
	}

	if sm.Token(ctx) != "orig-token" {
		t.Fatalf("token after outer rollback = %q, want orig-token", sm.Token(ctx))
	}
	if ops := store.ops(); len(ops) != 0 {
		t.Fatalf("store was written by a rolled-back outer savepoint: %v", ops)
	}
	if _, found, _ := store.Find("orig-token"); !found {
		t.Fatal("the browser's token was deleted despite the outer rollback")
	}
}

// TestSavepointStackOrder verifies that savepoints must end in stack order
// and that ending a non-existent or already-ended savepoint is an error, with
// nothing discarded in either case.
func TestSavepointStackOrder(t *testing.T) {
	t.Parallel()

	sm := New()
	ctx := newTestContext(t, sm)

	if err := sm.CommitSavepoint(ctx, SavepointID(1)); err != ErrNoSavepoint {
		t.Fatalf("CommitSavepoint with no savepoint error = %v, want ErrNoSavepoint", err)
	}
	if err := sm.RollbackSavepoint(ctx, SavepointID(1)); err != ErrNoSavepoint {
		t.Fatalf("RollbackSavepoint with no savepoint error = %v, want ErrNoSavepoint", err)
	}

	outer, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("outer BeginSavepoint returned error: %v", err)
	}
	sm.Put(ctx, "outer", "1")

	inner, err := sm.BeginSavepoint(ctx)
	if err != nil {
		t.Fatalf("inner BeginSavepoint returned error: %v", err)
	}
	sm.Put(ctx, "inner", "2")

	if err := sm.CommitSavepoint(ctx, outer); err != ErrSavepointOrder {
		t.Fatalf("out-of-order commit error = %v, want ErrSavepointOrder", err)
	}
	if err := sm.RollbackSavepoint(ctx, outer); err != ErrSavepointOrder {
		t.Fatalf("out-of-order rollback error = %v, want ErrSavepointOrder", err)
	}

	// Both savepoints must still be open and the changes must still be present.
	if !sm.savepointsActive(ctx) {
		t.Fatal("savepoint stack was altered by an out-of-order error")
	}
	if got := sm.GetString(ctx, "inner"); got != "2" {
		t.Fatalf("inner change lost after out-of-order error: %q", got)
	}

	if err := sm.CommitSavepoint(ctx, inner); err != nil {
		t.Fatalf("inner CommitSavepoint returned error: %v", err)
	}
	if err := sm.CommitSavepoint(ctx, outer); err != nil {
		t.Fatalf("outer CommitSavepoint returned error: %v", err)
	}
	if err := sm.RollbackSavepoint(ctx, inner); err != ErrNoSavepoint {
		t.Fatalf("re-ending a savepoint error = %v, want ErrNoSavepoint", err)
	}
	if got := sm.GetString(ctx, "outer"); got != "1" {
		t.Fatalf("committed change lost: %q", got)
	}
}

// TestSavepointResponseAlreadyWritten verifies that beginning a savepoint
// after the response has been committed returns a clear error.
func TestSavepointResponseAlreadyWritten(t *testing.T) {
	t.Parallel()

	sm := New()
	var beginErr error

	handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
		_, beginErr = sm.BeginSavepoint(r.Context())
	}))

	req := httptest.NewRequest("GET", "/", nil)
	rec := httptest.NewRecorder()
	handler.ServeHTTP(rec, req)

	if beginErr != ErrResponseAlreadyWritten {
		t.Fatalf("BeginSavepoint after WriteHeader error = %v, want ErrResponseAlreadyWritten", beginErr)
	}
}

// TestSavepointUnclosedInMiddleware verifies that a request ending with an
// open savepoint surfaces an explicit error instead of silently dropping the
// changes, both when the body is written and when nothing is written.
func TestSavepointUnclosedInMiddleware(t *testing.T) {
	t.Parallel()

	t.Run("no body written", func(t *testing.T) {
		sm := New()
		handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if _, err := sm.BeginSavepoint(r.Context()); err != nil {
				t.Fatalf("BeginSavepoint returned error: %v", err)
			}
			sm.Put(r.Context(), "foo", "bar")
		}))

		req := httptest.NewRequest("GET", "/", nil)
		rec := httptest.NewRecorder()
		handler.ServeHTTP(rec, req)

		if rec.Code != http.StatusInternalServerError {
			t.Fatalf("status = %d, want %d", rec.Code, http.StatusInternalServerError)
		}
		if rec.Header().Get("Set-Cookie") != "" {
			t.Fatalf("unexpected cookie on unclosed savepoint: %q", rec.Header().Get("Set-Cookie"))
		}
	})

	t.Run("body written", func(t *testing.T) {
		sm := New()
		handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if _, err := sm.BeginSavepoint(r.Context()); err != nil {
				t.Fatalf("BeginSavepoint returned error: %v", err)
			}
			sm.Put(r.Context(), "foo", "bar")
			w.Write([]byte("body"))
		}))

		req := httptest.NewRequest("GET", "/", nil)
		rec := httptest.NewRecorder()
		handler.ServeHTTP(rec, req)

		if rec.Code != http.StatusInternalServerError {
			t.Fatalf("status = %d, want %d", rec.Code, http.StatusInternalServerError)
		}
		if rec.Header().Get("Set-Cookie") != "" {
			t.Fatalf("unexpected cookie on unclosed savepoint: %q", rec.Header().Get("Set-Cookie"))
		}
	})
}

// TestLoadAndSaveWithSavepoint drives the full middleware with a recording
// store and httptest recorder: a committed savepoint is persisted at the end
// of the request with a cookie, and a rolled-back one leaves no trace.
func TestLoadAndSaveWithSavepoint(t *testing.T) {
	t.Parallel()

	store := newRecordingStore()
	sm := New()
	sm.Store = store
	sm.Cookie.Persist = false

	handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch r.URL.Path {
		case "/commit":
			sp, err := sm.BeginSavepoint(r.Context())
			if err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			sm.Put(r.Context(), "user", "alice")
			if err := sm.CommitSavepoint(r.Context(), sp); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			w.WriteHeader(http.StatusOK)
		case "/rollback":
			sp, err := sm.BeginSavepoint(r.Context())
			if err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			sm.Put(r.Context(), "user", "mallory")
			if err := sm.RollbackSavepoint(r.Context(), sp); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			w.WriteHeader(http.StatusOK)
		case "/get":
			w.Write([]byte(sm.GetString(r.Context(), "user")))
		}
	}))

	// First request: commit the savepoint; middleware persists and sets a
	// cookie exactly once at the end of the request.
	rec := httptest.NewRecorder()
	handler.ServeHTTP(rec, httptest.NewRequest("GET", "/commit", nil))

	if rec.Code != http.StatusOK {
		t.Fatalf("commit request status = %d", rec.Code)
	}
	cookie := rec.Header().Get("Set-Cookie")
	if cookie == "" {
		t.Fatal("expected a Set-Cookie header after the committed savepoint")
	}
	token := extractTokenFromCookie(cookie)

	ops := store.ops()
	if len(ops) != 1 || ops[0] != "commit:"+token {
		t.Fatalf("store calls after commit request = %v, want [commit:%s]", ops, token)
	}

	// Second request: present the cookie and read the saved value. The session
	// is unmodified, so no new cookie or store write should happen.
	rec2 := httptest.NewRecorder()
	req2 := httptest.NewRequest("GET", "/get", nil)
	req2.AddCookie(&http.Cookie{Name: sm.Cookie.Name, Value: token})
	handler.ServeHTTP(rec2, req2)

	if body := rec2.Body.String(); body != "alice" {
		t.Fatalf("body = %q, want alice", body)
	}
	if rec2.Header().Get("Set-Cookie") != "" {
		t.Fatalf("unexpected cookie on unmodified request: %q", rec2.Header().Get("Set-Cookie"))
	}
	ops2 := store.ops()
	if len(ops2) != 2 || ops2[1] != "find:"+token {
		t.Fatalf("store calls after read request = %v, want a trailing find:%s", ops2, token)
	}

	// Third request: a rolled-back savepoint must produce no store writes.
	rec3 := httptest.NewRecorder()
	handler.ServeHTTP(rec3, httptest.NewRequest("GET", "/rollback", nil))

	if rec3.Code != http.StatusOK {
		t.Fatalf("rollback request status = %d", rec3.Code)
	}
	if rec3.Header().Get("Set-Cookie") != "" {
		t.Fatalf("unexpected cookie after rolled-back savepoint: %q", rec3.Header().Get("Set-Cookie"))
	}
	if ops3 := store.ops(); len(ops3) != 2 {
		t.Fatalf("store calls after rollback request = %v, want no additional calls", ops3)
	}
}

// TestLoadAndSaveSavepointTokenLifecycle verifies through the middleware that
// RenewToken and Destroy inside a committed savepoint only touch the store
// and the cookie once the request completes, while a rolled-back savepoint
// leaves the browser's token untouched.
func TestLoadAndSaveSavepointTokenLifecycle(t *testing.T) {
	t.Parallel()

	t.Run("renew token rotates cookie only after commit", func(t *testing.T) {
		store := newRecordingStore()
		sm := New()
		sm.Store = store

		handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			sp, err := sm.BeginSavepoint(r.Context())
			if err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			if err := sm.RenewToken(r.Context()); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			sm.Put(r.Context(), "user", "alice")
			if err := sm.CommitSavepoint(r.Context(), sp); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			w.WriteHeader(http.StatusOK)
		}))

		// Establish an initial session.
		setupRec := httptest.NewRecorder()
		setupHandler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			sm.SetToken(r.Context(), "token-a")
		}))
		setupHandler.ServeHTTP(setupRec, httptest.NewRequest("GET", "/", nil))

		store.mu.Lock()
		store.calls = nil
		store.mu.Unlock()

		rec := httptest.NewRecorder()
		req := httptest.NewRequest("GET", "/", nil)
		req.AddCookie(&http.Cookie{Name: sm.Cookie.Name, Value: "token-a"})
		handler.ServeHTTP(rec, req)

		if rec.Code != http.StatusOK {
			t.Fatalf("status = %d, want 200", rec.Code)
		}

		cookie := rec.Header().Get("Set-Cookie")
		newToken := extractTokenFromCookie(cookie)
		if newToken == "" || newToken == "token-a" {
			t.Fatalf("cookie = %q, want a rotated token", cookie)
		}

		wantOps := []string{"find:token-a", "delete:token-a", "commit:" + newToken}
		if got := store.ops(); !reflect.DeepEqual(got, wantOps) {
			t.Fatalf("store calls = %v, want %v", got, wantOps)
		}

		if _, found, _ := store.Find("token-a"); found {
			t.Fatal("old token survived in the store")
		}
		if _, found, _ := store.Find(newToken); !found {
			t.Fatal("rotated token missing from the store")
		}
	})

	t.Run("rollback after renew keeps the browser cookie valid", func(t *testing.T) {
		store := newRecordingStore()
		sm := New()
		sm.Store = store

		handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			sp, err := sm.BeginSavepoint(r.Context())
			if err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			if err := sm.RenewToken(r.Context()); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			if err := sm.RollbackSavepoint(r.Context(), sp); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			w.WriteHeader(http.StatusOK)
		}))

		setupHandler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			sm.SetToken(r.Context(), "token-a")
		}))
		setupRec := httptest.NewRecorder()
		setupHandler.ServeHTTP(setupRec, httptest.NewRequest("GET", "/", nil))

		store.mu.Lock()
		store.calls = nil
		store.mu.Unlock()

		rec := httptest.NewRecorder()
		req := httptest.NewRequest("GET", "/", nil)
		req.AddCookie(&http.Cookie{Name: sm.Cookie.Name, Value: "token-a"})
		handler.ServeHTTP(rec, req)

		if rec.Code != http.StatusOK {
			t.Fatalf("status = %d, want 200", rec.Code)
		}
		if cookie := rec.Header().Get("Set-Cookie"); cookie != "" {
			t.Fatalf("unexpected cookie after rolled-back renewal: %q", cookie)
		}
		for _, op := range store.ops() {
			if op == "delete:token-a" {
				t.Fatal("the browser's token was deleted by a rolled-back renewal")
			}
		}
		if _, found, _ := store.Find("token-a"); !found {
			t.Fatal("the browser's token is no longer valid after rollback")
		}
	})

	t.Run("destroy inside committed savepoint clears the cookie", func(t *testing.T) {
		store := newRecordingStore()
		sm := New()
		sm.Store = store

		handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			sp, err := sm.BeginSavepoint(r.Context())
			if err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			if err := sm.Destroy(r.Context()); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			if err := sm.CommitSavepoint(r.Context(), sp); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			w.WriteHeader(http.StatusOK)
		}))

		setupHandler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			sm.SetToken(r.Context(), "token-a")
		}))
		setupRec := httptest.NewRecorder()
		setupHandler.ServeHTTP(setupRec, httptest.NewRequest("GET", "/", nil))

		store.mu.Lock()
		store.calls = nil
		store.mu.Unlock()

		rec := httptest.NewRecorder()
		req := httptest.NewRequest("GET", "/", nil)
		req.AddCookie(&http.Cookie{Name: sm.Cookie.Name, Value: "token-a"})
		handler.ServeHTTP(rec, req)

		if rec.Code != http.StatusOK {
			t.Fatalf("status = %d, want 200", rec.Code)
		}
		cookie := rec.Header().Get("Set-Cookie")
		if !strings.HasPrefix(cookie, sm.Cookie.Name+"=;") {
			t.Fatalf("cookie = %q, want an expired, empty session cookie", cookie)
		}
		wantOps := []string{"find:token-a", "delete:token-a"}
		if got := store.ops(); !reflect.DeepEqual(got, wantOps) {
			t.Fatalf("store calls = %v, want %v", got, wantOps)
		}
		if _, found, _ := store.Find("token-a"); found {
			t.Fatal("destroyed token survived in the store")
		}
	})
}

// ExampleSessionManager_savepoints demonstrates nested savepoints inside an
// HTTP request, showing both the returned cookie and the recorded store call
// sequence. Nothing is written to the store until the outermost savepoint has
// been committed and the request finishes.
func ExampleSessionManager_savepoints() {
	store := newRecordingStore()
	sm := New()
	sm.Store = store
	sm.Cookie.Persist = false

	handler := sm.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path == "/rollback" {
			sp, err := sm.BeginSavepoint(r.Context())
			if err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			sm.Put(r.Context(), "tmp", "discarded")
			if err := sm.RollbackSavepoint(r.Context(), sp); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			w.WriteHeader(http.StatusOK)
			return
		}

		sp, err := sm.BeginSavepoint(r.Context())
		if err != nil {
			http.Error(w, err.Error(), http.StatusInternalServerError)
			return
		}
		sm.SetToken(r.Context(), "fixed-token-123")
		sm.Put(r.Context(), "user", "alice")
		if err := sm.CommitSavepoint(r.Context(), sp); err != nil {
			http.Error(w, err.Error(), http.StatusInternalServerError)
			return
		}
		w.WriteHeader(http.StatusOK)
	}))

	commitRec := httptest.NewRecorder()
	handler.ServeHTTP(commitRec, httptest.NewRequest("GET", "/commit", nil))
	fmt.Printf("commit request cookie: %s\n", commitRec.Header().Get("Set-Cookie"))
	fmt.Printf("commit request store calls: %v\n", store.ops())

	rollbackRec := httptest.NewRecorder()
	handler.ServeHTTP(rollbackRec, httptest.NewRequest("GET", "/rollback", nil))
	fmt.Printf("rollback request cookie: %q\n", rollbackRec.Header().Get("Set-Cookie"))
	fmt.Printf("rollback request store calls: %v\n", store.ops())

	// Output:
	// commit request cookie: session=fixed-token-123; Path=/; HttpOnly; SameSite=Lax
	// commit request store calls: [commit:fixed-token-123]
	// rollback request cookie: ""
	// rollback request store calls: [commit:fixed-token-123]
}
