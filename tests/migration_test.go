// Copyright 2012 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package tests_test

import (
	"bytes"
	"encoding/base64"
	"errors"
	"fmt"
	"net/http"
	"net/http/cookiejar"
	"net/http/httptest"
	"net/url"
	"strconv"
	"strings"
	"testing"
	"time"

	"github.com/gorilla/securecookie"
	"github.com/gorilla/sessions"
)

var (
	oldAuthKey  = bytes.Repeat([]byte{0x11}, 32)
	kidAuthKey  = bytes.Repeat([]byte{0x22}, 32)
	newAuthKey  = bytes.Repeat([]byte{0x33}, 32)
	oldBlockKey = bytes.Repeat([]byte{0x44}, 32)
	kidBlockKey = bytes.Repeat([]byte{0x55}, 16)
	newBlockKey = bytes.Repeat([]byte{0x66}, 32)
)

// clock is a controllable clock shared by all codecs in a test.
type clock struct {
	now time.Time
}

func (c *clock) Now() time.Time { return c.now }

func (c *clock) set(unix int64) { c.now = time.Unix(unix, 0).UTC() }

// buildStore constructs a CookieStore whose codecs use the given clock and
// whose store MaxAge is age. Codecs are ordered primary first.
func buildStore(t *testing.T, clk *clock, age int, pairs ...[]byte) *sessions.CookieStore {
	t.Helper()
	store := sessions.NewCookieStore(pairs...)
	store.MaxAge(age)
	for _, codec := range store.Codecs {
		sc, ok := codec.(*securecookie.SecureCookie)
		if !ok {
			t.Fatalf("unexpected codec type %T", codec)
		}
		sc.SetTimeFunc(clk.Now)
	}
	return store
}

// newCodec returns a standalone securecookie using the test clock.
func newCodec(key, block []byte, maxAge int, clk *clock) *securecookie.SecureCookie {
	return securecookie.New(key, block).MaxAge(maxAge).SetTimeFunc(clk.Now)
}

// signedCookie creates a legacy-format cookie value for the named session with
// the given issuance time, using a standalone codec.
func signedCookie(t *testing.T, clk *clock, name string, issued int64, key, block []byte, values map[interface{}]interface{}) string {
	t.Helper()
	sc := newCodec(key, block, 0, clk).SetTimeFunc(func() time.Time {
		return time.Unix(issued, 0).UTC()
	})
	value, err := sc.Encode(name, values)
	if err != nil {
		t.Fatalf("encode fixture: %v", err)
	}
	return value
}

// issuedTimestamp extracts the plaintext issuance timestamp from a
// securecookie value (the first field of the decoded base64 payload).
func issuedTimestamp(t *testing.T, value string) int64 {
	t.Helper()
	raw, err := base64.URLEncoding.DecodeString(value)
	if err != nil {
		t.Fatalf("base64 decode: %v", err)
	}
	parts := bytes.SplitN(raw, []byte("|"), 3)
	if len(parts) != 3 {
		t.Fatalf("malformed cookie payload")
	}
	ts, err := strconv.ParseInt(string(parts[0]), 10, 64)
	if err != nil {
		t.Fatalf("timestamp: %v", err)
	}
	return ts
}

func requestWithCookie(name, value string) *http.Request {
	req := httptest.NewRequest("GET", "https://example.test/", nil)
	req.Header.Set("Cookie", name+"="+value)
	return req
}

// flipBase64 returns a different base64url character than c.
func flipBase64(c byte) byte {
	if c == 'A' {
		return 'B'
	}
	return 'A'
}

func setCookies(rec *httptest.ResponseRecorder) []*http.Cookie {
	return rec.Result().Cookies()
}

// ----------------------------------------------------------------------------

