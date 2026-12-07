package scs

import (
	"bytes"
	"context"
	"crypto/aes"
	"crypto/cipher"
	"crypto/rand"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/alexedwards/scs/v2/memstore"
	"github.com/alexedwards/scs/v2/task_support/taskcheck"
)

// -----------------------------------------------------------------------------
// Independent envelope helpers. These use only the standard library so tests
// do not rely exclusively on RotatingCodec's own encoder.
// -----------------------------------------------------------------------------

const testMagic = "SCSENC1\x00"

func independentEnvelope(keyID string, key, plain []byte) ([]byte, error) {
	block, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	gcm, err := cipher.NewGCM(block)
	if err != nil {
		return nil, err
	}

	prefix := append([]byte(testMagic), byte(len(keyID)))
	prefix = append(prefix, []byte(keyID)...)

	nonce := make([]byte, 12)
	if _, err := rand.Read(nonce); err != nil {
		return nil, err
	}

	out := append([]byte(nil), prefix...)
	out = append(out, nonce...)
	out = append(out, gcm.Seal(nil, nonce, plain, prefix)...)
	return out, nil
}

func independentOpen(keyID string, key, b []byte) ([]byte, error) {
	if !bytes.HasPrefix(b, []byte(testMagic)) {
		return nil, errors.New("missing magic")
	}
	idLen := int(b[len(testMagic)])
	gotID := string(b[len(testMagic)+1 : len(testMagic)+1+idLen])
	if gotID != keyID {
		return nil, errors.New("unexpected key id")
	}

	prefix := b[:len(testMagic)+1+idLen]
	rest := b[len(testMagic)+1+idLen:]
	if len(rest) < 12 {
		return nil, errors.New("short nonce")
	}

	block, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	gcm, err := cipher.NewGCM(block)
	if err != nil {
		return nil, err
	}
	return gcm.Open(nil, rest[:12], rest[12:], prefix)
}

func envelopeKeyID(b []byte) (string, error) {
	if !bytes.HasPrefix(b, []byte(testMagic)) || len(b) < len(testMagic)+1 {
		return "", errors.New("not an envelope")
	}
	n := int(b[len(testMagic)])
	if n < 1 || len(b) < len(testMagic)+1+n {
		return "", errors.New("bad key id length")
	}
	return string(b[len(testMagic)+1 : len(testMagic)+1+n]), nil
}

func newTestCodec(t *testing.T, primary string, keys map[string][]byte, legacy bool) *RotatingCodec {
	t.Helper()
	c, err := NewRotatingCodec(primary, keys, legacy)
	if err != nil {
		t.Fatalf("NewRotatingCodec: %v", err)
	}
	return c
}

func keyOf(fill byte) []byte {
	return bytes.Repeat([]byte{fill}, 32)
}

func mustEncode(t *testing.T, c Codec, deadline time.Time, values map[string]interface{}) []byte {
	t.Helper()
	b, err := c.Encode(deadline, values)
	if err != nil {
		t.Fatalf("Encode: %v", err)
	}
	return b
}

func commitRecord(t *testing.T, store Store, token string, b []byte, expiry time.Time) {
	t.Helper()
	if err := store.Commit(token, b, expiry); err != nil {
		t.Fatalf("Commit: %v", err)
	}
}

func findRecord(t *testing.T, store Store, token string) ([]byte, bool) {
	t.Helper()
	b, found, err := store.Find(token)
	if err != nil {
		t.Fatalf("Find: %v", err)
	}
	return b, found
}

func serve(t *testing.T, h http.Handler, target, cookie string) *httptest.ResponseRecorder {
	t.Helper()
	r := httptest.NewRequest(http.MethodGet, target, nil)
	if cookie != "" {
		r.Header.Set("Cookie", cookie)
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r)
	return w
}

func bodyOf(t *testing.T, w *httptest.ResponseRecorder) string {
	t.Helper()
	b, err := io.ReadAll(w.Result().Body)
	if err != nil {
		t.Fatalf("read body: %v", err)
	}
	return string(b)
}

// -----------------------------------------------------------------------------
// Store wrappers used by the migration tests.
// -----------------------------------------------------------------------------

// plainStore deliberately does not implement CompareAndSwap.
type plainStore struct {
	inner *memstore.MemStore
}

func (p plainStore) Delete(token string) error { return p.inner.Delete(token) }
func (p plainStore) Find(token string) ([]byte, bool, error) {
	return p.inner.Find(token)
}
func (p plainStore) Commit(token string, b []byte, expiry time.Time) error {
	return p.inner.Commit(token, b, expiry)
}

// recordingCASStore records context and token used by CompareAndSwapCtx and can
// be made to return an error.
type recordingCASStore struct {
	*memstore.MemStore

	mu      sync.Mutex
	calls   int
	ctxMark interface{}
	tokens  []string
	failErr error
}

func (r *recordingCASStore) CompareAndSwapCtx(ctx context.Context, token string, before, after []byte) (bool, error) {
	r.mu.Lock()
	r.calls++
	r.ctxMark = ctx.Value(markerKey{})
	r.tokens = append(r.tokens, token)
	err := r.failErr
	r.mu.Unlock()
	if err != nil {
		return false, err
	}
	return r.MemStore.CompareAndSwap(token, before, after)
}

