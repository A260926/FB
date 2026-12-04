package tests

import (
	"bytes"
	"encoding/json"
	"errors"
	"reflect"
	"strings"
	"testing"
	"time"

	"github.com/golang-jwt/jwt/v5"
)

// allConstraintsPolicy configures every supported constraint so a single
// evaluation can exercise all four categories.
func allConstraintsPolicy(name string) jwt.Policy {
	return jwt.Policy{
		Name:              name,
		Audiences:         []string{"desk"},
		Issuer:            "test.example",
		RequireExpiration: true,
	}
}

// TestShadow_FailureCategoriesSeparatelyCounted builds MapClaims sessions
// that trigger each failure class and asserts the four counters are
// independent and map to the library sentinel errors.
func TestShadow_FailureCategoriesSeparatelyCounted(t *testing.T) {
	t.Run("missing fields", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		// Empty claims: exp absent (required), aud expected but absent,
		// iss expected but absent.
		wire := signToken(t, jwt.MapClaims{})
		policy := allConstraintsPolicy("missing-current")

		token, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, policy, jwt.Policy{Name: "candidate"})
		if err == nil {
			t.Fatal("expected rejection")
		}
		if token != nil {
			t.Fatal("rejection must withhold token")
		}
		if !errors.Is(err, jwt.ErrPolicyRejected) || !errors.Is(err, jwt.ErrTokenRequiredClaimMissing) {
			t.Fatalf("want ErrPolicyRejected + ErrTokenRequiredClaimMissing, got %v", err)
		}
		v := report.Current
		if v.MissingCount != 3 || v.InvalidTypeCount != 0 || v.ClockCount != 0 || v.ConstraintCount != 0 {
			t.Fatalf("counts wrong: %s", v.String())
		}
		wantClaims := map[jwt.PolicyCategory]map[string]bool{
			jwt.PolicyCategoryMissing: {"exp": false, "aud": false, "iss": false},
		}
		for _, f := range v.Findings {
			if f.Category != jwt.PolicyCategoryMissing {
				t.Fatalf("unexpected category %s in %s", f.Category, v.String())
			}
			if _, ok := wantClaims[jwt.PolicyCategoryMissing][f.Claim]; !ok {
				t.Fatalf("unexpected missing claim name %q", f.Claim)
			}
			wantClaims[jwt.PolicyCategoryMissing][f.Claim] = true
		}
		for claim, seen := range wantClaims[jwt.PolicyCategoryMissing] {
			if !seen {
				t.Fatalf("missing finding for claim %q not recorded", claim)
			}
		}
	})

	t.Run("wrong field types", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		// iss is a number, aud is a boolean, exp is a string: every
		// standard accessor reports ErrInvalidType. MapClaims keeps the
		// raw JSON types, so these survive decoding.
		claims := jwt.MapClaims{
			"iss": 12345,
			"aud": true,
			"exp": "not-a-numeric-date",
		}
		wire := signToken(t, claims)

		_, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, allConstraintsPolicy("type-current"), jwt.Policy{Name: "candidate"})
		if err == nil {
			t.Fatal("expected rejection")
		}
		if !errors.Is(err, jwt.ErrInvalidType) {
			t.Fatalf("want ErrInvalidType, got %v", err)
		}
		v := report.Current
		if v.InvalidTypeCount != 3 || v.MissingCount != 0 || v.ClockCount != 0 || v.ConstraintCount != 0 {
			t.Fatalf("counts wrong: %s", v.String())
		}
		seenClaims := map[string]bool{}
		for _, f := range v.Findings {
			if f.Category != jwt.PolicyCategoryInvalidType {
				t.Fatalf("want invalid_type finding, got %s (%s)", f.Category, v.String())
			}
			seenClaims[f.Claim] = true
		}
		for _, claim := range []string{"exp", "aud", "iss"} {
			if !seenClaims[claim] {
				t.Fatalf("type finding for %q missing; findings=%s", claim, v.String())
			}
		}
	})

	t.Run("clock not satisfied", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		claims := jwt.MapClaims{
			"iss": "test.example",
			"aud": "desk",
			"exp": float64(fixedNow.Add(-2 * time.Hour).Unix()),
		}
		wire := signToken(t, claims)

		policy := jwt.Policy{Name: "clock-current", Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
		_, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, policy, jwt.Policy{Name: "candidate"})
		if err == nil || !errors.Is(err, jwt.ErrTokenExpired) {
			t.Fatalf("want ErrTokenExpired, got err=%v", err)
		}
		v := report.Current
		if v.ClockCount != 1 || v.MissingCount != 0 || v.InvalidTypeCount != 0 || v.ConstraintCount != 0 {
			t.Fatalf("counts wrong: %s", v.String())
		}
		if len(v.Findings) != 1 || v.Findings[0].Claim != "exp" {
			t.Fatalf("clock finding should target exp only: %s", v.String())
		}
	})

	t.Run("audience constraint mismatch", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		claims := jwt.MapClaims{
			"iss": "test.example",
			"aud": []string{"other-audience"},
			"exp": float64(fixedNow.Add(time.Hour).Unix()),
		}
		wire := signToken(t, claims)

		policy := jwt.Policy{Name: "aud-current", Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
		_, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, policy, jwt.Policy{Name: "candidate"})
		if err == nil || !errors.Is(err, jwt.ErrTokenInvalidAudience) {
			t.Fatalf("want ErrTokenInvalidAudience, got %v", err)
		}
		v := report.Current
		if v.ConstraintCount != 1 || v.ConstraintCount == 0 || v.Findings[0].Claim != "aud" || v.Findings[0].Category != jwt.PolicyCategoryConstraint {
			t.Fatalf("audience classification wrong: %s", v.String())
		}
	})

	t.Run("issuer constraint mismatch", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		claims := jwt.MapClaims{
			"iss": "other.example",
			"aud": []string{"desk"},
			"exp": float64(fixedNow.Add(time.Hour).Unix()),
		}
		wire := signToken(t, claims)

		policy := jwt.Policy{Name: "iss-current", Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
		_, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, policy, jwt.Policy{Name: "candidate"})
		if err == nil || !errors.Is(err, jwt.ErrTokenInvalidIssuer) {
			t.Fatalf("want ErrTokenInvalidIssuer, got %v", err)
		}
		v := report.Current
		if v.ConstraintCount != 1 || v.Findings[0].Claim != "iss" {
			t.Fatalf("issuer classification wrong: %s", v.String())
		}
	})

	t.Run("combined categories in one verdict", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		// iss wrong type, aud constraint mismatch, exp expired: three
		// distinct categories in a single policy evaluation.
		claims := jwt.MapClaims{
			"iss": 42,
			"aud": []string{"nope"},
			"exp": float64(fixedNow.Add(-time.Hour).Unix()),
		}
		wire := signToken(t, claims)

		_, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, allConstraintsPolicy("combined"), jwt.Policy{Name: "candidate"})
		if err == nil {
			t.Fatal("expected rejection")
		}
		v := report.Current
		if v.InvalidTypeCount != 1 || v.ConstraintCount != 1 || v.ClockCount != 1 || v.MissingCount != 0 {
			t.Fatalf("combined counts wrong: %s", v.String())
		}
		if v.TotalFindings() != 3 {
			t.Fatalf("expected 3 findings, got %d", v.TotalFindings())
		}
		if !errors.Is(err, jwt.ErrInvalidType) || !errors.Is(err, jwt.ErrTokenInvalidAudience) || !errors.Is(err, jwt.ErrTokenExpired) {
			t.Fatalf("joined error must wrap all three sentinels, got %v", err)
		}
	})
}

