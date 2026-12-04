package saml

import (
	"encoding/base64"
	"errors"
	"fmt"
	"net/http"
	"net/url"
	"strings"
	"time"

	"github.com/beevik/etree"
)

// DefaultProxyDelegationLifetime is the local validity period the default
// ProxyDelegationPolicy grants a delegated assertion when the policy does
// not set ProxyDelegationPolicy.AssertionLifetime. It is a cap on top of the
// upstream bounds, never a replacement for them.
const DefaultProxyDelegationLifetime = 5 * time.Minute

// ErrProxyDelegationDenied is attached to every proxy delegation refusal
// that follows from an authorization decision: the upstream
// ProxyRestriction.Count is zero, the downstream entity is outside the
// upstream or local audience allowlist, or the two audience sets have an
// empty intersection. It is also the error a caller can match with
// errors.Is to tell a policy refusal apart from a verification failure.
var ErrProxyDelegationDenied = errors.New("saml: proxy delegation denied by upstream ProxyRestriction or local policy")

// ErrProxyDelegationInput is attached when a delegation request is missing
// something the entry needs to bind the decision to: the upstream response
// bytes, the downstream entity descriptor, or its entity ID.
var ErrProxyDelegationInput = errors.New("saml: invalid proxy delegation input")

// ProxyDelegationPolicy is the local policy of a proxying identity provider
// that issues a new assertion for a downstream service provider from an
// assertion the upstream identity provider verified.
//
// Every field can only tighten the permissions carried by the upstream
// Conditions.ProxyRestriction; nothing here can widen them. The policy is
// passed explicitly with every IssueDelegatedAssertion call, so the local
// decision is bound to that issuance rather than to process-wide state.
type ProxyDelegationPolicy struct {
	// MaxProxyCount caps the remaining proxy count written into the new
	// assertion's ProxyRestriction. nil means the local policy adds no
	// numeric cap: the upstream Count stands when the upstream carried one,
	// and an upstream that omitted Count remains unlimited unless this cap
	// is set. A non-nil value must be non-negative.
	//
	// At a hop the effective budget is min(upstream Count, MaxProxyCount)
	// when both are set, the one that is set otherwise, or unlimited when
	// neither is. An effective budget of zero forbids the issuance. The
	// new assertion carries budget-1 as its remaining Count.
	MaxProxyCount *int

	// AllowedAudiences is the local allowlist of downstream entity IDs the
	// proxy may issue to. nil or an empty slice means the local policy
	// adds no audience restriction. When set, the audiences the new
	// ProxyRestriction carries are the intersection of this list and the
	// upstream ProxyRestriction.Audiences; an empty upstream audience list
	// means the upstream restricts no audience. An empty intersection is
	// refused.
	AllowedAudiences []string

	// AssertionLifetime is the local upper bound on the lifetime of the
	// delegated assertion, measured from the issuance instant. A zero
	// value uses DefaultProxyDelegationLifetime. The new assertion's
	// expiry is the earliest of this bound and every present upstream
	// expiry bound.
	AssertionLifetime time.Duration

	// StrictTimeBounds makes the entry refuse an upstream assertion that
	// omits any of the three upstream expiry bounds the delegation caps
	// against: Conditions.NotOnOrAfter, the bearer
	// SubjectConfirmationData.NotOnOrAfter and the earliest
	// AuthnStatement.SessionNotOnOrAfter. The default policy returned by
	// DefaultProxyDelegationPolicy sets this. When false, a missing bound
	// simply does not participate in the earliest-bound calculation.
	StrictTimeBounds bool
}

// DefaultProxyDelegationPolicy returns the strict local policy: a five
// minute local lifetime and rejection of any upstream assertion missing a
// required expiry bound. It adds no count or audience restriction of its
// own, so the upstream ProxyRestriction remains the only permission upper
// bound unless the caller tightens it.
func DefaultProxyDelegationPolicy() ProxyDelegationPolicy {
	return ProxyDelegationPolicy{
		AssertionLifetime: DefaultProxyDelegationLifetime,
		StrictTimeBounds:  true,
	}
}

