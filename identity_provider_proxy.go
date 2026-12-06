package saml

import (
	"errors"
	"fmt"
	"io"
	"net/http"
	"slices"
	"time"
)

// ErrProxyDelegation is attached to the errors with which an IdentityProxy
// refuses to delegate an upstream login to a downstream service provider:
// the upstream ProxyRestriction forbids further proxying (a Count of 0),
// the downstream service provider is not among the audiences the upstream
// assertion and the local policy both allow, a required validity bound of
// the upstream assertion is missing or has already passed, or the ProxyGrant
// offered was not produced by VerifyUpstreamResponse.
var ErrProxyDelegation = errors.New("saml: proxy delegation not permitted")

// ProxyPolicy is the local policy of an IdentityProxy: the limits it applies
// to the assertions it issues on the strength of an upstream login, on top
// of the limits of the upstream assertion's ProxyRestriction (saml-core
// §2.5.1.6). The policy can only tighten what the upstream identity provider
// allowed, never loosen it.
type ProxyPolicy struct {
	// MaxCount bounds the Count of the ProxyRestriction written to the
	// issued assertions: the effective count is the smaller of what the
	// upstream assertion leaves (its Count minus one) and MaxCount. If nil,
	// the proxy does not limit the count beyond the upstream limit. A
	// MaxCount of 0 lets the issued assertion be used by its service
	// provider but not proxied further.
	MaxCount *int

	// Audiences are the entity IDs of the downstream service providers the
	// proxy may issue assertions to, intersected with the audiences of the
	// upstream ProxyRestriction. If empty, the proxy does not restrict the
	// audiences beyond the upstream restriction.
	Audiences []string

	// ValidDuration is how long an issued assertion is valid at most: the
	// validity of a proxied assertion ends at the earliest of the upstream
	// assertion's Conditions NotOnOrAfter, bearer SubjectConfirmationData
	// NotOnOrAfter and AuthnStatement SessionNotOnOrAfter times, and this
	// duration after issuance. It must be positive: the proxy refuses to
	// issue without a local validity bound.
	ValidDuration time.Duration
}

// IdentityProxy is a SAML identity proxy: its ServiceProvider verifies login
// responses of an upstream identity provider, and its IdentityProvider
// issues new assertions to downstream service providers on the strength of
// them, limited by the upstream assertion's ProxyRestriction and by Policy.
//
// Delegation has two entry points. VerifyUpstreamResponse turns the upstream
// identity provider's response, received at the proxy's assertion consumer
// service, into a ProxyGrant, running the full ServiceProvider.ParseResponse
// validation and evaluating the upstream ProxyRestriction against Policy.
// MakeProxiedAssertion then issues an assertion for a downstream service
// provider's validated request from the grant.
//
// A ProxyGrant is the only proof of an upstream login that
// MakeProxiedAssertion accepts, and only VerifyUpstreamResponse creates one,
// so an assertion assembled by the caller cannot be passed off as a verified
// one, and a login the upstream did not allow to be proxied cannot be
// delegated by building an ordinary Session instead.
type IdentityProxy struct {
	// ServiceProvider verifies the upstream identity provider's responses.
	ServiceProvider *ServiceProvider

	// IdentityProvider issues assertions to downstream service providers.
	IdentityProvider *IdentityProvider

	// Policy is the local proxy policy; see ProxyPolicy.
	Policy ProxyPolicy
}

// ProxyGrant is a verified upstream login: the proof an IdentityProxy issues
// downstream assertions from. It is created only by
// IdentityProxy.VerifyUpstreamResponse, once the upstream response has been
// validated and the upstream ProxyRestriction has been found to permit
// further proxying. The verified assertion it holds must not be modified;
// MakeProxiedAssertion only reads it.
type ProxyGrant struct {
	// assertion is the verified upstream assertion, as ParseResponse
	// returned it. It is never modified: the remaining proxy permission is
	// computed here and written to the assertions the proxy issues, not to
	// it.
	assertion *Assertion

	// count is the proxy count the upstream assertion leaves for the
	// assertions issued from it: its ProxyRestriction Count minus one, or
	// nil if the upstream did not limit the count.
	count *int

	// audiences are the audiences of the upstream ProxyRestriction, or nil
	// if the upstream did not restrict the proxy audiences.
	audiences []string

	// notOnOrAfter is the earliest of the upstream assertion's validity
	// bounds: Conditions NotOnOrAfter, the bearer SubjectConfirmationData
	// NotOnOrAfter addressed to this proxy, and the earliest AuthnStatement
	// SessionNotOnOrAfter. All three are required of the upstream
	// assertion.
	notOnOrAfter time.Time
}

