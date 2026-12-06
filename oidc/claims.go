package oidc

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"slices"
	"strings"
)

// maxClaimSourceResponseBytes is the maximum number of bytes read from a
// distributed claim source response. A response larger than this is rejected
// rather than partially decoded.
const maxClaimSourceResponseBytes = 64 << 10

// ClaimSourcePolicy is the trust configuration for a single claim source,
// identified by its source ID in the ID Token's "_claim_sources" member.
//
// Policies MUST be explicit. Every source must be bound to the exact issuer,
// audience, and subject that the source JWT is expected to carry. A source
// that presents a matching "sub" value but a different issuer is a different
// identity and is rejected.
//
// For distributed claims (a source with an "endpoint") the policy must also
// name the exact endpoint URL. Redirects are not followed, and a source bearer
// token is only ever sent to that exact endpoint.
type ClaimSourcePolicy struct {
	// Issuer is the exact value required in the source JWT's "iss" claim.
	// It must be non-empty.
	Issuer string
	// Audience is the value that must appear in the source JWT's "aud" claim.
	// It must be non-empty.
	Audience string
	// Subject is the exact value required in the source JWT's "sub" claim.
	// It must be non-empty.
	Subject string
	// Endpoint is the exact URL of the distributed claim source. It is
	// required for distributed sources and ignored for aggregated sources,
	// which carry the JWT inline in "_claim_sources".
	Endpoint string
	// InsecureAllowHTTP permits an "http" endpoint. Endpoints must use HTTPS
	// by default. This option is intended for tests and MUST NOT be enabled
	// for untrusted networks.
	InsecureAllowHTTP bool
}

// ClaimValue is a claim value resolved from a claim source by
// [IDToken.ClaimSources], along with the source that provided it.
type ClaimValue struct {
	// Source is the source ID from the ID Token's "_claim_sources" member
	// that provided this value.
	Source string
	// Value is a freshly decoded JSON value. It never aliases package-internal
	// state, so callers are free to modify it.
	Value any
}

// claimSourceReservedClaims are fields that identify the main ID Token. They
// are never resolved from a claim source, even when the source JWT carries the
// same field, and requesting them is an error.
var claimSourceReservedClaims = map[string]bool{
	"iss":            true,
	"sub":            true,
	"aud":            true,
	"exp":            true,
	"iat":            true,
	"nbf":            true,
	"jti":            true,
	"nonce":          true,
	"at_hash":        true,
	"azp":            true,
	"sid":            true,
	"_claim_names":   true,
	"_claim_sources": true,
}

// ClaimSources resolves claims declared through the ID Token's "_claim_names"
// and "_claim_sources" members. It supports both aggregated claims, whose
// source carries a JWT in the "jwt" member, and distributed claims, whose
// source carries an "endpoint" and optional "access_token".
//
// The caller supplies the claim names to resolve and a map of trust policies
// keyed by source ID. Every source referenced by a requested claim must have an
// explicit [ClaimSourcePolicy] naming its issuer, audience, and subject. For
// distributed sources the exact endpoint must be named as well.
//
// Only sources actually referenced by requested claims are fetched, and a
// source referenced by multiple claims is fetched and verified once. Source
// JWTs are verified through the same signature verification path as the ID
// Token the method was called on.
//
// The returned map contains exactly the requested claims. Fields that are not
// requested, including identity fields such as "iss", "sub", and "aud" carried
// by the source JWT, are never merged into the result. If any requested claim
// cannot be resolved the whole call fails and no partial result is returned.
//
// Paths that would otherwise overwrite the main token are rejected: requesting
// an identity claim, or a claim already present in the main ID Token, is an
// error.
func (i *IDToken) ClaimSources(ctx context.Context, claimNames []string, policies map[string]ClaimSourcePolicy) (map[string]ClaimValue, error) {
	if i == nil {
		return nil, errors.New("oidc: nil id token")
	}
	if i.verifier == nil {
		return nil, errors.New("oidc: claim sources cannot be verified without an id token verifier")
	}
	if i.claims == nil {
		return nil, errors.New("oidc: claims not set")
	}

	if len(claimNames) == 0 {
		return map[string]ClaimValue{}, nil
	}

	var mainClaims map[string]json.RawMessage
	if err := json.Unmarshal(i.claims, &mainClaims); err != nil {
		return nil, fmt.Errorf("oidc: failed to unmarshal main token claims: %v", err)
	}

	// Validate every requested claim and group by source so that a source
	// referenced by multiple claims is only resolved once.
	var sourceOrder []string
	bySource := make(map[string][]string)
	seen := make(map[string]bool)
	for _, name := range claimNames {
		if seen[name] {
			continue
		}
		seen[name] = true

		if claimSourceReservedClaims[name] {
			return nil, fmt.Errorf("oidc: claim %q is an identity claim and cannot be resolved from a claim source", name)
		}
		if _, ok := mainClaims[name]; ok {
			return nil, fmt.Errorf("oidc: claim %q is already present in the main token and cannot be replaced by a claim source", name)
		}
		sourceID, ok := i.claimSourceIDs[name]
		if !ok {
			return nil, fmt.Errorf("oidc: claim %q is not available from a claim source", name)
		}
		policy, ok := policies[sourceID]
		if !ok {
			return nil, fmt.Errorf("oidc: no trust policy configured for claim source %q", sourceID)
		}
		if err := validateClaimSourcePolicy(sourceID, policy); err != nil {
			return nil, err
		}
		if _, ok := bySource[sourceID]; !ok {
			sourceOrder = append(sourceOrder, sourceID)
		}
		bySource[sourceID] = append(bySource[sourceID], name)
	}

	result := make(map[string]ClaimValue, len(seen))
	for _, sourceID := range sourceOrder {
		names := bySource[sourceID]
		src := i.distributedClaims[names[0]]
		policy := policies[sourceID]

		fields, err := i.resolveClaimSource(ctx, sourceID, src, policy)
		if err != nil {
			return nil, err
		}

		for _, name := range names {
			raw, ok := fields[name]
			if !ok {
				return nil, fmt.Errorf("oidc: claim source %q does not provide requested claim %q", sourceID, name)
			}
			// Decode into a fresh value for each caller so the returned value
			// never aliases the source payload or another result.
			var value any
			if err := json.Unmarshal(raw, &value); err != nil {
				return nil, fmt.Errorf("oidc: failed to decode claim %q from source %q: %v", name, sourceID, err)
			}
			result[name] = ClaimValue{Source: sourceID, Value: value}
		}
	}
	return result, nil
}

