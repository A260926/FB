package jwt_test

import (
	"bytes"
	"fmt"
	"reflect"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/golang-jwt/jwt/v5"
)

// fixedClock is a deterministic clock shared by every policy in a request.
type fixedClock struct {
	now   time.Time
	reads int64
}

func (c *fixedClock) timeFunc() time.Time {
	atomic.AddInt64(&c.reads, 1)
	return c.now
}

// countingMethod wraps a real signing method so tests can prove signature
// verification runs exactly once per request.
type countingMethod struct {
	inner       jwt.SigningMethod
	alg         string
	verifyCalls *int64
}

func (m *countingMethod) Verify(signingString string, signature []byte, key any) error {
	atomic.AddInt64(m.verifyCalls, 1)
	return m.inner.Verify(signingString, signature, key)
}

func (m *countingMethod) Sign(signingString string, key any) ([]byte, error) {
	return m.inner.Sign(signingString, key)
}

func (m *countingMethod) Alg() string { return m.alg }

type shadowEnv struct {
	key        []byte
	method     *countingMethod
	clock      *fixedClock
	keyLookups int64
}

func newShadowEnv(t *testing.T) *shadowEnv {
	t.Helper()
	env := &shadowEnv{
		key:   bytes.Repeat([]byte{7}, 32),
		clock: &fixedClock{now: time.Unix(1700000000, 0)},
	}
	env.method = &countingMethod{
		inner:       jwt.SigningMethodHS256,
		alg:         "HS256-SHADOW-TEST",
		verifyCalls: new(int64),
	}
	jwt.RegisterSigningMethod(env.method.alg, func() jwt.SigningMethod { return env.method })
	return env
}

func (e *shadowEnv) keyFunc() jwt.Keyfunc {
	return func(*jwt.Token) (any, error) {
		atomic.AddInt64(&e.keyLookups, 1)
		return e.key, nil
	}
}

func (e *shadowEnv) newParser() *jwt.Parser {
	return jwt.NewParser(jwt.WithValidMethods([]string{e.method.alg}))
}

func (e *shadowEnv) sign(t *testing.T, claims jwt.Claims) string {
	t.Helper()
	wire, err := jwt.NewWithClaims(e.method, claims).SignedString(e.key)
	if err != nil {
		t.Fatalf("signing token: %v", err)
	}
	return wire
}

func (e *shadowEnv) baseConfig(current, candidate jwt.ClaimPolicy) jwt.ShadowPolicyConfig {
	return jwt.ShadowPolicyConfig{
		Current:       current,
		CurrentName:   "current",
		Candidate:     candidate,
		CandidateName: "candidate",
		TimeFunc:      e.clock.timeFunc,
	}
}

func registeredClaims(now time.Time, iss string, aud jwt.ClaimStrings, exp *jwt.NumericDate) jwt.RegisteredClaims {
	return jwt.RegisteredClaims{Issuer: iss, Audience: aud, ExpiresAt: exp}
}

// A single valid signature accepted by both policies, for both claims types.
func TestShadowBothPoliciesAccept(t *testing.T) {
	env := newShadowEnv(t)
	wire := env.sign(t, registeredClaims(env.clock.now, "test.example",
		jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))))

	policy := jwt.ClaimPolicy{
		Audience:          []string{"desk"},
		Issuer:            "test.example",
		RequireExpiration: true,
		Leeway:            time.Second,
	}

	for _, claims := range []jwt.Claims{&jwt.RegisteredClaims{}, jwt.MapClaims{}} {
		token, report, err := env.newParser().ParseWithClaimsShadowed(
			wire, claims, env.keyFunc(), env.baseConfig(policy, policy))
		if err != nil {
			t.Fatalf("expected acceptance, got error %v", err)
		}
		if !token.Valid {
			t.Fatalf("token must be marked valid")
		}
		if report == nil || !report.Current.Accepted() || !report.Candidate.Accepted() {
			t.Fatalf("expected both verdicts to accept, got %+v", report)
		}
		if report.Current.Name != "current" || report.Candidate.Name != "candidate" {
			t.Fatalf("verdict names not preserved: %+v", report)
		}
	}
}

