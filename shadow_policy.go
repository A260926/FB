package jwt

import (
	"errors"
	"time"
)

// PolicyDecision classifies the outcome of evaluating one claims policy
// against a verified token. It only describes why a policy accepted or
// rejected a token; it never carries claim values.
type PolicyDecision int

const (
	// PolicyAccept means the policy accepted the verified claims.
	PolicyAccept PolicyDecision = iota

	// PolicyRejectMissing means a claim required by the policy was absent.
	PolicyRejectMissing

	// PolicyRejectType means a present claim had a type the claims object
	// could not interpret.
	PolicyRejectType

	// PolicyRejectClock means the shared verification clock did not satisfy a
	// time-bound claim (expired or not yet valid).
	PolicyRejectClock

	// PolicyRejectConstraint means a present, well-typed claim violated the
	// policy's value constraints (audience or issuer).
	PolicyRejectConstraint
)

// String renders a stable, value-free label suitable for logs and the
// report handed to the security team.
func (d PolicyDecision) String() string {
	switch d {
	case PolicyAccept:
		return "accept"
	case PolicyRejectMissing:
		return "reject_missing_claim"
	case PolicyRejectType:
		return "reject_claim_type"
	case PolicyRejectClock:
		return "reject_clock"
	case PolicyRejectConstraint:
		return "reject_claim_constraint"
	default:
		return "unknown"
	}
}

// ClaimPolicy is an independent claims-validation policy used for shadow
// evaluation. Two policies can be configured with different audiences,
// issuers, expiration requirements and clock-skew tolerances, but both are
// always evaluated against the same clock reading for a given token.
//
// A ClaimPolicy is safe for concurrent use once configuration is finished:
// its fields are read during evaluation and never mutated by the parser.
type ClaimPolicy struct {
	// Audience requires the token's aud claim to contain one of these
	// values. An empty slice disables audience checking.
	Audience []string

	// Issuer requires the token's iss claim to equal this value. An empty
	// string disables issuer checking.
	Issuer string

	// RequireExpiration makes the exp claim mandatory.
	RequireExpiration bool

	// Leeway is the clock-skew tolerance applied to time-bound checks.
	Leeway time.Duration
}

// PolicyVerdict is the value-free outcome of evaluating one policy. It
// contains no claim values and no token material.
type PolicyVerdict struct {
	// Name is the policy name supplied when configuring the parser.
	Name string

	// Decision is the normalized classification of the outcome.
	Decision PolicyDecision
}

// Accepted reports whether the policy accepted the claims.
func (v PolicyVerdict) Accepted() bool {
	return v.Decision == PolicyAccept
}

// ShadowReport summarizes how the current (enforcing) and candidate
// (shadow) policies judged the same verified claims. It is safe to log or
// hand to the security team: it never contains claim values or the raw
// token.
type ShadowReport struct {
	// Current is the verdict of the enforcing policy. Its rejection also
	// surfaces as the Parse entry point's error.
	Current PolicyVerdict

	// Candidate is the verdict of the shadow policy, recorded for
	// observation only. A candidate rejection never fails parsing.
	Candidate PolicyVerdict
}

// ShadowPolicyConfig configures dual-policy evaluation on a [Parser]. The
// parser keeps the supplied values; it never writes back to them or to the
// parsed claims. Both policies share a single clock read per token, taken
// from TimeFunc (or time.Now when nil).
type ShadowPolicyConfig struct {
	// Current is the enforcing policy. If it rejects, parsing fails.
	Current ClaimPolicy

	// CurrentName labels the enforcing policy in the report.
	CurrentName string

	// Candidate is the shadow policy, observed but never enforced.
	Candidate ClaimPolicy

	// CandidateName labels the shadow policy in the report.
	CandidateName string

	// TimeFunc supplies the single verification clock shared by both
	// policies. nil defaults to time.Now.
	TimeFunc func() time.Time
}

