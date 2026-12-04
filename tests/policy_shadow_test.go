package tests

import (
	"errors"
	"fmt"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/golang-jwt/jwt/v5"
)

// TestShadow_BothPoliciesAcceptSameSignature is the headline observation:
// one locally signed, valid session is parsed and verified exactly once,
// and the same verified claims are judged by both the current and the
// candidate policy, both accepting.
func TestShadow_BothPoliciesAcceptSameSignature(t *testing.T) {
	clock := newCountingClock(fixedNow)
	kf := &countingKeyFunc{key: testSigningKey}
	parser := newTestParser(clock)

	wire := signToken(t, baseRegisteredClaims(fixedNow))

	token, report, err := parser.ParseWithPolicyShadow(
		wire,
		&jwt.RegisteredClaims{},
		kf.keyFunc,
		currentPolicy(),
		candidatePolicy(),
	)
	if err != nil {
		t.Fatalf("expected both policies to accept, got error: %v", err)
	}
	if token == nil || !token.Valid {
		t.Fatalf("current policy accepted: expected a valid token, got token=%v valid=%v", token, token != nil && token.Valid)
	}

	parsed, ok := token.Claims.(*jwt.RegisteredClaims)
	if !ok {
		t.Fatalf("expected *jwt.RegisteredClaims from the shared decode, got %T", token.Claims)
	}
	if parsed.Issuer != "test.example" || len(parsed.Audience) != 1 || parsed.Audience[0] != "desk" || parsed.ExpiresAt == nil {
		t.Fatalf("verified claims were not carried through to the token: %+v", parsed)
	}

	if report == nil {
		t.Fatal("expected a shadow report")
	}
	if !report.Current.Accepted || !report.Candidate.Accepted || !report.Agreed {
		t.Fatalf("expected both verdicts accepted and agreement, report=%s", report.String())
	}
	if report.Current.TotalFindings() != 0 || report.Candidate.TotalFindings() != 0 {
		t.Fatalf("expected zero findings, current=%s candidate=%s", report.Current.String(), report.Candidate.String())
	}

	// The two policy checks must not duplicate infrastructure work.
	if got := kf.Calls(); got != 1 {
		t.Errorf("key lookup ran %d times, want exactly 1", got)
	}
	if got := clock.Calls(); got != 1 {
		t.Errorf("clock read %d times, want exactly 1", got)
	}

	// The synthesis must not echo claim values.
	rendered := report.String()
	if strings.Contains(rendered, "test.example") || strings.Contains(rendered, "desk") {
		t.Errorf("report rendering leaks claim values: %s", rendered)
	}
}

// TestShadow_SingleProductionPassPerRequest uses an instrumented signing
// method to prove that a single dual-policy request performs exactly one
// key lookup, one signature verification and one clock read — even when the
// two policies reach different decisions.
func TestShadow_SingleProductionPassPerRequest(t *testing.T) {
	verifyCalls.Store(0)

	clock := newCountingClock(fixedNow)
	kf := &countingKeyFunc{key: testSigningKey}
	parser := jwt.NewParser(
		jwt.WithValidMethods([]string{countingAlg}),
		jwt.WithTimeFunc(clock.Now),
	)

	claims := baseRegisteredClaims(fixedNow)
	wire := signCountedToken(t, &claims)

	// Current accepts (desk/test.example/exp required); candidate rejects
	// on the audience constraint.
	current := currentPolicy()
	candidate := jwt.Policy{Name: "candidate", Audiences: []string{"other-audience"}, Issuer: "test.example", RequireExpiration: true}

	token, report, err := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, current, candidate)
	if err != nil {
		t.Fatalf("current policy should accept, got error: %v", err)
	}
	if token == nil || !token.Valid {
		t.Fatal("expected the current-accepted token to be published as valid")
	}
	if report == nil || !report.Current.Accepted || report.Candidate.Accepted {
		t.Fatalf("unexpected verdicts: %v", report)
	}
	if report.Candidate.ConstraintCount != 1 || report.Candidate.Findings[0].Category != jwt.PolicyCategoryConstraint {
		t.Fatalf("expected one audience constraint finding on candidate, got %s", report.Candidate.String())
	}

	if got := kf.Calls(); got != 1 {
		t.Errorf("key callback count = %d, want 1", got)
	}
	if got := verifyCalls.Load(); got != 1 {
		t.Errorf("signature Verify count = %d, want 1", got)
	}
	if got := clock.Calls(); got != 1 {
		t.Errorf("clock read count = %d, want 1", got)
	}
}

