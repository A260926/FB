package tests

import (
	"errors"
	"fmt"
	"reflect"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	jwt "github.com/golang-jwt/jwt/v5"
)

// testMethod wraps the standard HMAC-SHA256 method so a test can count how
// many signature verifications happen. It is registered under a per-test
// algorithm name; the token header carries that name, so the parser resolves
// and calls this wrapper through the normal signing-method registry.
type testMethod struct {
	alg      string
	verifies *atomic.Int64
}

func (m testMethod) Verify(signingString string, sig []byte, key any) error {
	m.verifies.Add(1)
	return jwt.SigningMethodHS256.Verify(signingString, sig, key)
}

func (m testMethod) Sign(signingString string, key any) ([]byte, error) {
	return jwt.SigningMethodHS256.Sign(signingString, key)
}

func (m testMethod) Alg() string { return m.alg }

type harness struct {
	t          *testing.T
	key        []byte
	method     jwt.SigningMethod
	verify     *atomic.Int64
	keyCalls   *atomic.Int64
	clockCalls *atomic.Int64
	now        time.Time
}

func newHarness(t *testing.T) *harness {
	t.Helper()

	alg := "HS256-COUNT-" + t.Name()
	verify := new(atomic.Int64)
	keyCalls := new(atomic.Int64)
	clockCalls := new(atomic.Int64)
	now := time.Unix(1700000000, 0)
	key := []byte("0123456789abcdef0123456789abcdef")

	jwt.RegisterSigningMethod(alg, func() jwt.SigningMethod {
		return testMethod{alg: alg, verifies: verify}
	})

	return &harness{
		t:          t,
		key:        key,
		method:     testMethod{alg: alg, verifies: verify},
		verify:     verify,
		keyCalls:   keyCalls,
		clockCalls: clockCalls,
		now:        now,
	}
}

func (h *harness) resetCounters() {
	h.verify.Store(0)
	h.keyCalls.Store(0)
	h.clockCalls.Store(0)
}

func (h *harness) sign(claims jwt.Claims) string {
	h.t.Helper()
	wire, err := jwt.NewWithClaims(h.method, claims).SignedString(h.key)
	if err != nil {
		h.t.Fatalf("sign token: %v", err)
	}
	return wire
}

func (h *harness) keyFunc() jwt.Keyfunc {
	return func(*jwt.Token) (any, error) {
		h.keyCalls.Add(1)
		return h.key, nil
	}
}

func (h *harness) parser() *jwt.Parser {
	return jwt.NewParser(
		jwt.WithValidMethods([]string{h.method.Alg()}),
		jwt.WithTimeFunc(func() time.Time {
			h.clockCalls.Add(1)
			return h.now
		}),
	)
}

func (h *harness) assertCounter(name string, got *atomic.Int64, want int64) {
	h.t.Helper()
	if v := got.Load(); v != want {
		h.t.Fatalf("%s calls = %d, want %d", name, v, want)
	}
}

func fixedClaims(now time.Time, issuer string, aud ...string) jwt.RegisteredClaims {
	return jwt.RegisteredClaims{
		Issuer:    issuer,
		Audience:  jwt.ClaimStrings(aud),
		ExpiresAt: jwt.NewNumericDate(now.Add(time.Hour)),
		IssuedAt:  jwt.NewNumericDate(now.Add(-time.Minute)),
	}
}

func findFinding(d jwt.PolicyDecision, claim string) (jwt.PolicyFinding, bool) {
	for _, f := range d.Findings {
		if f.Claim == claim {
			return f, true
		}
	}
	return jwt.PolicyFinding{}, false
}