// ProxyDelegator is the independent proxy-issuance entry point. It bundles
// the two roles a restricted proxy plays:
//
//   - ServiceProvider verifies the upstream SAML Response with the full
//     ParseResponse validation (signature, Issuer, Destination,
//     InResponseTo, Conditions, audience, replay and time checks), using
//     the upstream IdP metadata configured on it.
//   - IdentityProvider signs the new delegated assertion through the
//     existing IdpAuthnRequest.MakeAssertionEl path, with the proxy's own
//     signing key and the selected downstream SP metadata.
//
// The entry never accepts a caller-assembled *Assertion as the verified
// upstream assertion: the upstream response is supplied as raw Response XML
// and verified inside the call. It also never creates a Session or runs the
// IdentityProvider.AssertionMaker: the delegated assertion is built from
// the verified upstream assertion together with the bound policy decision,
// so a missing proxy permission cannot be bypassed by falling back to the
// ordinary session-based issuance path.
type ProxyDelegator struct {
	// ServiceProvider is the proxy's service-provider role. Its
	// IDPMetadata must describe the upstream identity provider that signed
	// UpstreamResponse, and its AcsURL must be the URL at which the
	// upstream response was received. ParseResponse performs the complete
	// verification against this configuration.
	ServiceProvider *ServiceProvider

	// IdentityProvider is the proxy's identity-provider role. Its Key (or
	// Signer) and Certificate sign the delegated assertion via
	// MakeAssertionEl; its metadata EntityID becomes the new assertion's
	// Issuer.
	IdentityProvider *IdentityProvider
}

// ProxyDelegationInput binds one proxy issuance decision to all of its
// inputs. Every field that identifies a party or a message is explicit; the
// entry does not infer authorization from ambient state.
type ProxyDelegationInput struct {
	// UpstreamResponse is the raw SAML Response XML bytes received from
	// the upstream identity provider (the decoded document, not the
	// base64 POST form value). It is verified by
	// ProxyDelegator.ServiceProvider.ParseResponse inside IssueDelegatedAssertion.
	UpstreamResponse []byte

	// UpstreamRequestIDs are the IDs of the AuthnRequests the proxy sent
	// to the upstream identity provider. The upstream Response's
	// InResponseTo must match one of them, exactly as ParseResponse
	// checks for an ACS request. This is the explicit binding between the
	// verified response and the request information it answers.
	UpstreamRequestIDs []string

	// Downstream is the configured metadata entity of the selected
	// downstream service provider. Its EntityID is the only audience of
	// the new AudienceRestriction and the target of the proxy audience
	// check; its first SPSSODescriptor supplies the ACS endpoint and any
	// signing/encryption key descriptors MakeAssertionEl uses.
	Downstream *EntityDescriptor

	// DownstreamACSEndpoint, if set, pins the AssertionConsumerService
	// endpoint the new bearer confirmation names as Recipient and the
	// IdpAuthnRequest.ACSEndpoint MakeResponse would post to. If nil, the
	// first HTTP-POST ACS endpoint of Downstream's first
	// SPSSODescriptor is selected.
	DownstreamACSEndpoint *IndexedEndpoint

	// DownstreamRequestID is the ID of the AuthnRequest the downstream
	// SP sent to the proxy. It becomes the new assertion's
	// SubjectConfirmationData.InResponseTo (and the prepared
	// IdpAuthnRequest.Request.ID). It may be empty for an IdP-initiated
	// delegation, in which case the downstream SP must accept an
	// unsolicited assertion.
	DownstreamRequestID string

	// Policy is the local proxy policy applied to the verified upstream
	// ProxyRestriction. It may only tighten the upstream bounds.
	Policy ProxyDelegationPolicy

	// Now is the issuance instant and the reference time for the local
	// validity cap and the empty-window check. If zero, the proxy
	// IdentityProvider's clock is used (its Clock field, or the package
	// time source).
	Now time.Time
}