// TestShadow_AuthenticationFailuresProduceNoReport ensures that every
// failure on the original parse/verify path keeps the legacy Parser error
// shape and yields no policy verdict (and no clock read).
func TestShadow_AuthenticationFailuresProduceNoReport(t *testing.T) {
	validWire := signToken(t, baseRegisteredClaims(fixedNow))

	t.Run("malformed token", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		token, report, err := parser.ParseWithPolicyShadow("not-a-jwt", &jwt.RegisteredClaims{}, kf.keyFunc, currentPolicy(), candidatePolicy())
		if !errors.Is(err, jwt.ErrTokenMalformed) {
			t.Fatalf("want ErrTokenMalformed, got %v", err)
		}
		if report != nil {
			t.Fatalf("no policy report allowed on parse failure: %v", report)
		}
		if token != nil {
			t.Fatalf("malformed split returns no token, got %v", token)
		}
		if clock.Calls() != 0 {
			t.Errorf("clock must not be read without a verified signature, calls=%d", clock.Calls())
		}
	})

	t.Run("tampered signature", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		wire := tamperSignature(t, validWire)
		token, report, err := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, currentPolicy(), candidatePolicy())
		if !errors.Is(err, jwt.ErrTokenSignatureInvalid) {
			t.Fatalf("want ErrTokenSignatureInvalid, got %v", err)
		}
		if report != nil {
			t.Fatal("no policy verdict for an unreliable signature")
		}
		if token == nil {
			t.Fatal("legacy path returns the partially parsed token alongside the error")
		}
		if token.Valid {
			t.Fatal("failed token must not be marked valid")
		}
		if kf.Calls() != 1 {
			t.Errorf("key lookup should still run once, calls=%d", kf.Calls())
		}
		if clock.Calls() != 0 {
			t.Errorf("clock must not be read after signature failure, calls=%d", clock.Calls())
		}
	})

	t.Run("wrong key", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		wrongKey := &countingKeyFunc{key: bytes.Repeat([]byte{0x02}, 32)}
		parser := newTestParser(clock)

		_, report, err := parser.ParseWithPolicyShadow(validWire, &jwt.RegisteredClaims{}, wrongKey.keyFunc, currentPolicy(), candidatePolicy())
		if !errors.Is(err, jwt.ErrTokenSignatureInvalid) {
			t.Fatalf("want ErrTokenSignatureInvalid, got %v", err)
		}
		if report != nil {
			t.Fatal("no policy verdict for signature mismatch")
		}
		if wrongKey.Calls() != 1 || clock.Calls() != 0 {
			t.Errorf("counts key=%d clock=%d want 1/0", wrongKey.Calls(), clock.Calls())
		}
	})

	t.Run("signing method not allowed", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		// Production-style allowlist rejects HS256 before key lookup.
		parser := newTestParser(clock, "RS256")

		_, report, err := parser.ParseWithPolicyShadow(validWire, &jwt.RegisteredClaims{}, kf.keyFunc, currentPolicy(), candidatePolicy())
		if !errors.Is(err, jwt.ErrTokenSignatureInvalid) {
			t.Fatalf("method restriction error uses ErrTokenSignatureInvalid as in ParseWithClaims, got %v", err)
		}
		if report != nil {
			t.Fatal("no policy verdict when method is restricted")
		}
		if kf.Calls() != 0 {
			t.Errorf("keyFunc must not run after method rejection, calls=%d", kf.Calls())
		}
		if clock.Calls() != 0 {
			t.Errorf("clock must not be read, calls=%d", clock.Calls())
		}
	})

	t.Run("keyfunc error", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{err: errors.New("key service unavailable")}
		parser := newTestParser(clock)

		_, report, err := parser.ParseWithPolicyShadow(validWire, &jwt.RegisteredClaims{}, kf.keyFunc, currentPolicy(), candidatePolicy())
		if !errors.Is(err, jwt.ErrTokenUnverifiable) {
			t.Fatalf("want ErrTokenUnverifiable, got %v", err)
		}
		if report != nil {
			t.Fatal("no policy verdict when key lookup fails")
		}
		if clock.Calls() != 0 {
			t.Errorf("clock must not be read, calls=%d", clock.Calls())
		}
	})

	t.Run("structured claims wrong type fail decoding", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		// exp as a JSON string cannot populate *NumericDate; the failure
		// happens in the original claim decode step and keeps the legacy
		// malformed-token error.
		payload := []byte(`{"iss":"test.example","aud":"desk","exp":"not-a-number"}`)
		wire := signRawToken(t, map[string]any{"alg": "HS256", "typ": "JWT"}, payload)

		_, report, err := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, currentPolicy(), candidatePolicy())
		if !errors.Is(err, jwt.ErrTokenMalformed) {
			t.Fatalf("want ErrTokenMalformed from claim decoding, got %v", err)
		}
		if report != nil {
			t.Fatal("no policy verdict when claims cannot be decoded")
		}
		// Claim decoding happens before method resolution and key lookup in
		// the shared production path, so neither key callback nor clock ran.
		if kf.Calls() != 0 || clock.Calls() != 0 {
			t.Errorf("counts key=%d clock=%d want 0/0", kf.Calls(), clock.Calls())
		}
	})

	t.Run("nil keyfunc", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		parser := newTestParser(clock)

		_, report, err := parser.ParseWithPolicyShadow(validWire, &jwt.RegisteredClaims{}, nil, currentPolicy(), candidatePolicy())
		if !errors.Is(err, jwt.ErrTokenUnverifiable) {
			t.Fatalf("want ErrTokenUnverifiable for nil keyfunc, got %v", err)
		}
		if report != nil {
			t.Fatal("no policy verdict without keyfunc")
		}
	})
}

