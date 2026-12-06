package oidc

import (
	"bytes"
	"context"
	"crypto"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"sync"
	"testing"
	"time"
)

// roundTripperFunc adapts a function to an http.RoundTripper.
type roundTripperFunc func(*http.Request) (*http.Response, error)

func (f roundTripperFunc) RoundTrip(req *http.Request) (*http.Response, error) {
	return f(req)
}

// trackedBody records whether Close was called.
type trackedBody struct {
	*bytes.Reader
	closed *bool
}

func (b *trackedBody) Close() error {
	*b.closed = true
	return nil
}

// inProcessClient returns an HTTP client whose transport dispatches requests
// directly to handler. No socket or listener is involved.
func inProcessClient(handler http.Handler) *http.Client {
	return &http.Client{Transport: roundTripperFunc(func(req *http.Request) (*http.Response, error) {
		select {
		case <-req.Context().Done():
			return nil, req.Context().Err()
		default:
		}
		rec := httptest.NewRecorder()
		handler.ServeHTTP(rec, req)
		if err := req.Context().Err(); err != nil {
			return nil, err
		}
		resp := rec.Result()
		resp.Request = req
		closed := false
		resp.Body = &trackedBody{Reader: bytes.NewReader(rec.Body.Bytes()), closed: &closed}
		return resp, nil
	})}
}

func signClaims(t *testing.T, key *signingKey, claims map[string]any) string {
	t.Helper()
	b, err := json.Marshal(claims)
	if err != nil {
		t.Fatalf("marshaling claims: %v", err)
	}
	return key.sign(t, b)
}

func claimSourceTestVerifier(t *testing.T, keys ...*signingKey) *IDTokenVerifier {
	t.Helper()
	var pubs []crypto.PublicKey
	for _, k := range keys {
		pubs = append(pubs, k.pub)
	}
	return NewVerifier("https://main-issuer.example", &StaticKeySet{PublicKeys: pubs}, &Config{
		ClientID: "main-client",
	})
}

func mainTokenWithSources(t *testing.T, key *signingKey, names map[string]string, sources map[string]any, extraKeys ...*signingKey) *IDToken {
	t.Helper()
	claims := map[string]any{
		"iss":            "https://main-issuer.example",
		"sub":            "main-subject",
		"aud":            "main-client",
		"exp":            time.Now().Add(time.Hour).Unix(),
		"iat":            time.Now().Add(-time.Hour).Unix(),
		"_claim_names":   names,
		"_claim_sources": sources,
	}
	// Source JWTs are verified through the verifier's key set, so include the
	// keys that sign the sources alongside the main token's key.
	v := claimSourceTestVerifier(t, append([]*signingKey{key}, extraKeys...)...)
	tok, err := v.Verify(t.Context(), signClaims(t, key, claims))
	if err != nil {
		t.Fatalf("verifying main token: %v", err)
	}
	return tok
}

func sourceClaims(issuer, subject, audience string, extra map[string]any) map[string]any {
	claims := map[string]any{
		"iss": issuer,
		"sub": subject,
		"aud": audience,
		"exp": time.Now().Add(time.Hour).Unix(),
		"iat": time.Now().Add(-time.Hour).Unix(),
	}
	for k, v := range extra {
		claims[k] = v
	}
	return claims
}