// TestShadow_PolicyRolesSwap exchanges the current and candidate policies
// over the same valid signature. The online outcome must follow the
// current position: the rejecting side withholds the token and returns an
// error, while the other side's verdict is only recorded.
func TestShadow_PolicyRolesSwap(t *testing.T) {
	wire := signToken(t, baseRegisteredClaims(fixedNow))

	deskPolicy := jwt.Policy{Name: "desk-policy", Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	otherAudPolicy := jwt.Policy{Name: "other-aud-policy", Audiences: []string{"other"}, Issuer: "test.example", RequireExpiration: true}
	correctIssPolicy := jwt.Policy{Name: "correct-iss", Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	otherIssPolicy := jwt.Policy{Name: "other-iss", Audiences: []string{"desk"}, Issuer: "other.example", RequireExpiration: true}

	t.Run("audience swap", func(t *testing.T) {
		// Order 1: desk policy is current -> accept; other-aud candidate rejects.
		clock1 := newCountingClock(fixedNow)
		kf1 := &countingKeyFunc{key: testSigningKey}
		parser1 := newTestParser(clock1)

		token, report, err := parser1.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf1.keyFunc, deskPolicy, otherAudPolicy)
		if err != nil {
			t.Fatalf("desk current should accept: %v", err)
		}
		if token == nil || !token.Valid {
			t.Fatal("accepted current must publish a valid token")
		}
		if report.Current.Name != "desk-policy" || !report.Current.Accepted {
			t.Fatalf("current verdict wrong: %s", report.Current.String())
		}
		if report.Candidate.Name != "other-aud-policy" || report.Candidate.Accepted || report.Candidate.ConstraintCount != 1 {
			t.Fatalf("candidate verdict wrong: %s", report.Candidate.String())
		}
		if report.Agreed {
			t.Fatal("policies disagree but report says agreed")
		}

		// Order 2: swap positions -> other-aud is current and rejects.
		clock2 := newCountingClock(fixedNow)
		kf2 := &countingKeyFunc{key: testSigningKey}
		parser2 := newTestParser(clock2)

		token2, report2, err2 := parser2.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf2.keyFunc, otherAudPolicy, deskPolicy)
		if err2 == nil {
			t.Fatal("rejecting current must return an error")
		}
		if !errors.Is(err2, jwt.ErrPolicyRejected) || !errors.Is(err2, jwt.ErrTokenInvalidAudience) {
			t.Fatalf("error must wrap ErrPolicyRejected and ErrTokenInvalidAudience, got %v", err2)
		}
		if token2 != nil {
			t.Fatal("current rejection must not publish any Token")
		}
		if report2 == nil {
			t.Fatal("report must still be produced when current rejects")
		}
		if report2.Current.Accepted || report2.Current.ConstraintCount != 1 || report2.Current.Findings[0].Claim != "aud" {
			t.Fatalf("swapped current verdict wrong: %s", report2.Current.String())
		}
		if !report2.Candidate.Accepted || report2.Candidate.Name != "desk-policy" {
			t.Fatalf("swapped candidate verdict wrong: %s", report2.Candidate.String())
		}
		if kf2.Calls() != 1 || clock2.Calls() != 1 {
			t.Errorf("infra counts after swap: key=%d clock=%d want 1/1", kf2.Calls(), clock2.Calls())
		}
	})

	t.Run("issuer swap", func(t *testing.T) {
		clock := newCountingClock(fixedNow)
		kf := &countingKeyFunc{key: testSigningKey}
		parser := newTestParser(clock)

		// correct issuer is current -> accept; wrong issuer candidate rejects.
		token, report, err := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, correctIssPolicy, otherIssPolicy)
		if err != nil || token == nil || !token.Valid {
			t.Fatalf("correct-iss current should accept: err=%v token=%v", err, token)
		}
		if !report.Candidate.Rejected() || report.Candidate.ConstraintCount != 1 || report.Candidate.Findings[0].Claim != "iss" {
			t.Fatalf("candidate issuer classification wrong: %s", report.Candidate.String())
		}

		// Swap: wrong issuer becomes current -> hard rejection.
		token2, report2, err2 := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, otherIssPolicy, correctIssPolicy)
		if err2 == nil || !errors.Is(err2, jwt.ErrTokenInvalidIssuer) || token2 != nil {
			t.Fatalf("swapped issuer current should reject with ErrTokenInvalidIssuer and no token: err=%v token=%v", err2, token2)
		}
		if report2.Current.ConstraintCount != 1 || report2.Current.Findings[0].Category != jwt.PolicyCategoryConstraint {
			t.Fatalf("swapped current issuer finding wrong: %s", report2.Current.String())
		}
		if !report2.Candidate.Accepted {
			t.Fatalf("correct issuer candidate should accept after swap: %s", report2.Candidate.String())
		}
		// The shared parser/clock is used across two requests here: each
		// request reads the clock once.
		if got := clock.Calls(); got != 2 {
			t.Errorf("clock reads across two requests = %d, want 2", got)
		}
		if got := kf.Calls(); got != 2 {
			t.Errorf("key lookups across two requests = %d, want 2", got)
		}
	})
}