func (r *recordingCASStore) callCount() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.calls
}

func (r *recordingCASStore) setFailure(err error) {
	r.mu.Lock()
	r.failErr = err
	r.mu.Unlock()
}

type markerKey struct{}

// -----------------------------------------------------------------------------
// TestRotationEnvelope
// -----------------------------------------------------------------------------

func TestRotationEnvelope(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		amber := keyOf(0x21)
		blue := keyOf(0x42)

		deadline := time.Now().Add(time.Hour).UTC().Round(0)
		values := map[string]interface{}{"user": "mira", "visits": 1}

		codec := newTestCodec(t, "amber", map[string][]byte{"amber": amber}, true)
		record := mustEncode(t, codec, deadline, values)

		// Envelope layout: magic, one-byte ID length, key ID, nonce, GCM
		// ciphertext including the authentication tag. No compression.
		c.Check(len(record) > len(testMagic)+1, "envelope is too short")
		c.Check(bytes.HasPrefix(record, []byte(testMagic)), "magic prefix missing")
		c.Check(int(record[len(testMagic)]) == len("amber"), "key ID length byte = %d", record[len(testMagic)])
		c.Check(string(record[len(testMagic)+1:len(testMagic)+1+len("amber")]) == "amber", "key ID bytes are wrong")

		plain, err := independentOpen("amber", amber, record)
		c.Check(err == nil, "independent open failed: %v", err)
		if err == nil {
			var gotDeadline time.Time
			var gotValues map[string]interface{}
			gotDeadline, gotValues, err = (GobCodec{}).Decode(plain)
			c.Check(err == nil, "gob decode of opened plaintext: %v", err)
			c.Check(gotDeadline.Equal(deadline), "deadline = %v, want %v", gotDeadline, deadline)
			c.Check(gotValues["user"] == "mira" && gotValues["visits"] == 1, "values = %v", gotValues)
		}

		gotDeadline, gotValues, err := codec.Decode(record)
		c.Check(err == nil, "Decode envelope: %v", err)
		c.Check(gotDeadline.Equal(deadline), "Decode deadline = %v, want %v", gotDeadline, deadline)
		c.Check(gotValues["user"] == "mira", "Decode values = %v", gotValues)

		// Fixed independent old-key record must be readable.
		oldPlain := mustEncode(t, GobCodec{}, deadline, map[string]interface{}{"user": "legacy-user", "visits": 7})
		oldRecord, err := independentEnvelope("amber", amber, oldPlain)
		c.Check(err == nil, "build independent envelope: %v", err)
		if err == nil {
			d, v, err := codec.Decode(oldRecord)
			c.Check(err == nil, "Decode independent old-key record: %v", err)
			c.Check(d.Equal(deadline), "independent deadline = %v, want %v", d, deadline)
			c.Check(v["user"] == "legacy-user" && v["visits"] == 7, "independent values = %v", v)

			// With amber still primary the record needs no migration.
			_, _, candidate, err := codec.DecodeForMigration(record)
			c.Check(err == nil, "DecodeForMigration primary: %v", err)
			c.Check(candidate == nil, "primary record should not produce a candidate")
			_, _, candidate, err = codec.DecodeForMigration(oldRecord)
			c.Check(err == nil && candidate == nil, "record under the primary key should not produce a candidate")

			// After rotation the candidate uses the new primary key and the
			// original deadline/values.
			codecReplace := newTestCodec(t, "blue", map[string][]byte{"amber": amber, "blue": blue}, true)
			d, v, candidate, err = codecReplace.DecodeForMigration(oldRecord)
			c.Check(err == nil, "DecodeForMigration after rotation: %v", err)
			c.Check(d.Equal(deadline), "candidate deadline = %v, want %v", d, deadline)
			c.Check(v["user"] == "legacy-user" && v["visits"] == 7, "candidate values = %v", v)
			c.Check(len(candidate) > 0, "old-key record should yield a candidate")
			if len(candidate) > 0 {
				id, e := envelopeKeyID(candidate)
				c.Check(e == nil && id == "blue", "candidate key id = %q, %v; want primary blue", id, e)
				cd, cv, e := codecReplace.Decode(candidate)
				c.Check(e == nil, "decode candidate: %v", e)
				c.Check(cd.Equal(deadline) && cv["user"] == "legacy-user", "candidate content = %v %v", cd, cv)
				// Already-primary records under the new snapshot produce no
				// candidate.
				blueRecord := mustEncode(t, codecReplace, deadline, values)
				_, _, again, e := codecReplace.DecodeForMigration(blueRecord)
				c.Check(e == nil && again == nil, "new-primary record should not produce a candidate")
			}
		}

		// Legacy plaintext handling.
		legacyPlain := mustEncode(t, GobCodec{}, deadline, map[string]interface{}{"user": "legacy-plain"})
		d, v, candidate, err := codec.DecodeForMigration(legacyPlain)
		c.Check(err == nil, "allowLegacy decode: %v", err)
		c.Check(v["user"] == "legacy-plain", "allowLegacy values = %v", v)
		c.Check(len(candidate) > 0, "allowLegacy plaintext should yield a candidate")
		if len(candidate) > 0 {
			c.Check(candidate[0] == record[0] && candidate[1] == record[1], "legacy candidate missing envelope prefix")
			id, _ := envelopeKeyID(candidate)
			c.Check(id == "amber", "legacy candidate key id = %q, want amber", id)
			cd, cv, e := codec.Decode(candidate)
			c.Check(e == nil && cd.Equal(deadline) && cv["user"] == "legacy-plain", "legacy candidate content: %v %v %v", cd, cv, e)
		}

		strict := newTestCodec(t, "amber", map[string][]byte{"amber": amber}, false)
		_, _, _, err = strict.DecodeForMigration(legacyPlain)
		c.Check(err != nil, "allowLegacy=false accepted gob plaintext")
		_, _, err = strict.Decode(legacyPlain)
		c.Check(err != nil, "allowLegacy=false Decode accepted gob plaintext")

		// An input starting with the exact magic must never fall back to gob.
		gobMagicLookalike := append([]byte(testMagic), mustEncode(t, GobCodec{}, deadline, values)...)
		_, _, _, err = codec.DecodeForMigration(gobMagicLookalike)
		c.Check(err != nil, "magic-prefixed garbage fell back to gob")

		// Corrupted envelopes are rejected without candidates.
		corruptions := map[string][]byte{}
		corruptions["flipped ciphertext"] = func() []byte {
			x := append([]byte(nil), record...)
			x[len(x)-1] ^= 0xff
			return x
		}()
		corruptions["flipped nonce"] = func() []byte {
			x := append([]byte(nil), record...)
			x[len(x)-1-32] ^= 0xff // in the nonce region
			return x
		}()
		corruptions["truncated nonce"] = append([]byte(nil), record[:len(record)-34]...)
		corruptions["truncated tag"] = append([]byte(nil), record[:len(record)-1]...)
		corruptions["zero id length"] = func() []byte {
			x := append([]byte(nil), record...)
			x[len(testMagic)] = 0
			return x
		}()
		corruptions["oversized id length"] = func() []byte {
			x := append([]byte(nil), record...)
			x[len(testMagic)] = 200
			return x
		}()
		corruptions["truncated header"] = append([]byte(nil), record[:len(testMagic)+1]...)
		for name, bad := range corruptions {
			_, _, candidate, err := codec.DecodeForMigration(bad)
			c.Check(err != nil, "%s: expected error, got nil", name)
			c.Check(candidate == nil, "%s: corrupted input produced a candidate", name)
		}

		// A key that is not in the snapshot cannot be used.
		_, _, err = codec.Decode(oldRecord)
		c.Check(err == nil, "sanity: old record decodes with amber")
		_, _, err = newTestCodec(t, "blue", map[string][]byte{"blue": blue}, true).Decode(oldRecord)
		c.Check(err != nil, "record under an absent key was accepted")

		// Retiring a key makes records still under it unreadable, but a record
		// already migrated with the new primary remains readable.
		rotated := newTestCodec(t, "blue", map[string][]byte{"amber": amber, "blue": blue}, true)
		_, _, candidate, err = rotated.DecodeForMigration(oldRecord)
		c.Check(err == nil && len(candidate) > 0, "rotated candidate: %v", err)
		_, _, err = rotated.Decode(candidate)
		c.Check(err == nil, "migrated record should decode")
		c.Check(func() bool {
			if err := rotated.ReplaceKeys("blue", map[string][]byte{"blue": blue}); err != nil {
				return false
			}
			_, _, e1 := rotated.Decode(oldRecord)
			_, _, e2 := rotated.Decode(candidate)
			return e1 != nil && e2 == nil
		}(), "key retirement semantics wrong")

		// Invalid construction and replacement.
		badCases := []struct {
			name    string
			primary string
			keys    map[string][]byte
		}{
			{"short key", "a", map[string][]byte{"a": keyOf(1)[:31]}},
			{"long key", "a", map[string][]byte{"a": append(keyOf(1), 0)}},
			{"bad primary id", "bad id", map[string][]byte{"bad id": keyOf(1)}},
			{"bad key id", "a", map[string][]byte{"a": keyOf(1), "bad:id": keyOf(2)}},
			{"missing primary", "a", map[string][]byte{"b": keyOf(1)}},
			{"empty map", "a", map[string][]byte{}},
		}
		for _, bc := range badCases {
			_, err := NewRotatingCodec(bc.primary, bc.keys, true)
			c.Check(err != nil, "%s: expected construction error, got nil", bc.name)
			err = rotated.ReplaceKeys(bc.primary, bc.keys)
			c.Check(err != nil, "%s: expected replacement error, got nil", bc.name)
			// A failed replacement leaves the preceding snapshot intact.
			_, _, err = rotated.Decode(candidate)
			c.Check(err == nil, "%s: failed replacement changed the snapshot: %v", bc.name, err)
			_, _, err = rotated.Decode(oldRecord)
			c.Check(err != nil, "%s: retired key came back after failed replacement", bc.name)
		}

		// Published snapshots own private copies.
		mutableKey := append([]byte(nil), amber...)
		mutableKeys := map[string][]byte{"amber": mutableKey}
		copyCodec, err := NewRotatingCodec("amber", mutableKeys, true)
		c.Check(err == nil, "copy codec: %v", err)
		mutableKey[0] = 0x99
		mutableKeys["amber"] = keyOf(0x77)
		d, v, err = copyCodec.Decode(record)
		c.Check(err == nil, "mutating constructor inputs changed the snapshot: %v", err)
		c.Check(d.Equal(deadline) && v["user"] == "mira", "copy codec content = %v %v", d, v)

		replacementKey := append([]byte(nil), blue...)
		replacementMap := map[string][]byte{"amber": amber, "blue": replacementKey}
		err = copyCodec.ReplaceKeys("blue", replacementMap)
		c.Check(err == nil, "ReplaceKeys: %v", err)
		replacementKey[0] = 0x99
		replacementMap["blue"] = keyOf(0x77)
		d, v, candidate, err = copyCodec.DecodeForMigration(oldRecord)
		c.Check(err == nil && len(candidate) > 0, "mutated replacement inputs affected decode: %v", err)
		if len(candidate) > 0 {
			_, _, err = copyCodec.Decode(candidate)
			c.Check(err == nil, "mutating ReplaceKeys inputs changed the snapshot: %v", err)
		}

		// Concurrent rotations and codec operations (exercised with -race).
		race := newTestCodec(t, "amber", map[string][]byte{"amber": amber, "blue": blue}, true)
		raceCandidate, err := independentEnvelope("amber", amber, mustEncode(t, GobCodec{}, deadline, values))
		c.Check(err == nil, "build race envelope: %v", err)
		var wg sync.WaitGroup
		var failures int64
		for i := 0; i < 8; i++ {
			wg.Add(1)
			go func(i int) {
				defer wg.Done()
				for j := 0; j < 50; j++ {
					primary := "amber"
					if (i+j)%2 == 0 {
						primary = "blue"
					}
					if err := race.ReplaceKeys(primary, map[string][]byte{"amber": amber, "blue": blue}); err != nil {
						atomic.AddInt64(&failures, 1)
					}
					if _, _, err := race.Decode(raceCandidate); err != nil {
						atomic.AddInt64(&failures, 1)
					}
				}
			}(i)
		}
		wg.Add(1)
		go func() {
			defer wg.Done()
			for j := 0; j < 100; j++ {
				_, err := race.Encode(deadline, values)
				if err != nil {
					atomic.AddInt64(&failures, 1)
				}
			}
		}()
		wg.Wait()
		c.Check(failures == 0, "%d concurrent rotation/codec failures", failures)
	})
}