// ParseWithClaimsShadowed runs the unchanged production path — unverified
// parsing, signing-method restriction, key lookup and signature
// verification — exactly once, then evaluates the verified claims against
// two independent policies against a single shared clock reading.
//
// The current policy is enforcing: when it rejects, the returned token has
// Valid == false and the returned error is non-nil, so the result cannot be
// mistaken for a valid token. The candidate policy is observed only: its
// verdict is recorded in the report but never causes an error.
//
// No policy verdict is produced unless the signature is trustworthy. Parse
// errors keep the same shape as [Parser.ParseWithClaims]; reports contain
// classifications only, never claim values or raw token material. Only the
// library's [RegisteredClaims] and [MapClaims] types are evaluated;
// application-defined Validate methods are never invoked.
func (p *Parser) ParseWithClaimsShadowed(tokenString string, claims Claims, keyFunc Keyfunc, config ShadowPolicyConfig) (*Token, *ShadowReport, error) {
	token, _, err := p.parseAndVerify(tokenString, claims, keyFunc)
	if err != nil {
		// Signature (or parsing) is not trustworthy: produce no verdict.
		return token, nil, err
	}

	now := time.Now()
	if config.TimeFunc != nil {
		now = config.TimeFunc()
	}

	report := &ShadowReport{
		Current:   evaluateClaimPolicy(config.CurrentName, config.Current, claims, now),
		Candidate: evaluateClaimPolicy(config.CandidateName, config.Candidate, claims, now),
	}

	if !report.Current.Accepted() {
		// Keep the token invalid so callers cannot misuse it as accepted.
		token.Valid = false
		return token, report, newError("", ErrTokenInvalidClaims, errors.New(report.Current.Decision.String()))
	}

	token.Valid = true
	return token, report, nil
}

// evaluateClaimPolicy runs one policy against already-verified claims using
// the supplied clock. It deliberately mirrors the checks performed by
// [Validator] for exp, aud and iss, but classifies every failure into a
// value-free category and never calls application-defined Validate methods.
func evaluateClaimPolicy(name string, policy ClaimPolicy, claims Claims, now time.Time) PolicyVerdict {
	verdict := PolicyVerdict{Name: name, Decision: PolicyAccept}

	// Expiration: required-missing, type errors and clock failures are
	// reported separately so they can be counted independently.
	exp, err := claims.GetExpirationTime()
	if err != nil {
		verdict.Decision = PolicyRejectType
		return verdict
	}
	if exp == nil {
		if policy.RequireExpiration {
			verdict.Decision = PolicyRejectMissing
			return verdict
		}
	} else if !now.Before(exp.Time.Add(policy.Leeway)) {
		verdict.Decision = PolicyRejectClock
		return verdict
	}

	// Audience: only checked when the policy expects one. A missing or
	// empty aud claim is a missing-claim rejection; a value mismatch is a
	// constraint rejection.
	if len(policy.Audience) > 0 {
		aud, err := claims.GetAudience()
		if err != nil {
			verdict.Decision = PolicyRejectType
			return verdict
		}
		if len(aud) == 0 || len(aud) == 1 && aud[0] == "" {
			verdict.Decision = PolicyRejectMissing
			return verdict
		}
		matched := false
		for _, expected := range policy.Audience {
			for _, got := range aud {
				if got == expected {
					matched = true
					break
				}
			}
			if matched {
				break
			}
		}
		if !matched {
			verdict.Decision = PolicyRejectConstraint
			return verdict
		}
	}

	// Issuer: only checked when the policy expects one. An empty iss claim
	// is a missing-claim rejection; a value mismatch is a constraint
	// rejection.
	if policy.Issuer != "" {
		iss, err := claims.GetIssuer()
		if err != nil {
			verdict.Decision = PolicyRejectType
			return verdict
		}
		if iss == "" {
			verdict.Decision = PolicyRejectMissing
			return verdict
		}
		if iss != policy.Issuer {
			verdict.Decision = PolicyRejectConstraint
			return verdict
		}
	}

	return verdict
}
