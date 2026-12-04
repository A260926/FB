package oidc

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"strings"
	"time"
)

// MaxClaimSourceBodyBytes is the maximum number of bytes read from a single
// claim source HTTP response. Responses larger than this are rejected and the
// connection body is closed.
const MaxClaimSourceBodyBytes int64 = 64 << 10 // 64 KiB

// ClaimSourceKind describes how a claim source delivered its claims.
type ClaimSourceKind string

const (
	// ClaimSourceKindEndpoint is a distributed claim source fetched from the
	// exact endpoint declared in the ID token's _claim_sources object,
	// optionally authenticated with the source access token.
	ClaimSourceKindEndpoint ClaimSourceKind = "endpoint"

	// ClaimSourceKindJWT is an aggregated claim source whose signed JWT is
	// embedded directly in the ID token's _claim_sources object.
	ClaimSourceKindJWT ClaimSourceKind = "jwt"
)

// ClaimSourcePolicy is the explicit trust binding for a single entry of the
// ID token's "_claim_sources" object, keyed by its source ID.
//
// The package never infers trust from the source declaration itself. Every
// source that supplies a requested claim must have a policy that pins the
// identity the source JWT is allowed to assert: its issuer, audience and
// subject. Endpoint sources must additionally pin the exact endpoint URL
// found in the token. The source JWT signature is verified through the same
// [IDTokenVerifier.Verify] path used for the main ID token, using KeySet.
//
// Distinct issuers are distinct identities even when their "sub" strings are
// equal; the Subject field is matched against the source JWT after issuer and
// audience validation and is never compared to the main ID token's subject.
type ClaimSourcePolicy struct {
	// Issuer is the exact "iss" value the source JWT must carry. It is passed
	// to [NewVerifier] and checked by [IDTokenVerifier.Verify]. Required.
	Issuer string

	// Audience is the audience the source JWT must be issued for. It is used
	// as the verifier's expected client ID, so the JWT "aud" claim must
	// contain this value. Required.
	Audience string

	// Subject is the exact "sub" value the verified source JWT must carry.
	// Required.
	Subject string

	// Endpoint is the exact endpoint URL declared by the source.
	//
	// For [ClaimSourceKindEndpoint] sources it must equal the
	// "_claim_sources[sourceID].endpoint" value byte-for-byte and use HTTPS.
	// For [ClaimSourceKindJWT] sources it must be empty.
	Endpoint string

	// KeySet verifies the source JWT signature through the standard
	// [IDTokenVerifier.Verify] path. Required. A [StaticKeySet] is appropriate
	// when the source's keys are configured out of band; a [RemoteKeySet] may
	// be used for sources that publish their own JWKS.
	KeySet KeySet

	// SupportedSigningAlgs restricts the algorithms accepted on the source
	// JWT. When empty, [IDTokenVerifier] defaults to RS256.
	SupportedSigningAlgs []string

	// Now is the clock used for source JWT expiry validation. When nil the
	// current time is used. It is primarily useful for tests.
	Now func() time.Time
}

// ResolvedClaim is a single requested claim value together with the provenance
// of the verified source that supplied it.
type ResolvedClaim struct {
	// Name is the requested claim name, i.e. a key of the ID token's
	// "_claim_names" object.
	Name string

	// Value is the raw JSON value of the claim as it appeared in the verified
	// source JWT payload. The byte slice is an independent copy: mutating it
	// never affects the ID token, the source payload or another result.
	Value json.RawMessage

	// SourceID is the "_claim_sources" key the claim was resolved from.
	SourceID string

	// Kind is the delivery kind of the source.
	Kind ClaimSourceKind

	// Endpoint is the exact endpoint used for [ClaimSourceKindEndpoint]
	// sources. It is empty for [ClaimSourceKindJWT] sources.
	Endpoint string
}

// Unmarshal decodes the claim value into v.
func (c ResolvedClaim) Unmarshal(v any) error {
	if len(c.Value) == 0 {
		return errors.New("oidc: resolved claim has no value")
	}
	return json.Unmarshal(c.Value, v)
}

// ReservedIdentityClaims are ID token identity fields that must never be
// requested from a claim source. The main token is the sole authority for
// these values; source payloads only ever supply the caller-named claims.
var reservedIdentityClaims = map[string]struct{}{
	"iss":            {},
	"sub":            {},
	"aud":            {},
	"exp":            {},
	"iat":            {},
	"nbf":            {},
	"jti":            {},
	"nonce":          {},
	"at_hash":        {},
	"azp":            {},
	"auth_time":      {},
	"_claim_names":   {},
	"_claim_sources": {},
}