// TestShadow_IndependentLeewaysSameClock proves the two policies own their
// own tolerance while sharing one clock read: a token 20s past exp is
// rejected by a 10s-leeway current policy but accepted by a 30s-leeway
// candidate in the same request.
func TestShadow_IndependentLeewaysSameClock(t *testing.T) {
	clock := newCountingClock(fixedNow)
	kf := &countingKeyFunc{key: testSigningKey}
	parser := newTestParser(clock)

	claims := baseRegisteredClaims(fixedNow)
	claims.ExpiresAt = jwt.NewNumericDate(fixedNow.Add(-20 * time.Second))
	wire := signToken(t, &claims)

	current := jwt.Policy{Name: "current", RequireExpiration: true, Leeway: 10 * time.Second}
	candidate := jwt.Policy{Name: "candidate", RequireExpiration: true, Leeway: 30 * time.Second}

	token, report, err := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, current, candidate)
	if err == nil {
		t.Fatal("current with insufficient leeway must reject")
	}
	if !errors.Is(err, jwt.ErrTokenExpired) || !errors.Is(err, jwt.ErrPolicyRejected) {
		t.Fatalf("expected wrapped expiration error, got %v", err)
	}
	if token != nil {
		t.Fatal("rejected current must not return a token")
	}
	if report.Current.ClockCount != 1 || report.Current.Accepted {
		t.Fatalf("current should have one clock finding: %s", report.Current.String())
	}
	if !report.Candidate.Accepted || report.Candidate.ClockCount != 0 {
		t.Fatalf("candidate with larger leeway should accept: %s", report.Candidate.String())
	}
	if report.Agreed {
		t.Fatal("leeway difference must produce disagreement")
	}
	if clock.Calls() != 1 {
		t.Errorf("shared clock read %d times, want 1", clock.Calls())
	}
}