// -----------------------------------------------------------------------------
// TestRotationMigration
// -----------------------------------------------------------------------------

func TestRotationMigration(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		amber := keyOf(0x21)
		blue := keyOf(0x42)
		deadline := time.Now().Add(time.Hour).UTC().Round(0)
		values := map[string]interface{}{"user": "mira", "visits": 1}

		newManager := func(store Store, codec Codec) *SessionManager {
			s := New()
			s.Store = store
			s.Codec = codec
			return s
		}

		rotatedCodec := newTestCodec(t, "blue", map[string][]byte{"amber": amber, "blue": blue}, true)

		// Fixed old-key record written independently, then loaded and migrated
		// through the real LoadAndSave request path.
		oldRecord, err := independentEnvelope("amber", amber, mustEncode(t, GobCodec{}, deadline, values))
		c.Check(err == nil, "independent old record: %v", err)

		store := memstore.NewWithCleanupInterval(0)
		s := newManager(store, rotatedCodec)
		token := "token-old"
		commitRecord(t, store, token, oldRecord, deadline)

		h := s.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			io.WriteString(w, s.GetString(r.Context(), "user"))
		}))

		w := serve(t, h, "/profile", s.Cookie.Name+"="+token)
		c.Check(w.Code == http.StatusOK, "read status = %d", w.Code)
		c.Check(bodyOf(t, w) == "mira", "read body = %q", bodyOf(t, w))
		c.Check(len(w.Result().Cookies()) == 0, "read-only request set a cookie: %v", w.Result().Cookies())
		c.Check(w.Header().Get("Cache-Control") == "", "read-only migration added Cache-Control")

		after, found := findRecord(t, store, token)
		c.Check(found, "record disappeared after migration")
		c.Check(!bytes.Equal(after, oldRecord), "read-only migration did not replace the ciphertext")
		id, e := envelopeKeyID(after)
		c.Check(e == nil && id == "blue", "stored key id = %q, %v; want blue", id, e)
		migratedDeadline, migratedValues, e := rotatedCodec.Decode(after)
		c.Check(e == nil, "decode migrated record: %v", e)
		c.Check(migratedDeadline.Equal(deadline), "migrated deadline = %v, want %v", migratedDeadline, deadline)
		c.Check(migratedValues["user"] == "mira", "migrated values = %v", migratedValues)

		// Load direct + manual Migrate, repeated calls are harmless.
		directStore := memstore.NewWithCleanupInterval(0)
		direct := newManager(directStore, rotatedCodec)
		directToken := "token-direct"
		commitRecord(t, directStore, directToken, oldRecord, deadline)
		ctx, err := direct.Load(context.Background(), directToken)
		c.Check(err == nil, "direct Load: %v", err)
		c.Check(direct.Status(ctx) == Unmodified, "direct Load status = %v", direct.Status(ctx))
		c.Check(direct.Deadline(ctx).Equal(deadline), "direct deadline = %v", direct.Deadline(ctx))
		c.Check(direct.Token(ctx) == directToken, "direct token = %q", direct.Token(ctx))
		c.Check(direct.Migrate(ctx) == nil, "manual Migrate failed")
		firstMigrated, found := findRecord(t, directStore, directToken)
		c.Check(found, "manual Migrate lost the record")
		c.Check(direct.Migrate(ctx) == nil, "second Migrate failed")
		secondMigrated, _ := findRecord(t, directStore, directToken)
		c.Check(bytes.Equal(firstMigrated, secondMigrated), "repeated Migrate rewrote the record")
		c.Check(direct.Deadline(ctx).Equal(deadline), "manual Migrate changed the deadline")
		c.Check(direct.Token(ctx) == directToken, "manual Migrate changed the token")
		c.Check(direct.Status(ctx) == Unmodified, "manual Migrate changed status to %v", direct.Status(ctx))

		// A loaded expired absolute deadline is not migrated.
		expiredDeadline := time.Now().Add(-time.Hour)
		expiredRecord, err := independentEnvelope("amber", amber, mustEncode(t, GobCodec{}, expiredDeadline, values))
		c.Check(err == nil, "expired envelope: %v", err)
		expiredStore := memstore.NewWithCleanupInterval(0)
		expiredMgr := newManager(expiredStore, rotatedCodec)
		expiredToken := "token-expired"
		commitRecord(t, expiredStore, expiredToken, expiredRecord, time.Now().Add(time.Hour))
		loaded, err := expiredMgr.Load(context.Background(), expiredToken)
		c.Check(err == nil, "expired Load: %v", err)
		c.Check(expiredMgr.GetString(loaded, "user") == "", "expired session was restored")
		c.Check(expiredMgr.Migrate(loaded) == nil, "expired Migrate error: %v", err)
		unchanged, found := findRecord(t, expiredStore, expiredToken)
		c.Check(found && bytes.Equal(unchanged, expiredRecord), "expired record was migrated or removed")

		// Legacy plaintext is accepted and migrated when allowLegacy is true.
		plainRecord := mustEncode(t, GobCodec{}, deadline, values)
		plainStoreInst := memstore.NewWithCleanupInterval(0)
		plainMgr := newManager(plainStoreInst, rotatedCodec)
		plainToken := "token-plain"
		commitRecord(t, plainStoreInst, plainToken, plainRecord, deadline)
		plainCtx, err := plainMgr.Load(context.Background(), plainToken)
		c.Check(err == nil, "legacy Load: %v", err)
		c.Check(plainMgr.Migrate(plainCtx) == nil, "legacy Migrate: %v", err)
		plainAfter, found := findRecord(t, plainStoreInst, plainToken)
		c.Check(found && !bytes.Equal(plainAfter, plainRecord), "legacy plaintext was not migrated")
		plainID, e := envelopeKeyID(plainAfter)
		c.Check(e == nil && plainID == "blue", "legacy migrated key id = %q, %v; want blue", plainID, e)

		// Strict codecs reject legacy plaintext all the way through Load.
		strict := newTestCodec(t, "amber", map[string][]byte{"amber": amber}, false)
		strictStore := memstore.NewWithCleanupInterval(0)
		strictMgr := newManager(strictStore, strict)
		strictToken := "token-strict"
		commitRecord(t, strictStore, strictToken, plainRecord, deadline)
		_, err = strictMgr.Load(context.Background(), strictToken)
		c.Check(err != nil, "strict Load accepted legacy plaintext")

		// Precisely-preserved memstore expiry: the record's absolute deadline
		// is far in the future while its store expiry is short. Read migration
		// must retain the short expiry rather than commit the future deadline.
		shortStore := memstore.NewWithCleanupInterval(0)
		shortMgr := newManager(shortStore, rotatedCodec)
		shortToken := "token-short-expiry"
		shortExpiry := time.Now().Add(200 * time.Millisecond)
		commitRecord(t, shortStore, shortToken, oldRecord, shortExpiry)
		_ = serve(t, shortMgr.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			io.WriteString(w, "ok")
		})), "/profile", shortMgr.Cookie.Name+"="+shortToken)
		shortAfter, found := findRecord(t, shortStore, shortToken)
		c.Check(found, "short-expiry record missing after migration")
		shortDeadline, _, e := rotatedCodec.Decode(shortAfter)
		c.Check(e == nil && shortDeadline.Equal(deadline), "short-expiry record deadline = %v, %v", shortDeadline, e)
		time.Sleep(250 * time.Millisecond)
		_, found = findRecord(t, shortStore, shortToken)
		c.Check(!found, "migration extended the store expiry beyond its original value")

		// HashTokenInStore and the request context must be used for CAS.
		hashStore := memstore.NewWithCleanupInterval(0)
		rec := &recordingCASStore{MemStore: hashStore}
		hashMgr := newManager(rec, rotatedCodec)
		hashMgr.HashTokenInStore = true
		hashTokenRaw := "token-hashed"
		commitRecord(t, hashStore, hashToken(hashTokenRaw), oldRecord, deadline)
		ctxHash := context.WithValue(context.Background(), markerKey{}, "request-ctx")
		loadedHash, err := hashMgr.Load(ctxHash, hashTokenRaw)
		c.Check(err == nil, "hashed Load: %v", err)
		c.Check(hashMgr.Migrate(loadedHash) == nil, "hashed Migrate: %v", err)
		rec.mu.Lock()
		c.Check(rec.calls == 1, "CAS calls = %d, want 1", rec.calls)
		c.Check(rec.ctxMark == "request-ctx", "CAS context marker = %v, want request-ctx", rec.ctxMark)
		c.Check(len(rec.tokens) == 1 && rec.tokens[0] == hashToken(hashTokenRaw), "CAS token = %v, want hashed key", rec.tokens)
		rec.mu.Unlock()
		hashedAfter, found := findRecord(t, hashStore, hashToken(hashTokenRaw))
		c.Check(found && !bytes.Equal(hashedAfter, oldRecord), "hashed store key was not migrated")
		_, rawFound := findRecord(t, hashStore, hashTokenRaw)
		c.Check(!rawFound, "migration wrote under the unhashed token")

		// A store without CAS capability skips migration without an error and
		// without a store write.
		noCAS := plainStore{inner: memstore.NewWithCleanupInterval(0)}
		noCASMgr := newManager(noCAS, rotatedCodec)
		noCASToken := "token-no-cas"
		commitRecord(t, noCAS, noCASToken, oldRecord, deadline)
		noCASw := serve(t, noCASMgr.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			io.WriteString(w, noCASMgr.GetString(r.Context(), "user"))
		})), "/profile", noCASMgr.Cookie.Name+"="+noCASToken)
		c.Check(noCASw.Code == http.StatusOK && bodyOf(t, noCASw) == "mira", "no-CAS read = %d %q", noCASw.Code, bodyOf(t, noCASw))
		c.Check(len(noCASw.Result().Cookies()) == 0, "no-CAS read set a cookie")
		noCASBytes, found := findRecord(t, noCAS, noCASToken)
		c.Check(found && bytes.Equal(noCASBytes, oldRecord), "no-CAS store was modified")

		// Storage errors propagate before successful business headers/body,
		// and a later explicit Migrate can retry.
		failingStore := memstore.NewWithCleanupInterval(0)
		failing := &recordingCASStore{MemStore: failingStore}
		failingMgr := newManager(failing, rotatedCodec)
		failToken := "token-fail"
		commitRecord(t, failingStore, failToken, oldRecord, deadline)
		failing.setFailure(errors.New("cas exploded"))
		var errorCalls int32
		failingMgr.ErrorFunc = func(w http.ResponseWriter, r *http.Request, err error) {
			atomic.AddInt32(&errorCalls, 1)
			http.Error(w, "boom: "+err.Error(), http.StatusInternalServerError)
		}
		failW := serve(t, failingMgr.LoadAndSave(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			io.WriteString(w, "business body")
		})), "/profile", failingMgr.Cookie.Name+"="+failToken)
		c.Check(failW.Code == http.StatusInternalServerError, "storage error status = %d, want 500", failW.Code)
		c.Check(strings.HasPrefix(bodyOf(t, failW), "boom:"), "storage error body = %q", bodyOf(t, failW))
		c.Check(!strings.Contains(bodyOf(t, failW), "business"), "business body was written despite storage error")
		c.Check(atomic.LoadInt32(&errorCalls) == 1, "ErrorFunc calls = %d, want 1", errorCalls)
		failBytes, found := findRecord(t, failingStore, failToken)
		c.Check(found && bytes.Equal(failBytes, oldRecord), "failed CAS modified the record")

		failing.setFailure(nil)
		ctxRetry, err := failingMgr.Load(context.Background(), failToken)
		c.Check(err == nil, "retry Load: %v", err)
		c.Check(failingMgr.Migrate(ctxRetry) == nil, "retry Migrate: %v", err)
		retryBytes, found := findRecord(t, failingStore, failToken)
		c.Check(found && !bytes.Equal(retryBytes, oldRecord), "retry Migrate did not succeed")

		// Status changes drop the pending migration with no extra store write.
		businessStore := memstore.NewWithCleanupInterval(0)
		business := newManager(businessStore, rotatedCodec)
		businessToken := "token-business"
		commitRecord(t, businessStore, businessToken, oldRecord, deadline)
		bctx, err := business.Load(context.Background(), businessToken)
		c.Check(err == nil, "business Load: %v", err)
		business.Put(bctx, "user", "changed")
		c.Check(business.Migrate(bctx) == nil, "Migrate after Put: %v", err)
		untouched, found := findRecord(t, businessStore, businessToken)
		c.Check(found && bytes.Equal(untouched, oldRecord), "Put + Migrate wrote storage")
		businessTokenOut, _, err := business.Commit(bctx)
		c.Check(err == nil, "business Commit: %v", err)
		c.Check(businessTokenOut == businessToken, "business Commit token = %q", businessTokenOut)
		committed, _ := findRecord(t, businessStore, businessToken)
		committedID, e := envelopeKeyID(committed)
		c.Check(e == nil && committedID == "blue", "business commit key id = %q, %v; want blue", committedID, e)
		_, committedValues, e := rotatedCodec.Decode(committed)
		c.Check(e == nil && committedValues["user"] == "changed", "business commit values = %v, %v", committedValues, e)

		destroyStore := memstore.NewWithCleanupInterval(0)
		destroyMgr := newManager(destroyStore, rotatedCodec)
		destroyToken := "token-destroy"
		commitRecord(t, destroyStore, destroyToken, oldRecord, deadline)
		dctx, err := destroyMgr.Load(context.Background(), destroyToken)
		c.Check(err == nil, "destroy Load: %v", err)
		c.Check(destroyMgr.Destroy(dctx) == nil, "Destroy: %v", err)
		c.Check(destroyMgr.Migrate(dctx) == nil, "Migrate after Destroy: %v", err)
		_, destroyFound := findRecord(t, destroyStore, destroyToken)
		c.Check(!destroyFound, "Migrate resurrected a destroyed record")
		c.Check(destroyMgr.Status(dctx) == Destroyed, "destroy status = %v", destroyMgr.Status(dctx))
	})
}