// ResolveClaims resolves the requested distributed and aggregated claims from
// the verified ID token t.
//
// names are the claim names the caller wants, each of which must appear as a
// key in the token's "_claim_names" object. policies maps every source ID
// referenced by those names to its explicit trust policy. Only sources
// actually referenced by the requested names are accessed, and each source is
// fetched and signature-verified at most once even when several requested
// claims share it.
//
// The call is all-or-nothing: if any requested claim cannot be resolved or any
// policy or source fails validation, the returned map is nil and the error
// describes the first failure. No partial results are returned.
//
// Only the requested claim names are extracted from source payloads; other
// source fields are discarded. A requested name that already exists as an
// ordinary top-level claim of the main ID token is rejected rather than
// silently replaced, as are requests for reserved identity claims.
//
// Endpoint requests use the HTTP client carried by ctx through [ClientContext]
// (falling back to [http.DefaultClient]) and the caller's context for
// cancellation. The source bearer token is never forwarded to a different
// host while following redirects, and endpoints are restricted to HTTPS.
// Each source response is limited to [MaxClaimSourceBodyBytes].
func (t *IDToken) ResolveClaims(ctx context.Context, names []string, policies map[string]ClaimSourcePolicy) (map[string]ResolvedClaim, error) {
	return resolveClaimSources(ctx, t, names, policies)
}

// resolveClaimSources implements [IDToken.ResolveClaims] so the core logic
// is available as a package-level function for testing and reuse.
func resolveClaimSources(ctx context.Context, idToken *IDToken, names []string, policies map[string]ClaimSourcePolicy) (map[string]ResolvedClaim, error) {
	if idToken == nil {
		return nil, errors.New("oidc: cannot resolve claims from a nil ID token")
	}
	if len(names) == 0 {
		return map[string]ResolvedClaim{}, nil
	}
	if idToken.claims == nil {
		return nil, errors.New("oidc: ID token has no raw claims")
	}

	var mainClaims map[string]json.RawMessage
	if err := json.Unmarshal(idToken.claims, &mainClaims); err != nil {
		return nil, fmt.Errorf("oidc: failed to parse ID token claims: %w", err)
	}
	var claimNames map[string]string
	var claimSources map[string]claimSource
	if raw, ok := mainClaims["_claim_names"]; ok {
		if err := json.Unmarshal(raw, &claimNames); err != nil {
			return nil, fmt.Errorf("oidc: failed to parse _claim_names: %w", err)
		}
	}
	if raw, ok := mainClaims["_claim_sources"]; ok {
		if err := json.Unmarshal(raw, &claimSources); err != nil {
			return nil, fmt.Errorf("oidc: failed to parse _claim_sources: %w", err)
		}
	}

	// Plan every requested claim and validate the complete binding before any
	// network access so a misconfiguration fails fast without side effects.
	type claimPlan struct {
		name     string
		sourceID string
	}
	plans := make([]claimPlan, 0, len(names))
	plannedNames := make(map[string]struct{}, len(names))
	sourceOrder := make([]string, 0)
	sourceSeen := make(map[string]struct{})
	for _, name := range names {
		if name == "" {
			return nil, errors.New("oidc: claim name must not be empty")
		}
		if _, dup := plannedNames[name]; dup {
			continue
		}
		plannedNames[name] = struct{}{}

		if _, reserved := reservedIdentityClaims[name]; reserved {
			return nil, fmt.Errorf("oidc: claim %q is a reserved ID token identity field and cannot be resolved from a claim source", name)
		}
		// The main token's own ordinary claim wins; never silently replace it.
		if _, exists := mainClaims[name]; exists {
			return nil, fmt.Errorf("oidc: claim %q is already present as a direct claim in the ID token; refusing to replace it with a source value", name)
		}

		sourceID, ok := claimNames[name]
		if !ok || sourceID == "" {
			return nil, fmt.Errorf("oidc: claim %q is not mapped to a claim source in _claim_names", name)
		}
		src, ok := claimSources[sourceID]
		if !ok {
			return nil, fmt.Errorf("oidc: claim %q references source %q which is missing from _claim_sources", name, sourceID)
		}
		policy, ok := policies[sourceID]
		if !ok {
			return nil, fmt.Errorf("oidc: no trust policy configured for claim source %q (required by claim %q)", sourceID, name)
		}
		if err := validateClaimSourcePolicy(sourceID, src, policy); err != nil {
			return nil, err
		}

		plans = append(plans, claimPlan{name: name, sourceID: sourceID})
		if _, seen := sourceSeen[sourceID]; !seen {
			sourceSeen[sourceID] = struct{}{}
			sourceOrder = append(sourceOrder, sourceID)
		}
	}

	// Resolve each unique source exactly once: one fetch for endpoint sources
	// (or the embedded JWT string) and one signature/claims verification.
	resolved := make(map[string]*verifiedClaimSource, len(sourceOrder))
	for _, sourceID := range sourceOrder {
		src := claimSources[sourceID]
		policy := policies[sourceID]

		rawJWT, kind, err := loadClaimSourceJWT(ctx, sourceID, src, policy)
		if err != nil {
			return nil, err
		}
		token, err := verifyClaimSourceJWT(ctx, sourceID, policy, rawJWT)
		if err != nil {
			return nil, err
		}
		if token.Subject != policy.Subject {
			return nil, fmt.Errorf("oidc: claim source %q asserts subject %q but policy allows %q", sourceID, token.Subject, policy.Subject)
		}

		var payload map[string]json.RawMessage
		if err := json.Unmarshal(token.claims, &payload); err != nil {
			return nil, fmt.Errorf("oidc: claim source %q returned an invalid claims object: %w", sourceID, err)
		}
		// A source must not itself carry distributed-claim indirection.
		if _, ok := payload["_claim_names"]; ok {
			return nil, fmt.Errorf("oidc: claim source %q returned a nested _claim_names object", sourceID)
		}
		if _, ok := payload["_claim_sources"]; ok {
			return nil, fmt.Errorf("oidc: claim source %q returned a nested _claim_sources object", sourceID)
		}

		resolved[sourceID] = &verifiedClaimSource{payload: payload, kind: kind, endpoint: policy.Endpoint}
	}

	// Extract the requested values only after every source is verified. Build
	// the complete result before returning so a missing claim yields no
	// partial map.
	result := make(map[string]ResolvedClaim, len(plans))
	for _, plan := range plans {
		source := resolved[plan.sourceID]
		rawValue, ok := source.payload[plan.name]
		if !ok {
			return nil, fmt.Errorf("oidc: requested claim %q is absent from the verified claims of source %q", plan.name, plan.sourceID)
		}
		// Copy the bytes so returned mutable content never aliases the
		// verified source payload or any internal buffer.
		value := append(json.RawMessage(nil), rawValue...)
		result[plan.name] = ResolvedClaim{
			Name:     plan.name,
			Value:    value,
			SourceID: plan.sourceID,
			Kind:     source.kind,
			Endpoint: source.endpoint,
		}
	}
	return result, nil
}