// ProxyDelegationResult is the output of a successful
// IssueDelegatedAssertion.
type ProxyDelegationResult struct {
	// Assertion is the new delegated assertion, with its ProxyRestriction
	// carrying the remaining count and still-allowed audiences. Its
	// Signature field is set by MakeAssertionEl.
	Assertion *Assertion

	// AssertionEl is the signed (and, if the downstream metadata
	// advertises an encryption key, encrypted) assertion element produced
	// by IdpAuthnRequest.MakeAssertionEl. It is ready to be added to a
	// SAML Response.
	AssertionEl *etree.Element

	// AuthnRequest is the IdpAuthnRequest through which MakeAssertionEl
	// ran. Its Assertion and AssertionEl are the values above and its
	// ACSEndpoint is the selected downstream ACS, so callers that want
	// the complete Response can call AuthnRequest.MakeResponse. The
	// entry itself does not sign or emit a Response.
	AuthnRequest *IdpAuthnRequest

	// Expires is the earliest bound the new assertion's validity was
	// capped to: the value written to its Conditions.NotOnOrAfter,
	// SubjectConfirmationData.NotOnOrAfter and
	// AuthnStatement.SessionNotOnOrAfter.
	Expires time.Time
}

// IssueDelegatedAssertion verifies the upstream response with the proxy
// ServiceProvider's full ParseResponse validation, evaluates the upstream
// ProxyRestriction against the explicit local policy and the selected
// downstream entity, and issues a new signed assertion for that downstream
// SP through MakeAssertionEl.
//
// It returns an error wrapping *InvalidResponseError (or the underlying
// signature/condition error) when the upstream response fails validation,
// an error matching ErrProxyDelegationDenied when the delegation is not
// permitted, and an error matching ErrProxyDelegationInput for malformed
// input. On success the verified upstream assertion is only read; it is
// never modified.
func (d *ProxyDelegator) IssueDelegatedAssertion(in ProxyDelegationInput) (*ProxyDelegationResult, error) {
	if d == nil {
		return nil, classify(errors.New("nil ProxyDelegator"), ErrProxyDelegationInput)
	}
	if d.ServiceProvider == nil {
		return nil, classify(errors.New("ProxyDelegator.ServiceProvider is required to verify the upstream response"), ErrProxyDelegationInput)
	}
	if d.IdentityProvider == nil {
		return nil, classify(errors.New("ProxyDelegator.IdentityProvider is required to sign the delegated assertion"), ErrProxyDelegationInput)
	}
	if len(in.UpstreamResponse) == 0 {
		return nil, classify(errors.New("UpstreamResponse is required: the entry verifies the upstream response itself and does not accept a pre-assembled Assertion"), ErrProxyDelegationInput)
	}
	if in.Downstream == nil {
		return nil, classify(errors.New("Downstream entity descriptor is required"), ErrProxyDelegationInput)
	}
	target := in.Downstream.EntityID
	if target == "" {
		return nil, classify(errors.New("Downstream.EntityID is required"), ErrProxyDelegationInput)
	}
	spDescriptor, acsEndpoint, err := selectDownstreamACS(in.Downstream, in.DownstreamACSEndpoint)
	if err != nil {
		return nil, classify(err, ErrProxyDelegationInput)
	}

	now := in.Now
	if now.IsZero() {
		now = d.IdentityProvider.now()
	}
	now = now.UTC()

	// Verify the upstream response through the complete ParseResponse
	// path. The synthetic POST request carries exactly the raw response
	// bytes the caller supplied, base64-encoded as the HTTP-POST binding
	// does, and the explicit request IDs bind the response to the
	// proxy's upstream AuthnRequest.
	upstreamReq, err := newUpstreamPOSTRequest(d.ServiceProvider.AcsURL, in.UpstreamResponse)
	if err != nil {
		return nil, classify(fmt.Errorf("cannot build upstream ACS request: %w", err), ErrMalformedMessage)
	}
	verified, err := d.ServiceProvider.ParseResponse(upstreamReq, in.UpstreamRequestIDs)
	if err != nil {
		return nil, fmt.Errorf("proxy delegation: upstream response failed ParseResponse verification: %w", err)
	}
	if verified.Conditions == nil {
		// ParseResponse rejects an assertion without Conditions, but keep
		// the boundary explicit.
		return nil, classify(errors.New("verified upstream assertion has no Conditions"), ErrMissingElement)
	}

	limits, err := evaluateProxyDelegation(verified, in.Policy, target, now)
	if err != nil {
		return nil, err
	}

	assertion := buildDelegatedAssertion(d.IdentityProvider, verified, target, in.DownstreamRequestID, acsEndpoint.Location, now, limits)

	// Drive the existing signing output path exactly as the ordinary IDP
	// flow does: an IdpAuthnRequest carrying the new assertion and the
	// selected downstream SP metadata, then MakeAssertionEl. This reuses
	// the proxy IDP's signing context, signature method, certificate chain
	// and the downstream encryption handling instead of reimplementing
	// signing here.
	req := &IdpAuthnRequest{
		IDP:                     d.IdentityProvider,
		Now:                     now,
		Request:                 AuthnRequest{ID: in.DownstreamRequestID, Version: "2.0", IssueInstant: now},
		ServiceProviderMetadata: in.Downstream,
		SPSSODescriptor:         spDescriptor,
		ACSEndpoint:             acsEndpoint,
		Assertion:               assertion,
	}
	if err := req.MakeAssertionEl(); err != nil {
		return nil, fmt.Errorf("proxy delegation: cannot sign delegated assertion: %w", err)
	}

	return &ProxyDelegationResult{
		Assertion:    assertion,
		AssertionEl:  req.AssertionEl,
		AuthnRequest: req,
		Expires:      limits.expires,
	}, nil
}