func validateClaimSourcePolicy(sourceID string, policy ClaimSourcePolicy) error {
	if policy.Issuer == "" {
		return fmt.Errorf("oidc: claim source %q is missing the required issuer binding", sourceID)
	}
	if policy.Audience == "" {
		return fmt.Errorf("oidc: claim source %q is missing the required audience binding", sourceID)
	}
	if policy.Subject == "" {
		return fmt.Errorf("oidc: claim source %q is missing the required subject binding", sourceID)
	}
	return nil
}

// resolveClaimSource resolves and verifies a single source. It returns the raw
// JSON fields carried by the source JWT.
func (i *IDToken) resolveClaimSource(ctx context.Context, sourceID string, src claimSource, policy ClaimSourcePolicy) (map[string]json.RawMessage, error) {
	hasJWT := src.JWT != ""
	hasEndpoint := src.Endpoint != ""

	if hasJWT && (hasEndpoint || src.AccessToken != "") {
		return nil, fmt.Errorf("oidc: claim source %q specifies both a JWT and a distributed source", sourceID)
	}
	if hasJWT {
		return i.verifyClaimSourceJWT(ctx, sourceID, src.JWT, policy)
	}
	if !hasEndpoint {
		return nil, fmt.Errorf("oidc: claim source %q specifies neither a JWT nor an endpoint", sourceID)
	}

	if policy.Endpoint == "" {
		return nil, fmt.Errorf("oidc: claim source %q is missing the required endpoint binding", sourceID)
	}
	if src.Endpoint != policy.Endpoint {
		return nil, fmt.Errorf("oidc: claim source %q endpoint %q does not match configured endpoint %q", sourceID, src.Endpoint, policy.Endpoint)
	}

	rawJWT, err := fetchClaimSource(ctx, src.Endpoint, src.AccessToken, policy.InsecureAllowHTTP)
	if err != nil {
		return nil, fmt.Errorf("oidc: fetching claim source %q: %w", sourceID, err)
	}
	return i.verifyClaimSourceJWT(ctx, sourceID, rawJWT, policy)
}