type verifiedClaimSource struct {
	payload  map[string]json.RawMessage
	kind     ClaimSourceKind
	endpoint string
}

// validateClaimSourcePolicy checks that the caller's explicit trust binding
// is complete and consistent with the source declaration.
func validateClaimSourcePolicy(sourceID string, src claimSource, policy ClaimSourcePolicy) error {
	if strings.TrimSpace(policy.Issuer) == "" {
		return fmt.Errorf("oidc: claim source policy %q must set Issuer", sourceID)
	}
	if strings.TrimSpace(policy.Audience) == "" {
		return fmt.Errorf("oidc: claim source policy %q must set Audience", sourceID)
	}
	if strings.TrimSpace(policy.Subject) == "" {
		return fmt.Errorf("oidc: claim source policy %q must set Subject", sourceID)
	}
	if policy.KeySet == nil {
		return fmt.Errorf("oidc: claim source policy %q must set KeySet", sourceID)
	}

	switch {
	case src.JWT != "" && src.Endpoint != "":
		return fmt.Errorf("oidc: claim source %q defines both an embedded JWT and an endpoint; exactly one is allowed", sourceID)
	case src.JWT != "":
		if policy.Endpoint != "" {
			return fmt.Errorf("oidc: claim source %q is an embedded-JWT source but its policy sets Endpoint %q; Endpoint must be empty", sourceID, policy.Endpoint)
		}
		return nil
	case src.Endpoint != "":
		if policy.Endpoint == "" {
			return fmt.Errorf("oidc: claim source policy %q must pin the exact endpoint %q", sourceID, src.Endpoint)
		}
		if policy.Endpoint != src.Endpoint {
			return fmt.Errorf("oidc: claim source policy %q endpoint %q does not match the _claim_sources endpoint %q", sourceID, policy.Endpoint, src.Endpoint)
		}
		if err := validateHTTPSEndpoint(policy.Endpoint); err != nil {
			return fmt.Errorf("oidc: claim source policy %q has an invalid endpoint: %w", sourceID, err)
		}
		return nil
	default:
		return fmt.Errorf("oidc: claim source %q defines neither a JWT nor an endpoint", sourceID)
	}
}

