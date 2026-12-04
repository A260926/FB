package jwt

import (
	"errors"
	"fmt"
	"slices"
	"strings"
	"time"
)

// ErrPolicyRejected is returned by [Parser.ParseWithPolicyShadow] when the
// current (online) policy rejects the claims of a signature-verified token.
// It wraps the classified validation errors of the current policy, so
// callers can still use [errors.Is] against the library sentinels such as
// [ErrTokenExpired], [ErrTokenRequiredClaimMissing], [ErrInvalidType],
// [ErrTokenInvalidAudience] and [ErrTokenInvalidIssuer].
//
// A rejection by the candidate (shadow) policy is never returned as an
// error; it is only recorded in the [ShadowReport].
var ErrPolicyRejected = errors.New("current policy rejected")

// PolicyCategory identifies the cause class of a policy finding. The four
// categories are counted separately in every [PolicyVerdict] so that a
// strategy comparison can distinguish missing claims, wrong claim types,
// clock (expiration) failures and constraint mismatches.
type PolicyCategory string

const (
	// PolicyCategoryMissing is recorded when a claim required by the policy
	// (exp when [Policy.RequireExpiration] is set, or aud/iss when the
	// corresponding expected value is configured) is absent or empty.
	PolicyCategoryMissing PolicyCategory = "missing_claim"

	// PolicyCategoryInvalidType is recorded when a present claim cannot be
	// read with the type expected by the standard claims accessors, e.g. an
	// exp claim encoded as a string in a [MapClaims] token.
	PolicyCategoryInvalidType PolicyCategory = "invalid_claim_type"

	// PolicyCategoryClock is recorded when the expiration check against the
	// single shared clock read (including the policy's leeway) fails.
	PolicyCategoryClock PolicyCategory = "clock_not_satisfied"

	// PolicyCategoryConstraint is recorded when a present, correctly typed
	// claim does not satisfy the policy constraint, i.e. audience or issuer
	// mismatch.
	PolicyCategoryConstraint PolicyCategory = "constraint_mismatch"
)

// Policy is one independently configurable claims strategy used by
// [Parser.ParseWithPolicyShadow].
//
// The zero value disables the audience and issuer constraints and does not
// require exp; however, as with the library [Validator], a present exp claim
// is always checked against the shared clock with zero leeway (so an
// already-expired token is still rejected). Each policy owns its expected
// audiences, expected issuer, whether exp is required when absent and its
// expiration tolerance; the clock instant used for the expiration
// comparison is read exactly once per parsed token and shared by the current
// and candidate policies.
type Policy struct {
	// Name is an optional label used in the [PolicyVerdict] and rendered
	// report, e.g. "current" or "candidate". It is configuration metadata,
	// not a claim value, and is never used for validation.
	Name string

	// Audiences is the set of accepted audience values. When non-empty, the
	// aud claim is required and at least one of its values must match one
	// of the configured audiences (the same any-match semantics as
	// [WithAudience]). An empty slice disables the audience check.
	Audiences []string

	// Issuer is the expected iss value. When non-empty, the iss claim is
	// required and must equal this value. An empty string disables the
	// issuer check.
	Issuer string

	// RequireExpiration makes the exp claim mandatory. When false, a missing
	// exp claim is accepted; a present exp is always checked against the
	// clock.
	RequireExpiration bool

	// Leeway is the tolerance added to exp before the clock comparison,
	// mirroring [WithLeeway] semantics: the token is accepted when
	// now < exp + Leeway.
	Leeway time.Duration
}

// PolicyFinding is a single classified policy failure. It intentionally
// carries only the stable category and the registered claim name (for
// example "exp", "aud" or "iss"); it never contains the claim value, the
// raw token or any decoded field value.
type PolicyFinding struct {
	// Category is one of the [PolicyCategory] constants.
	Category PolicyCategory

	// Claim is the registered claim name that produced the finding.
	Claim string
}

// PolicyVerdict is the decision of one [Policy] against the shared,
// signature-verified claims. All counts are category-separated and the
// verdict itself contains no claim values.
type PolicyVerdict struct {
	// Name is the effective policy label ("current" / "candidate" when the
	// policy did not set [Policy.Name]).
	Name string

	// Accepted reports whether the policy produced no findings.
	Accepted bool

	// Findings is the ordered list of classified failures.
	Findings []PolicyFinding

	// MissingCount counts [PolicyCategoryMissing] findings.
	MissingCount int

	// InvalidTypeCount counts [PolicyCategoryInvalidType] findings.
	InvalidTypeCount int

	// ClockCount counts [PolicyCategoryClock] findings.
	ClockCount int

	// ConstraintCount counts [PolicyCategoryConstraint] findings.
	ConstraintCount int
}