// Swapping the policies must swap the verdicts; the enforcing side's
// rejection fails the request while the shadow side's rejection only lands
// in the report.
func TestShadowPolicySidesSwapped(t *testing.T) {
	env := newShadowEnv(t)
	wire := env.sign(t, registeredClaims(env.clock.now, "test.example",
		jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))))

	strict := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	otherIssuer := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "other.example", RequireExpiration: true}

	// Current accepts, candidate rejects: parsing succeeds, report records
	// the candidate's constraint rejection.
	token, report, err := env.newParser().ParseWithClaimsShadowed(
		wire, &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(strict, otherIssuer))
	if err != nil {
		t.Fatalf("candidate rejection must not fail parsing, got %v", err)
	}
	if !token.Valid {
		t.Fatalf("token stays valid when only the candidate rejects")
	}
	if report.Current.Decision != jwt.PolicyAccept || report.Candidate.Decision != jwt.PolicyRejectConstraint {
		t.Fatalf("expected accept/constraint, got %s/%s", report.Current.Decision, report.Candidate.Decision)
	}

	// Swap: current rejects, candidate accepts. The call must fail and the
	// token must not be usable as a valid one.
	token, report, err = env.newParser().ParseWithClaimsShadowed(
		wire, &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(otherIssuer, strict))
	if err == nil {
		t.Fatalf("current policy rejection must return an error")
	}
	if token != nil && token.Valid {
		t.Fatalf("rejected token must not be marked valid")
	}
	if report == nil {
		t.Fatalf("a verified token still rejected by policy must carry a report")
	}
	if report.Current.Decision != jwt.PolicyRejectConstraint || report.Candidate.Decision != jwt.PolicyAccept {
		t.Fatalf("expected constraint/accept, got %s/%s", report.Current.Decision, report.Candidate.Decision)
	}
}

// Expiration boundary behavior with the fixed clock and leeway.
func TestShadowExpirationBoundaries(t *testing.T) {
	env := newShadowEnv(t)
	now := env.clock.now

	cases := []struct {
		name   string
		exp    time.Time
		leeway time.Duration
		want   jwt.PolicyDecision
	}{
		{"expires one second in the future", now.Add(time.Second), 0, jwt.PolicyAccept},
		{"expires exactly at the clock reading", now, 0, jwt.PolicyRejectClock},
		{"expired one second without leeway", now.Add(-time.Second), 0, jwt.PolicyRejectClock},
		{"expired one second covered by a larger leeway", now.Add(-time.Second), 2 * time.Second, jwt.PolicyAccept},
		{"boundary expiry covered by leeway", now, time.Second, jwt.PolicyAccept},
		{"insufficient leeway stays expired", now.Add(-2 * time.Second), time.Second, jwt.PolicyRejectClock},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			wire := env.sign(t, registeredClaims(now, "test.example",
				jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(tc.exp)))
			policy := jwt.ClaimPolicy{
				Audience:          []string{"desk"},
				Issuer:            "test.example",
				RequireExpiration: true,
				Leeway:            tc.leeway,
			}
			_, report, err := env.newParser().ParseWithClaimsShadowed(
				wire, &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(policy, policy))

			if tc.want == jwt.PolicyAccept {
				if err != nil {
					t.Fatalf("expected accept, got %v", err)
				}
			} else if err == nil {
				t.Fatalf("expected rejection error")
			}
			if report.Current.Decision != tc.want || report.Candidate.Decision != tc.want {
				t.Fatalf("expected %s on both sides, got %s/%s",
					tc.want, report.Current.Decision, report.Candidate.Decision)
			}
		})
	}
}