func validateHTTPSEndpoint(endpoint string) error {
	u, err := url.Parse(endpoint)
	if err != nil {
		return err
	}
	if u.Scheme != "https" {
		return fmt.Errorf("endpoint %q must use HTTPS", endpoint)
	}
	if u.Host == "" {
		return fmt.Errorf("endpoint %q is missing a host", endpoint)
	}
	return nil
}

// loadClaimSourceJWT returns the raw source JWT string and its delivery kind.
// Endpoint sources are fetched over HTTP with a bounded body read; embedded
// JWT sources are returned as declared.
func loadClaimSourceJWT(ctx context.Context, sourceID string, src claimSource, policy ClaimSourcePolicy) (string, ClaimSourceKind, error) {
	if src.JWT != "" {
		return src.JWT, ClaimSourceKindJWT, nil
	}

	body, err := fetchClaimSourceBody(ctx, sourceID, src, policy.Endpoint)
	if err != nil {
		return "", "", err
	}
	return string(body), ClaimSourceKindEndpoint, nil
}

// fetchClaimSourceBody performs the GET to the pinned source endpoint using
// the caller's context and HTTP client.
func fetchClaimSourceBody(ctx context.Context, sourceID string, src claimSource, endpoint string) ([]byte, error) {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, endpoint, nil)
	if err != nil {
		return nil, fmt.Errorf("oidc: create claim source %q request: %w", sourceID, err)
	}
	if src.AccessToken != "" {
		req.Header.Set("Authorization", "Bearer "+src.AccessToken)
	}

	client := claimSourceHTTPClient(ctx)
	resp, err := client.Do(req)
	if err != nil {
		return nil, fmt.Errorf("oidc: request to claim source %q endpoint failed: %w", sourceID, err)
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("oidc: claim source %q endpoint returned HTTP %s", sourceID, resp.Status)
	}

	body, err := readBoundedBody(resp.Body, MaxClaimSourceBodyBytes)
	if err != nil {
		return nil, fmt.Errorf("oidc: reading claim source %q response: %w", sourceID, err)
	}
	return body, nil
}

// claimSourceHTTPClient returns a shallow copy of the caller-configured
// client (or http.DefaultClient) with a redirect policy that keeps the source
// bearer token confined to the pinned host and refuses non-HTTPS redirect
// targets. The underlying transport and all other client settings are reused.
func claimSourceHTTPClient(ctx context.Context) *http.Client {
	base := getClient(ctx)
	if base == nil {
		base = http.DefaultClient
	}
	client := *base
	client.CheckRedirect = checkClaimSourceRedirect
	return &client
}

func checkClaimSourceRedirect(req *http.Request, via []*http.Request) error {
	if len(via) >= 10 {
		return errors.New("oidc: too many redirects while fetching claim source")
	}
	if req.URL.Scheme != "https" {
		return fmt.Errorf("oidc: refusing to follow redirect from claim source to non-HTTPS URL %q", req.URL)
	}
	// The bearer token belongs to the pinned source endpoint. Never carry it
	// to a different host reached through a redirect.
	if len(via) > 0 && via[0].URL.Host != req.URL.Host {
		req.Header.Del("Authorization")
	}
	return nil
}

// readBoundedBody reads at most max+1 bytes so an oversized response can be
// detected while keeping memory bounded. The caller owns closing the body.
func readBoundedBody(r io.Reader, max int64) ([]byte, error) {
	body, err := io.ReadAll(io.LimitReader(r, max+1))
	if err != nil {
		return nil, err
	}
	if int64(len(body)) > max {
		return nil, fmt.Errorf("response exceeds the %d-byte limit", max)
	}
	return body, nil
}

// verifyClaimSourceJWT verifies a source JWT through the package's standard
// verifier path: signature via the policy KeySet, then issuer, audience and
// expiry checks using the explicit policy binding.
func verifyClaimSourceJWT(ctx context.Context, sourceID string, policy ClaimSourcePolicy, rawJWT string) (*IDToken, error) {
	cfg := &Config{
		ClientID:             policy.Audience,
		SupportedSigningAlgs: policy.SupportedSigningAlgs,
		Now:                  policy.Now,
	}
	verifier := NewVerifier(policy.Issuer, policy.KeySet, cfg)
	token, err := verifier.Verify(ctx, rawJWT)
	if err != nil {
		return nil, fmt.Errorf("source JWT failed verification for claim source %q: %w", sourceID, err)
	}
	return token, nil
}