func TestClaimSourcesSharedSourceVerifiedOnce(t *testing.T) {
	mainKey := newRSAKey(t)
	srcKey := newRSAKey(t)

	sourceJWT := signClaims(t, srcKey, sourceClaims("https://src.example", "src-sub", "src-aud", map[string]any{
		"address":      "1 Main St",
		"phone_number": "+1-555-0100",
	}))

	counting := &countingKeySet{KeySet: &StaticKeySet{PublicKeys: []crypto.PublicKey{mainKey.pub, srcKey.pub}}}
	v := NewVerifier("https://main-issuer.example", counting, &Config{ClientID: "main-client"})

	claims := map[string]any{
		"iss":            "https://main-issuer.example",
		"sub":            "main-subject",
		"aud":            "main-client",
		"exp":            time.Now().Add(time.Hour).Unix(),
		"_claim_names":   map[string]string{"address": "src", "phone_number": "src"},
		"_claim_sources": map[string]any{"src": map[string]any{"jwt": sourceJWT}},
	}
	tok, err := v.Verify(t.Context(), signClaims(t, mainKey, claims))
	if err != nil {
		t.Fatalf("verifying main token: %v", err)
	}
	counting.calls = 0 // Ignore the main token's verification.

	policy := ClaimSourcePolicy{Issuer: "https://src.example", Audience: "src-aud", Subject: "src-sub"}
	got, err := tok.ClaimSources(t.Context(), []string{"address", "phone_number"}, map[string]ClaimSourcePolicy{"src": policy})
	if err != nil {
		t.Fatalf("ClaimSources: %v", err)
	}
	if counting.calls != 1 {
		t.Errorf("source JWT verified %d times, want exactly 1", counting.calls)
	}
	if got["address"].Value != "1 Main St" || got["phone_number"].Value != "+1-555-0100" {
		t.Errorf("unexpected values: %#v", got)
	}
}

type countingKeySet struct {
	KeySet
	calls int
}

func (c *countingKeySet) VerifySignature(ctx context.Context, jwt string) ([]byte, error) {
	c.calls++
	return c.KeySet.VerifySignature(ctx, jwt)
}

func TestClaimSourcesAggregated(t *testing.T) {
	mainKey := newRSAKey(t)
	srcA := newRSAKey(t)
	srcB := newRSAKey(t)

	// Two different issuers both assert the same "sub" string. They are
	// different people, and each source policy must bind its own issuer.
	jwtA := signClaims(t, srcA, sourceClaims("https://issuer-a.example", "same-sub", "aud-a", map[string]any{
		"address": map[string]any{"locality": "Los Angeles"},
		"email":   "leak-a@example.com",
	}))
	jwtB := signClaims(t, srcB, sourceClaims("https://issuer-b.example", "same-sub", "aud-b", map[string]any{
		"phone_number": "+1-555-0100",
		"email":        "leak-b@example.com",
	}))

	names := map[string]string{"address": "srcA", "phone_number": "srcB"}
	sources := map[string]any{
		"srcA": map[string]any{"jwt": jwtA},
		"srcB": map[string]any{"jwt": jwtB},
	}
	tok := mainTokenWithSources(t, mainKey, names, sources, srcA, srcB)

	policies := map[string]ClaimSourcePolicy{
		"srcA": {Issuer: "https://issuer-a.example", Audience: "aud-a", Subject: "same-sub"},
		"srcB": {Issuer: "https://issuer-b.example", Audience: "aud-b", Subject: "same-sub"},
	}

	got, err := tok.ClaimSources(t.Context(), []string{"address", "phone_number"}, policies)
	if err != nil {
		t.Fatalf("ClaimSources: %v", err)
	}

	if len(got) != 2 {
		t.Fatalf("got %d claims, want 2: %#v", len(got), got)
	}
	if got["address"].Source != "srcA" {
		t.Errorf("address source = %q, want srcA", got["address"].Source)
	}
	if got["phone_number"].Source != "srcB" {
		t.Errorf("phone_number source = %q, want srcB", got["phone_number"].Source)
	}

	addr, ok := got["address"].Value.(map[string]any)
	if !ok {
		t.Fatalf("address value has type %T, want map", got["address"].Value)
	}
	if addr["locality"] != "Los Angeles" {
		t.Errorf("address locality = %v", addr["locality"])
	}
	if got["phone_number"].Value != "+1-555-0100" {
		t.Errorf("phone_number = %v", got["phone_number"].Value)
	}

	// Unrequested source fields must not be merged into the result.
	if _, ok := got["email"]; ok {
		t.Errorf("unrequested email was merged into result")
	}

	// The returned values must not alias internal state: mutating a result
	// must not change what a later call returns.
	addr["locality"] = "mutated"
	got2, err := tok.ClaimSources(t.Context(), []string{"address"}, policies)
	if err != nil {
		t.Fatalf("second ClaimSources: %v", err)
	}
	if got2["address"].Value.(map[string]any)["locality"] != "Los Angeles" {
		t.Errorf("result aliases internal state: %#v", got2["address"].Value)
	}
}