// TestSameSignatureDifferentPolicies verifies that one valid signature can be
// evaluated against two policies with different outcomes, and that swapping the
// policies mirrors the decisions.
func TestSameSignatureDifferentPolicies(t *testing.T) {
	h := newHarness(t)
	wire := h.sign(fixedClaims(h.now, "test.example", "desk"))

	desk := jwt.Policy{Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	ops := jwt.Policy{Audiences: []string{"ops"}, Issuer: "test.example", RequireExpiration: true}
	parser := h.parser()

	h.resetCounters()
	token, report, err := parser.ParseWithPolicyReport(wire, &jwt.RegisteredClaims{}, h.keyFunc(), desk, ops)
	if err != nil {
		t.Fatalf("current=desk should accept, got %v", err)
	}
	if token == nil || !token.Valid {
		t.Fatalf("expected a valid token, got %#v", token)
	}
	if !report.Current.Accepted {
		t.Fatalf("current decision should accept: %#v", report.Current)
	}
	if report.Candidate.Accepted {
		t.Fatalf("candidate decision should reject: %#v", report.Candidate)
	}
	if f, ok := findFinding(report.Candidate, "aud"); !ok || f.Kind != jwt.PolicyFindingConstraint || f.Reason != "audience_mismatch" {
		t.Fatalf("candidate aud finding = %#v, found=%v", f, ok)
	}
	h.assertCounter("keyfunc", h.keyCalls, 1)
	h.assertCounter("verify", h.verify, 1)
	h.assertCounter("clock", h.clockCalls, 1)

	// Swap: the same signature and claims must now be refused by the current
	// policy while the candidate accepts.
	h.resetCounters()
	token, report, err = parser.ParseWithPolicyReport(wire, &jwt.RegisteredClaims{}, h.keyFunc(), ops, desk)
	if !errors.Is(err, jwt.ErrTokenPolicyRejected) || !errors.Is(err, jwt.ErrTokenInvalidClaims) {
		t.Fatalf("swapped call error = %v, want ErrTokenPolicyRejected wrapping ErrTokenInvalidClaims", err)
	}
	if token != nil {
		t.Fatalf("current rejection must not return a token, got %#v", token)
	}
	if report == nil {
		t.Fatal("current rejection after valid signature must still produce a report")
	}
	if report.Current.Accepted {
		t.Fatalf("swapped current decision should reject: %#v", report.Current)
	}
	if !report.Candidate.Accepted {
		t.Fatalf("swapped candidate decision should accept: %#v", report.Candidate)
	}
	h.assertCounter("keyfunc", h.keyCalls, 1)
	h.assertCounter("verify", h.verify, 1)
	h.assertCounter("clock", h.clockCalls, 1)
}

// TestExpirationBoundaries pins down the expiry and not-before boundary
// semantics including per-policy leeway, all against one fixed clock read.
func TestExpirationBoundaries(t *testing.T) {
	h := newHarness(t)
	parser := h.parser()
	permissive := jwt.Policy{}

	strict := jwt.Policy{Issuer: "test.example", RequireExpiration: true}
	tolerant := jwt.Policy{Issuer: "test.example", RequireExpiration: true, Leeway: 2 * time.Minute}

	cases := []struct {
		name       string
		exp        time.Time
		nbf        time.Time
		policy     jwt.Policy
		wantKind   jwt.PolicyFindingKind
		wantClaim  string
		wantReason string
	}{
		{name: "well before expiry", exp: h.now.Add(time.Hour), policy: strict},
		{name: "exactly at expiry", exp: h.now, policy: strict, wantKind: jwt.PolicyFindingClock, wantClaim: "exp", wantReason: "expired"},
		{name: "one second past expiry", exp: h.now.Add(-time.Second), policy: strict, wantKind: jwt.PolicyFindingClock, wantClaim: "exp", wantReason: "expired"},
		{name: "expired but within leeway", exp: h.now.Add(-time.Minute), policy: tolerant},
		{name: "exactly at leeway boundary", exp: h.now.Add(-2 * time.Minute), policy: tolerant, wantKind: jwt.PolicyFindingClock, wantClaim: "exp", wantReason: "expired"},
		{name: "not before exactly now", exp: h.now.Add(time.Hour), nbf: h.now, policy: strict},
		{name: "not before in the future", exp: h.now.Add(time.Hour), nbf: h.now.Add(time.Minute), policy: strict, wantKind: jwt.PolicyFindingClock, wantClaim: "nbf", wantReason: "not_valid_yet"},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			h.resetCounters()
			rc := jwt.RegisteredClaims{
				Issuer:    "test.example",
				ExpiresAt: jwt.NewNumericDate(tc.exp),
			}
			if !tc.nbf.IsZero() {
				rc.NotBefore = jwt.NewNumericDate(tc.nbf)
			}
			wire := h.sign(rc)

			// A permissive candidate so only the current policy drives the
			// pass/fail assertions.
			token, report, err := parser.ParseWithPolicyReport(wire, &jwt.RegisteredClaims{}, h.keyFunc(), tc.policy, permissive)
			if report == nil {
				t.Fatalf("expected report after verified signature, err=%v", err)
			}
			if tc.wantKind == "" {
				if err != nil || token == nil || !token.Valid {
					t.Fatalf("want accept, err=%v token=%#v", err, token)
				}
				if !report.Current.Accepted {
					t.Fatalf("current rejected unexpectedly: %#v", report.Current)
				}
			} else {
				if !errors.Is(err, jwt.ErrTokenPolicyRejected) {
					t.Fatalf("error = %v, want policy rejection", err)
				}
				if token != nil {
					t.Fatalf("rejected current policy returned token %#v", token)
				}
				if report.Current.Accepted {
					t.Fatalf("current accepted unexpectedly: %#v", report.Current)
				}
				if n := report.Current.Count(tc.wantKind); n != 1 {
					t.Fatalf("findings of %s = %d, want 1: %#v", tc.wantKind, n, report.Current.Findings)
				}
				f, ok := findFinding(report.Current, tc.wantClaim)
				if !ok || f.Kind != tc.wantKind || f.Reason != tc.wantReason {
					t.Fatalf("finding for %q = %#v, found=%v", tc.wantClaim, f, ok)
				}
			}
			// Both policies observed the exact same bit of time: the clock
			// function ran once for the whole request.
			h.assertCounter("keyfunc", h.keyCalls, 1)
			h.assertCounter("verify", h.verify, 1)
			h.assertCounter("clock", h.clockCalls, 1)
		})
	}
}