// TestShadow_ExpiryBoundaries table-drives the exp/leeway comparison at the
// exact boundaries using a fixed clock and whole-second timestamps.
func TestShadow_ExpiryBoundaries(t *testing.T) {
	cases := []struct {
		name         string
		hasExp       bool
		expOffset    time.Duration // exp = fixedNow + expOffset when hasExp
		requireExp   bool
		leeway       time.Duration
		wantAccept   bool
		wantCategory jwt.PolicyCategory
	}{
		{name: "exp one second ahead accepts", hasExp: true, expOffset: +time.Second, requireExp: true, wantAccept: true},
		{name: "exact exp instant rejects", hasExp: true, expOffset: 0, requireExp: true, wantAccept: false, wantCategory: jwt.PolicyCategoryClock},
		{name: "leeway boundary equality rejects", hasExp: true, expOffset: -30 * time.Second, requireExp: true, leeway: 30 * time.Second, wantAccept: false, wantCategory: jwt.PolicyCategoryClock},
		{name: "leeway one second beyond boundary accepts", hasExp: true, expOffset: -30 * time.Second, requireExp: true, leeway: 31 * time.Second, wantAccept: true},
		{name: "leeway shorter than age rejects", hasExp: true, expOffset: -31 * time.Second, requireExp: true, leeway: 30 * time.Second, wantAccept: false, wantCategory: jwt.PolicyCategoryClock},
		{name: "missing exp required rejects", hasExp: false, requireExp: true, wantAccept: false, wantCategory: jwt.PolicyCategoryMissing},
		{name: "missing exp optional accepts", hasExp: false, requireExp: false, wantAccept: true},
	}

	for _, tc := range cases {
		t.Run("RegisteredClaims/"+tc.name, func(t *testing.T) {
			clock := newCountingClock(fixedNow)
			kf := &countingKeyFunc{key: testSigningKey}
			parser := newTestParser(clock)

			rc := baseRegisteredClaims(fixedNow)
			if tc.hasExp {
				rc.ExpiresAt = jwt.NewNumericDate(fixedNow.Add(tc.expOffset))
			} else {
				rc.ExpiresAt = nil
			}
			wire := signToken(t, &rc)

			policy := jwt.Policy{
				Name:              "boundary-current",
				Audiences:         []string{"desk"},
				Issuer:            "test.example",
				RequireExpiration: tc.requireExp,
				Leeway:            tc.leeway,
			}
			// The candidate evaluates the identical boundary configuration
			// against the same single clock read, so its verdict must mirror
			// the current side exactly.
			candidate := policy
			candidate.Name = "boundary-candidate"

			token, report, err := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, policy, candidate)
			if tc.wantAccept {
				if err != nil {
					t.Fatalf("want accept, got error: %v", err)
				}
				if token == nil || !token.Valid {
					t.Fatal("accepted boundary case must return a valid token")
				}
				if !report.Current.Accepted {
					t.Fatalf("current rejected unexpectedly: %s", report.Current.String())
				}
				if !report.Candidate.Accepted || !report.Agreed {
					t.Fatalf("identical boundary policy must agree: %s", report.String())
				}
			} else {
				if err == nil {
					t.Fatal("want rejection error, got nil")
				}
				if !errors.Is(err, jwt.ErrPolicyRejected) {
					t.Fatalf("want ErrPolicyRejected, got %v", err)
				}
				if token != nil {
					t.Fatal("rejected boundary case must return nil token")
				}
				if got := report.Current.Count(tc.wantCategory); got != 1 {
					t.Fatalf("want exactly 1 %s finding, verdict=%s", tc.wantCategory, report.Current.String())
				}
				if report.Candidate.Count(tc.wantCategory) != 1 || report.Candidate.Accepted {
					t.Fatalf("candidate must mirror current boundary classification: %s", report.Candidate.String())
				}
				if !report.Agreed {
					t.Fatal("identical policies both rejecting must report agreement")
				}
			}
			if clock.Calls() != 1 {
				t.Errorf("clock calls=%d want 1", clock.Calls())
			}
			if kf.Calls() != 1 {
				t.Errorf("key calls=%d want 1", kf.Calls())
			}
		})
	}

	// The same boundary semantics must hold for MapClaims, whose numeric
	// dates decode as float64.
	mapCases := []struct {
		name       string
		expUnix    float64
		leeway     time.Duration
		wantAccept bool
	}{
		{name: "map exact exp rejects", expUnix: float64(fixedNow.Unix()), wantAccept: false},
		{name: "map exp one second ahead accepts", expUnix: float64(fixedNow.Add(time.Second).Unix()), wantAccept: true},
		{name: "map leeway equality rejects", expUnix: float64(fixedNow.Add(-30 * time.Second).Unix()), leeway: 30 * time.Second, wantAccept: false},
		{name: "map leeway enough accepts", expUnix: float64(fixedNow.Add(-30 * time.Second).Unix()), leeway: 31 * time.Second, wantAccept: true},
	}
	for _, mc := range mapCases {
		t.Run("MapClaims/"+mc.name, func(t *testing.T) {
			clock := newCountingClock(fixedNow)
			kf := &countingKeyFunc{key: testSigningKey}
			parser := newTestParser(clock)

			claims := jwt.MapClaims{
				"iss": "test.example",
				"aud": "desk",
				"exp": mc.expUnix,
			}
			wire := signToken(t, claims)

			policy := jwt.Policy{Name: "map-boundary", Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true, Leeway: mc.leeway}
			token, report, err := parser.ParseWithPolicyShadow(wire, jwt.MapClaims{}, kf.keyFunc, policy, jwt.Policy{Name: "candidate"})
			if mc.wantAccept {
				if err != nil || token == nil || !token.Valid {
					t.Fatalf("want accept, err=%v token=%v", err, token)
				}
				if !report.Current.Accepted {
					t.Fatalf("current rejected: %s", report.Current.String())
				}
			} else {
				if err == nil || !errors.Is(err, jwt.ErrTokenExpired) || token != nil {
					t.Fatalf("want expiration rejection with nil token, err=%v token=%v", err, token)
				}
				if report.Current.ClockCount != 1 {
					t.Fatalf("want one clock finding: %s", report.Current.String())
				}
			}
			if clock.Calls() != 1 || kf.Calls() != 1 {
				t.Errorf("infra counts clock=%d key=%d want 1/1", clock.Calls(), kf.Calls())
			}
		})
	}
}