// VerifyUpstreamResponse verifies the upstream identity provider's response
// received in req at the proxy's assertion consumer service, with the full
// ServiceProvider.ParseResponse validation, and returns the ProxyGrant for
// it. possibleRequestIDs are the IDs of the authentication requests the
// proxy sent to the upstream identity provider, as for ParseResponse.
//
// It returns an error matching ErrProxyDelegation if the upstream
// assertion's ProxyRestriction forbids further proxying (a Count of 0), if
// its audiences and the policy's Audiences do not intersect, or if the
// assertion lacks a validity bound the proxy requires (Conditions
// NotOnOrAfter, a bearer SubjectConfirmationData NotOnOrAfter addressed to
// the proxy, or an AuthnStatement SessionNotOnOrAfter) or such a bound has
// already passed: a bound is not valid at the instant it names.
func (proxy *IdentityProxy) VerifyUpstreamResponse(req *http.Request, possibleRequestIDs []string) (*ProxyGrant, error) {
	if proxy == nil || proxy.ServiceProvider == nil {
		return nil, errors.New("saml: IdentityProxy has no ServiceProvider")
	}
	assertion, err := proxy.ServiceProvider.ParseResponse(req, possibleRequestIDs)
	if err != nil {
		return nil, err
	}
	// ParseResponse has validated the assertion: it has Conditions, a
	// Subject with a bearer confirmation for the proxy, and an
	// AuthnStatement.
	if err := proxy.checkPolicy(); err != nil {
		return nil, err
	}

	// The upstream ProxyRestriction is the upper bound of what the proxy
	// may delegate. A Count of 0 forbids further proxying; a positive Count
	// leaves Count-1 for the assertions the proxy issues.
	var count *int
	var audiences []string
	if restriction := assertion.Conditions.ProxyRestriction; restriction != nil {
		if restriction.Count != nil {
			if *restriction.Count <= 0 {
				return nil, classify(fmt.Errorf("upstream assertion ProxyRestriction Count %d forbids further proxying", *restriction.Count), ErrProxyDelegation)
			}
			remaining := *restriction.Count - 1
			count = &remaining
		}
		audiences = audienceValues(restriction.Audiences)
	}
	// The local policy can only tighten the upstream restriction, so the
	// two must intersect for any downstream service provider to be served.
	if _, err := intersectProxyAudiences(audiences, proxy.Policy.Audiences); err != nil {
		return nil, err
	}

	bound, err := proxy.upstreamValidityBound(assertion)
	if err != nil {
		return nil, err
	}
	if !bound.After(proxy.ServiceProvider.now()) {
		return nil, classify(fmt.Errorf("upstream assertion validity ended at %s", bound), ErrProxyDelegation, ErrExpired)
	}

	return &ProxyGrant{
		assertion:    assertion,
		count:        count,
		audiences:    audiences,
		notOnOrAfter: bound,
	}, nil
}

// checkPolicy checks the local proxy policy for misconfigurations that must
// fail closed.
func (proxy *IdentityProxy) checkPolicy() error {
	if proxy.Policy.MaxCount != nil && *proxy.Policy.MaxCount < 0 {
		return classify(fmt.Errorf("proxy policy MaxCount %d is negative", *proxy.Policy.MaxCount), ErrProxyDelegation)
	}
	return nil
}