// TestClaimsTypesInterop checks that RegisteredClaims and MapClaims carrying
// the same claim names produce identical policy decisions.
func TestClaimsTypesInterop(t *testing.T) {
	h := newHarness(t)
	policy := jwt.Policy{Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	parser := h.parser()

	type result struct {
		claims    jwt.Claims
		wire      string
		decisions [2]jwt.PolicyDecision
	}
	results := []result{
		{
			claims: &jwt.RegisteredClaims{},
			wire:   h.sign(fixedClaims(h.now, "test.example", "desk")),
		},
		{
			claims: jwt.MapClaims{},
			wire: h.sign(jwt.MapClaims{
				"iss": "test.example",
				"aud": "desk",
				"exp": float64(h.now.Add(time.Hour).Unix()),
			}),
		},
	}

	for i := range results {
		h.resetCounters()
		token, report, err := parser.ParseWithPolicyReport(results[i].wire, results[i].claims, h.keyFunc(), policy, policy)
		if err != nil || token == nil || !token.Valid {
			t.Fatalf("case %d: err=%v token=%#v", i, err, token)
		}
		results[i].decisions = [2]jwt.PolicyDecision{report.Current, report.Candidate}
		h.assertCounter(fmt.Sprintf("case %d keyfunc", i), h.keyCalls, 1)
		h.assertCounter(fmt.Sprintf("case %d verify", i), h.verify, 1)
		h.assertCounter(fmt.Sprintf("case %d clock", i), h.clockCalls, 1)
	}

	if !reflect.DeepEqual(results[0].decisions, results[1].decisions) {
		t.Fatalf("RegisteredClaims and MapClaims decisions differ: %#v vs %#v",
			results[0].decisions, results[1].decisions)
	}
}

// TestFindingCategories checks that missing, mistyped, clock and constraint
// failures are classified and countable separately.
func TestFindingCategories(t *testing.T) {
	h := newHarness(t)
	needsAll := jwt.Policy{Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	never := jwt.Policy{}

	missingWire := h.sign(jwt.RegisteredClaims{}) // no exp, no aud, no iss
	typeErrorWire := h.sign(jwt.MapClaims{
		"iss": "test.example",
		"aud": 12345,
		"exp": float64(h.now.Add(time.Hour).Unix()),
	})
	clockWire := h.sign(jwt.RegisteredClaims{
		Issuer:    "test.example",
		Audience:  jwt.ClaimStrings{"desk"},
		ExpiresAt: jwt.NewNumericDate(h.now.Add(-time.Minute)),
	})
	constraintWire := h.sign(jwt.RegisteredClaims{
		Issuer:    "other.example",
		Audience:  jwt.ClaimStrings{"other"},
		ExpiresAt: jwt.NewNumericDate(h.now.Add(time.Hour)),
	})

	cases := []struct {
		name          string
		wire          string
		claims        jwt.Claims
		matchCounts   map[jwt.PolicyFindingKind]int
		reasonByClaim map[string]string
	}{
		{
			name: "missing claims", wire: missingWire, claims: &jwt.RegisteredClaims{},
			matchCounts: map[jwt.PolicyFindingKind]int{jwt.PolicyFindingMissingClaim: 3},
			reasonByClaim: map[string]string{
				"exp": "required_claim_missing",
				"aud": "required_claim_missing",
				"iss": "required_claim_missing",
			},
		},
		{
			name: "invalid claim type", wire: typeErrorWire, claims: jwt.MapClaims{},
			matchCounts:   map[jwt.PolicyFindingKind]int{jwt.PolicyFindingInvalidClaimType: 1},
			reasonByClaim: map[string]string{"aud": "invalid_claim_type"},
		},
		{
			name: "clock", wire: clockWire, claims: &jwt.RegisteredClaims{},
			matchCounts:   map[jwt.PolicyFindingKind]int{jwt.PolicyFindingClock: 1},
			reasonByClaim: map[string]string{"exp": "expired"},
		},
		{
			name: "constraint", wire: constraintWire, claims: &jwt.RegisteredClaims{},
			matchCounts: map[jwt.PolicyFindingKind]int{jwt.PolicyFindingConstraint: 2},
			reasonByClaim: map[string]string{
				"iss": "issuer_mismatch",
				"aud": "audience_mismatch",
			},
		},
	}

	parser := h.parser()
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			h.resetCounters()
			_, report, err := parser.ParseWithPolicyReport(tc.wire, tc.claims, h.keyFunc(), needsAll, never)
			if report == nil {
				t.Fatalf("expected report, err=%v", err)
			}
			if !errors.Is(err, jwt.ErrTokenPolicyRejected) {
				t.Fatalf("error = %v, want policy rejection", err)
			}
			if report.Current.Accepted {
				t.Fatalf("current accepted unexpectedly: %#v", report.Current)
			}

			for kind, want := range tc.matchCounts {
				if got, _ := report.Count(kind); got != want {
					t.Fatalf("%s count = %d, want %d: %#v", kind, got, want, report.Current.Findings)
				}
			}

			for claim, reason := range tc.reasonByClaim {
				f, ok := findFinding(report.Current, claim)
				if !ok || f.Reason != reason {
					t.Fatalf("finding for %q = %#v, found=%v", claim, f, ok)
				}
			}
			h.assertCounter("keyfunc", h.keyCalls, 1)
			h.assertCounter("verify", h.verify, 1)
			h.assertCounter("clock", h.clockCalls, 1)
		})
	}
}

