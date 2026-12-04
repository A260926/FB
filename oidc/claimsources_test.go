package oidc

import (
	"bytes"
	"context"
	"crypto"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// This file exercises the public claim-source resolution API added in
// claimsources.go. Every HTTP interaction is routed through an in-process
// http.RoundTripper (or httptest.ResponseRecorder handlers), so the tests bind
// no network ports and need no external services. The JWTs are real tokens
// signed with locally generated RSA keys and verified through the standard
// IDTokenVerifier path.

const (
	csMainIssuer = "https://main.example"
	csMainAud    = "main-client"

	csIssuerA   = "https://source-a.example"
	csIssuerB   = "https://source-b.example"
	csSourceAud = "claim-client"
	// csSharedSub is the same subject string asserted by two different
	// issuers' source JWTs. It must NOT be treated as the same person across
	// issuers; each policy pins its own issuer/key binding.
	csSharedSub = "shared-subject-id"

	csEndpointA = "https://source-a.example/claims"
)

// csRoundTripFunc adapts a function to an http.RoundTripper.
type csRoundTripFunc func(req *http.Request) (*http.Response, error)

func (f csRoundTripFunc) RoundTrip(req *http.Request) (*http.Response, error) {
	return f(req)
}

// csInProcessRouter dispatches requests to in-process http.Handlers keyed by
// host, counting hits per host. It never opens a socket.
type csInProcessRouter struct {
	mu       sync.Mutex
	handlers map[string]http.Handler
	hits     map[string]int
}

func csNewRouter() *csInProcessRouter {
	return &csInProcessRouter{
		handlers: make(map[string]http.Handler),
		hits:     make(map[string]int),
	}
}

func (r *csInProcessRouter) add(host string, h http.Handler) {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.handlers[host] = h
}

func (r *csInProcessRouter) hitsFor(host string) int {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.hits[host]
}

func (r *csInProcessRouter) RoundTrip(req *http.Request) (*http.Response, error) {
	r.mu.Lock()
	r.hits[req.URL.Host]++
	h := r.handlers[req.URL.Host]
	r.mu.Unlock()
	if h == nil {
		return nil, fmt.Errorf("TestClaimSources: no in-process handler for host %q", req.URL.Host)
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	resp := rec.Result()
	resp.Request = req
	return resp, nil
}

// csClientContext returns a context carrying a client backed by the router,
// mirroring how callers inject their HTTP client with ClientContext.
func (r *csInProcessRouter) clientContext(ctx context.Context) context.Context {
	return ClientContext(ctx, &http.Client{Transport: r})
}

// csAuthRecorder records the Authorization header seen per host+path.
type csAuthRecorder struct {
	mu   sync.Mutex
	seen map[string]string
}

func csNewAuthRecorder() *csAuthRecorder {
	return &csAuthRecorder{seen: make(map[string]string)}
}

func (a *csAuthRecorder) record(r *http.Request) {
	a.mu.Lock()
	defer a.mu.Unlock()
	a.seen[r.URL.Host+" "+r.URL.Path] = r.Header.Get("Authorization")
}

func (a *csAuthRecorder) headerFor(host, path string) string {
	a.mu.Lock()
	defer a.mu.Unlock()
	return a.seen[host+" "+path]
}

// csCountingKeySet wraps a KeySet and counts VerifySignature calls, used to
// prove a shared source is verified only once.
type csCountingKeySet struct {
	inner KeySet
	calls atomic.Int32
}

func (k *csCountingKeySet) VerifySignature(ctx context.Context, jwt string) ([]byte, error) {
	k.calls.Add(1)
	return k.inner.VerifySignature(ctx, jwt)
}

// csTrackingBody is an in-memory response body that records Close calls.
type csTrackingBody struct {
	reader *bytes.Reader
	closed atomic.Bool
}

func (b *csTrackingBody) Read(p []byte) (int, error) { return b.reader.Read(p) }
func (b *csTrackingBody) Close() error               { b.closed.Store(true); return nil }

// csBlockingBody blocks reads until the request context is canceled, simulating
// a source that streams forever. Close is recorded.
type csBlockingBody struct {
	ctx     context.Context
	entered chan struct{}
	once    sync.Once
	closed  atomic.Bool
}

func (b *csBlockingBody) Read(p []byte) (int, error) {
	b.once.Do(func() { close(b.entered) })
	<-b.ctx.Done()
	return 0, b.ctx.Err()
}

func (b *csBlockingBody) Close() error { b.closed.Store(true); return nil }

// csSignClaims marshals claims and signs them with the test key.
func csSignClaims(t *testing.T, key *signingKey, claims map[string]any) string {
	t.Helper()
	raw, err := json.Marshal(claims)
	if err != nil {
		t.Fatalf("marshal claims: %v", err)
	}
	return key.sign(t, raw)
}

// csFutureClaims returns claims with fresh exp/iat merged over extra.
func csFutureClaims(extra map[string]any) map[string]any {
	claims := map[string]any{
		"iat": time.Now().Unix(),
		"exp": time.Now().Add(time.Hour).Unix(),
	}
	for k, v := range extra {
		claims[k] = v
	}
	return claims
}

// csVerifiedMainToken builds and verifies a main ID token from claims using a
// static key set, exactly as a caller would after the normal Verify path.
func csVerifiedMainToken(t *testing.T, key *signingKey, issuer, audience string, claims map[string]any) *IDToken {
	t.Helper()
	claims["iss"] = issuer
	claims["aud"] = audience
	if _, ok := claims["exp"]; !ok {
		claims["exp"] = time.Now().Add(time.Hour).Unix()
	}
	raw := csSignClaims(t, key, claims)
	verifier := NewVerifier(issuer, &StaticKeySet{PublicKeys: []crypto.PublicKey{key.pub}}, &Config{ClientID: audience})
	token, err := verifier.Verify(t.Context(), raw)
	if err != nil {
		t.Fatalf("verify main ID token: %v", err)
	}
	return token
}

func csPolicy(issuer, audience, subject, endpoint string, key *signingKey) ClaimSourcePolicy {
	return ClaimSourcePolicy{
		Issuer:   issuer,
		Audience: audience,
		Subject:  subject,
		Endpoint: endpoint,
		KeySet:   &StaticKeySet{PublicKeys: []crypto.PublicKey{key.pub}},
	}
}

// csJWTHandler returns an http.Handler that writes a signed source JWT,
// optionally enforcing the expected Authorization header.
func csJWTHandler(t *testing.T, key *signingKey, claims map[string]any, wantAuth string, rec *csAuthRecorder) http.Handler {
	t.Helper()
	jwt := csSignClaims(t, key, claims)
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if rec != nil {
			rec.record(r)
		}
		if wantAuth != "" && r.Header.Get("Authorization") != wantAuth {
			http.Error(w, "unexpected Authorization header", http.StatusUnauthorized)
			return
		}
		w.Header().Set("Content-Type", "application/jwt")
		_, _ = io.WriteString(w, jwt)
	})
}