// upstreamValidityBound returns the earliest of the validity bounds of the
// verified upstream assertion that a proxied assertion must not exceed: the
// Conditions NotOnOrAfter, the NotOnOrAfter of the bearer
// SubjectConfirmationData addressed to this proxy, and the earliest
// AuthnStatement SessionNotOnOrAfter. The proxy's policy is strict: each of
// them is required, and an assertion missing one is refused rather than
// treated as unbounded.
func (proxy *IdentityProxy) upstreamValidityBound(assertion *Assertion) (time.Time, error) {
	conditions := assertion.Conditions
	if conditions.NotOnOrAfter.IsZero() {
		return time.Time{}, classify(errors.New("upstream assertion Conditions has no NotOnOrAfter"), ErrProxyDelegation, ErrMissingElement)
	}
	bound := conditions.NotOnOrAfter

	var confirmationBound time.Time
	confirmationFound := false
	if assertion.Subject != nil {
		for i := range assertion.Subject.SubjectConfirmations {
			confirmation := &assertion.Subject.SubjectConfirmations[i]
			data := confirmation.SubjectConfirmationData
			if confirmation.Method != bearerSubjectConfirmationMethod || data == nil {
				continue
			}
			if data.Recipient != proxy.ServiceProvider.AcsURL.String() || data.NotOnOrAfter.IsZero() {
				continue
			}
			if !confirmationFound || data.NotOnOrAfter.Before(confirmationBound) {
				confirmationBound, confirmationFound = data.NotOnOrAfter, true
			}
		}
	}
	if !confirmationFound {
		return time.Time{}, classify(errors.New("upstream assertion has no bearer SubjectConfirmationData NotOnOrAfter for this proxy"), ErrProxyDelegation, ErrMissingElement)
	}
	bound = earliest(bound, confirmationBound)

	sessionBound, ok := earliestSessionNotOnOrAfter(assertion)
	if !ok {
		return time.Time{}, classify(errors.New("upstream assertion AuthnStatement has no SessionNotOnOrAfter"), ErrProxyDelegation, ErrMissingElement)
	}
	bound = earliest(bound, sessionBound)

	return bound, nil
}

// MakeProxiedAssertion issues a new assertion for the downstream service
// provider of req, the validated request the proxy's IdentityProvider
// received, on the strength of grant, and signs (and, if the service
// provider publishes an encryption key, encrypts) it with
// IdpAuthnRequest.MakeAssertionEl, as ServeSSO does. req must have been
// built and validated for proxy.IdentityProvider, so that the downstream
// service provider and its assertion consumer service come from the proxy's
// own configuration.
//
// The assertion is made by the IdentityProvider's AssertionMaker (or
// DefaultAssertionMaker) from a Session derived from the verified upstream
// assertion, and then constrained, whatever the maker produced: its
// AudienceRestriction names only the service provider of req, its
// ProxyRestriction carries the remaining proxy count and the audiences
// still allowed (the intersection of the upstream restriction and the
// policy), and its Conditions, SubjectConfirmationData and AuthnStatement
// SessionNotOnOrAfter validity ends at the earliest of the upstream bounds
// and the policy's ValidDuration. The assertion is a new one, with a new ID
// and the downstream Recipient and InResponseTo; the verified upstream
// assertion is not modified.
//
// grant must be a ProxyGrant from VerifyUpstreamResponse; an assertion the
// caller assembled itself is not one, and there is no way to delegate a
// login the upstream did not allow to be proxied by building an ordinary
// Session.
func (proxy *IdentityProxy) MakeProxiedAssertion(req *IdpAuthnRequest, grant *ProxyGrant) error {
	if proxy == nil || proxy.IdentityProvider == nil {
		return errors.New("saml: IdentityProxy has no IdentityProvider")
	}
	if grant == nil || grant.assertion == nil {
		return classify(errors.New("the proxy grant was not produced by VerifyUpstreamResponse"), ErrProxyDelegation)
	}
	if req == nil || req.IDP != proxy.IdentityProvider {
		return classify(errors.New("the request was not made to this IdentityProxy's IdentityProvider"), ErrProxyDelegation)
	}
	if req.ServiceProviderMetadata == nil || req.ACSEndpoint == nil {
		return errNoACSEndpoint
	}
	if err := proxy.checkPolicy(); err != nil {
		return err
	}
	if proxy.Policy.ValidDuration <= 0 {
		return classify(errors.New("the proxy policy has no ValidDuration"), ErrProxyDelegation)
	}

	// The downstream service provider must be one the upstream assertion
	// and the local policy both allow proxying to.
	downstream := req.ServiceProviderMetadata.EntityID
	audiences, err := intersectProxyAudiences(grant.audiences, proxy.Policy.Audiences)
	if err != nil {
		return err
	}
	if audiences != nil && !slices.Contains(audiences, downstream) {
		return classify(fmt.Errorf("service provider %q is not among the audiences the upstream assertion and the local policy allow proxying to", downstream), ErrProxyDelegation, ErrAudienceMismatch)
	}

	// The local policy can only tighten the count the upstream left.
	count := minOptionalCount(grant.count, proxy.Policy.MaxCount)

	now := proxy.IdentityProvider.now()
	bound := earliest(grant.notOnOrAfter, now.Add(proxy.Policy.ValidDuration))
	if !bound.After(now) {
		return classify(fmt.Errorf("the proxied assertion would already be expired (valid until %s)", bound), ErrProxyDelegation, ErrExpired)
	}

	session := proxySessionFromAssertion(grant.assertion, bound, proxy.IdentityProvider.randReader())
	assertionMaker := proxy.IdentityProvider.AssertionMaker
	if assertionMaker == nil {
		assertionMaker = DefaultAssertionMaker{}
	}
	if err := assertionMaker.MakeAssertion(req, session); err != nil {
		return err
	}
	if err := proxy.restrictProxiedAssertion(req, audiences, count, bound, now); err != nil {
		return err
	}
	return req.MakeAssertionEl()
}