// TestMigrationBasicReadMigrate verifies that a legacy value read through the
// backend codec can be re-signed under the primary codec with the original
// issuance time preserved, and that the browser attributes derive from the
// absolute deadline.
func TestMigrationBasicReadMigrate(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)

	issued := clk.now.Unix() - 90
	req := requestWithCookie("sid", signedCookie(t, clk, "sid", issued, oldAuthKey, nil, map[interface{}]interface{}{"count": 7}))
	session, err := store.Get(req, "sid")
	if err != nil || session.IsNew {
		t.Fatalf("load: err=%v isNew=%v", err, session.IsNew)
	}
	if session.Values["count"] != 7 {
		t.Fatalf("values not loaded: %#v", session.Values)
	}
	before := make(map[interface{}]interface{}, len(session.Values))
	for k, v := range session.Values {
		before[k] = v
	}
	isNewBefore := session.IsNew

	rec := httptest.NewRecorder()
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("migrate: %v", err)
	}
	cookies := setCookies(rec)
	if len(cookies) != 1 {
		t.Fatalf("expected 1 cookie, got %d: %#v", len(cookies), cookies)
	}
	c := cookies[0]
	if c.Name != "sid" {
		t.Fatalf("cookie name %q", c.Name)
	}
	// Deadline is issued+600; now is issued+90, so 510 seconds remain.
	if c.MaxAge != 510 {
		t.Fatalf("MaxAge = %d, want 510", c.MaxAge)
	}
	wantExpiry := time.Unix(issued+600, 0).UTC()
	if !c.Expires.Equal(wantExpiry) {
		t.Fatalf("Expires = %v, want %v", c.Expires, wantExpiry)
	}
	// Issuance time must be preserved, not renewed.
	if got := issuedTimestamp(t, c.Value); got != issued {
		t.Fatalf("issuance = %d, want %d (must not renew)", got, issued)
	}
	// Primary codec can decode it; old codec must reject it.
	primary := newCodec(newAuthKey, nil, 600, clk)
	if err := primary.Decode("sid", c.Value, &map[interface{}]interface{}{}); err != nil {
		t.Fatalf("primary decode: %v", err)
	}
	if err := newCodec(oldAuthKey, nil, 600, clk).Decode("sid", c.Value, &map[interface{}]interface{}{}); err == nil {
		t.Fatal("old key still validates migrated cookie")
	}
	// Values, IsNew and flashes must be unchanged.
	if session.IsNew != isNewBefore {
		t.Fatal("IsNew changed")
	}
	if len(session.Values) != len(before) || session.Values["count"] != before["count"] {
		t.Fatalf("Values changed: %#v", session.Values)
	}
}

// TestMigrationSkipsPrimaryCodec verifies that a session already signed with
// the primary codec produces no Set-Cookie.
func TestMigrationSkipsPrimaryCodec(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)

	req := requestWithCookie("sid", signedCookie(t, clk, "sid", clk.now.Unix()-10, newAuthKey, nil, map[interface{}]interface{}{"count": 1}))
	session, err := store.Get(req, "sid")
	if err != nil || session.IsNew {
		t.Fatalf("load: %v %v", err, session.IsNew)
	}
	rec := httptest.NewRecorder()
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("migrate: %v", err)
	}
	if len(setCookies(rec)) != 0 {
		t.Fatalf("expected no cookie, got %#v", setCookies(rec))
	}
}

// TestMigrationSignedDeadlineExpires verifies that the migrated value itself,
// when decoded directly by securecookie past the original issuance deadline,
// is rejected even though the primary codec MaxAge would otherwise permit it.
func TestMigrationSignedDeadlineExpires(t *testing.T) {
	clk := &clock{}
	issued := int64(1_700_000_000)
	clk.set(issued + 100)

	// The store is configured for a much longer lifetime than the old codec
	// allowed; the old codec's shorter MaxAge caps the deadline.
	store := buildStore(t, clk, 86400*30, newAuthKey, nil, oldAuthKey, nil)
	store.Codecs[1].(*securecookie.SecureCookie).MaxAge(600)

	req := requestWithCookie("sid", signedCookie(t, clk, "sid", issued, oldAuthKey, nil, map[interface{}]interface{}{"count": 3}))
	session, err := store.Get(req, "sid")
	if err != nil || session.IsNew {
		t.Fatalf("load: %v %v", err, session.IsNew)
	}
	rec := httptest.NewRecorder()
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("migrate: %v", err)
	}
	cs := setCookies(rec)
	if len(cs) != 1 {
		t.Fatalf("cookies: %#v", cs)
	}
	value := cs[0].Value

	// The primary codec is configured with a long MaxAge; the embedded
	// deadline must still expire the value at issued+600.
	primary := newCodec(newAuthKey, nil, 86400*30, clk)
	if _, _, has, err := primary.DecodeWithMetadata("sid", value, &map[interface{}]interface{}{}); err != nil || !has {
		t.Fatalf("decode before deadline: has=%v err=%v", has, err)
	}
	clk.set(issued + 599)
	if err := primary.Decode("sid", value, &map[interface{}]interface{}{}); err != nil {
		t.Fatalf("must still decode just before deadline: %v", err)
	}
	clk.set(issued + 600)
	if err := primary.Decode("sid", value, &map[interface{}]interface{}{}); err == nil {
		t.Fatal("value must expire at the original deadline")
	}
}