// The four rejection families must be counted separately. Missing, clock
// and constraint failures are exercised against both claims
// representations; type failures can only reach policy evaluation through
// MapClaims, because RegisteredClaims rejects wrong JSON types while
// decoding the token, before any policy runs.
func TestShadowRejectionCategories(t *testing.T) {
	env := newShadowEnv(t)
	now := env.clock.now

	base := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}

	sharedCases := []struct {
		name   string
		claims jwt.Claims
		want   jwt.PolicyDecision
	}{
		{
			"missing expiration",
			registeredClaims(now, "test.example", jwt.ClaimStrings{"desk"}, nil),
			jwt.PolicyRejectMissing,
		},
		{
			"missing audience",
			registeredClaims(now, "test.example", nil, jwt.NewNumericDate(now.Add(time.Hour))),
			jwt.PolicyRejectMissing,
		},
		{
			"missing issuer",
			registeredClaims(now, "", jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(now.Add(time.Hour))),
			jwt.PolicyRejectMissing,
		},
		{
			"expired clock failure",
			registeredClaims(now, "test.example", jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(now.Add(-time.Hour))),
			jwt.PolicyRejectClock,
		},
		{
			"audience constraint mismatch",
			registeredClaims(now, "test.example", jwt.ClaimStrings{"kiosk"}, jwt.NewNumericDate(now.Add(time.Hour))),
			jwt.PolicyRejectConstraint,
		},
		{
			"issuer constraint mismatch",
			registeredClaims(now, "other.example", jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(now.Add(time.Hour))),
			jwt.PolicyRejectConstraint,
		},
	}

	for _, tc := range sharedCases {
		t.Run(tc.name, func(t *testing.T) {
			wire := env.sign(t, tc.claims)

			// Parse once as each supported claims representation; both must
			// classify the failure the same way.
			for _, target := range []jwt.Claims{&jwt.RegisteredClaims{}, jwt.MapClaims{}} {
				_, report, err := env.newParser().ParseWithClaimsShadowed(
					wire, target, env.keyFunc(), env.baseConfig(base, base))
				if err == nil {
					t.Fatalf("expected rejection error for %s", tc.name)
				}
				if report == nil {
					t.Fatalf("verified token must still carry a report for %s", tc.name)
				}
				if report.Current.Decision != tc.want || report.Candidate.Decision != tc.want {
					t.Fatalf("expected %s on both sides, got %s/%s",
						tc.want, report.Current.Decision, report.Candidate.Decision)
				}
			}
		})
	}

	typeCases := []struct {
		name   string
		claims jwt.MapClaims
	}{
		{
			"map claims wrong expiration type",
			jwt.MapClaims{"iss": "test.example", "aud": "desk", "exp": "not-a-date"},
		},
		{
			"map claims wrong audience type",
			jwt.MapClaims{"iss": "test.example", "aud": 123, "exp": float64(now.Add(time.Hour).Unix())},
		},
		{
			"map claims wrong issuer type",
			jwt.MapClaims{"iss": 7, "aud": "desk", "exp": float64(now.Add(time.Hour).Unix())},
		},
	}

	for _, tc := range typeCases {
		t.Run(tc.name, func(t *testing.T) {
			wire := env.sign(t, tc.claims)
			_, report, err := env.newParser().ParseWithClaimsShadowed(
				wire, jwt.MapClaims{}, env.keyFunc(), env.baseConfig(base, base))
			if err == nil {
				t.Fatalf("expected rejection error for %s", tc.name)
			}
			if report == nil || report.Current.Decision != jwt.PolicyRejectType ||
				report.Candidate.Decision != jwt.PolicyRejectType {
				t.Fatalf("expected type rejection on both sides, got %+v", report)
			}
		})
	}
}