// TestShadow_ReportNeverContainsClaimValues ensures the synthesis report
// (both its String rendering and JSON form) carries categories and claim
// names only, never field values or the raw token.
func TestShadow_ReportNeverContainsClaimValues(t *testing.T) {
	secretIssuer := "issuer-secret-value-9f3a2b"
	secretAudience := "audience-secret-value-7c21d8"

	clock := newCountingClock(fixedNow)
	kf := &countingKeyFunc{key: testSigningKey}
	parser := newTestParser(clock)

	claims := jwt.MapClaims{
		"iss": secretIssuer,
		"aud": []string{secretAudience},
		// A valid future exp keeps the clock category quiet so this test
		// isolates value-free reporting for the constraint categories.
		"exp": float64(fixedNow.Add(time.Hour).Unix()),
	}
	wire := signToken(t, claims)

	policy := jwt.Policy{
		Name:              "current",
		Audiences:         []string{"expected-audience"},
		Issuer:            "expected-issuer",
		RequireExpiration: true,
	}
	// The candidate sets no constraints; a present, valid exp is still
	// clock-checked by the shared semantics (as in the library Validator),
	// and it passes.
	candidate := jwt.Policy{Name: "candidate"}
	_, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, policy, candidate)
	if err == nil {
		t.Fatal("current policy should reject")
	}
	if report == nil {
		t.Fatal("report required")
	}

	rendered := report.String()
	for _, secret := range []string{secretIssuer, secretAudience, wire} {
		if strings.Contains(rendered, secret) {
			t.Fatalf("String report leaks sensitive value %q", secret)
		}
	}
	// The categories actually hit must be rendered with their stable codes.
	for _, category := range []jwt.PolicyCategory{jwt.PolicyCategoryConstraint} {
		if !strings.Contains(rendered, string(category)) {
			t.Errorf("report rendering should expose category %q: %s", category, rendered)
		}
	}
	// The four metric category codes are part of the report contract.
	if got := []jwt.PolicyCategory{
		jwt.PolicyCategoryMissing,
		jwt.PolicyCategoryInvalidType,
		jwt.PolicyCategoryClock,
		jwt.PolicyCategoryConstraint,
	}; string(got[0]) != "missing_claim" || string(got[1]) != "invalid_claim_type" ||
		string(got[2]) != "clock_not_satisfied" || string(got[3]) != "constraint_mismatch" {
		t.Fatalf("unstable category codes: %v", got)
	}

	jsonReport, marshalErr := json.Marshal(report)
	if marshalErr != nil {
		t.Fatalf("marshal report: %v", marshalErr)
	}
	if bytes.Contains(jsonReport, []byte(secretIssuer)) || bytes.Contains(jsonReport, []byte(secretAudience)) || bytes.Contains(jsonReport, []byte(wire)) {
		t.Fatalf("JSON report leaks claim values or raw token: %s", jsonReport)
	}

	// The classification itself is constraint(iss,aud)=2 and nothing else.
	v := report.Current
	if v.ConstraintCount != 2 || v.ClockCount != 0 || v.MissingCount != 0 || v.InvalidTypeCount != 0 {
		t.Fatalf("unexpected counts: %s", v.String())
	}
	if report.Agreed {
		t.Fatal("strict current rejecting constraints vs unconstrained candidate accepting must disagree")
	}
	if !report.Candidate.Accepted {
		t.Fatalf("unconstrained candidate with valid exp should accept: %s", report.Candidate.String())
	}
}

