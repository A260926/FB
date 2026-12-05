package jwt

import (
	"fmt"
	"strings"
	"time"
)

// Policy describes the claim expectations of a single session validation
// policy. The zero value adds no constraints beyond the standard clock checks
// on exp (when present) and nbf (when present).
//
// Policies only inspect claims through the standard [Claims] accessors. They
// never invoke a custom Claims' Validate method.
type Policy struct {
	// Audiences is the set of acceptable audiences. An empty set disables the
	// audience check. When set, the aud claim is required and at least one of
	// its values must be listed here.
	Audiences []string

	// Issuer is the required issuer. An empty string disables the issuer
	// check. When set, the iss claim is required and must match exactly.
	Issuer string

	// RequireExpiration makes the exp claim mandatory.
	RequireExpiration bool

	// Leeway is applied to the expiration and not-before clock checks.
	Leeway time.Duration
}

// PolicyFindingKind classifies why a policy did or did not accept a claim set.
// The categories are coarse and stable so callers can count them without
// inspecting claim values.
type PolicyFindingKind string

const (
	// PolicyFindingMissingClaim means a claim required by the policy is absent
	// (or, for aud, empty).
	PolicyFindingMissingClaim PolicyFindingKind = "missing_claim"

	// PolicyFindingInvalidClaimType means a claim is present but cannot be
	// represented using the expected type.
	PolicyFindingInvalidClaimType PolicyFindingKind = "invalid_claim_type"

	// PolicyFindingClock means a time-based claim is outside its valid window,
	// taking the policy's leeway into account.
	PolicyFindingClock PolicyFindingKind = "clock"

	// PolicyFindingConstraint means a present claim does not match a configured
	// expected value, such as an issuer or audience.
	PolicyFindingConstraint PolicyFindingKind = "constraint"
)

// PolicyFinding is one classification produced while a policy evaluates claims.
// It contains only a claim name and fixed reason code; it never contains claim
// values, claim contents, or the raw token.
type PolicyFinding struct {
	// Claim is the name of the affected claim, e.g. "exp", "nbf", "aud" or
	// "iss".
	Claim string

	// Kind is the coarse classification of the finding.
	Kind PolicyFindingKind

	// Reason is a fixed, machine-friendly reason code such as "expired",
	// "not_valid_yet", "issuer_mismatch" or "audience_mismatch".
	Reason string
}

// PolicyDecision is the outcome of evaluating one policy against one claims
// set. A decision with no findings is accepted.
type PolicyDecision struct {
	Accepted bool
	Findings []PolicyFinding
}

// Count returns the number of findings of the supplied kind.
func (d PolicyDecision) Count(kind PolicyFindingKind) int {
	n := 0
	for _, finding := range d.Findings {
		if finding.Kind == kind {
			n++
		}
	}
	return n
}

// PolicyReport contains the independent decisions of the current and candidate
// policies for the same signature-verified claims and the same clock reading.
//
// A nil report means that no policy decision was produced, for example because
// the token could not be parsed or its signature could not be verified.
//
// The report deliberately holds no claim values and no raw token. Its string
// representation is safe to log.
type PolicyReport struct {
	Current   PolicyDecision
	Candidate PolicyDecision
}

// Count returns the number of findings of the supplied kind for the current
// and candidate decisions.
func (r *PolicyReport) Count(kind PolicyFindingKind) (current, candidate int) {
	if r == nil {
		return 0, 0
	}
	return r.Current.Count(kind), r.Candidate.Count(kind)
}

// Summary returns a deterministic, value-free description of the report
// suitable for logs and security review. It names claims and classifications,
// but never includes claim values or the raw token.
func (r *PolicyReport) Summary() string {
	if r == nil {
		return "policy report: not evaluated"
	}

	var b strings.Builder
	b.WriteString("policy report: current=")
	writeDecisionSummary(&b, r.Current)
	b.WriteString(" candidate=")
	writeDecisionSummary(&b, r.Candidate)
	return b.String()
}

// String implements [fmt.Stringer] and is identical to [PolicyReport.Summary].
func (r *PolicyReport) String() string {
	return r.Summary()
}

func writeDecisionSummary(b *strings.Builder, d PolicyDecision) {
	if d.Accepted {
		b.WriteString("accepted")
		return
	}

	b.WriteString("rejected(")
	for i, finding := range d.Findings {
		if i > 0 {
			b.WriteString(",")
		}
		fmt.Fprintf(b, "%s:%s", finding.Claim, finding.Kind)
	}
	b.WriteString(")")
}