// Count returns the number of findings in the given category.
func (v PolicyVerdict) Count(category PolicyCategory) int {
	switch category {
	case PolicyCategoryMissing:
		return v.MissingCount
	case PolicyCategoryInvalidType:
		return v.InvalidTypeCount
	case PolicyCategoryClock:
		return v.ClockCount
	case PolicyCategoryConstraint:
		return v.ConstraintCount
	default:
		return 0
	}
}

// TotalFindings returns the total number of classified findings.
func (v PolicyVerdict) TotalFindings() int {
	return v.MissingCount + v.InvalidTypeCount + v.ClockCount + v.ConstraintCount
}

// Rejected reports whether the policy did not accept.
func (v PolicyVerdict) Rejected() bool {
	return !v.Accepted
}

// String renders a compact, value-free synthesis of the verdict suitable
// for logs and the security-team report.
func (v PolicyVerdict) String() string {
	findings := make([]string, 0, len(v.Findings))
	for _, f := range v.Findings {
		findings = append(findings, string(f.Category)+":"+f.Claim)
	}
	decision := "reject"
	if v.Accepted {
		decision = "accept"
	}
	return fmt.Sprintf("%s(decision=%s missing=%d invalid_type=%d clock=%d constraint=%d findings=[%s])",
		v.Name, decision, v.MissingCount, v.InvalidTypeCount, v.ClockCount,
		v.ConstraintCount, strings.Join(findings, ","))
}

// ShadowReport is the dual-policy synthesis for one signature-verified
// token. It contains only category-level classifications and policy
// labels; it never contains claim values or the raw token.
type ShadowReport struct {
	// Current is the verdict of the online (authoritative) policy.
	Current PolicyVerdict

	// Candidate is the verdict of the shadow (candidate) policy.
	Candidate PolicyVerdict

	// Agreed reports whether both policies reached the same accept/reject
	// decision.
	Agreed bool
}

// String renders a compact, value-free synthesis for the security team.
func (r *ShadowReport) String() string {
	if r == nil {
		return "shadow report: <nil>"
	}
	agreement := "disagree"
	if r.Agreed {
		agreement = "agree"
	}
	return fmt.Sprintf("shadow report: agreement=%s current[%s] candidate[%s]",
		agreement, r.Current.String(), r.Candidate.String())
}

// ParseWithPolicyShadow parses and verifies tokenString through the parser's
// original production path exactly once — segment decoding, the configured
// signing-method allowlist ([WithValidMethods]), the keyFunc callback and the
// cryptographic signature verification are shared with
// [Parser.ParseWithClaims] via [Parser.parseAndVerify].
//
// After the signature has been established as reliable, the parser reads the
// clock exactly once (using the parser's configured [WithTimeFunc], or
// time.Now when none was configured) and evaluates both current and
// candidate [Policy] values against the same decoded claims object. The
// application custom [ClaimsValidator.Validate] method is never invoked;
// only the library's standard [RegisteredClaims] and [MapClaims] accessors
// are used. The policies are evaluated as pure reads: neither the parser
// configuration nor the decoded claims (including a [MapClaims] map) are
// written back.
//
// The current policy remains the sole online authority:
//
//   - If parsing, method restriction, key lookup or signature verification
//     fails, the behavior and returned error are identical to
//     [Parser.ParseWithClaims] and no [ShadowReport] (no policy verdict) is
//     produced.
//   - If the signature is valid but the current policy rejects, the returned
//     token is nil (so it cannot be mistaken for a valid [Token]) and the
//     error wraps [ErrPolicyRejected] together with the classified current
//     policy errors. The non-nil report still contains both verdicts,
//     including the candidate classification.
//   - If the current policy accepts, the verified token is returned with
//     [Token.Valid] set to true. A candidate rejection does not affect the
//     returned token or error; it is recorded only in the report.
//
// The parser is not mutated by this method and is safe for concurrent use
// when the supplied keyFunc and time function are themselves safe for
// concurrent use.
func (p *Parser) ParseWithPolicyShadow(tokenString string, claims Claims, keyFunc Keyfunc, current, candidate Policy) (*Token, *ShadowReport, error) {
	token, _, err := p.parseAndVerify(tokenString, claims, keyFunc)
	if err != nil {
		// The token could not be authenticated through the production path.
		// Keep the legacy Parser error usage and do not produce policy
		// judgments on an unreliable signature.
		return token, nil, err
	}

	// One clock read for both independent policy checks.
	now := p.clockNow()

	currentVerdict, currentErr := evaluatePolicy(current, token.Claims, now, "current")
	candidateVerdict, _ := evaluatePolicy(candidate, token.Claims, now, "candidate")

	report := &ShadowReport{
		Current:   currentVerdict,
		Candidate: candidateVerdict,
		Agreed:    currentVerdict.Accepted == candidateVerdict.Accepted,
	}

	if currentErr != nil {
		// The current policy decides the online outcome. Withhold the token
		// entirely rather than returning a Token a caller could misuse as
		// valid; the report preserves both classifications for the security
		// team's strategy comparison. The joined error keeps the legacy
		// sentinel chain (expired / missing / invalid type / audience /
		// issuer) intact.
		return nil, report, newError("", ErrPolicyRejected, currentErr)
	}

	// The current policy accepted the signature-verified claims.
	token.Valid = true
	return token, report, nil
}