func csDecodeValue[T any](t *testing.T, claim ResolvedClaim) T {
	t.Helper()
	var v T
	if err := claim.Unmarshal(&v); err != nil {
		t.Fatalf("decode claim %q: %v", claim.Name, err)
	}
	return v
}

func csAssertResolveError(t *testing.T, got map[string]ResolvedClaim, err error, wantSubstr string) {
	t.Helper()
	if err == nil {
		t.Fatalf("expected error containing %q, got success: %#v", wantSubstr, got)
	}
	if got != nil {
		t.Fatalf("expected nil result on error, got %#v", got)
	}
	if wantSubstr != "" && !strings.Contains(err.Error(), wantSubstr) {
		t.Fatalf("error %q does not contain expected substring %q", err.Error(), wantSubstr)
	}
}

// TestClaimSources is the acceptance series for the public claim-source
// resolution API. It covers aggregated embedded JWTs, endpoint distributed
// claims, per-source trust bindings across multiple issuers, identity
// confusion (equal sub strings), audience/issuer/subject/signature failures,
// field isolation, redirect credential handling, body size limits and
// cancellation.
func TestClaimSources(t *testing.T) {
	t.Run("multi_issuers_same_subject_two_identities", func(t *testing.T) {
		mainKey := newRSAKey(t)
		keyA := newRSAKey(t)
		keyB := newRSAKey(t)

		// Source A is an endpoint source protected by its own bearer token.
		claimsA := csFutureClaims(map[string]any{
			"iss":          csIssuerA,
			"aud":          csSourceAud,
			"sub":          csSharedSub, // same string as source B
			"person_name":  "Alice Anderson",
			"email":        "alice@source-a.example",
			"extra_from_a": "must-not-be-returned",
		})

		// Source B is an aggregated JWT embedded in _claim_sources.
		claimsB := csFutureClaims(map[string]any{
			"iss":          csIssuerB,
			"aud":          csSourceAud,
			"sub":          csSharedSub, // identical sub string, different issuer
			"display_name": "Bob Brown",
			"account_id":   "acct-B-002",
			"extra_from_b": 42,
		})
		embeddedJWTB := csSignClaims(t, keyB, claimsB)

		mainClaims := map[string]any{
			"sub":  "main-user-7",
			"name": "Main Token User",
			"_claim_names": map[string]string{
				"person_name":  "src-a",
				"email":        "src-a",
				"display_name": "src-b",
				"account_id":   "src-b",
			},
			"_claim_sources": map[string]any{
				"src-a": map[string]string{
					"endpoint":     csEndpointA,
					"access_token": "bearer-a-secret",
				},
				"src-b": map[string]string{
					"JWT": embeddedJWTB,
				},
				"src-unused": map[string]string{
					"endpoint": "https://unused.example/claims",
				},
			},
		}
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, mainClaims)

		router := csNewRouter()
		auth := csNewAuthRecorder()
		router.add("source-a.example", csJWTHandler(t, keyA, claimsA, "Bearer bearer-a-secret", auth))
		unusedHits := atomic.Int32{}
		router.add("unused.example", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			unusedHits.Add(1)
			http.Error(w, "unused source must not be fetched", http.StatusInternalServerError)
		}))

		policies := map[string]ClaimSourcePolicy{
			"src-a": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, keyA),
			"src-b": csPolicy(csIssuerB, csSourceAud, csSharedSub, "", keyB),
		}

		got, err := mainToken.ResolveClaims(
			router.clientContext(t.Context()),
			[]string{"person_name", "email", "display_name", "account_id"},
			policies,
		)
		if err != nil {
			t.Fatalf("ResolveClaims: %v", err)
		}
		if len(got) != 4 {
			t.Fatalf("expected 4 resolved claims, got %d: %#v", len(got), got)
		}

		if name := csDecodeValue[string](t, got["person_name"]); name != "Alice Anderson" {
			t.Errorf("person_name = %q, want Alice Anderson", name)
		}
		if email := csDecodeValue[string](t, got["email"]); email != "alice@source-a.example" {
			t.Errorf("email = %q", email)
		}
		if name := csDecodeValue[string](t, got["display_name"]); name != "Bob Brown" {
			t.Errorf("display_name = %q, want Bob Brown", name)
		}
		if id := csDecodeValue[string](t, got["account_id"]); id != "acct-B-002" {
			t.Errorf("account_id = %q", id)
		}

		// Provenance: each value points at its source ID and delivery kind.
		if c := got["person_name"]; c.SourceID != "src-a" || c.Kind != ClaimSourceKindEndpoint || c.Endpoint != csEndpointA {
			t.Errorf("person_name provenance = %#v", c)
		}
		if c := got["email"]; c.SourceID != "src-a" || c.Kind != ClaimSourceKindEndpoint {
			t.Errorf("email provenance = %#v", c)
		}
		if c := got["display_name"]; c.SourceID != "src-b" || c.Kind != ClaimSourceKindJWT || c.Endpoint != "" {
			t.Errorf("display_name provenance = %#v", c)
		}
		if c := got["account_id"]; c.SourceID != "src-b" || c.Kind != ClaimSourceKindJWT {
			t.Errorf("account_id provenance = %#v", c)
		}

		// Only requested names are returned; source extras never leak in.
		for _, want := range []string{"person_name", "email", "display_name", "account_id"} {
			if _, ok := got[want]; !ok {
				t.Errorf("missing result for requested claim %q", want)
			}
		}
		for _, leaked := range []string{"extra_from_a", "extra_from_b"} {
			if _, ok := got[leaked]; ok {
				t.Errorf("source-only field %q was merged into the result", leaked)
			}
		}

		// The endpoint source backs two requested claims but is fetched once.
		if hits := router.hitsFor("source-a.example"); hits != 1 {
			t.Errorf("source-a endpoint hits = %d, want exactly 1", hits)
		}
		if hits := unusedHits.Load(); hits != 0 || router.hitsFor("unused.example") != 0 {
			t.Errorf("unused source was accessed (handler hits=%d, router hits=%d)", hits, router.hitsFor("unused.example"))
		}
	})

	t.Run("same_subject_wrong_issuer_binding_rejected", func(t *testing.T) {
		mainKey := newRSAKey(t)
		keyA := newRSAKey(t)

		// A JWT asserting the shared sub string but issued by source A and
		// signed by keyA. The policy for src1 wrongly pins issuer B while
		// trusting keyA: the signature passes but the issuer binding fails,
		// proving the equal sub string does not identify the same principal
		// across issuers.
		sourceClaims := csFutureClaims(map[string]any{
			"iss":  csIssuerA,
			"aud":  csSourceAud,
			"sub":  csSharedSub,
			"name": "Alice Anderson",
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, keyA, sourceClaims, "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			// The policy trusts the source key (signature passes) but pins the
			// wrong issuer for this source ID; the equal sub string must not
			// bridge the issuer binding.
			"src1": csPolicy(csIssuerB, csSourceAud, csSharedSub, csEndpointA, keyA),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "different provider")
	})

	t.Run("wrong_audience_rejected", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		sourceClaims := csFutureClaims(map[string]any{
			"iss":  csIssuerA,
			"aud":  "some-other-audience",
			"sub":  csSharedSub,
			"name": "Should Not Appear",
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, key, sourceClaims, "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "expected audience")
	})

	t.Run("wrong_subject_rejected", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		sourceClaims := csFutureClaims(map[string]any{
			"iss":  csIssuerA,
			"aud":  csSourceAud,
			"sub":  "a-different-person",
			"name": "Stranger",
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, key, sourceClaims, "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "subject")
	})

	t.Run("bad_signature_rejected", func(t *testing.T) {
		mainKey := newRSAKey(t)
		signingKey := newRSAKey(t)
		otherKey := newRSAKey(t)
		sourceClaims := csFutureClaims(map[string]any{
			"iss":  csIssuerA,
			"aud":  csSourceAud,
			"sub":  csSharedSub,
			"name": "Forged",
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, signingKey, sourceClaims, "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		// Policy trusts a different key than the one that signed the source JWT.
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, otherKey),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "failed to verify signature")
	})

	t.Run("extra_fields_and_identity_claims_not_merged", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		// The source carries identity fields and unrelated extras; only "name"
		// is requested.
		sourceClaims := csFutureClaims(map[string]any{
			"iss":        csIssuerA,
			"aud":        csSourceAud,
			"sub":        csSharedSub,
			"nonce":      "source-nonce",
			"at_hash":    "source-at-hash",
			"name":       "Only Requested",
			"evil_claim": "inject-me",
			"nested":     map[string]any{"a": 1},
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, key, sourceClaims, "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
		if err != nil {
			t.Fatalf("ResolveClaims: %v", err)
		}
		if len(got) != 1 {
			t.Fatalf("result must contain exactly the requested claim, got %#v", got)
		}
		if v := csDecodeValue[string](t, got["name"]); v != "Only Requested" {
			t.Errorf("name = %q", v)
		}
		for _, forbidden := range []string{"evil_claim", "nested", "iss", "sub", "aud", "nonce", "at_hash"} {
			if _, ok := got[forbidden]; ok {
				t.Errorf("source field %q leaked into the result map", forbidden)
			}
		}
	})

	t.Run("redirect_followed_bearer_not_forwarded_cross_host", func(t *testing.T) {
		mainKey := newRSAKey(t)
		keyB := newRSAKey(t)

		finalClaims := csFutureClaims(map[string]any{
			"iss":       "https://redir-b.example",
			"aud":       csSourceAud,
			"sub":       "redir-user",
			"full_name": "Redirected User",
		})
		finalJWT := csSignClaims(t, keyB, finalClaims)

		auth := csNewAuthRecorder()
		router := csNewRouter()
		router.add("redir-a.example", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			auth.record(r)
			if r.URL.Path != "/start" {
				http.NotFound(w, r)
				return
			}
			w.Header().Set("Location", "https://redir-b.example/final")
			w.WriteHeader(http.StatusFound)
		}))
		router.add("redir-b.example", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			auth.record(r)
			if r.URL.Path != "/final" {
				http.NotFound(w, r)
				return
			}
			w.Header().Set("Content-Type", "application/jwt")
			_, _ = io.WriteString(w, finalJWT)
		}))

		const startURL = "https://redir-a.example/start"
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"full_name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": startURL, "access_token": "bearer-redirect-secret"}},
		})
		// The policy binds the identity of the JWT ultimately returned (issuer B)
		// while pinning the exact declared start endpoint.
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy("https://redir-b.example", csSourceAud, "redir-user", startURL, keyB),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"full_name"}, policies)
		if err != nil {
			t.Fatalf("ResolveClaims after redirect: %v", err)
		}
		if v := csDecodeValue[string](t, got["full_name"]); v != "Redirected User" {
			t.Errorf("full_name = %q", v)
		}
		if c := got["full_name"]; c.Endpoint != startURL || c.Kind != ClaimSourceKindEndpoint {
			t.Errorf("provenance = %#v, want endpoint %q", c, startURL)
		}
		if want := "Bearer bearer-redirect-secret"; auth.headerFor("redir-a.example", "/start") != want {
			t.Errorf("first hop Authorization = %q, want %q", auth.headerFor("redir-a.example", "/start"), want)
		}
		if gotAuth := auth.headerFor("redir-b.example", "/final"); gotAuth != "" {
			t.Errorf("bearer token leaked to redirect target: Authorization = %q", gotAuth)
		}
		if router.hitsFor("redir-a.example") != 1 || router.hitsFor("redir-b.example") != 1 {
			t.Errorf("redirect hop counts: a=%d b=%d, want 1/1", router.hitsFor("redir-a.example"), router.hitsFor("redir-b.example"))
		}
	})

	t.Run("redirect_to_http_refused", func(t *testing.T) {
		mainKey := newRSAKey(t)
		router := csNewRouter()
		secondHits := atomic.Int32{}
		router.add("redir-a.example", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			w.Header().Set("Location", "http://insecure.example/final")
			w.WriteHeader(http.StatusFound)
		}))
		router.add("insecure.example", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			secondHits.Add(1)
			_, _ = io.WriteString(w, "{}")
		}))

		const startURL = "https://redir-a.example/start"
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": startURL}},
		})
		key := newRSAKey(t)
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, startURL, key),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "non-HTTPS")
		if secondHits.Load() != 0 {
			t.Errorf("non-HTTPS redirect target was contacted %d times", secondHits.Load())
		}
	})

	t.Run("response_over_64kiB_rejected_and_body_closed", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		body := &csTrackingBody{reader: bytes.NewReader(bytes.Repeat([]byte("a"), int(MaxClaimSourceBodyBytes)+1024))}
		rt := csRoundTripFunc(func(req *http.Request) (*http.Response, error) {
			return &http.Response{
				Status:     "200 OK",
				StatusCode: http.StatusOK,
				Header:     http.Header{"Content-Type": []string{"application/jwt"}},
				Body:       body,
				Request:    req,
			}, nil
		})
		ctx := ClientContext(t.Context(), &http.Client{Transport: rt})

		const endpoint = "https://big.example/claims"
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": endpoint}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, endpoint, key),
		}
		got, err := mainToken.ResolveClaims(ctx, []string{"name"}, policies)
		csAssertResolveError(t, got, err, "limit")
		if !body.closed.Load() {
			t.Error("oversized response body was not closed")
		}
	})

	t.Run("context_cancellation_closes_body", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)

		ctx, cancel := context.WithCancel(t.Context())
		defer cancel()
		blocking := &csBlockingBody{ctx: ctx, entered: make(chan struct{})}
		rt := csRoundTripFunc(func(req *http.Request) (*http.Response, error) {
			return &http.Response{
				Status:     "200 OK",
				StatusCode: http.StatusOK,
				Header:     http.Header{"Content-Type": []string{"application/jwt"}},
				Body:       blocking,
				Request:    req,
			}, nil
		})
		clientCtx := ClientContext(ctx, &http.Client{Transport: rt})

		const endpoint = "https://slow.example/claims"
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": endpoint}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, endpoint, key),
		}

		errCh := make(chan error, 1)
		go func() {
			_, err := mainToken.ResolveClaims(clientCtx, []string{"name"}, policies)
			errCh <- err
		}()
		select {
		case <-blocking.entered:
		case <-time.After(5 * time.Second):
			t.Fatal("source body read never started")
		}
		cancel()
		select {
		case err := <-errCh:
			if !errors.Is(err, context.Canceled) {
				t.Fatalf("expected context.Canceled, got %v", err)
			}
		case <-time.After(5 * time.Second):
			t.Fatal("ResolveClaims did not return after context cancellation")
		}
		if !blocking.closed.Load() {
			t.Error("canceled response body was not closed")
		}
	})

	t.Run("missing_requested_claim_errors", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		sourceClaims := csFutureClaims(map[string]any{
			"iss": csIssuerA, "aud": csSourceAud, "sub": csSharedSub,
			"other_claim": "present",
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, key, sourceClaims, "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"wanted": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"wanted"}, policies)
		csAssertResolveError(t, got, err, "absent")
	})

	t.Run("nested_claim_indirection_rejected", func(t *testing.T) {
		for _, nestedKey := range []string{"_claim_names", "_claim_sources"} {
			t.Run(nestedKey, func(t *testing.T) {
				mainKey := newRSAKey(t)
				key := newRSAKey(t)
				sourceClaims := csFutureClaims(map[string]any{
					"iss":  csIssuerA,
					"aud":  csSourceAud,
					"sub":  csSharedSub,
					"name": "Outer",
				})
				// Build a internally-consistent nested indirection so the
				// standard Verify path accepts the JWT and the resolver's own
				// no-nested-indirection guard is what rejects it.
				switch nestedKey {
				case "_claim_names":
					sourceClaims["_claim_names"] = map[string]string{"x": "src-nested"}
					sourceClaims["_claim_sources"] = map[string]any{
						"src-nested": map[string]string{"endpoint": "https://nested.example/claims"},
					}
				case "_claim_sources":
					sourceClaims["_claim_sources"] = map[string]any{
						"src-nested": map[string]string{"endpoint": "https://nested.example/claims"},
					}
				}
				router := csNewRouter()
				router.add("source-a.example", csJWTHandler(t, key, sourceClaims, "", nil))

				mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
					"_claim_names":   map[string]string{"name": "src1"},
					"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
				})
				policies := map[string]ClaimSourcePolicy{
					"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
				}
				got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
				csAssertResolveError(t, got, err, "nested "+nestedKey)
			})
		}
	})

	t.Run("source_with_both_jwt_and_endpoint_rejected", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		embedded := csSignClaims(t, key, csFutureClaims(map[string]any{
			"iss": csIssuerA, "aud": csSourceAud, "sub": csSharedSub, "name": "x",
		}))
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names": map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{
				"JWT":      embedded,
				"endpoint": csEndpointA,
			}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
		}
		got, err := mainToken.ResolveClaims(t.Context(), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "both an embedded JWT and an endpoint")
	})

	t.Run("referenced_source_missing_from_claim_sources", func(t *testing.T) {
		// A token whose _claim_names points at an absent source cannot pass
		// Verify, so construct the verified-shaped IDToken directly to exercise
		// the resolver's own consistency check.
		raw := []byte(`{
			"iss": "` + csMainIssuer + `",
			"aud": "` + csMainAud + `",
			"sub": "main-user-7",
			"_claim_names": {"name": "ghost"},
			"_claim_sources": {}
		}`)
		token := &IDToken{claims: raw}
		got, err := token.ResolveClaims(t.Context(), []string{"name"}, nil)
		csAssertResolveError(t, got, err, "missing from _claim_sources")
	})

	t.Run("no_policy_for_source_rejected", func(t *testing.T) {
		mainKey := newRSAKey(t)
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		got, err := mainToken.ResolveClaims(t.Context(), []string{"name"}, map[string]ClaimSourcePolicy{})
		csAssertResolveError(t, got, err, "no trust policy configured")
	})

	t.Run("plain_claim_on_main_token_not_replaced", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, key, csFutureClaims(map[string]any{
			"iss": csIssuerA, "aud": csSourceAud, "sub": csSharedSub, "name": "Source Name",
		}), "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"name":           "Main Token Name",
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
		}
		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "already present as a direct claim")
	})

	t.Run("reserved_identity_claim_name_rejected", func(t *testing.T) {
		mainKey := newRSAKey(t)
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{})
		for _, name := range []string{"iss", "sub", "aud", "exp", "iat", "nonce", "at_hash"} {
			got, err := mainToken.ResolveClaims(t.Context(), []string{name}, nil)
			csAssertResolveError(t, got, err, "reserved ID token identity field")
		}
	})

	t.Run("policy_endpoint_must_match_declared_exactly", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, "https://other.example/claims", key),
		}
		got, err := mainToken.ResolveClaims(t.Context(), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "does not match the _claim_sources endpoint")
	})

	t.Run("http_endpoint_rejected_by_default", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		const httpEndpoint = "http://source-a.example/claims"
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": httpEndpoint}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, httpEndpoint, key),
		}
		got, err := mainToken.ResolveClaims(t.Context(), []string{"name"}, policies)
		csAssertResolveError(t, got, err, "must use HTTPS")
	})

	t.Run("policy_requires_identity_binding_fields", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		base := csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key)
		cases := []struct {
			name   string
			modify func(*ClaimSourcePolicy)
			want   string
		}{
			{"missing issuer", func(p *ClaimSourcePolicy) { p.Issuer = "" }, "must set Issuer"},
			{"missing audience", func(p *ClaimSourcePolicy) { p.Audience = "" }, "must set Audience"},
			{"missing subject", func(p *ClaimSourcePolicy) { p.Subject = "" }, "must set Subject"},
			{"missing keyset", func(p *ClaimSourcePolicy) { p.KeySet = nil }, "must set KeySet"},
		}
		for _, tc := range cases {
			t.Run(tc.name, func(t *testing.T) {
				policy := base
				tc.modify(&policy)
				got, err := mainToken.ResolveClaims(t.Context(), []string{"name"}, map[string]ClaimSourcePolicy{"src1": policy})
				csAssertResolveError(t, got, err, tc.want)
			})
		}
	})

	t.Run("shared_source_fetched_and_verified_once", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		sourceClaims := csFutureClaims(map[string]any{
			"iss": csIssuerA, "aud": csSourceAud, "sub": csSharedSub,
			"first":  "one",
			"second": "two",
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, key, sourceClaims, "", nil))

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names": map[string]string{
				"first":  "src1",
				"second": "src1",
			},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		countingKS := &csCountingKeySet{inner: &StaticKeySet{PublicKeys: []crypto.PublicKey{key.pub}}}
		policy := csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key)
		policy.KeySet = countingKS

		got, err := mainToken.ResolveClaims(router.clientContext(t.Context()), []string{"first", "second"}, map[string]ClaimSourcePolicy{"src1": policy})
		if err != nil {
			t.Fatalf("ResolveClaims: %v", err)
		}
		if len(got) != 2 {
			t.Fatalf("expected 2 claims, got %#v", got)
		}
		if hits := router.hitsFor("source-a.example"); hits != 1 {
			t.Errorf("HTTP fetches = %d, want 1", hits)
		}
		if calls := countingKS.calls.Load(); calls != 1 {
			t.Errorf("source JWT signature verifications = %d, want 1", calls)
		}
	})

	t.Run("returned_bytes_are_independent_copies", func(t *testing.T) {
		mainKey := newRSAKey(t)
		key := newRSAKey(t)
		sourceClaims := csFutureClaims(map[string]any{
			"iss": csIssuerA, "aud": csSourceAud, "sub": csSharedSub,
			"name": "Stable Value",
		})
		router := csNewRouter()
		router.add("source-a.example", csJWTHandler(t, key, sourceClaims, "", nil))
		ctx := router.clientContext(t.Context())

		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{
			"_claim_names":   map[string]string{"name": "src1"},
			"_claim_sources": map[string]any{"src1": map[string]string{"endpoint": csEndpointA}},
		})
		policies := map[string]ClaimSourcePolicy{
			"src1": csPolicy(csIssuerA, csSourceAud, csSharedSub, csEndpointA, key),
		}

		first, err := mainToken.ResolveClaims(ctx, []string{"name"}, policies)
		if err != nil {
			t.Fatalf("first ResolveClaims: %v", err)
		}
		// Mutate every returned byte; the result must not alias source/token memory.
		for i := range first["name"].Value {
			first["name"].Value[i] = 'X'
		}
		second, err := mainToken.ResolveClaims(ctx, []string{"name"}, policies)
		if err != nil {
			t.Fatalf("second ResolveClaims: %v", err)
		}
		if v := csDecodeValue[string](t, second["name"]); v != "Stable Value" {
			t.Errorf("second resolution returned corrupted value %q", v)
		}
	})

	t.Run("empty_names_and_nil_token", func(t *testing.T) {
		mainKey := newRSAKey(t)
		mainToken := csVerifiedMainToken(t, mainKey, csMainIssuer, csMainAud, map[string]any{})
		got, err := mainToken.ResolveClaims(t.Context(), nil, nil)
		if err != nil || got == nil || len(got) != 0 {
			t.Fatalf("empty names: got map=%#v err=%v", got, err)
		}
		var nilToken *IDToken
		got, err = nilToken.ResolveClaims(t.Context(), []string{"name"}, nil)
		csAssertResolveError(t, got, err, "nil ID token")
	})
}