// verifyClaimSourceJWT verifies a source JWT through the same signature path
// as the main ID Token, then checks the source-specific identity binding.
func (i *IDToken) verifyClaimSourceJWT(ctx context.Context, sourceID, rawJWT string, policy ClaimSourcePolicy) (map[string]json.RawMessage, error) {
	rawJWT = strings.TrimSpace(rawJWT)
	if rawJWT == "" {
		return nil, fmt.Errorf("oidc: claim source %q returned an empty JWT", sourceID)
	}

	payload, _, err := i.verifier.verifyJWT(ctx, rawJWT)
	if err != nil {
		return nil, fmt.Errorf("oidc: verifying claim source %q: %v", sourceID, err)
	}

	var fields map[string]json.RawMessage
	if err := json.Unmarshal(payload, &fields); err != nil {
		return nil, fmt.Errorf("oidc: claim source %q is not a JSON object: %v", sourceID, err)
	}

	// A source must not itself declare nested claim names or sources. Doing so
	// would require following another trust hop that the caller did not
	// explicitly configure.
	if _, ok := fields["_claim_names"]; ok {
		return nil, fmt.Errorf("oidc: claim source %q contains nested _claim_names", sourceID)
	}
	if _, ok := fields["_claim_sources"]; ok {
		return nil, fmt.Errorf("oidc: claim source %q contains nested _claim_sources", sourceID)
	}

	var token idToken
	if err := json.Unmarshal(payload, &token); err != nil {
		return nil, fmt.Errorf("oidc: failed to unmarshal claim source %q: %v", sourceID, err)
	}

	if token.Issuer != policy.Issuer {
		return nil, fmt.Errorf("oidc: claim source %q issuer %q does not match configured issuer %q", sourceID, token.Issuer, policy.Issuer)
	}
	if !slices.Contains([]string(token.Audience), policy.Audience) {
		return nil, fmt.Errorf("oidc: claim source %q audience %v does not contain configured audience %q", sourceID, []string(token.Audience), policy.Audience)
	}
	if token.Subject != policy.Subject {
		return nil, fmt.Errorf("oidc: claim source %q subject %q does not match configured subject %q", sourceID, token.Subject, policy.Subject)
	}

	return fields, nil
}

// fetchClaimSource performs the HTTP GET for a distributed claim source.
//
// The caller's context (including its HTTP client through [ClientContext]) is
// reused, so cancellation propagates. Redirects are never followed: this keeps
// the source bearer token from being forwarded to another address and prevents
// discovery of endpoints the caller did not configure. Responses are capped at
// [maxClaimSourceResponseBytes] and the body is always closed.
func fetchClaimSource(ctx context.Context, endpoint, accessToken string, allowHTTP bool) (string, error) {
	u, err := url.Parse(endpoint)
	if err != nil {
		return "", fmt.Errorf("malformed endpoint: %v", err)
	}
	if u.Host == "" {
		return "", fmt.Errorf("malformed endpoint %q: missing host", endpoint)
	}
	switch strings.ToLower(u.Scheme) {
	case "https":
	case "http":
		if !allowHTTP {
			return "", fmt.Errorf("endpoint %q must use HTTPS", endpoint)
		}
	default:
		return "", fmt.Errorf("endpoint %q must use HTTPS", endpoint)
	}

	req, err := http.NewRequest("GET", endpoint, nil)
	if err != nil {
		return "", fmt.Errorf("malformed request: %v", err)
	}
	if accessToken != "" {
		req.Header.Set("Authorization", "Bearer "+accessToken)
	}
	req.Header.Set("Accept", "application/jwt")

	resp, err := doClaimSourceRequest(ctx, req)
	if err != nil {
		return "", err
	}
	defer resp.Body.Close()

	if isRedirect(resp.StatusCode) {
		return "", fmt.Errorf("redirects are not allowed (got %d)", resp.StatusCode)
	}
	if resp.StatusCode != http.StatusOK {
		return "", fmt.Errorf("request failed: %s", resp.Status)
	}

	body, err := readClaimSourceBody(ctx, resp.Body)
	if err != nil {
		return "", err
	}
	return string(body), nil
}

// doClaimSourceRequest is like [doRequest] but never follows redirects. The
// caller's client is copied rather than modified so its configuration is not
// changed for other requests.
func doClaimSourceRequest(ctx context.Context, req *http.Request) (*http.Response, error) {
	client := http.DefaultClient
	if c := getClient(ctx); c != nil {
		client = c
	}
	cp := *client
	cp.CheckRedirect = func(_ *http.Request, _ []*http.Request) error {
		return http.ErrUseLastResponse
	}
	return cp.Do(req.WithContext(ctx))
}

func isRedirect(status int) bool {
	switch status {
	case http.StatusMovedPermanently, http.StatusFound, http.StatusSeeOther,
		http.StatusTemporaryRedirect, http.StatusPermanentRedirect:
		return true
	}
	return false
}

func readClaimSourceBody(ctx context.Context, body io.Reader) ([]byte, error) {
	// Read one byte past the limit so an oversized response can be
	// distinguished from one that is exactly at the limit.
	limited := &io.LimitedReader{R: body, N: maxClaimSourceResponseBytes + 1}
	b, err := io.ReadAll(limited)
	if err != nil {
		if ctxErr := ctx.Err(); ctxErr != nil {
			return nil, ctxErr
		}
		return nil, fmt.Errorf("unable to read response body: %v", err)
	}
	if err := ctx.Err(); err != nil {
		return nil, err
	}
	if len(b) > maxClaimSourceResponseBytes {
		return nil, fmt.Errorf("response exceeds %d bytes", maxClaimSourceResponseBytes)
	}
	return b, nil
}