// TestNoPolicyDecisionWithoutTrustedSignature makes sure that parsing and
// signature failures produce no policy report and never read the clock, while
// keeping the old Parser error behavior.
func TestNoPolicyDecisionWithoutTrustedSignature(t *testing.T) {
	h := newHarness(t)
	never := jwt.Policy{}

	t.Run("bad signature", func(t *testing.T) {
		// Sign with a different key, verify with the harness key.
		other, err := jwt.NewWithClaims(h.method, fixedClaims(h.now, "test.example", "desk")).
			SignedString([]byte("different-key-different-key-different"))
		if err != nil {
			t.Fatalf("sign with wrong key: %v", err)
		}

		h.resetCounters()
		token, report, err := h.parser().ParseWithPolicyReport(other, &jwt.RegisteredClaims{}, h.keyFunc(), never, never)
		if !errors.Is(err, jwt.ErrTokenSignatureInvalid) {
			t.Fatalf("error = %v, want ErrTokenSignatureInvalid", err)
		}
		if token == nil || token.Valid {
			t.Fatalf("expected returned, invalid token; got %#v", token)
		}
		if report != nil {
			t.Fatalf("report must be nil for an untrusted signature: %#v", report)
		}
		h.assertCounter("keyfunc", h.keyCalls, 1)
		h.assertCounter("verify", h.verify, 1)
		h.assertCounter("clock", h.clockCalls, 0)
	})

	t.Run("malformed", func(t *testing.T) {
		malformed := "not-a-token"
		h.resetCounters()
		oldToken, oldErr := h.parser().ParseWithClaims(malformed, &jwt.RegisteredClaims{}, h.keyFunc())
		newToken, report, newErr := h.parser().ParseWithPolicyReport(malformed, &jwt.RegisteredClaims{}, h.keyFunc(), never, never)

		if !errors.Is(oldErr, jwt.ErrTokenMalformed) || !errors.Is(newErr, jwt.ErrTokenMalformed) {
			t.Fatalf("old=%v new=%v, want ErrTokenMalformed from both", oldErr, newErr)
		}
		if oldToken != nil || newToken != nil {
			t.Fatalf("unexpected tokens old=%#v new=%#v", oldToken, newToken)
		}
		if report != nil {
			t.Fatalf("report must be nil for a malformed token: %#v", report)
		}
		h.assertCounter("clock", h.clockCalls, 0)
	})

	t.Run("keyfunc error", func(t *testing.T) {
		wire := h.sign(fixedClaims(h.now, "test.example", "desk"))
		h.resetCounters()
		_, report, err := h.parser().ParseWithPolicyReport(wire, &jwt.RegisteredClaims{}, func(*jwt.Token) (any, error) {
			h.keyCalls.Add(1)
			return nil, errors.New("key lookup failed")
		}, never, never)
		if !errors.Is(err, jwt.ErrTokenUnverifiable) {
			t.Fatalf("error = %v, want ErrTokenUnverifiable", err)
		}
		if report != nil {
			t.Fatalf("report must be nil when the keyfunc fails: %#v", report)
		}
		h.assertCounter("keyfunc", h.keyCalls, 1)
		h.assertCounter("verify", h.verify, 0)
		h.assertCounter("clock", h.clockCalls, 0)
	})
}