// -----------------------------------------------------------------------------
// TestRotationConflict
// -----------------------------------------------------------------------------

func TestRotationConflict(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		amber := keyOf(0x21)
		blue := keyOf(0x42)
		deadline := time.Now().Add(time.Hour).UTC().Round(0)
		values := map[string]interface{}{"user": "mira", "visits": 1}

		oldRecord, err := independentEnvelope("amber", amber, mustEncode(t, GobCodec{}, deadline, values))
		c.Check(err == nil, "independent old record: %v", err)
		codec := newTestCodec(t, "blue", map[string][]byte{"amber": amber, "blue": blue}, true)

		// A competing business write wins: migration loses and leaves the
		// competitor's bytes untouched.
		writeStore := memstore.NewWithCleanupInterval(0)
		writeMgr := New()
		writeMgr.Store = writeStore
		writeMgr.Codec = codec
		writeToken := "token-competitor"
		commitRecord(t, writeStore, writeToken, oldRecord, deadline)
		writeCtx, err := writeMgr.Load(context.Background(), writeToken)
		c.Check(err == nil, "competing Load: %v", err)
		competitor := mustEncode(t, codec, deadline, map[string]interface{}{"user": "other", "visits": 2})
		commitRecord(t, writeStore, writeToken, competitor, deadline)
		c.Check(writeMgr.Migrate(writeCtx) == nil, "lost-race Migrate: %v", err)
		afterWrite, found := findRecord(t, writeStore, writeToken)
		c.Check(found && bytes.Equal(afterWrite, competitor), "migration overwrote a competing write")
		c.Check(writeMgr.GetString(writeCtx, "user") == "mira", "loading request values were changed")

		// A competing delete wins.
		deleteStore := memstore.NewWithCleanupInterval(0)
		deleteMgr := New()
		deleteMgr.Store = deleteStore
		deleteMgr.Codec = codec
		deleteToken := "token-deleted"
		commitRecord(t, deleteStore, deleteToken, oldRecord, deadline)
		deleteCtx, err := deleteMgr.Load(context.Background(), deleteToken)
		c.Check(err == nil, "delete Load: %v", err)
		if err := deleteStore.Delete(deleteToken); err != nil {
			c.Check(false, "competitor Delete: %v", err)
		}
		c.Check(deleteMgr.Migrate(deleteCtx) == nil, "Migrate after competitor delete: %v", err)
		_, found = findRecord(t, deleteStore, deleteToken)
		c.Check(!found, "migration resurrected a deleted record")

		// RenewToken deletes the old record; the pending migration is dropped.
		renewStore := memstore.NewWithCleanupInterval(0)
		renewMgr := New()
		renewMgr.Store = renewStore
		renewMgr.Codec = codec
		renewToken := "token-renew"
		commitRecord(t, renewStore, renewToken, oldRecord, deadline)
		renewCtx, err := renewMgr.Load(context.Background(), renewToken)
		c.Check(err == nil, "renew Load: %v", err)
		c.Check(renewMgr.RenewToken(renewCtx) == nil, "RenewToken: %v", err)
		c.Check(renewMgr.Migrate(renewCtx) == nil, "Migrate after RenewToken: %v", err)
		_, found = findRecord(t, renewStore, renewToken)
		c.Check(!found, "migration used the discarded old token")
		c.Check(renewMgr.Token(renewCtx) != renewToken, "RenewToken did not change the token")
		c.Check(renewMgr.Status(renewCtx) == Modified, "renew status = %v", renewMgr.Status(renewCtx))

		// Ordinary Put modifies in-memory values; Commit then writes once with
		// the primary key, as before.
		putStore := memstore.NewWithCleanupInterval(0)
		putMgr := New()
		putMgr.Store = putStore
		putMgr.Codec = codec
		putToken := "token-put"
		commitRecord(t, putStore, putToken, oldRecord, deadline)
		putCtx, err := putMgr.Load(context.Background(), putToken)
		c.Check(err == nil, "put Load: %v", err)
		putMgr.Put(putCtx, "visits", 9)
		c.Check(putMgr.Migrate(putCtx) == nil, "Migrate after Put: %v", err)
		putBeforeCommit, _ := findRecord(t, putStore, putToken)
		c.Check(bytes.Equal(putBeforeCommit, oldRecord), "Put + Migrate wrote storage")
		_, _, err = putMgr.Commit(putCtx)
		c.Check(err == nil, "Commit after Put: %v", err)

		// Many requests migrate the same fixed record concurrently; exactly
		// one write should win but every call is error-free.
		concurrentStore := memstore.NewWithCleanupInterval(0)
		concurrentMgr := New()
		concurrentMgr.Store = concurrentStore
		concurrentMgr.Codec = codec
		concurrentToken := "token-concurrent"
		commitRecord(t, concurrentStore, concurrentToken, oldRecord, deadline)

		var wg sync.WaitGroup
		var failures int64
		for i := 0; i < 16; i++ {
			wg.Add(1)
			go func() {
				defer wg.Done()
				ctx, err := concurrentMgr.Load(context.Background(), concurrentToken)
				if err != nil {
					atomic.AddInt64(&failures, 1)
					return
				}
				if err := concurrentMgr.Migrate(ctx); err != nil {
					atomic.AddInt64(&failures, 1)
				}
			}()
		}
		wg.Wait()
		c.Check(failures == 0, "%d concurrent migration errors", failures)
		finalBytes, found := findRecord(t, concurrentStore, concurrentToken)
		c.Check(found, "concurrent migration lost the record")
		finalID, e := envelopeKeyID(finalBytes)
		c.Check(e == nil && finalID == "blue", "concurrent migrated key id = %q, %v; want blue", finalID, e)
		finalDeadline, finalValues, e := codec.Decode(finalBytes)
		c.Check(e == nil && finalDeadline.Equal(deadline) && finalValues["user"] == "mira", "concurrent migrated content = %v %v %v", finalDeadline, finalValues, e)

		// A concurrent business Commit always decides the final content. The
		// loaded request migrates in a goroutine while the same request
		// commits its own modification.
		racedStore := memstore.NewWithCleanupInterval(0)
		racedMgr := New()
		racedMgr.Store = racedStore
		racedMgr.Codec = codec
		for i := 0; i < 8; i++ {
			token := "token-race-write-" + time.Now().Format("150405.000000000") + "-" + string(rune('a'+i))
			commitRecord(t, racedStore, token, oldRecord, deadline)
			ctx, err := racedMgr.Load(context.Background(), token)
			c.Check(err == nil, "race Load: %v", err)
			racedMgr.Put(ctx, "visits", i+10)

			var race sync.WaitGroup
			race.Add(2)
			go func() {
				defer race.Done()
				if err := racedMgr.Migrate(ctx); err != nil {
					atomic.AddInt64(&failures, 1)
				}
			}()
			go func() {
				defer race.Done()
				if _, _, err := racedMgr.Commit(ctx); err != nil {
					atomic.AddInt64(&failures, 1)
				}
			}()
			race.Wait()

			// The business Commit wins regardless of scheduling: the stored
			// record carries the modified value.
			final, found := findRecord(t, racedStore, token)
			c.Check(found, "race business commit lost the record")
			_, finalValues, e := codec.Decode(final)
			c.Check(e == nil, "decode raced business commit: %v", e)
			c.Check(finalValues["visits"] == i+10, "raced business commit values = %v, want visits %d", finalValues, i+10)
		}
		c.Check(failures == 0, "%d concurrent Migrate/Commit errors", failures)

		// Concurrent ReplaceKeys while requests load and migrate old records.
		rotationStore := memstore.NewWithCleanupInterval(0)
		rotationMgr := New()
		rotationMgr.Store = rotationStore
		rotationCodec := newTestCodec(t, "blue", map[string][]byte{"amber": amber, "blue": blue}, true)
		rotationMgr.Codec = rotationCodec

		tokens := make([]string, 12)
		for i := range tokens {
			tokens[i] = "token-rotation-" + time.Now().Format("150405.000000000") + "-" + string(rune('a'+i))
			commitRecord(t, rotationStore, tokens[i], oldRecord, deadline)
		}

		var rotateWG sync.WaitGroup
		stop := make(chan struct{})
		rotateWG.Add(1)
		go func() {
			defer rotateWG.Done()
			for {
				select {
				case <-stop:
					return
				default:
				}
				if err := rotationCodec.ReplaceKeys("blue", map[string][]byte{"amber": amber, "blue": blue}); err != nil {
					atomic.AddInt64(&failures, 1)
				}
				if err := rotationCodec.ReplaceKeys("amber", map[string][]byte{"amber": amber, "blue": blue}); err != nil {
					atomic.AddInt64(&failures, 1)
				}
			}
		}()

		var reqWG sync.WaitGroup
		for _, token := range tokens {
			reqWG.Add(1)
			go func(token string) {
				defer reqWG.Done()
				ctx, err := rotationMgr.Load(context.Background(), token)
				if err != nil {
					atomic.AddInt64(&failures, 1)
					return
				}
				if err := rotationMgr.Migrate(ctx); err != nil {
					atomic.AddInt64(&failures, 1)
				}
				if rotationMgr.GetString(ctx, "user") != "mira" {
					atomic.AddInt64(&failures, 1)
				}
			}(token)
		}
		reqWG.Wait()
		close(stop)
		rotateWG.Wait()
		c.Check(failures == 0, "%d rotation/request concurrency failures", failures)
	})
}