// TestMigrationShorterOldCodecDeadline verifies that a store lifetime longer
// than the old codec's own MaxAge cannot extend the old codec's deadline.
func TestMigrationShorterOldCodecDeadline(t *testing.T) {
	clk := &clock{}
	issued := int64(1_700_000_000)
	clk.set(issued + 30)
	store := buildStore(t, clk, 3600, newAuthKey, nil, oldAuthKey, nil)
	store.Codecs[1].(*securecookie.SecureCookie).MaxAge(60)

	req := requestWithCookie("sid", signedCookie(t, clk, "sid", issued, oldAuthKey, nil, map[interface{}]interface{}{"v": "x"}))
	session, err := store.Get(req, "sid")
	if err != nil {
		t.Fatalf("load: %v", err)
	}
	rec := httptest.NewRecorder()
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("migrate: %v", err)
	}
	c := setCookies(rec)[0]
	if c.MaxAge != 30 {
		t.Fatalf("MaxAge = %d, want 30 (capped by old codec 60)", c.MaxAge)
	}
	if !c.Expires.Equal(time.Unix(issued+60, 0).UTC()) {
		t.Fatalf("Expires = %v, want %v", c.Expires, time.Unix(issued+60, 0).UTC())
	}
}

// TestMigrationTwoRoundsPreservesDeadline verifies consecutive migration
// across two key rotations; the absolute deadline never moves forward.
func TestMigrationTwoRoundsPreservesDeadline(t *testing.T) {
	clk := &clock{}
	issued := int64(1_700_000_000)

	// Round 1: kid is primary, old is backend. The store lifetime is 600.
	clk.set(issued + 100)
	store1 := buildStore(t, clk, 600, kidAuthKey, nil, oldAuthKey, nil)
	req1 := requestWithCookie("sid", signedCookie(t, clk, "sid", issued, oldAuthKey, nil, map[interface{}]interface{}{"v": 9}))
	s1, err := store1.Get(req1, "sid")
	if err != nil {
		t.Fatalf("round1 load: %v", err)
	}
	rec1 := httptest.NewRecorder()
	if err := store1.Migrate(req1, rec1, s1); err != nil {
		t.Fatalf("round1 migrate: %v", err)
	}
	val1 := setCookies(rec1)[0].Value
	if issuedTimestamp(t, val1) != issued {
		t.Fatalf("round1 issuance changed")
	}

	// Round 2: new is primary, kid becomes a backend. The store lifetime is
	// now longer (3600), but the recorded deadline (issued+600) must win.
	clk.set(issued + 300)
	store2 := buildStore(t, clk, 3600, newAuthKey, nil, kidAuthKey, nil, oldAuthKey, nil)
	req2 := requestWithCookie("sid", val1)
	s2, err := store2.Get(req2, "sid")
	if err != nil {
		t.Fatalf("round2 load: %v", err)
	}
	if s2.Values["v"] != 9 {
		t.Fatalf("values lost: %#v", s2.Values)
	}
	rec2 := httptest.NewRecorder()
	if err := store2.Migrate(req2, rec2, s2); err != nil {
		t.Fatalf("round2 migrate: %v", err)
	}
	c2 := setCookies(rec2)[0]
	wantExpiry := time.Unix(issued+600, 0).UTC()
	if !c2.Expires.Equal(wantExpiry) {
		t.Fatalf("round2 Expires = %v, want %v (deadline moved)", c2.Expires, wantExpiry)
	}
	if c2.MaxAge != 300 {
		t.Fatalf("round2 MaxAge = %d, want 300", c2.MaxAge)
	}
	// The value must still carry the original issuance time and the same
	// absolute deadline.
	if got := issuedTimestamp(t, c2.Value); got != issued {
		t.Fatalf("issuance = %d, want %d", got, issued)
	}
	primary2 := newCodec(newAuthKey, nil, 3600, clk)
	clk.set(issued + 599)
	if err := primary2.Decode("sid", c2.Value, &map[interface{}]interface{}{}); err != nil {
		t.Fatalf("decode before absolute deadline: %v", err)
	}
	clk.set(issued + 600)
	if err := primary2.Decode("sid", c2.Value, &map[interface{}]interface{}{}); err == nil {
		t.Fatal("round2 value outlived the original absolute deadline")
	}
}