// TestShadow_ClaimsTypesInterop runs equivalent claim sets through both
// library claim types — structured RegisteredClaims and map-backed
// MapClaims (with string and array audience forms) — and asserts normal
// interop: both policies accept and the verified values are readable.
func TestShadow_ClaimsTypesInterop(t *testing.T) {
	now := fixedNow
	expUnix := now.Add(time.Hour).Unix()

	type tc struct {
		name   string
		sign   jwt.Claims
		decode jwt.Claims
		check  func(t *testing.T, token *jwt.Token)
	}

	cases := []tc{
		{
			name:   "RegisteredClaims",
			sign:   baseRegisteredClaims(now),
			decode: &jwt.RegisteredClaims{},
			check: func(t *testing.T, token *jwt.Token) {
				rc, ok := token.Claims.(*jwt.RegisteredClaims)
				if !ok {
					t.Fatalf("claims type %T", token.Claims)
				}
				if rc.Issuer != "test.example" || len(rc.Audience) != 1 || rc.Audience[0] != "desk" || rc.ExpiresAt == nil {
					t.Fatalf("unexpected registered claims: %+v", rc)
				}
			},
		},
		{
			name: "MapClaims audience array",
			sign: jwt.MapClaims{
				"iss": "test.example",
				"aud": []string{"desk"},
				"exp": expUnix,
			},
			decode: jwt.MapClaims{},
			check: func(t *testing.T, token *jwt.Token) {
				mc, ok := token.Claims.(jwt.MapClaims)
				if !ok {
					t.Fatalf("claims type %T", token.Claims)
				}
				iss, err := mc.GetIssuer()
				if err != nil || iss != "test.example" {
					t.Fatalf("iss read=%q err=%v", iss, err)
				}
				aud, err := mc.GetAudience()
				if err != nil || len(aud) != 1 || aud[0] != "desk" {
					t.Fatalf("aud read=%v err=%v", aud, err)
				}
				exp, err := mc.GetExpirationTime()
				if err != nil || exp == nil || !exp.Equal(now.Add(time.Hour)) {
					t.Fatalf("exp read=%v err=%v", exp, err)
				}
			},
		},
		{
			name: "MapClaims audience single string",
			sign: jwt.MapClaims{
				"iss": "test.example",
				"aud": "desk",
				"exp": float64(expUnix),
			},
			decode: jwt.MapClaims{},
			check: func(t *testing.T, token *jwt.Token) {
				mc := token.Claims.(jwt.MapClaims)
				aud, err := mc.GetAudience()
				if err != nil || len(aud) != 1 || aud[0] != "desk" {
					t.Fatalf("single-string aud read=%v err=%v", aud, err)
				}
			},
		},
	}

	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			clock := newCountingClock(now)
			kf := &countingKeyFunc{key: testSigningKey}
			parser := newTestParser(clock)
			wire := signToken(t, c.sign)

			token, report, err := parser.ParseWithPolicyShadow(wire, c.decode, kf.keyFunc, currentPolicy(), candidatePolicy())
			if err != nil {
				t.Fatalf("interop parse failed: %v", err)
			}
			if token == nil || !token.Valid {
				t.Fatal("expected valid token")
			}
			if !report.Current.Accepted || !report.Candidate.Accepted || !report.Agreed {
				t.Fatalf("expected both policies to accept: %s", report.String())
			}
			if report.Current.TotalFindings() != 0 || report.Candidate.TotalFindings() != 0 {
				t.Fatalf("expected no findings: current=%s candidate=%s", report.Current.String(), report.Candidate.String())
			}
			c.check(t, token)
			if clock.Calls() != 1 || kf.Calls() != 1 {
				t.Errorf("infra counts clock=%d key=%d want 1/1", clock.Calls(), kf.Calls())
			}
		})
	}
}