// proxyDelegationLimits is the decided permission and validity for one
// issuance.
type proxyDelegationLimits struct {
	// remainingCount is the Count to write on the new ProxyRestriction;
	// nil means the downstream proxy budget is unlimited.
	remainingCount *int
	// audiences is the still-allowed proxy audience set to write; nil
	// means no audience restriction remains.
	audiences []Audience
	// expires is the capped validity instant shared by the new assertion's
	// three expiry attributes.
	expires time.Time
}

// evaluateProxyDelegation applies the upstream ProxyRestriction upper bound
// and the local tightening policy, and computes the capped expiry. It is a
// pure decision over the verified assertion and never mutates it.
func evaluateProxyDelegation(upstream *Assertion, policy ProxyDelegationPolicy, target string, now time.Time) (*proxyDelegationLimits, error) {
	pr := upstream.Conditions.ProxyRestriction

	remainingCount, permitted := resolveProxyCount(proxyCountValue(pr), policy.MaxProxyCount)
	if !permitted {
		up := "absent"
		if pr != nil && pr.Count != nil {
			up = fmt.Sprintf("%d", *pr.Count)
		}
		local := "unset"
		if policy.MaxProxyCount != nil {
			local = fmt.Sprintf("%d", *policy.MaxProxyCount)
		}
		return nil, classify(fmt.Errorf("proxy delegation to %q denied: remaining proxy count is zero (upstream Count=%s, local MaxProxyCount=%s)", target, up, local), ErrProxyDelegationDenied)
	}

	outputAudiences, err := resolveProxyAudiences(proxyAudienceValues(pr), policy.AllowedAudiences, target)
	if err != nil {
		return nil, err
	}

	expires, err := proxyDelegationExpiry(upstream, policy, now)
	if err != nil {
		return nil, err
	}

	return &proxyDelegationLimits{
		remainingCount: remainingCount,
		audiences:      outputAudiences,
		expires:        expires,
	}, nil
}

// proxyCountValue returns the upstream ProxyRestriction Count, or nil when
// there is no ProxyRestriction or no Count attribute (both mean the
// upstream does not limit the number of proxy steps).
func proxyCountValue(pr *ProxyRestriction) *int {
	if pr == nil {
		return nil
	}
	return pr.Count
}

// proxyAudienceValues returns the upstream ProxyRestriction audience
// values in document order. A nil or empty result means the upstream
// restricts no proxy audience.
func proxyAudienceValues(pr *ProxyRestriction) []string {
	if pr == nil || len(pr.Audiences) == 0 {
		return nil
	}
	values := make([]string, 0, len(pr.Audiences))
	for _, audience := range pr.Audiences {
		if audience.Value != "" {
			values = append(values, audience.Value)
		}
	}
	return values
}