// Tokens whose claim values have JSON types incompatible with
// RegisteredClaims never reach policy evaluation through that
// representation: decoding fails first, so no policy verdict is produced.
// MapClaims decodes them and surfaces the type error during evaluation.
func TestShadowTypedClaimsDecodeFailureProducesNoReport(t *testing.T) {
	env := newShadowEnv(t)
	wire := env.sign(t, jwt.MapClaims{
		"iss": "test.example", "aud": "desk", "exp": "not-a-date",
	})

	token, report, err := env.newParser().ParseWithClaimsShadowed(
		wire, &jwt.RegisteredClaims{}, env.keyFunc(),
		env.baseConfig(jwt.ClaimPolicy{RequireExpiration: true}, jwt.ClaimPolicy{RequireExpiration: true}))
	if err == nil {
		t.Fatalf("incompatible JSON types must fail RegisteredClaims decoding")
	}
	if report != nil {
		t.Fatalf("decode failures must not produce a policy report")
	}
	if token != nil && token.Valid {
		t.Fatalf("undecodable token must not be valid")
	}
}

// Tokens built from either claims type must parse and judge identically
// through the other representation.
func TestShadowClaimsTypeInterop(t *testing.T) {
	env := newShadowEnv(t)
	now := env.clock.now
	exp := jwt.NewNumericDate(now.Add(time.Hour))

	structured := jwt.RegisteredClaims{Issuer: "test.example", Audience: jwt.ClaimStrings{"desk"}, ExpiresAt: exp}
	mapped := jwt.MapClaims{
		"iss": "test.example",
		"aud": jwt.ClaimStrings{"desk"},
		"exp": float64(now.Add(time.Hour).Unix()),
	}

	structuredWire := env.sign(t, structured)
	mappedWire := env.sign(t, mapped)

	policy := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}

	for _, wire := range []string{structuredWire, mappedWire} {
		var first, second jwt.PolicyDecision
		_, report, err := env.newParser().ParseWithClaimsShadowed(
			wire, &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(policy, policy))
		if err != nil {
			t.Fatalf("structured parse failed: %v", err)
		}
		first = report.Current.Decision

		_, report, err = env.newParser().ParseWithClaimsShadowed(
			wire, jwt.MapClaims{}, env.keyFunc(), env.baseConfig(policy, policy))
		if err != nil {
			t.Fatalf("map parse failed: %v", err)
		}
		second = report.Current.Decision

		if first != jwt.PolicyAccept || second != jwt.PolicyAccept {
			t.Fatalf("interop verdicts differ: %s vs %s", first, second)
		}
	}
}

// An untrustworthy signature (or malformed input) yields the legacy-style
// parse error and no policy verdict at all.
func TestShadowUnreliableSignatureProducesNoReport(t *testing.T) {
	env := newShadowEnv(t)
	wire := env.sign(t, registeredClaims(env.clock.now, "test.example",
		jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))))

	policy := jwt.ClaimPolicy{RequireExpiration: true}

	// Tampered signature: swap the final base64url character so decoding
	// still works but the signature bytes differ.
	last := wire[len(wire)-1]
	replacement := byte('A')
	if last == 'A' {
		replacement = 'B'
	}
	tampered := wire[:len(wire)-1] + string(replacement)
	token, report, err := env.newParser().ParseWithClaimsShadowed(
		tampered, &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(policy, policy))
	if err == nil {
		t.Fatalf("tampered token must fail verification")
	}
	if report != nil {
		t.Fatalf("no policy verdict allowed when the signature is unreliable")
	}
	if token != nil && token.Valid {
		t.Fatalf("unverified token must not be valid")
	}

	// Malformed input keeps the old parser's error behavior.
	_, report, err = env.newParser().ParseWithClaimsShadowed(
		"not-a-jwt", &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(policy, policy))
	if err == nil {
		t.Fatalf("malformed token must fail parsing")
	}
	if report != nil {
		t.Fatalf("malformed input must not produce a report")
	}
}