// shadowCustomClaims is an application-style claims type embedding the
// library RegisteredClaims and implementing the custom Validate hook.
type shadowCustomClaims struct {
	jwt.RegisteredClaims
	Marker        string `json:"marker"`
	validateCalls *atomic.Int32
}

func (c *shadowCustomClaims) Validate() error {
	c.validateCalls.Add(1)
	return errors.New("application custom Validate must not run in shadow mode")
}

// TestShadow_DoesNotRunApplicationValidate proves the shadow entry only
// evaluates the library standard claims and never invokes a custom
// ClaimsValidator.Validate; the legacy Parser entry still does.
func TestShadow_DoesNotRunApplicationValidate(t *testing.T) {
	var validateCalls atomic.Int32
	clock := newCountingClock(fixedNow)
	kf := &countingKeyFunc{key: testSigningKey}
	parser := newTestParser(clock)

	signerClaims := &shadowCustomClaims{
		RegisteredClaims: baseRegisteredClaims(fixedNow),
		Marker:           "present",
	}
	wire := signToken(t, signerClaims)

	// Shadow path: custom Validate must stay untouched.
	parsedClaims := &shadowCustomClaims{validateCalls: &validateCalls}
	token, report, err := parser.ParseWithPolicyShadow(wire, parsedClaims, kf.keyFunc, currentPolicy(), candidatePolicy())
	if err != nil {
		t.Fatalf("shadow should succeed without custom validation: %v", err)
	}
	if token == nil || !token.Valid || report == nil || !report.Current.Accepted {
		t.Fatalf("unexpected shadow result token=%v report=%v", token, report)
	}
	if got := validateCalls.Load(); got != 0 {
		t.Fatalf("custom Validate ran %d times during shadow parse, want 0", got)
	}
	if strings.Contains(report.String(), "custom Validate") {
		t.Fatal("report must not surface custom validation errors")
	}
	if parsedClaims.Marker != "present" {
		t.Fatalf("custom payload field was not decoded: marker=%q", parsedClaims.Marker)
	}

	// Legacy entry still runs the application Validate hook (and therefore
	// rejects with ErrTokenInvalidClaims), guarding the shared-refactor
	// behavior of ParseWithClaims.
	legacyClaims := &shadowCustomClaims{validateCalls: &validateCalls}
	_, legacyErr := parser.ParseWithClaims(wire, legacyClaims, kf.keyFunc)
	if legacyErr == nil {
		t.Fatal("legacy ParseWithClaims should run custom Validate and fail")
	}
	if !errors.Is(legacyErr, jwt.ErrTokenInvalidClaims) {
		t.Fatalf("legacy error must wrap ErrTokenInvalidClaims, got %v", legacyErr)
	}
	if got := validateCalls.Load(); got != 1 {
		t.Fatalf("custom Validate calls after legacy parse = %d, want 1", got)
	}
}