// resolveProxyCount computes the Count the new ProxyRestriction carries
// after this issuance. The effective pre-issuance budget is the tighter of
// the upstream Count and the local cap; an absent bound on either side
// means that side is unlimited. permitted is false when the effective
// budget is zero or negative.
func resolveProxyCount(upstreamCount *int, localMax *int) (remaining *int, permitted bool) {
	budget := -1 // -1 means unlimited
	if upstreamCount != nil {
		if *upstreamCount < 0 {
			return nil, false
		}
		budget = *upstreamCount
	}
	if localMax != nil {
		if *localMax < 0 {
			return nil, false
		}
		if budget == -1 || *localMax < budget {
			budget = *localMax
		}
	}
	if budget == -1 {
		// Both sides leave the count unlimited; the output omits Count.
		return nil, true
	}
	if budget == 0 {
		return nil, false
	}
	remainingCount := budget - 1
	return &remainingCount, true
}

// resolveProxyAudiences computes the audience list the new ProxyRestriction
// carries: the intersection of the upstream allowlist and the local
// allowlist, with an empty list on either side meaning "no restriction".
// The selected target must be in the resulting set.
func resolveProxyAudiences(upstreamAudiences []string, localAudiences []string, target string) ([]Audience, error) {
	var allowed []string
	switch {
	case len(upstreamAudiences) == 0 && len(localAudiences) == 0:
		// Neither side restricts audiences: the output carries no Audience
		// elements.
		return nil, nil
	case len(upstreamAudiences) > 0 && len(localAudiences) == 0:
		allowed = dedupeNonEmpty(upstreamAudiences)
	case len(upstreamAudiences) == 0 && len(localAudiences) > 0:
		allowed = dedupeNonEmpty(localAudiences)
	default:
		localSet := make(map[string]bool, len(localAudiences))
		for _, audience := range localAudiences {
			if audience != "" {
				localSet[audience] = true
			}
		}
		seen := make(map[string]bool)
		for _, audience := range upstreamAudiences {
			if audience == "" || seen[audience] || !localSet[audience] {
				continue
			}
			seen[audience] = true
			allowed = append(allowed, audience)
		}
		if len(allowed) == 0 {
			return nil, classify(errors.New("proxy audience restrictions intersect to an empty set"), ErrProxyDelegationDenied, ErrAudienceMismatch)
		}
	}

	if !stringSliceContains(allowed, target) {
		return nil, classify(fmt.Errorf("downstream entity %q is not an allowed proxy audience (allowed=%v)", target, allowed), ErrProxyDelegationDenied, ErrAudienceMismatch)
	}

	audiences := make([]Audience, 0, len(allowed))
	for _, value := range allowed {
		audiences = append(audiences, Audience{Value: value})
	}
	return audiences, nil
}

// proxyDelegationExpiry returns the earliest valid upper bound among the
// upstream Conditions.NotOnOrAfter, the bearer
// SubjectConfirmationData.NotOnOrAfter, the earliest
// AuthnStatement.SessionNotOnOrAfter and the local validity period. Under
// the strict policy a missing required upstream bound is refused. The
// returned instant is exclusive as a NotOnOrAfter and must be after now,
// or there is no validity window left.
func proxyDelegationExpiry(upstream *Assertion, policy ProxyDelegationPolicy, now time.Time) (time.Time, error) {
	var bounds []time.Time

	addBound := func(name string, value time.Time, present bool) error {
		if policy.StrictTimeBounds && (!present || value.IsZero()) {
			return classify(fmt.Errorf("verified upstream assertion is missing required %s bound for strict proxy delegation", name), ErrMissingElement)
		}
		if present && !value.IsZero() {
			bounds = append(bounds, value)
		}
		return nil
	}

	if err := addBound("Conditions.NotOnOrAfter", upstream.Conditions.NotOnOrAfter, !upstream.Conditions.NotOnOrAfter.IsZero()); err != nil {
		return time.Time{}, err
	}

	confirmationEnd, confirmationFound := bearerConfirmationNotOnOrAfter(upstream)
	if err := addBound("SubjectConfirmationData.NotOnOrAfter", confirmationEnd, confirmationFound); err != nil {
		return time.Time{}, err
	}

	sessionEnd, sessionFound := earliestSessionNotOnOrAfter(upstream)
	if err := addBound("AuthnStatement.SessionNotOnOrAfter", sessionEnd, sessionFound); err != nil {
		return time.Time{}, err
	}

	lifetime := policy.AssertionLifetime
	if lifetime <= 0 {
		lifetime = DefaultProxyDelegationLifetime
	}
	bounds = append(bounds, now.Add(lifetime))

	expires := bounds[0]
	for _, bound := range bounds[1:] {
		if bound.Before(expires) {
			expires = bound
		}
	}
	if !expires.After(now) {
		return time.Time{}, classify(fmt.Errorf("proxy delegation has no remaining validity window: earliest bound %s is at or before issuance time %s", expires, now), ErrExpired)
	}
	return expires, nil
}