// TestNoWriteback verifies that evaluating policies does not mutate the
// MapClaims it inspected or the policy configuration.
func TestNoWriteback(t *testing.T) {
	h := newHarness(t)
	claims := jwt.MapClaims{
		"iss": "test.example",
		"aud": "desk",
		"exp": float64(h.now.Add(time.Hour).Unix()),
	}
	snapshot := make(jwt.MapClaims, len(claims))
	for k, v := range claims {
		snapshot[k] = v
	}

	audiences := []string{"desk"}
	policy := jwt.Policy{Audiences: audiences, Issuer: "test.example", RequireExpiration: true, Leeway: time.Second}
	policyBefore := jwt.Policy{
		Audiences:         append([]string(nil), audiences...),
		Issuer:            policy.Issuer,
		RequireExpiration: policy.RequireExpiration,
		Leeway:            policy.Leeway,
	}
	wire := h.sign(claims)

	token, _, err := h.parser().ParseWithPolicyReport(wire, claims, h.keyFunc(), policy, policy)
	if err != nil || token == nil || !token.Valid {
		t.Fatalf("err=%v token=%#v", err, token)
	}
	if !reflect.DeepEqual(claims, snapshot) {
		t.Fatalf("MapClaims mutated:\n got %#v\nwant %#v", claims, snapshot)
	}
	if !reflect.DeepEqual(policy, policyBefore) {
		t.Fatalf("policy mutated: got %#v want %#v", policy, policyBefore)
	}
	if !reflect.DeepEqual(policy.Audiences, policyBefore.Audiences) {
		t.Fatalf("policy audience slice mutated: got %#v want %#v", policy.Audiences, policyBefore.Audiences)
	}
}

// customClaims records whether its application-specific Validate method ran.
type customClaims struct {
	jwt.RegisteredClaims
	validated *atomic.Int64
}

func (c *customClaims) Validate() error {
	c.validated.Add(1)
	return nil
}