func TestClaimSourcesDistributed(t *testing.T) {
	mainKey := newRSAKey(t)
	srcKey := newRSAKey(t)

	sourceJWT := signClaims(t, srcKey, sourceClaims("https://dist-issuer.example", "dist-sub", "dist-aud", map[string]any{
		"address":      map[string]any{"locality": "Springfield"},
		"phone_number": "+1-555-0199",
		"email":        "leak@example.com",
	}))

	var mu sync.Mutex
	hits := map[string]int{}
	var gotAuth string
	handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		mu.Lock()
		hits[r.URL.Path]++
		gotAuth = r.Header.Get("Authorization")
		mu.Unlock()
		w.Header().Set("Content-Type", "application/jwt")
		io.WriteString(w, sourceJWT)
	})

	client := inProcessClient(handler)

	names := map[string]string{"address": "src", "phone_number": "src"}
	sources := map[string]any{
		"src": map[string]any{"endpoint": "https://source.example/claims", "access_token": "dist-token"},
	}
	tok := mainTokenWithSources(t, mainKey, names, sources, srcKey)
	ctx := ClientContext(t.Context(), client)

	policies := map[string]ClaimSourcePolicy{
		"src": {
			Issuer:   "https://dist-issuer.example",
			Audience: "dist-aud",
			Subject:  "dist-sub",
			Endpoint: "https://source.example/claims",
		},
	}

	got, err := tok.ClaimSources(ctx, []string{"address", "phone_number"}, policies)
	if err != nil {
		t.Fatalf("ClaimSources: %v", err)
	}

	mu.Lock()
	defer mu.Unlock()
	if hits["/claims"] != 1 {
		t.Errorf("source fetched %d times, want exactly 1", hits["/claims"])
	}
	if gotAuth != "Bearer dist-token" {
		t.Errorf("Authorization = %q, want %q", gotAuth, "Bearer dist-token")
	}
	if got["address"].Source != "src" || got["phone_number"].Source != "src" {
		t.Errorf("unexpected sources: %#v", got)
	}
	if _, ok := got["email"]; ok {
		t.Error("unrequested email from distributed source was merged")
	}
}

func TestClaimSourcesOnlyRequestedSourcesAreFetched(t *testing.T) {
	mainKey := newRSAKey(t)
	aggKey := newRSAKey(t)
	distKey := newRSAKey(t)

	aggJWT := signClaims(t, aggKey, sourceClaims("https://agg.example", "agg-sub", "agg-aud", map[string]any{
		"address": "1 Main St",
	}))
	distJWT := signClaims(t, distKey, sourceClaims("https://dist.example", "dist-sub", "dist-aud", map[string]any{
		"phone_number": "+1-555-0101",
	}))

	var mu sync.Mutex
	hits := map[string]int{}
	handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		mu.Lock()
		hits[r.URL.Path]++
		mu.Unlock()
		io.WriteString(w, distJWT)
	})
	client := inProcessClient(handler)

	names := map[string]string{"address": "agg", "phone_number": "dist"}
	sources := map[string]any{
		"agg":  map[string]any{"jwt": aggJWT},
		"dist": map[string]any{"endpoint": "https://dist.example/claims"},
	}
	tok := mainTokenWithSources(t, mainKey, names, sources, aggKey, distKey)
	ctx := ClientContext(t.Context(), client)

	policies := map[string]ClaimSourcePolicy{
		"agg":  {Issuer: "https://agg.example", Audience: "agg-aud", Subject: "agg-sub"},
		"dist": {Issuer: "https://dist.example", Audience: "dist-aud", Subject: "dist-sub", Endpoint: "https://dist.example/claims"},
	}

	got, err := tok.ClaimSources(ctx, []string{"address"}, policies)
	if err != nil {
		t.Fatalf("ClaimSources: %v", err)
	}
	if got["address"].Value != "1 Main St" {
		t.Errorf("address = %v", got["address"].Value)
	}
	mu.Lock()
	if hits["/claims"] != 0 {
		t.Errorf("unrequested distributed source was fetched %d times", hits["/claims"])
	}
	mu.Unlock()
}