// bearerConfirmationNotOnOrAfter returns the NotOnOrAfter of the bearer
// SubjectConfirmationData the upstream SP accepted. When several bearer
// confirmations carry one, the earliest is the tightest bound.
func bearerConfirmationNotOnOrAfter(upstream *Assertion) (time.Time, bool) {
	if upstream.Subject == nil {
		return time.Time{}, false
	}
	var rv time.Time
	found := false
	for _, confirmation := range upstream.Subject.SubjectConfirmations {
		if confirmation.Method != bearerSubjectConfirmationMethod || confirmation.SubjectConfirmationData == nil {
			continue
		}
		end := confirmation.SubjectConfirmationData.NotOnOrAfter
		if end.IsZero() {
			continue
		}
		if !found || end.Before(rv) {
			rv, found = end, true
		}
	}
	return rv, found
}

// selectDownstreamACS resolves the SPSSODescriptor and the ACS endpoint to
// name as Recipient and bind the response to. An explicitly pinned endpoint
// is used as given (the caller has bound the exact endpoint); otherwise the
// first HTTP-POST ACS endpoint of the first SPSSODescriptor is selected,
// falling back to the first endpoint when the metadata lists no POST one.
func selectDownstreamACS(descriptor *EntityDescriptor, pinned *IndexedEndpoint) (*SPSSODescriptor, *IndexedEndpoint, error) {
	if len(descriptor.SPSSODescriptors) == 0 {
		return nil, nil, fmt.Errorf("downstream entity %q has no SPSSODescriptor", descriptor.EntityID)
	}
	spDescriptor := &descriptor.SPSSODescriptors[0]

	if pinned != nil {
		return spDescriptor, pinned, nil
	}

	for i := range spDescriptor.AssertionConsumerServices {
		ep := &spDescriptor.AssertionConsumerServices[i]
		if ep.Binding == HTTPPostBinding {
			return spDescriptor, ep, nil
		}
	}
	if len(spDescriptor.AssertionConsumerServices) > 0 {
		return spDescriptor, &spDescriptor.AssertionConsumerServices[0], nil
	}
	return nil, nil, fmt.Errorf("downstream entity %q has no AssertionConsumerService endpoint", descriptor.EntityID)
}

// newUpstreamPOSTRequest builds the HTTP-POST request ParseResponse
// expects for rawResponseXML: the SAMLResponse form field carries the
// standard base64 encoding of the document. The request is addressed to
// the proxy ACS URL so the Response Destination check sees the configured
// receipt location.
func newUpstreamPOSTRequest(acsURL url.URL, rawResponseXML []byte) (*http.Request, error) {
	form := url.Values{}
	form.Set("SAMLResponse", base64.StdEncoding.EncodeToString(rawResponseXML))
	req, err := http.NewRequest(http.MethodPost, acsURL.String(), strings.NewReader(form.Encode()))
	if err != nil {
		return nil, err
	}
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	if err := req.ParseForm(); err != nil {
		return nil, err
	}
	return req, nil
}