// TestShadow_DoesNotWriteBackMapClaims verifies policy evaluation is a
// pure read: the caller's MapClaims map ends with exactly the decoded
// claims and gains no policy-normalized keys.
func TestShadow_DoesNotWriteBackMapClaims(t *testing.T) {
	expValue := float64(fixedNow.Add(time.Hour).Unix())
	signerClaims := jwt.MapClaims{
		"iss": "test.example",
		"aud": "desk",
		"exp": expValue,
	}
	wire := signToken(t, signerClaims)

	clock := newCountingClock(fixedNow)
	kf := &countingKeyFunc{key: testSigningKey}
	parser := newTestParser(clock)

	decodeClaims := jwt.MapClaims{}
	for request := 1; request <= 2; request++ {
		token, report, err := parser.ParseWithPolicyShadow(wire, decodeClaims, kf.keyFunc, currentPolicy(), candidatePolicy())
		if err != nil {
			t.Fatalf("request %d: %v", request, err)
		}
		if token == nil || !token.Valid || report == nil || !report.Current.Accepted {
			t.Fatalf("request %d: unexpected result token=%v report=%v", request, token, report)
		}

		want := jwt.MapClaims{
			"iss": "test.example",
			"aud": "desk",
			"exp": expValue,
		}
		if !reflect.DeepEqual(decodeClaims, want) {
			t.Fatalf("request %d: MapClaims written back or mutated: %#v want %#v", request, decodeClaims, want)
		}
		tokenMap, ok := token.Claims.(jwt.MapClaims)
		if !ok || !reflect.DeepEqual(tokenMap, want) {
			t.Fatalf("request %d: token claims mismatch: %#v", request, token.Claims)
		}
	}
	if kf.Calls() != 2 || clock.Calls() != 2 {
		t.Errorf("two requests: key=%d clock=%d want 2/2", kf.Calls(), clock.Calls())
	}
}