func TestClaimSourcesRejections(t *testing.T) {
	mainKey := newRSAKey(t)
	srcKey := newRSAKey(t)

	goodJWT := signClaims(t, srcKey, sourceClaims("https://src.example", "src-sub", "src-aud", map[string]any{
		"address": "1 Main St",
	}))
	badAudienceJWT := signClaims(t, srcKey, sourceClaims("https://src.example", "src-sub", "wrong-aud", map[string]any{
		"address": "1 Main St",
	}))
	missingClaimJWT := signClaims(t, srcKey, sourceClaims("https://src.example", "src-sub", "src-aud", map[string]any{
		"other": "x",
	}))
	nestedJWT := signClaims(t, srcKey, sourceClaims("https://src.example", "src-sub", "src-aud", map[string]any{
		"address": "1 Main St",
		"_claim_names": map[string]string{
			"email": "nested",
		},
	}))

	goodPolicy := ClaimSourcePolicy{Issuer: "https://src.example", Audience: "src-aud", Subject: "src-sub"}

	for _, tc := range []struct {
		name     string
		names    map[string]string
		sources  map[string]any
		claims   []string
		policies map[string]ClaimSourcePolicy
	}{
		{
			name:     "audience mismatch",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": badAudienceJWT}},
			claims:   []string{"address"},
			policies: map[string]ClaimSourcePolicy{"src": goodPolicy},
		},
		{
			name:     "subject mismatch",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": goodJWT}},
			claims:   []string{"address"},
			policies: map[string]ClaimSourcePolicy{"src": {Issuer: "https://src.example", Audience: "src-aud", Subject: "someone-else"}},
		},
		{
			name:     "issuer mismatch",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": goodJWT}},
			claims:   []string{"address"},
			policies: map[string]ClaimSourcePolicy{"src": {Issuer: "https://evil.example", Audience: "src-aud", Subject: "src-sub"}},
		},
		{
			name:     "missing policy",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": goodJWT}},
			claims:   []string{"address"},
			policies: map[string]ClaimSourcePolicy{},
		},
		{
			name:     "missing identity binding",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": goodJWT}},
			claims:   []string{"address"},
			policies: map[string]ClaimSourcePolicy{"src": {Issuer: "https://src.example", Audience: "src-aud"}},
		},
		{
			name:     "source missing requested claim",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": missingClaimJWT}},
			claims:   []string{"address"},
			policies: map[string]ClaimSourcePolicy{"src": goodPolicy},
		},
		{
			name:     "nested claim names",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": nestedJWT}},
			claims:   []string{"address"},
			policies: map[string]ClaimSourcePolicy{"src": goodPolicy},
		},
		{
			name:    "both jwt and endpoint",
			names:   map[string]string{"address": "src"},
			sources: map[string]any{"src": map[string]any{"jwt": goodJWT, "endpoint": "https://src.example/claims"}},
			claims:  []string{"address"},
			policies: map[string]ClaimSourcePolicy{"src": {
				Issuer: "https://src.example", Audience: "src-aud", Subject: "src-sub",
				Endpoint: "https://src.example/claims",
			}},
		},
		{
			name:     "requested claim not declared",
			names:    map[string]string{"address": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": goodJWT}},
			claims:   []string{"phone_number"},
			policies: map[string]ClaimSourcePolicy{"src": goodPolicy},
		},
		{
			name:     "identity claim requested",
			names:    map[string]string{"sub": "src"},
			sources:  map[string]any{"src": map[string]any{"jwt": goodJWT}},
			claims:   []string{"sub"},
			policies: map[string]ClaimSourcePolicy{"src": goodPolicy},
		},
	} {
		t.Run(tc.name, func(t *testing.T) {
			tok := mainTokenWithSources(t, mainKey, tc.names, tc.sources, srcKey)
			got, err := tok.ClaimSources(t.Context(), tc.claims, tc.policies)
			if err == nil {
				t.Fatalf("expected error, got result %#v", got)
			}
			if got != nil {
				t.Errorf("expected no partial result, got %#v", got)
			}
		})
	}

	t.Run("main token claim cannot be replaced", func(t *testing.T) {
		claims := map[string]any{
			"iss":          "https://main-issuer.example",
			"sub":          "main-subject",
			"aud":          "main-client",
			"exp":          time.Now().Add(time.Hour).Unix(),
			"iat":          time.Now().Add(-time.Hour).Unix(),
			"email":        "main@example.com",
			"_claim_names": map[string]string{"email": "src"},
			"_claim_sources": map[string]any{
				"src": map[string]any{"jwt": goodJWT},
			},
		}
		v := claimSourceTestVerifier(t, mainKey, srcKey)
		tok, err := v.Verify(t.Context(), signClaims(t, mainKey, claims))
		if err != nil {
			t.Fatalf("verifying main token: %v", err)
		}
		got, err := tok.ClaimSources(t.Context(), []string{"email"}, map[string]ClaimSourcePolicy{"src": goodPolicy})
		if err == nil {
			t.Fatalf("expected error replacing main claim, got %#v", got)
		}
	})

	t.Run("reference to nonexistent source", func(t *testing.T) {
		claims := map[string]any{
			"iss":            "https://main-issuer.example",
			"sub":            "main-subject",
			"aud":            "main-client",
			"exp":            time.Now().Add(time.Hour).Unix(),
			"_claim_names":   map[string]string{"address": "missing"},
			"_claim_sources": map[string]any{},
		}
		v := claimSourceTestVerifier(t, mainKey)
		if _, err := v.Verify(t.Context(), signClaims(t, mainKey, claims)); err == nil {
			t.Fatal("expected Verify to reject a claim name with no source")
		}
	})

	t.Run("nested claim sources", func(t *testing.T) {
		nestedSourceJWT := signClaims(t, srcKey, sourceClaims("https://src.example", "src-sub", "src-aud", map[string]any{
			"address":        "1 Main St",
			"_claim_sources": map[string]any{"inner": map[string]any{"jwt": goodJWT}},
		}))
		tok := mainTokenWithSources(t, mainKey, map[string]string{"address": "src"}, map[string]any{
			"src": map[string]any{"jwt": nestedSourceJWT},
		}, srcKey)
		if _, err := tok.ClaimSources(t.Context(), []string{"address"}, map[string]ClaimSourcePolicy{"src": goodPolicy}); err == nil {
			t.Fatal("expected nested _claim_sources to be rejected")
		}
	})
}

func TestClaimSourcesTransportLimits(t *testing.T) {
	mainKey := newRSAKey(t)
	srcKey := newRSAKey(t)

	sourceJWT := signClaims(t, srcKey, sourceClaims("https://src.example", "src-sub", "src-aud", map[string]any{
		"address": "1 Main St",
	}))

	newToken := func(endpoint string) *IDToken {
		return mainTokenWithSources(t, mainKey, map[string]string{"address": "src"}, map[string]any{
			"src": map[string]any{"endpoint": endpoint, "access_token": "token"},
		}, srcKey)
	}

	t.Run("redirect is not followed", func(t *testing.T) {
		var mu sync.Mutex
		hits := map[string]int{}
		handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			mu.Lock()
			hits[r.URL.Path]++
			mu.Unlock()
			if r.URL.Path == "/claims" {
				http.Redirect(w, r, "https://other.example/steal", http.StatusFound)
				return
			}
			io.WriteString(w, sourceJWT)
		})
		ctx := ClientContext(t.Context(), inProcessClient(handler))
		policy := ClaimSourcePolicy{
			Issuer: "https://src.example", Audience: "src-aud", Subject: "src-sub",
			Endpoint: "https://src.example/claims",
		}
		_, err := newToken("https://src.example/claims").ClaimSources(ctx, []string{"address"}, map[string]ClaimSourcePolicy{"src": policy})
		if err == nil {
			t.Fatal("expected redirect to be rejected")
		}
		mu.Lock()
		defer mu.Unlock()
		if hits["/steal"] != 0 {
			t.Errorf("redirect target was visited %d times", hits["/steal"])
		}
	})

	t.Run("http endpoint rejected by default", func(t *testing.T) {
		handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			io.WriteString(w, sourceJWT)
		})
		ctx := ClientContext(t.Context(), inProcessClient(handler))
		policy := ClaimSourcePolicy{
			Issuer: "https://src.example", Audience: "src-aud", Subject: "src-sub",
			Endpoint: "http://src.example/claims",
		}
		if _, err := newToken("http://src.example/claims").ClaimSources(ctx, []string{"address"}, map[string]ClaimSourcePolicy{"src": policy}); err == nil {
			t.Fatal("expected http endpoint to be rejected")
		}

		policy.InsecureAllowHTTP = true
		got, err := newToken("http://src.example/claims").ClaimSources(ctx, []string{"address"}, map[string]ClaimSourcePolicy{"src": policy})
		if err != nil {
			t.Fatalf("allowed http endpoint: %v", err)
		}
		if got["address"].Value != "1 Main St" {
			t.Errorf("address = %v", got["address"].Value)
		}
	})

	t.Run("response over 64KiB rejected", func(t *testing.T) {
		bodyClosed := false
		handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			io.WriteString(w, string(bytes.Repeat([]byte("x"), maxClaimSourceResponseBytes+1)))
		})
		client := &http.Client{Transport: roundTripperFunc(func(req *http.Request) (*http.Response, error) {
			rec := httptest.NewRecorder()
			handler.ServeHTTP(rec, req)
			resp := rec.Result()
			resp.Request = req
			resp.Body = &trackedBody{Reader: bytes.NewReader(rec.Body.Bytes()), closed: &bodyClosed}
			return resp, nil
		})}
		ctx := ClientContext(t.Context(), client)
		policy := ClaimSourcePolicy{
			Issuer: "https://src.example", Audience: "src-aud", Subject: "src-sub",
			Endpoint: "https://src.example/claims",
		}
		_, err := newToken("https://src.example/claims").ClaimSources(ctx, []string{"address"}, map[string]ClaimSourcePolicy{"src": policy})
		if err == nil {
			t.Fatal("expected oversized response to be rejected")
		}
		if !bodyClosed {
			t.Error("response body was not closed after size limit")
		}
	})

	t.Run("canceled context", func(t *testing.T) {
		ctx, cancel := context.WithCancel(t.Context())
		time.AfterFunc(50*time.Millisecond, cancel)
		handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			<-r.Context().Done()
		})
		client := inProcessClient(handler)
		ctx = ClientContext(ctx, client)
		policy := ClaimSourcePolicy{
			Issuer: "https://src.example", Audience: "src-aud", Subject: "src-sub",
			Endpoint: "https://src.example/claims",
		}
		_, err := newToken("https://src.example/claims").ClaimSources(ctx, []string{"address"}, map[string]ClaimSourcePolicy{"src": policy})
		if err == nil {
			t.Fatal("expected canceled context to abort resolution")
		}
		if !errors.Is(err, context.Canceled) {
			t.Errorf("expected context.Canceled, got %v", err)
		}
	})
}