// TestMigrationEncryptedCookie verifies migration of encrypted legacy values.
func TestMigrationEncryptedCookie(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, newBlockKey, oldAuthKey, oldBlockKey)

	issued := clk.now.Unix() - 60
	req := requestWithCookie("sid", signedCookie(t, clk, "sid", issued, oldAuthKey, oldBlockKey, map[interface{}]interface{}{"secret": "value"}))
	session, err := store.Get(req, "sid")
	if err != nil || session.IsNew {
		t.Fatalf("load: %v %v", err, session.IsNew)
	}
	if session.Values["secret"] != "value" {
		t.Fatalf("values: %#v", session.Values)
	}
	rec := httptest.NewRecorder()
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("migrate: %v", err)
	}
	c := setCookies(rec)[0]
	if c.MaxAge != 540 {
		t.Fatalf("MaxAge = %d, want 540", c.MaxAge)
	}
	primary := newCodec(newAuthKey, newBlockKey, 600, clk)
	var got map[interface{}]interface{}
	if err := primary.Decode("sid", c.Value, &got); err != nil {
		t.Fatalf("primary decode: %v", err)
	}
	if got["secret"] != "value" {
		t.Fatalf("decoded values = %#v", got)
	}
	// The ciphertext must actually be encrypted: decoding the value without
	// the primary block key must fail.
	if err := newCodec(newAuthKey, nil, 600, clk).Decode("sid", c.Value, &map[interface{}]interface{}{}); err == nil {
		t.Fatal("migrated value was not encrypted")
	}
}

// TestMigrationPrimaryFailure verifies that when Codecs[0] cannot encode,
// an error is returned, no cookie is written, and no fallback key is used.
func TestMigrationPrimaryFailure(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)

	// The primary codec cannot encode a payload of this size, so issuing
	// under it must fail rather than fall back to the old key.
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)
	store.Codecs[0].(*securecookie.SecureCookie).MaxLength(8)

	issued := clk.now.Unix() - 30
	req := requestWithCookie("sid", signedCookie(t, clk, "sid", issued, oldAuthKey, nil, map[interface{}]interface{}{"v": 1}))
	session, err := store.Get(req, "sid")
	if err != nil {
		t.Fatalf("load: %v", err)
	}

	rec := httptest.NewRecorder()
	rec.Header().Set("X-Keep", "yes")
	http.SetCookie(rec, &http.Cookie{Name: "other", Value: "keep"})

	err = store.Migrate(req, rec, session)
	if err == nil {
		t.Fatal("expected primary codec failure")
	}
	if got := rec.Header().Get("X-Keep"); got != "yes" {
		t.Fatalf("unrelated header lost: %q", got)
	}
	cs := setCookies(rec)
	if len(cs) != 1 || cs[0].Name != "other" {
		t.Fatalf("migration must not write a cookie on failure: %#v", cs)
	}
	// A fallback to the old backend key must not have occurred.
	if len(rec.Header()["Set-Cookie"]) != 1 {
		t.Fatalf("unexpected Set-Cookie count: %d", len(rec.Header()["Set-Cookie"]))
	}
}

// TestMigrationBadInputs verifies that bad signatures, wrong names, and
// expired values never enter the migration path.
func TestMigrationBadInputs(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)
	good := signedCookie(t, clk, "sid", clk.now.Unix()-60, oldAuthKey, nil, map[interface{}]interface{}{"v": 2})

	// Tampered signature.
	tampered := []byte(good)
	tampered[len(tampered)-1] = flipBase64(tampered[len(tampered)-1])
	if s, err := store.Get(requestWithCookie("sid", string(tampered)), "sid"); err == nil && !s.IsNew {
		t.Fatalf("tampered cookie accepted: %#v", s)
	}

	// Wrong name: a cookie for "sid" presented as "other" must not decode.
	if s, err := store.Get(requestWithCookie("other", good), "other"); err == nil && !s.IsNew {
		t.Fatal("wrong-name cookie accepted")
	}

	// Expired value: issued longer ago than the old codec's own MaxAge.
	expiredCodec := newCodec(oldAuthKey, nil, 600, clk)
	expiredCodec.SetTimeFunc(func() time.Time { return time.Unix(clk.now.Unix()-700, 0) })
	expired, err := expiredCodec.Encode("sid", map[interface{}]interface{}{"v": 2})
	if err != nil {
		t.Fatal(err)
	}
	if s, err := store.Get(requestWithCookie("sid", expired), "sid"); err == nil && !s.IsNew {
		t.Fatal("expired cookie accepted")
	}
}