// One request means exactly one key lookup, one signature verification and
// one clock read, even though two policies are evaluated.
func TestShadowSinglePassOverSharedPath(t *testing.T) {
	env := newShadowEnv(t)
	wire := env.sign(t, registeredClaims(env.clock.now, "test.example",
		jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))))

	policy := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	_, _, err := env.newParser().ParseWithClaimsShadowed(
		wire, &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(policy, policy))
	if err != nil {
		t.Fatalf("parse failed: %v", err)
	}

	if got := atomic.LoadInt64(&env.keyLookups); got != 1 {
		t.Fatalf("key lookup ran %d times, want exactly 1", got)
	}
	if got := atomic.LoadInt64(env.method.verifyCalls); got != 1 {
		t.Fatalf("signature verification ran %d times, want exactly 1", got)
	}
	if got := atomic.LoadInt64(&env.clock.reads); got != 1 {
		t.Fatalf("clock read %d times, want exactly 1 shared read", got)
	}
}

// The same parser and policies must stay correct under concurrent use.
func TestShadowConcurrentUse(t *testing.T) {
	env := newShadowEnv(t)
	wire := env.sign(t, registeredClaims(env.clock.now, "test.example",
		jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))))

	policy := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	config := env.baseConfig(policy, policy)
	parser := env.newParser()

	const goroutines = 64
	const iterations = 200
	var wg sync.WaitGroup
	var failures int64

	for g := 0; g < goroutines; g++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for i := 0; i < iterations; i++ {
				token, report, err := parser.ParseWithClaimsShadowed(
					wire, &jwt.RegisteredClaims{}, env.keyFunc(), config)
				if err != nil || !token.Valid || report == nil ||
					!report.Current.Accepted() || !report.Candidate.Accepted() {
					atomic.AddInt64(&failures, 1)
				}
			}
		}()
	}
	wg.Wait()

	if failures != 0 {
		t.Fatalf("got %d failed concurrent parses", failures)
	}
	requests := int64(goroutines * iterations)
	if got := atomic.LoadInt64(&env.keyLookups); got != requests {
		t.Fatalf("key lookups = %d, want %d", got, requests)
	}
	if got := atomic.LoadInt64(env.method.verifyCalls); got != requests {
		t.Fatalf("verifications = %d, want %d", got, requests)
	}
	if got := atomic.LoadInt64(&env.clock.reads); got != requests {
		t.Fatalf("clock reads = %d, want %d", got, requests)
	}
}

// Reports carry classifications only: no raw token and no claim values.
func TestShadowReportExcludesSensitiveData(t *testing.T) {
	env := newShadowEnv(t)
	const secretIssuer = "secret-issuer-value-42"
	const secretAudience = "secret-audience-value-99"
	wire := env.sign(t, registeredClaims(env.clock.now, secretIssuer,
		jwt.ClaimStrings{secretAudience}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))))

	current := jwt.ClaimPolicy{Audience: []string{secretAudience}, Issuer: secretIssuer, RequireExpiration: true}
	candidate := jwt.ClaimPolicy{Audience: []string{"different-audience"}, Issuer: secretIssuer, RequireExpiration: true}

	_, report, err := env.newParser().ParseWithClaimsShadowed(
		wire, &jwt.RegisteredClaims{}, env.keyFunc(), env.baseConfig(current, candidate))
	if err != nil {
		t.Fatalf("current policy should accept: %v", err)
	}

	rendered := fmt.Sprintf("%+v", report) + " " + report.Current.Decision.String() + " " + report.Candidate.Decision.String()
	for _, leak := range []string{wire, secretIssuer, secretAudience} {
		if strings.Contains(rendered, leak) {
			t.Fatalf("report leaks sensitive material %q: %s", leak, rendered)
		}
	}
	if report.Candidate.Decision != jwt.PolicyRejectConstraint {
		t.Fatalf("candidate should record a constraint rejection")
	}
}