// buildDelegatedAssertion constructs the new assertion for the selected
// downstream SP from the verified upstream assertion. It copies the
// principal identifier and attribute statements rather than sharing or
// mutating the verified assertion, and gives the new assertion a fresh ID,
// fresh bearer confirmation data bound to the downstream request and ACS,
// a single-audience AudienceRestriction and the decided ProxyRestriction.
func buildDelegatedAssertion(idp *IdentityProvider, upstream *Assertion, target, downstreamRequestID, recipient string, now time.Time, limits *proxyDelegationLimits) *Assertion {
	assertion := &Assertion{
		ID:           fmt.Sprintf("id-%x", randomBytes(idp.randReader(), 20)),
		IssueInstant: now,
		Version:      "2.0",
		Issuer: Issuer{
			Format: "urn:oasis:names:tc:SAML:2.0:nameid-format:entity",
			Value:  idp.entityID(),
		},
		Subject: &Subject{
			NameID: copiedNameID(upstream.Subject),
			SubjectConfirmations: []SubjectConfirmation{
				{
					Method: bearerSubjectConfirmationMethod,
					// Fresh confirmation data: never reuse the upstream
					// SubjectConfirmationData, its Recipient, InResponseTo
					// or Address.
					SubjectConfirmationData: &SubjectConfirmationData{
						NotOnOrAfter: limits.expires,
						Recipient:    recipient,
						InResponseTo: downstreamRequestID,
					},
				},
			},
		},
		Conditions: &Conditions{
			NotBefore:    now,
			NotOnOrAfter: limits.expires,
			AudienceRestrictions: []AudienceRestriction{
				// The downstream AudienceRestriction grants only the
				// selected SP.
				{Audience: Audience{Value: target}},
			},
			// The proxy permission that remains after this issuance: the
			// decremented count and the intersected audience set.
			ProxyRestriction: &ProxyRestriction{
				Count:     limits.remainingCount,
				Audiences: limits.audiences,
			},
		},
		AuthnStatements:     []AuthnStatement{delegatedAuthnStatement(idp, upstream, now, limits.expires)},
		AttributeStatements: copiedAttributeStatements(upstream.AttributeStatements),
	}
	return assertion
}

// copiedNameID returns a value copy of the upstream subject's NameID, or
// nil when the verified assertion identified the principal another way.
func copiedNameID(subject *Subject) *NameID {
	if subject == nil || subject.NameID == nil {
		return nil
	}
	nameID := *subject.NameID
	return &nameID
}

// delegatedAuthnStatement builds the AuthnStatement of the new assertion,
// carrying the upstream authentication context class reference forward and
// bounding the downstream session to the capped expiry.
func delegatedAuthnStatement(idp *IdentityProvider, upstream *Assertion, now, sessionEnd time.Time) AuthnStatement {
	statement := AuthnStatement{
		AuthnInstant:        now,
		SessionIndex:        fmt.Sprintf("id-%x", randomBytes(idp.randReader(), 16)),
		SessionNotOnOrAfter: &sessionEnd,
		AuthnContext: AuthnContext{
			AuthnContextClassRef: &AuthnContextClassRef{
				Value: string(AuthnContextPasswordProtectedTransport),
			},
		},
	}
	if len(upstream.AuthnStatements) > 0 {
		up := upstream.AuthnStatements[0]
		if !up.AuthnInstant.IsZero() {
			statement.AuthnInstant = up.AuthnInstant
		}
		if up.AuthnContext.AuthnContextClassRef != nil && up.AuthnContext.AuthnContextClassRef.Value != "" {
			classRef := *up.AuthnContext.AuthnContextClassRef
			statement.AuthnContext.AuthnContextClassRef = &classRef
		}
	}
	return statement
}

// copiedAttributeStatements copies the upstream attribute statements so the
// new assertion owns its values and the verified original is untouched.
func copiedAttributeStatements(in []AttributeStatement) []AttributeStatement {
	if len(in) == 0 {
		return nil
	}
	out := make([]AttributeStatement, 0, len(in))
	for _, statement := range in {
		copied := statement
		copied.Attributes = make([]Attribute, len(statement.Attributes))
		for i, attribute := range statement.Attributes {
			attr := attribute
			attr.Values = append([]AttributeValue(nil), attribute.Values...)
			copied.Attributes[i] = attr
		}
		out = append(out, copied)
	}
	return out
}

func dedupeNonEmpty(values []string) []string {
	seen := make(map[string]bool, len(values))
	out := make([]string, 0, len(values))
	for _, value := range values {
		if value == "" || seen[value] {
			continue
		}
		seen[value] = true
		out = append(out, value)
	}
	return out
}

func stringSliceContains(values []string, target string) bool {
	for _, value := range values {
		if value == target {
			return true
		}
	}
	return false
}