// clockNow returns the current instant from the parser-configured time
// function, falling back to time.Now. It is called at most once per
// ParseWithPolicyShadow invocation.
func (p *Parser) clockNow() time.Time {
	if p.validator != nil && p.validator.timeFunc != nil {
		return p.validator.timeFunc()
	}
	return time.Now()
}

// evaluatePolicy checks one policy against the verified claims at the shared
// instant now. It returns the value-free verdict and the joined classified
// errors (nil when the policy accepts). The evaluation only reads claims via
// the standard [Claims] accessors and never mutates them. label is used as
// the verdict name when the policy does not set [Policy.Name].
func evaluatePolicy(policy Policy, claims Claims, now time.Time, label string) (PolicyVerdict, error) {
	name := policy.Name
	if name == "" {
		name = label
	}
	verdict := PolicyVerdict{Name: name, Accepted: true}
	var errs []error

	addFinding := func(category PolicyCategory, claim string, err error) {
		verdict.Findings = append(verdict.Findings, PolicyFinding{Category: category, Claim: claim})
		switch category {
		case PolicyCategoryMissing:
			verdict.MissingCount++
		case PolicyCategoryInvalidType:
			verdict.InvalidTypeCount++
		case PolicyCategoryClock:
			verdict.ClockCount++
		case PolicyCategoryConstraint:
			verdict.ConstraintCount++
		}
		verdict.Accepted = false
		errs = append(errs, err)
	}

	// Expiration (and the required-exp flag). This mirrors the comparison
	// semantics of Validator.verifyExpiresAt: the check succeeds when
	// now < exp + leeway, so equality at the boundary is a rejection.
	exp, err := claims.GetExpirationTime()
	if err != nil {
		addFinding(PolicyCategoryInvalidType, "exp", err)
	} else if exp == nil {
		if policy.RequireExpiration {
			addFinding(PolicyCategoryMissing, "exp",
				newError("exp claim is required", ErrTokenRequiredClaimMissing))
		}
	} else if !now.Before(exp.Time.Add(policy.Leeway)) {
		age := now.Sub(exp.Time).Truncate(time.Second)
		addFinding(PolicyCategoryClock, "exp",
			fmt.Errorf("%w by %s", ErrTokenExpired, age))
	}

	// Audience constraint. Configuring expected audiences makes the aud
	// claim mandatory and uses any-match semantics, matching WithAudience.
	if len(policy.Audiences) > 0 {
		aud, err := claims.GetAudience()
		if err != nil {
			addFinding(PolicyCategoryInvalidType, "aud", err)
		} else if len(aud) == 0 || len(aud) == 1 && aud[0] == "" {
			addFinding(PolicyCategoryMissing, "aud",
				newError("aud claim is required", ErrTokenRequiredClaimMissing))
		} else {
			matched := false
			for _, a := range aud {
				if slices.Contains(policy.Audiences, a) {
					matched = true
					break
				}
			}
			if !matched {
				addFinding(PolicyCategoryConstraint, "aud", ErrTokenInvalidAudience)
			}
		}
	}

	// Issuer constraint. Configuring an expected issuer makes the iss claim
	// mandatory and requires an exact match.
	if policy.Issuer != "" {
		iss, err := claims.GetIssuer()
		if err != nil {
			addFinding(PolicyCategoryInvalidType, "iss", err)
		} else if iss == "" {
			addFinding(PolicyCategoryMissing, "iss",
				newError("iss claim is required", ErrTokenRequiredClaimMissing))
		} else if iss != policy.Issuer {
			addFinding(PolicyCategoryConstraint, "iss", ErrTokenInvalidIssuer)
		}
	}

	if len(errs) == 0 {
		return verdict, nil
	}
	return verdict, joinErrors(errs...)
}
