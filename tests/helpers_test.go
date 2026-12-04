// Package tests contains the strategy-comparison test suite for the
// dual-policy shadow entry point on jwt.Parser.
//
// The suite only uses the Go standard library plus the module under test
// (github.com/golang-jwt/jwt/v5). All sessions are generated locally with
// HMAC-SHA256; no identity service is contacted.
package tests

import (
	"bytes"
	"crypto/hmac"
	"crypto/sha256"
	"encoding/base64"
	"encoding/json"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"github.com/golang-jwt/jwt/v5"
)

// fixedNow is the deterministic clock instant used by every fixed-clock
// test. It is a whole second so NumericDate truncation cannot shift it.
var fixedNow = time.Unix(1700000000, 0).UTC()

// testSigningKey is a local, fixed 32-byte HMAC key (distinct from the
// key used by task_support/baseline.go).
var testSigningKey = bytes.Repeat([]byte{0x7a}, 32)

// countingClock is a fixed clock that records how many times it was read.
// It is safe for concurrent use.
type countingClock struct {
	now   time.Time
	calls atomic.Int64
}

func newCountingClock(now time.Time) *countingClock {
	return &countingClock{now: now}
}

// Now implements the func() time.Time expected by jwt.WithTimeFunc.
func (c *countingClock) Now() time.Time {
	c.calls.Add(1)
	return c.now
}

func (c *countingClock) Calls() int { return int(c.calls.Load()) }

// countingKeyFunc is a Keyfunc that returns a fixed key and counts callbacks.
type countingKeyFunc struct {
	key   []byte
	calls atomic.Int64
	err   error
}

func (k *countingKeyFunc) keyFunc(_ *jwt.Token) (any, error) {
	k.calls.Add(1)
	if k.err != nil {
		return nil, k.err
	}
	return k.key, nil
}

func (k *countingKeyFunc) Calls() int { return int(k.calls.Load()) }

// countingAlg is the registered algorithm name used to observe the number
// of cryptographic Verify calls through the production parser path. It
// delegates every operation to the real HS256 implementation.
const countingAlg = "COUNT-HS256"

// verifyCalls counts signature verifications performed through the
// countingSigningMethod wrapper. It is reset by the tests that assert an
// exact per-request count.
var verifyCalls atomic.Int64

// countingSigningMethod wraps the library HS256 method while counting
// Verify invocations. Its Alg name is a dedicated registered algorithm so
// the parser resolves the wrapper through the same signing-method registry
// and valid-method allowlist as production traffic.
type countingSigningMethod struct {
	jwt.SigningMethod
}

func (m *countingSigningMethod) Alg() string { return countingAlg }

func (m *countingSigningMethod) Verify(signingString string, sig []byte, key any) error {
	verifyCalls.Add(1)
	return m.SigningMethod.Verify(signingString, sig, key)
}

func init() {
	jwt.RegisterSigningMethod(countingAlg, func() jwt.SigningMethod {
		return &countingSigningMethod{SigningMethod: jwt.SigningMethodHS256}
	})
}

// newTestParser builds a Parser using the fixed counting clock and the
// given allowed algorithms (defaulting to plain HS256).
func newTestParser(clock *countingClock, algs ...string) *jwt.Parser {
	if len(algs) == 0 {
		algs = []string{"HS256"}
	}
	return jwt.NewParser(
		jwt.WithValidMethods(algs),
		jwt.WithTimeFunc(clock.Now),
	)
}

// baseRegisteredClaims returns the standard valid claims shared by most
// tests: issuer test.example, audience desk, exp one hour after now.
func baseRegisteredClaims(now time.Time) jwt.RegisteredClaims {
	return jwt.RegisteredClaims{
		Issuer:    "test.example",
		Audience:  jwt.ClaimStrings{"desk"},
		ExpiresAt: jwt.NewNumericDate(now.Add(time.Hour)),
	}
}

// currentPolicy is the representative online policy used across tests.
func currentPolicy() jwt.Policy {
	return jwt.Policy{
		Name:              "current",
		Audiences:         []string{"desk"},
		Issuer:            "test.example",
		RequireExpiration: true,
	}
}

// candidatePolicy mirrors currentPolicy by default so the headline case is
// an agreement.
func candidatePolicy() jwt.Policy {
	return jwt.Policy{
		Name:              "candidate",
		Audiences:         []string{"desk"},
		Issuer:            "test.example",
		RequireExpiration: true,
	}
}

// signToken signs claims with plain HS256 and the local test key.
func signToken(t *testing.T, claims jwt.Claims) string {
	t.Helper()
	wire, err := jwt.NewWithClaims(jwt.SigningMethodHS256, claims).SignedString(testSigningKey)
	if err != nil {
		t.Fatalf("sign token: %v", err)
	}
	return wire
}

// signCountedToken signs claims with the counting algorithm wrapper so the
// parser-side Verify call is observable.
func signCountedToken(t *testing.T, claims jwt.Claims) string {
	t.Helper()
	method := &countingSigningMethod{SigningMethod: jwt.SigningMethodHS256}
	wire, err := jwt.NewWithClaims(method, claims).SignedString(testSigningKey)
	if err != nil {
		t.Fatalf("sign counted token: %v", err)
	}
	return wire
}

// signRawToken builds a syntactically valid JWT with an arbitrary JSON
// payload (and HS256 signature) without going through the typed claims
// serializer, used to craft claims that fail structured decoding.
func signRawToken(t *testing.T, header map[string]any, payload []byte) string {
	t.Helper()
	headerJSON, err := json.Marshal(header)
	if err != nil {
		t.Fatalf("marshal header: %v", err)
	}
	headerSeg := base64.RawURLEncoding.EncodeToString(headerJSON)
	payloadSeg := base64.RawURLEncoding.EncodeToString(payload)
	signingInput := headerSeg + "." + payloadSeg

	mac := hmac.New(sha256.New, testSigningKey)
	mac.Write([]byte(signingInput))
	sigSeg := base64.RawURLEncoding.EncodeToString(mac.Sum(nil))
	return signingInput + "." + sigSeg
}

// tamperSignature flips the first byte of the decoded signature segment,
// producing a token whose signature no longer verifies.
func tamperSignature(t *testing.T, wire string) string {
	t.Helper()
	parts := strings.Split(wire, ".")
	if len(parts) != 3 {
		t.Fatalf("expected 3 token segments, got %d", len(parts))
	}
	sig, err := base64.RawURLEncoding.DecodeString(parts[2])
	if err != nil {
		t.Fatalf("decode signature: %v", err)
	}
	if len(sig) == 0 {
		t.Fatal("empty signature")
	}
	sig[0] ^= 0xff
	parts[2] = base64.RawURLEncoding.EncodeToString(sig)
	return strings.Join(parts, ".")
}