// ParseWithPolicyReport parses and verifies a token through the same production
// path as [Parser.ParseWithClaims], then evaluates the signature-verified
// claims against two independent policies instead of the parser's normal
// claims validator.
//
// Parsing, the parser's signing-method restriction, the key callback and
// signature verification happen exactly once per call. Both policies observe
// the same claims value, and the parser's clock function is read exactly once
// for the whole call.
//
// The current policy controls production admission. If it rejects the claims,
// ParseWithPolicyReport returns an error and a nil token; no token that a
// caller could mistake for a valid session is returned. The candidate policy is
// still evaluated and its classification is recorded in the report. A
// candidate rejection by itself does not reject an otherwise current-policy
// approved token.
//
// If the token cannot be parsed or its signature cannot be verified, no policy
// evaluation happens and the report is nil. Parsing and verification errors
// retain the same error values and token behavior as ParseWithClaims.
//
// Custom Claims implementations are inspected through the standard [Claims]
// accessors, but their Validate method is never called by this method.
func (p *Parser) ParseWithPolicyReport(tokenString string, claims Claims, keyFunc Keyfunc, current, candidate Policy) (*Token, *PolicyReport, error) {
	token, _, err := p.parseAndVerify(tokenString, claims, keyFunc)
	if err != nil {
		// The signature is not trustworthy, so there is no policy decision to
		// report. The token remains unmodified (and Valid remains false).
		return token, nil, err
	}

	// Read the clock exactly once for both policies. Both decisions therefore
	// observe identical time even if the clock function advances between calls.
	now := p.policyTime()

	report := &PolicyReport{
		Current:   evaluatePolicy(claims, now, current),
		Candidate: evaluatePolicy(claims, now, candidate),
	}

	if !report.Current.Accepted {
		// Do not expose a token that a caller could mistake for an accepted
		// session. ErrTokenInvalidClaims keeps errors.Is compatible with the
		// normal claims-validation rejection of ParseWithClaims.
		return nil, report, newError("", ErrTokenPolicyRejected, ErrTokenInvalidClaims)
	}

	token.Valid = true
	return token, report, nil
}

// policyTime reads the parser's configured clock once. It is only called after
// the signature has been verified, so parsing failures never consume clock
// readings.
func (p *Parser) policyTime() time.Time {
	if p.validator != nil && p.validator.timeFunc != nil {
		return p.validator.timeFunc()
	}
	return time.Now()
}

// evaluatePolicy checks the standard registered claim names against policy. It
// never calls a custom Validate method and never writes to claims.
func evaluatePolicy(claims Claims, now time.Time, policy Policy) PolicyDecision {
	findings := make([]PolicyFinding, 0, 4)

	// exp is inspected whenever it is present; the policy merely decides
	// whether it is also required.
	exp, err := claims.GetExpirationTime()
	switch {
	case err != nil:
		findings = append(findings, invalidTypeFinding("exp"))
	case exp == nil:
		if policy.RequireExpiration {
			findings = append(findings, missingClaimFinding("exp"))
		}
	case !now.Before(exp.Time.Add(policy.Leeway)):
		findings = append(findings, clockFinding("exp", "expired"))
	}

	// nbf is inspected whenever present, mirroring the Validator.
	nbf, err := claims.GetNotBefore()
	switch {
	case err != nil:
		findings = append(findings, invalidTypeFinding("nbf"))
	case nbf == nil:
		// Optional claim, no check.
	case now.Before(nbf.Time.Add(-policy.Leeway)):
		findings = append(findings, clockFinding("nbf", "not_valid_yet"))
	}

	if len(policy.Audiences) > 0 {
		aud, err := claims.GetAudience()
		switch {
		case err != nil:
			findings = append(findings, invalidTypeFinding("aud"))
		case len(aud) == 0 || len(aud) == 1 && aud[0] == "":
			findings = append(findings, missingClaimFinding("aud"))
		case !audienceMatches(aud, policy.Audiences):
			findings = append(findings, constraintFinding("aud", "audience_mismatch"))
		}
	}

	if policy.Issuer != "" {
		iss, err := claims.GetIssuer()
		switch {
		case err != nil:
			findings = append(findings, invalidTypeFinding("iss"))
		case iss == "":
			findings = append(findings, missingClaimFinding("iss"))
		case iss != policy.Issuer:
			findings = append(findings, constraintFinding("iss", "issuer_mismatch"))
		}
	}

	return PolicyDecision{
		Accepted: len(findings) == 0,
		Findings: findings,
	}
}

func audienceMatches(actual ClaimStrings, expected []string) bool {
	for _, a := range actual {
		for _, e := range expected {
			if a == e {
				return true
			}
		}
	}
	return false
}

func missingClaimFinding(claim string) PolicyFinding {
	return PolicyFinding{Claim: claim, Kind: PolicyFindingMissingClaim, Reason: "required_claim_missing"}
}

func invalidTypeFinding(claim string) PolicyFinding {
	return PolicyFinding{Claim: claim, Kind: PolicyFindingInvalidClaimType, Reason: "invalid_claim_type"}
}

func clockFinding(claim, reason string) PolicyFinding {
	return PolicyFinding{Claim: claim, Kind: PolicyFindingClock, Reason: reason}
}

func constraintFinding(claim, reason string) PolicyFinding {
	return PolicyFinding{Claim: claim, Kind: PolicyFindingConstraint, Reason: reason}
}