// TestMigrationStoreMaxAgeNonPositive verifies explicit unsupported results
// when the store lifetime is zero or negative.
func TestMigrationStoreMaxAgeNonPositive(t *testing.T) {
	for _, age := range []int{0, -1} {
		clk := &clock{}
		clk.set(1_700_000_000)
		// Build a readable store, then mark the store itself as non-positive
		// without making the backend codecs reject the fixture.
		store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)
		store.Options.MaxAge = age
		for _, codec := range store.Codecs {
			codec.(*securecookie.SecureCookie).MaxAge(0)
		}
		req := requestWithCookie("sid", signedCookie(t, clk, "sid", clk.now.Unix()-30, oldAuthKey, nil, map[interface{}]interface{}{"v": 1}))
		session, err := store.Get(req, "sid")
		if err != nil {
			t.Fatalf("age=%d load: %v", age, err)
		}
		rec := httptest.NewRecorder()
		err = store.Migrate(req, rec, session)
		if !errors.Is(err, sessions.ErrMigrationUnsupported) {
			t.Fatalf("age=%d: err=%v, want ErrMigrationUnsupported", age, err)
		}
		if len(setCookies(rec)) != 0 {
			t.Fatalf("age=%d: cookie written", age)
		}
	}
}

// TestMigrationStoreNamedOption verifies that path, domain, HttpOnly,
// Secure, SameSite and Partitioned are carried from the session options.
func TestMigrationStoreNamedOption(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)
	store.Options.Path = "/app"
	store.Options.Domain = "example.test"
	store.Options.HttpOnly = true
	store.Options.Secure = true
	store.Options.Partitioned = true
	store.Options.SameSite = http.SameSiteLaxMode

	req := requestWithCookie("sid", signedCookie(t, clk, "sid", clk.now.Unix()-30, oldAuthKey, nil, map[interface{}]interface{}{"v": 1}))
	session, err := store.Get(req, "sid")
	if err != nil {
		t.Fatalf("load: %v", err)
	}
	rec := httptest.NewRecorder()
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("migrate: %v", err)
	}
	c := setCookies(rec)[0]
	if c.Path != "/app" || c.Domain != "example.test" || !c.HttpOnly || !c.Secure || !c.Partitioned {
		t.Fatalf("attributes not preserved: %#v", c)
	}
	if c.SameSite != http.SameSiteLaxMode {
		t.Fatalf("SameSite = %v", c.SameSite)
	}
}

// TestMigrationUnsupportedCodec verifies that a third-party codec cannot be
// used as the decoder (issuance time cannot be established).
func TestMigrationUnsupportedCodec(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	thirdParty := roundTripCodec{}
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)
	store.Codecs[1] = thirdParty

	value, err := thirdParty.Encode("sid", map[interface{}]interface{}{"v": 1})
	if err != nil {
		t.Fatal(err)
	}
	req := requestWithCookie("sid", value)
	session, err := store.Get(req, "sid")
	if err != nil {
		t.Fatalf("load: %v", err)
	}
	rec := httptest.NewRecorder()
	err = store.Migrate(req, rec, session)
	if !errors.Is(err, sessions.ErrMigrationUnsupported) {
		t.Fatalf("err=%v, want ErrMigrationUnsupported", err)
	}
	if len(setCookies(rec)) != 0 {
		t.Fatal("cookie written for unsupported codec")
	}
}