// The shadow path must not write back to the supplied configuration or
// mutate the parsed MapClaims.
func TestShadowDoesNotMutateInputs(t *testing.T) {
	env := newShadowEnv(t)
	wire := env.sign(t, registeredClaims(env.clock.now, "test.example",
		jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))))

	policy := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	config := env.baseConfig(policy, policy)
	configSnapshot := config

	claims := jwt.MapClaims{}
	_, _, err := env.newParser().ParseWithClaimsShadowed(wire, claims, env.keyFunc(), config)
	if err != nil {
		t.Fatalf("parse failed: %v", err)
	}

	if !reflect.DeepEqual(config.Current, configSnapshot.Current) ||
		!reflect.DeepEqual(config.Candidate, configSnapshot.Candidate) ||
		config.CurrentName != configSnapshot.CurrentName || config.CandidateName != configSnapshot.CandidateName {
		t.Fatalf("configuration was mutated: before %+v after %+v", configSnapshot, config)
	}

	want := map[string]any{"iss": "test.example", "aud": []string{"desk"}, "exp": float64(env.clock.now.Add(time.Hour).Unix())}
	if len(claims) != len(want) {
		t.Fatalf("MapClaims changed size: got %d keys, want %d", len(claims), len(want))
	}
	for key, wantVal := range want {
		gotVal, ok := claims[key]
		if !ok {
			t.Fatalf("claim %q missing after parse", key)
		}
		if fmt.Sprint(gotVal) != fmt.Sprint(wantVal) {
			t.Fatalf("claim %q altered: got %v, want %v", key, gotVal, wantVal)
		}
	}
}

// customValidatingClaims embeds RegisteredClaims and adds an application
// Validate method, which the shadow evaluation must never invoke.
type customValidatingClaims struct {
	jwt.RegisteredClaims
	validateRan *bool `json:"-"`
}

func (c customValidatingClaims) Validate() error {
	*c.validateRan = true
	return nil
}

func TestShadowSkipsApplicationValidate(t *testing.T) {
	env := newShadowEnv(t)
	validateRan := false
	wire := env.sign(t, customValidatingClaims{
		RegisteredClaims: registeredClaims(env.clock.now, "test.example",
			jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(env.clock.now.Add(time.Hour))),
		validateRan: &validateRan,
	})

	policy := jwt.ClaimPolicy{Audience: []string{"desk"}, Issuer: "test.example", RequireExpiration: true}
	target := customValidatingClaims{validateRan: &validateRan}
	token, _, err := env.newParser().ParseWithClaimsShadowed(
		wire, &target, env.keyFunc(), env.baseConfig(policy, policy))
	if err != nil || !token.Valid {
		t.Fatalf("shadow parse should succeed, got err=%v valid=%v", err, token != nil && token.Valid)
	}
	if validateRan {
		t.Fatalf("application-defined Validate must not be executed")
	}
}

// The legacy entry point keeps working unchanged after the parser refactor.
func TestLegacyParseStillWorks(t *testing.T) {
	env := newShadowEnv(t)
	now := env.clock.now
	wire := env.sign(t, registeredClaims(now, "test.example",
		jwt.ClaimStrings{"desk"}, jwt.NewNumericDate(now.Add(time.Hour))))

	parser := jwt.NewParser(
		jwt.WithValidMethods([]string{env.method.alg}),
		jwt.WithAudience("desk"),
		jwt.WithIssuer("test.example"),
		jwt.WithExpirationRequired(),
		jwt.WithTimeFunc(func() time.Time { return now }),
	)
	token, err := parser.ParseWithClaims(wire, &jwt.RegisteredClaims{}, env.keyFunc())
	if err != nil || !token.Valid {
		t.Fatalf("legacy parse failed: err=%v", err)
	}
	if got := atomic.LoadInt64(&env.keyLookups); got != 1 {
		t.Fatalf("legacy key lookup ran %d times, want 1", got)
	}
	if got := atomic.LoadInt64(env.method.verifyCalls); got != 1 {
		t.Fatalf("legacy verification ran %d times, want 1", got)
	}
}