// proxySessionFromAssertion returns the Session for the downstream assertion
// made from a verified upstream assertion: the same principal, the original
// authentication time and context, and the upstream attributes.
func proxySessionFromAssertion(assertion *Assertion, bound time.Time, randReader io.Reader) *Session {
	session := &Session{
		ID:         fmt.Sprintf("id-%x", randomBytes(randReader, 20)),
		Index:      fmt.Sprintf("id-%x", randomBytes(randReader, 20)),
		ExpireTime: bound,
	}
	if assertion.Subject != nil && assertion.Subject.NameID != nil {
		session.NameID = assertion.Subject.NameID.Value
		session.NameIDFormat = assertion.Subject.NameID.Format
	}
	for i := range assertion.AuthnStatements {
		statement := &assertion.AuthnStatements[i]
		if session.CreateTime.IsZero() {
			session.CreateTime = statement.AuthnInstant
		}
		if session.AuthnContextClassRef == "" && statement.AuthnContext.AuthnContextClassRef != nil {
			session.AuthnContextClassRef = statement.AuthnContext.AuthnContextClassRef.Value
		}
	}
	for _, statement := range assertion.AttributeStatements {
		session.CustomAttributes = append(session.CustomAttributes, statement.Attributes...)
	}
	return session
}

// restrictProxiedAssertion constrains the assertion an AssertionMaker made
// for req to what the proxy may grant: only the downstream service provider
// as audience, the remaining proxy count and still-allowed audiences in a
// ProxyRestriction, validity bounded by bound, and a bearer confirmation for
// the downstream request. The assertion gets a new ID and IssueInstant: it
// is a new assertion, and never reuses the upstream confirmation data.
func (proxy *IdentityProxy) restrictProxiedAssertion(req *IdpAuthnRequest, audiences []string, count *int, bound, now time.Time) error {
	assertion := req.Assertion
	if assertion == nil {
		return errors.New("the AssertionMaker did not make an assertion")
	}
	if assertion.Subject == nil {
		return classify(errors.New("the AssertionMaker's assertion has no Subject"), ErrMissingElement)
	}

	assertion.ID = fmt.Sprintf("id-%x", randomBytes(proxy.IdentityProvider.randReader(), 20))
	assertion.IssueInstant = now

	if assertion.Conditions == nil {
		assertion.Conditions = &Conditions{}
	}
	// Only the service provider of this request is granted.
	assertion.Conditions.AudienceRestrictions = []AudienceRestriction{{
		Audience: Audience{Value: req.ServiceProviderMetadata.EntityID},
	}}
	assertion.Conditions.NotOnOrAfter = earliestNonZero(assertion.Conditions.NotOnOrAfter, bound)

	// The proxy permission the downstream service provider gets: the
	// remaining count and the audiences still allowed, so that a proxy
	// downstream can evaluate them in turn.
	restriction := &ProxyRestriction{}
	if count != nil {
		remaining := *count
		restriction.Count = &remaining
	}
	for _, audience := range audiences {
		restriction.Audiences = append(restriction.Audiences, Audience{Value: audience})
	}
	assertion.Conditions.ProxyRestriction = restriction

	// The bearer confirmations confirm the subject to the downstream
	// service provider: its Recipient, its request and the bounded
	// validity, never the upstream confirmation data.
	bearer := false
	for i := range assertion.Subject.SubjectConfirmations {
		confirmation := &assertion.Subject.SubjectConfirmations[i]
		if confirmation.Method != bearerSubjectConfirmationMethod {
			continue
		}
		bearer = true
		if confirmation.SubjectConfirmationData == nil {
			confirmation.SubjectConfirmationData = &SubjectConfirmationData{}
		}
		data := confirmation.SubjectConfirmationData
		data.Recipient = req.ACSEndpoint.Location
		data.InResponseTo = req.Request.ID
		data.NotOnOrAfter = earliestNonZero(data.NotOnOrAfter, bound)
	}
	if !bearer {
		assertion.Subject.SubjectConfirmations = append(assertion.Subject.SubjectConfirmations, SubjectConfirmation{
			Method: bearerSubjectConfirmationMethod,
			SubjectConfirmationData: &SubjectConfirmationData{
				Recipient:    req.ACSEndpoint.Location,
				InResponseTo: req.Request.ID,
				NotOnOrAfter: bound,
			},
		})
	}

	// The session the assertion establishes ends with the same bound, so
	// that a proxy downstream has the SessionNotOnOrAfter it requires.
	for i := range assertion.AuthnStatements {
		statement := &assertion.AuthnStatements[i]
		if statement.SessionNotOnOrAfter == nil || statement.SessionNotOnOrAfter.After(bound) {
			sessionEnd := bound
			statement.SessionNotOnOrAfter = &sessionEnd
		}
	}
	return nil
}