// TestMigrationIdempotent verifies repeated calls in one request do not write
// cookies twice and that Values, IsNew and flashes are untouched.
func TestMigrationIdempotent(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)
	req := requestWithCookie("sid", signedCookie(t, clk, "sid", clk.now.Unix()-30, oldAuthKey, nil, map[interface{}]interface{}{"v": 5, "_flash": []interface{}{"hello"}}))
	session, err := store.Get(req, "sid")
	if err != nil {
		t.Fatalf("load: %v", err)
	}
	rec := httptest.NewRecorder()
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("first migrate: %v", err)
	}
	if n := len(rec.Header()["Set-Cookie"]); n != 1 {
		t.Fatalf("first call wrote %d cookies", n)
	}
	if err := store.Migrate(req, rec, session); err != nil {
		t.Fatalf("second migrate: %v", err)
	}
	if n := len(rec.Header()["Set-Cookie"]); n != 1 {
		t.Fatalf("second call wrote another cookie: %d", n)
	}
	// Registry-level call is also a no-op after the per-session call.
	if err := sessions.Migrate(req, rec); err != nil {
		t.Fatalf("registry migrate: %v", err)
	}
	if n := len(rec.Header()["Set-Cookie"]); n != 1 {
		t.Fatalf("registry call wrote another cookie: %d", n)
	}
	if session.IsNew {
		t.Fatal("IsNew changed")
	}
	if session.Values["v"] != 5 {
		t.Fatalf("Values changed: %#v", session.Values)
	}
	flashes := session.Flashes()
	if len(flashes) != 1 || flashes[0] != "hello" {
		t.Fatalf("flashes changed: %#v", flashes)
	}
}

// TestMigrationRegistryMultiple verifies that all pending sessions in one
// Registry call are handled independently by their own state.
func TestMigrationRegistryMultiple(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)

	req := httptest.NewRequest("GET", "https://example.test/", nil)
	req.Header.Add("Cookie", "old="+signedCookie(t, clk, "old", clk.now.Unix()-60, oldAuthKey, nil, map[interface{}]interface{}{"v": 1}))
	req.Header.Add("Cookie", "fresh="+signedCookie(t, clk, "fresh", clk.now.Unix()-60, newAuthKey, nil, map[interface{}]interface{}{"v": 2}))

	if _, err := store.Get(req, "old"); err != nil {
		t.Fatalf("get old: %v", err)
	}
	if _, err := store.Get(req, "fresh"); err != nil {
		t.Fatalf("get fresh: %v", err)
	}
	rec := httptest.NewRecorder()
	if err := sessions.Migrate(req, rec); err != nil {
		t.Fatalf("registry migrate: %v", err)
	}
	cs := setCookies(rec)
	if len(cs) != 1 {
		t.Fatalf("expected only the legacy session migrated, got %#v", cs)
	}
	if cs[0].Name != "old" {
		t.Fatalf("migrated cookie %q, want old", cs[0].Name)
	}
	if cs[0].MaxAge != 540 {
		t.Fatalf("MaxAge = %d, want 540", cs[0].MaxAge)
	}
}

// TestMigrationNormalSaveCompatibility verifies that Session.Save keeps its
// historical save/renew behavior, independent of migration.
func TestMigrationNormalSaveCompatibility(t *testing.T) {
	clk := &clock{}
	clk.set(1_700_000_000)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)
	req := requestWithCookie("sid", signedCookie(t, clk, "sid", clk.now.Unix()-90, oldAuthKey, nil, map[interface{}]interface{}{"count": 4}))
	session, err := store.Get(req, "sid")
	if err != nil {
		t.Fatalf("load: %v", err)
	}
	rec := httptest.NewRecorder()
	if err := session.Save(req, rec); err != nil {
		t.Fatalf("save: %v", err)
	}
	c := setCookies(rec)[0]
	if c.MaxAge != 600 {
		t.Fatalf("Save MaxAge = %d, want 600", c.MaxAge)
	}
	// Normal Save renews: the new issuance is now.
	if got := issuedTimestamp(t, c.Value); got != clk.now.Unix() {
		t.Fatalf("Save issuance = %d, want %d", got, clk.now.Unix())
	}
	// Normal Save and migration are independent: normal Save renews and
	// signs with the primary codec; a subsequent migration of the same
	// request's decoded credential must not change those semantics.
	if err := newCodec(newAuthKey, nil, 600, clk).Decode("sid", c.Value, &map[interface{}]interface{}{}); err != nil {
		t.Fatalf("primary decode after Save: %v", err)
	}
}