// TestShadow_ConcurrentUse hammers one shared Parser from many goroutines
// with a mix of current-accept and current-reject requests. Every request
// must perform exactly one key lookup, one verification and one clock read,
// and all outcomes must match the policy roles.
func TestShadow_ConcurrentUse(t *testing.T) {
	verifyCalls.Store(0)

	clock := newCountingClock(fixedNow)
	kf := &countingKeyFunc{key: testSigningKey}
	parser := jwt.NewParser(
		jwt.WithValidMethods([]string{countingAlg}),
		jwt.WithTimeFunc(clock.Now),
	)

	goodClaims := baseRegisteredClaims(fixedNow)
	goodWire := signCountedToken(t, &goodClaims)

	expiredClaims := baseRegisteredClaims(fixedNow)
	expiredClaims.ExpiresAt = jwt.NewNumericDate(fixedNow.Add(-time.Hour))
	badWire := signCountedToken(t, &expiredClaims)

	const goroutines = 32
	const iterations = 25
	total := goroutines * iterations

	var wg sync.WaitGroup
	var mu sync.Mutex
	var failures []string
	var accepted atomic.Int64
	var rejected atomic.Int64

	for g := 0; g < goroutines; g++ {
		wg.Add(1)
		go func(g int) {
			defer wg.Done()
			for i := 0; i < iterations; i++ {
				bad := (g+i)%7 == 0
				wire := goodWire
				current := currentPolicy()
				candidate := candidatePolicy()
				if bad {
					wire = badWire
					// Current enforces exp with zero leeway and rejects the
					// token expired one hour ago; the candidate tolerates two
					// hours, so it accepts the same verified claims.
					current = jwt.Policy{Name: "current", Audiences: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
					candidate = jwt.Policy{Name: "candidate", Leeway: 2 * time.Hour}
				}

				token, report, err := parser.ParseWithPolicyShadow(wire, &jwt.RegisteredClaims{}, kf.keyFunc, current, candidate)

				mu.Lock()
				switch {
				case bad:
					if err == nil || !errors.Is(err, jwt.ErrPolicyRejected) || token != nil {
						failures = append(failures, fmt.Sprintf("bad g=%d i=%d: err=%v token=%v", g, i, err, token))
					} else if report == nil || report.Current.ClockCount != 1 || !report.Candidate.Accepted {
						failures = append(failures, fmt.Sprintf("bad g=%d i=%d: report=%v", g, i, report))
					} else {
						rejected.Add(1)
					}
				default:
					if err != nil || token == nil || !token.Valid || report == nil || !report.Current.Accepted || !report.Candidate.Accepted {
						failures = append(failures, fmt.Sprintf("good g=%d i=%d: err=%v token=%v report=%v", g, i, err, token, report))
					} else {
						accepted.Add(1)
					}
				}
				mu.Unlock()
			}
		}(g)
	}
	wg.Wait()

	if len(failures) > 0 {
		t.Fatalf("concurrent run produced %d failures, first: %s", len(failures), failures[0])
	}
	if accepted.Load()+rejected.Load() != int64(total) {
		t.Fatalf("accounting mismatch: accepted=%d rejected=%d total=%d", accepted.Load(), rejected.Load(), total)
	}
	if got := kf.Calls(); got != total {
		t.Errorf("key callbacks = %d, want %d (one per request)", got, total)
	}
	if got := clock.Calls(); got != total {
		t.Errorf("clock reads = %d, want %d (one per request)", got, total)
	}
	if got := verifyCalls.Load(); got != int64(total) {
		t.Errorf("signature verifications = %d, want %d (one per request)", got, total)
	}
}