// intersectProxyAudiences returns the audiences both the upstream
// ProxyRestriction and the local policy allow, in the upstream order. A nil
// (or empty) list on either side means that side does not restrict the
// audiences; the result is nil only when neither does. It is an error
// matching ErrProxyDelegation and ErrAudienceMismatch when both restrict and
// the intersection is empty.
func intersectProxyAudiences(upstream, local []string) ([]string, error) {
	if len(upstream) == 0 {
		return slices.Clone(local), nil
	}
	if len(local) == 0 {
		return slices.Clone(upstream), nil
	}
	var rv []string
	for _, audience := range upstream {
		if slices.Contains(local, audience) {
			rv = append(rv, audience)
		}
	}
	if len(rv) == 0 {
		return nil, classify(fmt.Errorf("the upstream ProxyRestriction audiences %v and the local proxy policy audiences %v do not intersect", upstream, local), ErrProxyDelegation, ErrAudienceMismatch)
	}
	return rv, nil
}

// minOptionalCount returns the tighter of two optional proxy counts: the
// non-nil one, or the smaller if both are set. nil means unlimited.
func minOptionalCount(a, b *int) *int {
	if a == nil {
		return b
	}
	if b == nil || *a < *b {
		return a
	}
	return b
}

// earliestNonZero returns bound if t is the zero time, and the earlier of
// the two otherwise.
func earliestNonZero(t, bound time.Time) time.Time {
	if t.IsZero() {
		return bound
	}
	return earliest(t, bound)
}

// audienceValues returns the values of audiences, or nil if there are none.
func audienceValues(audiences []Audience) []string {
	if len(audiences) == 0 {
		return nil
	}
	rv := make([]string, 0, len(audiences))
	for _, audience := range audiences {
		rv = append(rv, audience.Value)
	}
	return rv
}