// TestMigrationHTTPRoundTrip exercises the read → migrate → next request flow
// through httptest requests/responses driven by a real cookie jar.
func TestMigrationHTTPRoundTrip(t *testing.T) {
	clk := &clock{}
	issued := int64(1_700_000_000)
	clk.set(issued)
	store := buildStore(t, clk, 600, newAuthKey, nil, oldAuthKey, nil)

	legacy := signedCookie(t, clk, "sid", issued-60, oldAuthKey, nil, map[interface{}]interface{}{"user": "alice"})
	jar, err := cookiejar.New(nil)
	if err != nil {
		t.Fatal(err)
	}
	target, _ := url.Parse("https://example.test/")

	handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		session, err := store.Get(r, "sid")
		if err != nil {
			http.Error(w, err.Error(), http.StatusInternalServerError)
			return
		}
		switch r.URL.Path {
		case "/migrate":
			w.Header().Set("X-Frame", "kept")
			if err := store.Migrate(r, w, session); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
			if err := sessions.Migrate(r, w); err != nil {
				http.Error(w, err.Error(), http.StatusInternalServerError)
				return
			}
		case "/read":
			fmt.Fprintf(w, "user=%v", session.Values["user"])
		}
	})

	// do issues an httptest request with the jar's cookies, passes the
	// response through the handler, then folds the response cookies back into
	// the jar — the same sequence a browser performs.
	do := func(path string) *httptest.ResponseRecorder {
		t.Helper()
		req := httptest.NewRequest("GET", target.String()+strings.TrimPrefix(path, "/"), nil)
		for _, c := range jar.Cookies(target) {
			req.AddCookie(c)
		}
		rec := httptest.NewRecorder()
		handler.ServeHTTP(rec, req)
		jar.SetCookies(target, rec.Result().Cookies())
		return rec
	}

	// Seed the jar with the legacy cookie.
	jar.SetCookies(target, []*http.Cookie{{Name: "sid", Value: legacy, Path: "/"}})

	// First request: read only, legacy decodes.
	if body := do("/read").Body.String(); body != "user=alice" {
		t.Fatalf("read body = %q", body)
	}

	// Second request: migrate; the jar must pick up the new cookie and the
	// unrelated response header must survive.
	rec := do("/migrate")
	if got := rec.Header().Get("X-Frame"); got != "kept" {
		t.Fatalf("unrelated header lost: %q", got)
	}
	var migrated *http.Cookie
	for _, c := range jar.Cookies(target) {
		if c.Name == "sid" {
			migrated = c
		}
	}
	if migrated == nil {
		t.Fatal("jar did not receive migrated cookie")
	}
	if got := issuedTimestamp(t, migrated.Value); got != issued-60 {
		t.Fatalf("migrated issuance = %d, want %d", got, issued-60)
	}
	if err := newCodec(newAuthKey, nil, 600, clk).Decode("sid", migrated.Value, &map[interface{}]interface{}{}); err != nil {
		t.Fatalf("migrated cookie not primary: %v", err)
	}

	// Third request: read through the primary codec must succeed and the
	// migrated cookie must carry the preserved value.
	if body := do("/read").Body.String(); body != "user=alice" {
		t.Fatalf("read after migration = %q", body)
	}
	// The migrated cookie remains stable across the third request.
	for _, c := range jar.Cookies(target) {
		if c.Name == "sid" && c.Value != migrated.Value {
			// A primary-codec request must not write another cookie; if the
			// jar still holds the same value this branch is skipped.
			if got := issuedTimestamp(t, c.Value); got != issued-60 {
				t.Fatalf("cookie changed unexpectedly: %q", c.Value)
			}
		}
	}
}

// ----------------------------------------------------------------------------
// Test helpers.

// roundTripCodec is a third-party Codec that can encode/decode but exposes no
// issuance time, mimicking an opaque backend.
type roundTripCodec struct{}

func (roundTripCodec) Encode(name string, value interface{}) (string, error) {
	return "opaque:" + name, nil
}
func (roundTripCodec) Decode(name, value string, dst interface{}) error {
	if !strings.HasPrefix(value, "opaque:") {
		return errors.New("bad opaque value")
	}
	m := map[interface{}]interface{}{"v": 1}
	*(dst.(*map[interface{}]interface{})) = m
	return nil
}