// TestCustomValidateNotCalled ensures application-specific Validate methods are
// not invoked by the policy entry point, even when the claims implement
// ClaimsValidator.
func TestCustomValidateNotCalled(t *testing.T) {
	h := newHarness(t)
	counter := new(atomic.Int64)
	claims := &customClaims{
		RegisteredClaims: fixedClaims(h.now, "test.example", "desk"),
		validated:        counter,
	}
	wire := h.sign(claims)
	policy := jwt.Policy{Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}

	token, report, err := h.parser().ParseWithPolicyReport(wire, claims, h.keyFunc(), policy, policy)
	if err != nil || token == nil || !token.Valid {
		t.Fatalf("err=%v token=%#v", err, token)
	}
	if !report.Current.Accepted {
		t.Fatalf("current decision = %#v", report.Current)
	}
	if got := counter.Load(); got != 0 {
		t.Fatalf("custom Validate called %d times, want 0", got)
	}
}

// TestReportSummaryDoesNotLeak asserts the report's log representation names
// classifications but never claim values or the raw token.
func TestReportSummaryDoesNotLeak(t *testing.T) {
	h := newHarness(t)
	secretIssuer := "issuer-secret-value"
	secretAudience := "audience-secret-value"
	secretSubject := "subject-secret-value"
	wire := h.sign(jwt.RegisteredClaims{
		Issuer:    secretIssuer,
		Subject:   secretSubject,
		Audience:  jwt.ClaimStrings{secretAudience},
		ExpiresAt: jwt.NewNumericDate(h.now.Add(time.Hour)),
	})
	policy := jwt.Policy{Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}

	_, report, err := h.parser().ParseWithPolicyReport(wire, &jwt.RegisteredClaims{}, h.keyFunc(), policy, policy)
	if !errors.Is(err, jwt.ErrTokenPolicyRejected) || report == nil {
		t.Fatalf("err=%v report=%#v", err, report)
	}

	summary := report.Summary()
	for _, forbidden := range []string{secretIssuer, secretAudience, secretSubject, wire} {
		if strings.Contains(summary, forbidden) {
			t.Fatalf("summary leaked %q: %s", forbidden, summary)
		}
	}
	if summary != report.String() {
		t.Fatalf("String and Summary differ: %q vs %q", report.String(), summary)
	}
	for _, want := range []string{"iss:constraint", "aud:constraint"} {
		if !strings.Contains(summary, want) {
			t.Fatalf("summary %q missing classification %q", summary, want)
		}
	}
	// The report holds no claim values at all, including under %+v formatting.
	formatted := fmt.Sprintf("%+v", *report)
	for _, forbidden := range []string{secretIssuer, secretAudience, secretSubject} {
		if strings.Contains(formatted, forbidden) {
			t.Fatalf("formatted report leaked %q: %s", forbidden, formatted)
		}
	}
}

// TestConcurrentPolicyParsing runs the same parser and signed token from many
// goroutines and asserts each request performs exactly one key lookup, one
// signature verification and one clock read, with no data races (run with -race).
func TestConcurrentPolicyParsing(t *testing.T) {
	h := newHarness(t)
	wire := h.sign(fixedClaims(h.now, "test.example", "desk"))
	policy := jwt.Policy{Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	parser := h.parser()
	keyFunc := h.keyFunc()

	const goroutines = 16
	const perGoroutine = 20

	var wg sync.WaitGroup
	errs := make(chan error, goroutines*perGoroutine)
	wg.Add(goroutines)
	for g := 0; g < goroutines; g++ {
		go func() {
			defer wg.Done()
			for i := 0; i < perGoroutine; i++ {
				token, report, err := parser.ParseWithPolicyReport(wire, &jwt.RegisteredClaims{}, keyFunc, policy, policy)
				if err != nil {
					errs <- err
					continue
				}
				if token == nil || !token.Valid || report == nil ||
					!report.Current.Accepted || !report.Candidate.Accepted {
					errs <- fmt.Errorf("unexpected result token=%#v report=%#v", token, report)
				}
			}
		}()
	}
	wg.Wait()
	close(errs)
	for err := range errs {
		t.Fatal(err)
	}

	const total = goroutines * perGoroutine
	h.assertCounter("keyfunc", h.keyCalls, total)
	h.assertCounter("verify", h.verify, total)
	h.assertCounter("clock", h.clockCalls, total)
}
