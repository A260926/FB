package saml

import (
	"encoding/base64"
	"encoding/xml"
	"net/http"
	"net/url"
	"os"
	"strings"
	"testing"
	"time"

	"github.com/beevik/etree"
	dsig "github.com/russellhaering/goxmldsig"
	"gotest.tools/v3/assert"
	is "gotest.tools/v3/assert/cmp"
	"gotest.tools/v3/golden"

	"github.com/crewjam/saml/logger"
)

// proxyTestNow is the fixed time of the proxy delegation tests, within the
// validity period of the test certificates (idp_cert.pem and sp_cert.pem,
// 2013-10-02 to 2014-10-02).
var proxyTestNow = time.Date(2014, 1, 15, 12, 0, 0, 0, time.UTC)

// proxyTestbed is an in-process identity proxy topology: one upstream
// identity provider, one proxy (a ServiceProvider facing the upstream IdP
// and an IdentityProvider facing the downstream service providers) and two
// downstream service providers. No server is started; requests and responses
// are carried between the parties as *http.Request values.
type proxyTestbed struct {
	now time.Time

	upstreamIDP *IdentityProvider
	proxySP     *ServiceProvider
	proxyIDP    *IdentityProvider
	sp1         *ServiceProvider
	sp2         *ServiceProvider
	proxy       *IdentityProxy
	randReader  *testRandomReader

	upstreamSession *Session

	// upstream assertion shape, applied by upstreamResponse
	upstreamProxyRestriction         *ProxyRestriction
	upstreamConditionsNotOnOrAfter   time.Time
	upstreamConfirmationNotOnOrAfter time.Time
	upstreamSessionNotOnOrAfter      *time.Time
}

func newProxyTestbed(t *testing.T) *proxyTestbed {
	t.Helper()
	now := proxyTestNow
	clock := dsig.NewFakeClockAt(now)
	// One shared deterministic source of randomness, so that every ID the
	// parties generate is distinct.
	randReader := &testRandomReader{}

	upstreamKey := mustParsePrivateKey(golden.Get(t, "idp_key.pem"))
	upstreamCert := mustParseCertificate(golden.Get(t, "idp_cert.pem"))
	proxyKey := mustParsePrivateKey(golden.Get(t, "sp_key.pem"))
	proxyCert := mustParseCertificate(golden.Get(t, "sp_cert.pem"))

	tb := &proxyTestbed{now: now, randReader: randReader}

	tb.proxySP = &ServiceProvider{
		Key:         proxyKey,
		Certificate: proxyCert,
		MetadataURL: mustParseURL("https://proxy.example.com/saml/metadata"),
		AcsURL:      mustParseURL("https://proxy.example.com/saml/acs"),
		Clock:       clock,
		Rand:        randReader,
	}
	tb.sp1 = &ServiceProvider{
		MetadataURL: mustParseURL("https://sp1.example.com/saml/metadata"),
		AcsURL:      mustParseURL("https://sp1.example.com/saml/acs"),
		Clock:       clock,
		Rand:        randReader,
	}
	tb.sp2 = &ServiceProvider{
		MetadataURL: mustParseURL("https://sp2.example.com/saml/metadata"),
		AcsURL:      mustParseURL("https://sp2.example.com/saml/acs"),
		Clock:       clock,
		Rand:        randReader,
	}

	tb.upstreamIDP = &IdentityProvider{
		Key:         upstreamKey,
		Certificate: upstreamCert,
		Logger:      logger.DefaultLogger,
		MetadataURL: mustParseURL("https://upstream-idp.example.com/saml/metadata"),
		SSOURL:      mustParseURL("https://upstream-idp.example.com/saml/sso"),
		Clock:       clock,
		Rand:        randReader,
	}
	tb.proxyIDP = &IdentityProvider{
		Key:         proxyKey,
		Certificate: proxyCert,
		Logger:      logger.DefaultLogger,
		MetadataURL: mustParseURL("https://proxy-idp.example.com/saml/metadata"),
		SSOURL:      mustParseURL("https://proxy-idp.example.com/saml/sso"),
		// Keep the IdP's own validity allowance out of the way of the proxy
		// bounds under test: the issued validity is bounded by the proxy
		// policy, not by MaxIssueDelay.
		MaxIssueDelay: 2 * time.Hour,
		Clock:         clock,
		Rand:          randReader,
	}

	serviceProviders := map[string]*EntityDescriptor{
		tb.proxySP.MetadataURL.String(): tb.proxySP.Metadata(),
		tb.sp1.MetadataURL.String():     tb.sp1.Metadata(),
		tb.sp2.MetadataURL.String():     tb.sp2.Metadata(),
	}
	tb.proxyIDP.ServiceProviderProvider = &mockServiceProviderProvider{
		GetServiceProviderFunc: func(_ *http.Request, serviceProviderID string) (*EntityDescriptor, error) {
			if metadata, ok := serviceProviders[serviceProviderID]; ok {
				return metadata, nil
			}
			return nil, os.ErrNotExist
		},
	}
	tb.upstreamIDP.ServiceProviderProvider = &mockServiceProviderProvider{
		GetServiceProviderFunc: func(_ *http.Request, serviceProviderID string) (*EntityDescriptor, error) {
			if serviceProviderID == tb.proxySP.MetadataURL.String() {
				return tb.proxySP.Metadata(), nil
			}
			return nil, os.ErrNotExist
		},
	}

	tb.proxySP.IDPMetadata = tb.upstreamIDP.Metadata()
	tb.sp1.IDPMetadata = tb.proxyIDP.Metadata()
	tb.sp2.IDPMetadata = tb.proxyIDP.Metadata()

	tb.proxy = &IdentityProxy{
		ServiceProvider:  tb.proxySP,
		IdentityProvider: tb.proxyIDP,
		Policy: ProxyPolicy{
			ValidDuration: 30 * time.Minute,
		},
	}

	tb.upstreamSession = &Session{
		ID:                   "upstream-session",
		NameID:               "alice",
		NameIDFormat:         string(PersistentNameIDFormat),
		UserName:             "alice",
		UserEmail:            "alice@example.com",
		CreateTime:           now.Add(-1 * time.Hour),
		AuthnContextClassRef: string(AuthnContextX509),
		CustomAttributes: []Attribute{{
			FriendlyName: "Department",
			Name:         "department",
			NameFormat:   "urn:oasis:names:tc:SAML:2.0:attrname-format:basic",
			Values:       []AttributeValue{{Type: "xs:string", Value: "engineering"}},
		}},
	}

	tb.upstreamConditionsNotOnOrAfter = now.Add(1 * time.Hour)
	tb.upstreamConfirmationNotOnOrAfter = now.Add(1 * time.Hour)
	sessionEnd := now.Add(2 * time.Hour)
	tb.upstreamSessionNotOnOrAfter = &sessionEnd

	return tb
}

// proxyUpstreamAssertionMaker is the upstream IdP's AssertionMaker: the
// default assertion plus the ProxyRestriction and validity bounds the test
// configures on the testbed.
type proxyUpstreamAssertionMaker struct {
	proxyRestriction         *ProxyRestriction
	conditionsNotOnOrAfter   time.Time
	confirmationNotOnOrAfter time.Time
	sessionNotOnOrAfter      *time.Time
}

func (m proxyUpstreamAssertionMaker) MakeAssertion(req *IdpAuthnRequest, session *Session) error {
	if err := (DefaultAssertionMaker{}).MakeAssertion(req, session); err != nil {
		return err
	}
	assertion := req.Assertion
	assertion.Conditions.NotOnOrAfter = m.conditionsNotOnOrAfter
	assertion.Conditions.ProxyRestriction = m.proxyRestriction
	for i := range assertion.Subject.SubjectConfirmations {
		if data := assertion.Subject.SubjectConfirmations[i].SubjectConfirmationData; data != nil {
			data.NotOnOrAfter = m.confirmationNotOnOrAfter
		}
	}
	for i := range assertion.AuthnStatements {
		assertion.AuthnStatements[i].SessionNotOnOrAfter = m.sessionNotOnOrAfter
	}
	return nil
}

// upstreamResponse runs the upstream login: the proxy's ServiceProvider
// makes an authentication request, the upstream IdP answers it with a
// signed (and, the proxy publishes an encryption key, encrypted) response,
// and the response is returned as the POST request the proxy's assertion
// consumer service would receive, with the authentication request ID.
func (tb *proxyTestbed) upstreamResponse(t *testing.T) (*http.Request, string) {
	t.Helper()
	tb.upstreamIDP.AssertionMaker = proxyUpstreamAssertionMaker{
		proxyRestriction:         tb.upstreamProxyRestriction,
		conditionsNotOnOrAfter:   tb.upstreamConditionsNotOnOrAfter,
		confirmationNotOnOrAfter: tb.upstreamConfirmationNotOnOrAfter,
		sessionNotOnOrAfter:      tb.upstreamSessionNotOnOrAfter,
	}

	authnRequest, err := tb.proxySP.MakeAuthenticationRequest(tb.upstreamIDP.SSOURL.String(), HTTPPostBinding, HTTPPostBinding)
	assert.Check(t, err)
	req := postSAMLRequest(t, tb.upstreamIDP, authnRequest)
	assert.Check(t, req.Validate())
	assert.Check(t, tb.upstreamIDP.AssertionMaker.MakeAssertion(req, tb.upstreamSession))
	assert.Check(t, req.MakeResponse())
	return responseRequest(t, req, tb.proxySP.AcsURL), authnRequest.ID
}

// downstreamRequest returns the proxy IdentityProvider's validated request
// for an authentication request of the downstream service provider sp, and
// the authentication request ID.
func (tb *proxyTestbed) downstreamRequest(t *testing.T, sp *ServiceProvider) (*IdpAuthnRequest, string) {
	t.Helper()
	authnRequest, err := sp.MakeAuthenticationRequest(tb.proxyIDP.SSOURL.String(), HTTPPostBinding, HTTPPostBinding)
	assert.Check(t, err)
	req := postSAMLRequest(t, tb.proxyIDP, authnRequest)
	assert.Check(t, req.Validate())
	return req, authnRequest.ID
}

// postSAMLRequest delivers an authentication request to an IdP with the
// HTTP-POST binding and returns the IdP's request for it.
func postSAMLRequest(t *testing.T, idp *IdentityProvider, authnRequest *AuthnRequest) *IdpAuthnRequest {
	t.Helper()
	buf, err := xml.Marshal(authnRequest)
	assert.Check(t, err)
	form := url.Values{}
	form.Set("SAMLRequest", base64.StdEncoding.EncodeToString(buf))
	r, err := http.NewRequest("POST", idp.SSOURL.String(), strings.NewReader(form.Encode()))
	assert.Check(t, err)
	r.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	req, err := NewIdpAuthnRequest(idp, r)
	assert.Check(t, err)
	return req
}

// responseRequest serializes the response of a fulfilled IdpAuthnRequest as
// the POST request the assertion consumer service at acsURL would receive.
func responseRequest(t *testing.T, req *IdpAuthnRequest, acsURL url.URL) *http.Request {
	t.Helper()
	if req.ResponseEl == nil {
		assert.Check(t, req.MakeResponse())
	}
	doc := etree.NewDocument()
	doc.SetRoot(req.ResponseEl)
	buf, err := doc.WriteToBytes()
	assert.Check(t, err)
	form := url.Values{}
	form.Set("SAMLResponse", base64.StdEncoding.EncodeToString(buf))
	return &http.Request{PostForm: form, URL: &acsURL}
}

// issue runs the proxy issuance for a downstream service provider and
// returns the assertion the service provider verifies, the IdP request and
// the authentication request ID.
func (tb *proxyTestbed) issue(t *testing.T, proxy *IdentityProxy, sp *ServiceProvider, grant *ProxyGrant) (*Assertion, *IdpAuthnRequest, string) {
	t.Helper()
	req, requestID := tb.downstreamRequest(t, sp)
	assert.Check(t, proxy.MakeProxiedAssertion(req, grant))
	assertion, err := sp.ParseResponse(responseRequest(t, req, sp.AcsURL), []string{requestID})
	assert.Check(t, err)
	return assertion, req, requestID
}

// verify returns the grant for the upstream response built by
// upstreamResponse, requiring that it succeeds.
func (tb *proxyTestbed) verify(t *testing.T, proxy *IdentityProxy) *ProxyGrant {
	t.Helper()
	r, requestID := tb.upstreamResponse(t)
	grant, err := proxy.VerifyUpstreamResponse(r, []string{requestID})
	assert.Check(t, err)
	return grant
}

// tamperedResponseRequest returns request with old replaced by new in the
// decoded SAMLResponse it carries, invalidating its signature.
func tamperedResponseRequest(t *testing.T, r *http.Request, old, new string) *http.Request {
	t.Helper()
	raw, err := base64.StdEncoding.DecodeString(r.PostForm.Get("SAMLResponse"))
	assert.Check(t, err)
	tampered := strings.Replace(string(raw), old, new, 1)
	assert.Assert(t, tampered != string(raw), "the response does not contain %q", old)
	form := url.Values{}
	form.Set("SAMLResponse", base64.StdEncoding.EncodeToString([]byte(tampered)))
	return &http.Request{PostForm: form, URL: r.URL}
}

func intPtr(i int) *int { return &i }

// proxyTestAttributeValue returns the first value of the attribute name in
// assertion, or "".
func proxyTestAttributeValue(assertion *Assertion, name string) string {
	for _, statement := range assertion.AttributeStatements {
		for _, attribute := range statement.Attributes {
			if attribute.Name == name && len(attribute.Values) > 0 {
				return attribute.Values[0].Value
			}
		}
	}
	return ""
}

// TestProxyDelegationRoundtrip is the basic proxy delegation: the proxy
// verifies the upstream login and issues a new assertion to a downstream
// service provider, which verifies it in turn.
func TestProxyDelegationRoundtrip(t *testing.T) {
	tb := newProxyTestbed(t)

	// The upstream response is verified by ParseResponse as for any login.
	upstreamReq, upstreamRequestID := tb.upstreamResponse(t)
	upstreamAssertion, err := tb.proxySP.ParseResponse(upstreamReq, []string{upstreamRequestID})
	assert.Check(t, err)
	assert.Check(t, is.Equal("alice", upstreamAssertion.Subject.NameID.Value))

	grant, err := tb.proxy.VerifyUpstreamResponse(upstreamReq, []string{upstreamRequestID})
	assert.Check(t, err)

	assertion, _, requestID := tb.issue(t, tb.proxy, tb.sp1, grant)

	// The downstream assertion is a new assertion for the downstream
	// service provider: new ID, downstream Recipient and InResponseTo, and
	// only the downstream audience.
	assert.Assert(t, assertion.ID != "")
	assert.Assert(t, assertion.ID != upstreamAssertion.ID)
	assert.Check(t, is.Equal(tb.proxyIDP.MetadataURL.String(), assertion.Issuer.Value))
	assert.Check(t, is.Equal("alice", assertion.Subject.NameID.Value))
	assert.Check(t, is.Equal(string(PersistentNameIDFormat), assertion.Subject.NameID.Format))

	assert.Assert(t, is.Len(assertion.Conditions.AudienceRestrictions, 1))
	assert.Check(t, is.Equal(tb.sp1.MetadataURL.String(), assertion.Conditions.AudienceRestrictions[0].Audience.Value))

	confirmations := assertion.Subject.SubjectConfirmations
	assert.Assert(t, is.Len(confirmations, 1))
	data := confirmations[0].SubjectConfirmationData
	assert.Check(t, is.Equal(tb.sp1.AcsURL.String(), data.Recipient))
	assert.Check(t, is.Equal(requestID, data.InResponseTo))
	assert.Assert(t, data.InResponseTo != upstreamAssertion.Subject.SubjectConfirmations[0].SubjectConfirmationData.InResponseTo)

	// The validity is bounded by the local policy (30 minutes), which is
	// earlier than every upstream bound, and the bound is written to all
	// three places the next hop requires.
	bound := tb.now.Add(30 * time.Minute)
	assert.Check(t, is.DeepEqual(bound, assertion.Conditions.NotOnOrAfter))
	assert.Check(t, is.DeepEqual(bound, data.NotOnOrAfter))
	assert.Assert(t, is.Len(assertion.AuthnStatements, 1))
	assert.Assert(t, assertion.AuthnStatements[0].SessionNotOnOrAfter != nil)
	assert.Check(t, is.DeepEqual(bound, *assertion.AuthnStatements[0].SessionNotOnOrAfter))

	// The upstream had no ProxyRestriction: the proxy writes one that
	// passes on the absence of a limit.
	assert.Assert(t, assertion.Conditions.ProxyRestriction != nil)
	assert.Check(t, assertion.Conditions.ProxyRestriction.Count == nil)
	assert.Check(t, is.Len(assertion.Conditions.ProxyRestriction.Audiences, 0))

	// The authentication context, the authentication instant and the
	// attributes of the upstream login are propagated.
	assert.Check(t, is.DeepEqual(tb.now.Add(-1*time.Hour), assertion.AuthnStatements[0].AuthnInstant))
	assert.Check(t, is.Equal(string(AuthnContextX509), assertion.AuthnStatements[0].AuthnContext.AuthnContextClassRef.Value))
	assert.Check(t, is.Equal("engineering", proxyTestAttributeValue(assertion, "department")))
	assert.Check(t, is.Equal("alice@example.com", proxyTestAttributeValue(assertion, "urn:oid:0.9.2342.19200300.100.1.3")))

	// The grant is not used up: the proxy logs the user into the second
	// service provider with the same verified login, and the verified
	// upstream assertion is unchanged by the first issuance.
	assertion2, _, _ := tb.issue(t, tb.proxy, tb.sp2, grant)
	assert.Check(t, is.Equal(tb.sp2.MetadataURL.String(), assertion2.Conditions.AudienceRestrictions[0].Audience.Value))
	assert.Assert(t, assertion2.ID != assertion.ID)
	assert.Check(t, is.Equal("alice", upstreamAssertion.Subject.NameID.Value))
}

// TestProxyDelegationCount covers the ProxyRestriction Count: absent means
// unlimited, 0 forbids proxying, a positive count is decremented by each
// issuance, and the local policy can tighten but not loosen it.
func TestProxyDelegationCount(t *testing.T) {
	t.Run("Zero", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(0)}
		r, requestID := tb.upstreamResponse(t)
		_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
	})

	t.Run("Negative", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(-1)}
		r, requestID := tb.upstreamResponse(t)
		_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
	})

	t.Run("One", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(1)}
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		// One indirection was allowed, and it is used up: the issued
		// assertion forbids further proxying.
		assert.Assert(t, assertion.Conditions.ProxyRestriction.Count != nil)
		assert.Check(t, is.Equal(0, *assertion.Conditions.ProxyRestriction.Count))
	})

	t.Run("Absent", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{}
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		assert.Assert(t, assertion.Conditions.ProxyRestriction != nil)
		assert.Check(t, assertion.Conditions.ProxyRestriction.Count == nil)
	})

	t.Run("LocalTightens", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(5)}
		tb.proxy.Policy.MaxCount = intPtr(2)
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		assert.Assert(t, assertion.Conditions.ProxyRestriction.Count != nil)
		assert.Check(t, is.Equal(2, *assertion.Conditions.ProxyRestriction.Count))
	})

	t.Run("LocalCannotLoosen", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(2)}
		tb.proxy.Policy.MaxCount = intPtr(5)
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		assert.Assert(t, assertion.Conditions.ProxyRestriction.Count != nil)
		assert.Check(t, is.Equal(1, *assertion.Conditions.ProxyRestriction.Count))
	})

	t.Run("LocalOnly", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.proxy.Policy.MaxCount = intPtr(3)
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		assert.Assert(t, assertion.Conditions.ProxyRestriction.Count != nil)
		assert.Check(t, is.Equal(3, *assertion.Conditions.ProxyRestriction.Count))
	})

	t.Run("IssueTwiceKeepsCount", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(5)}
		grant := tb.verify(t, tb.proxy)
		first, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		second, _, _ := tb.issue(t, tb.proxy, tb.sp2, grant)
		// The count is decremented per hop, not per issuance, and the
		// verified upstream assertion is not modified by issuing.
		assert.Check(t, is.Equal(4, *first.Conditions.ProxyRestriction.Count))
		assert.Check(t, is.Equal(4, *second.Conditions.ProxyRestriction.Count))
	})
}

// TestProxyDelegationAudienceIntersection covers the ProxyRestriction
// audiences: the downstream service provider must be allowed by both the
// upstream assertion and the local policy, and the issued assertion carries
// the intersection.
func TestProxyDelegationAudienceIntersection(t *testing.T) {
	t.Run("Intersection", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{
			Audiences: []Audience{{Value: tb.sp1.MetadataURL.String()}, {Value: tb.sp2.MetadataURL.String()}},
		}
		tb.proxy.Policy.Audiences = []string{tb.proxySP.MetadataURL.String(), tb.sp1.MetadataURL.String()}
		grant := tb.verify(t, tb.proxy)

		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		// The issued ProxyRestriction carries the intersection only.
		assert.Assert(t, is.Len(assertion.Conditions.ProxyRestriction.Audiences, 1))
		assert.Check(t, is.Equal(tb.sp1.MetadataURL.String(), assertion.Conditions.ProxyRestriction.Audiences[0].Value))

		// sp2 is allowed by the upstream but not by the local policy.
		req, _ := tb.downstreamRequest(t, tb.sp2)
		err := tb.proxy.MakeProxiedAssertion(req, grant)
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
		assert.Check(t, is.ErrorIs(err, ErrAudienceMismatch))
	})

	t.Run("EmptyIntersectionFails", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{
			Audiences: []Audience{{Value: tb.sp2.MetadataURL.String()}},
		}
		tb.proxy.Policy.Audiences = []string{tb.sp1.MetadataURL.String()}
		r, requestID := tb.upstreamResponse(t)
		_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
		assert.Check(t, is.ErrorIs(err, ErrAudienceMismatch))
	})

	t.Run("UpstreamUnrestricted", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.proxy.Policy.Audiences = []string{tb.sp1.MetadataURL.String()}
		grant := tb.verify(t, tb.proxy)

		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		assert.Assert(t, is.Len(assertion.Conditions.ProxyRestriction.Audiences, 1))
		assert.Check(t, is.Equal(tb.sp1.MetadataURL.String(), assertion.Conditions.ProxyRestriction.Audiences[0].Value))

		req, _ := tb.downstreamRequest(t, tb.sp2)
		err := tb.proxy.MakeProxiedAssertion(req, grant)
		assert.Check(t, is.ErrorIs(err, ErrAudienceMismatch))
	})

	t.Run("LocalUnrestricted", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamProxyRestriction = &ProxyRestriction{
			Audiences: []Audience{{Value: tb.sp1.MetadataURL.String()}, {Value: tb.sp2.MetadataURL.String()}},
		}
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp2, grant)
		assert.Assert(t, is.Len(assertion.Conditions.ProxyRestriction.Audiences, 2))
	})
}

// TestProxyDelegationValidityBounds covers the validity bounds of the
// proxied assertion: the earliest of the upstream bounds and the local
// validity wins, a missing required bound is refused, and a bound is
// expired at the instant it names.
func TestProxyDelegationValidityBounds(t *testing.T) {
	t.Run("LocalValidityWins", func(t *testing.T) {
		tb := newProxyTestbed(t)
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		bound := tb.now.Add(30 * time.Minute)
		assert.Check(t, is.DeepEqual(bound, assertion.Conditions.NotOnOrAfter))
		assert.Check(t, is.DeepEqual(bound, assertion.Subject.SubjectConfirmations[0].SubjectConfirmationData.NotOnOrAfter))
		assert.Check(t, is.DeepEqual(bound, *assertion.AuthnStatements[0].SessionNotOnOrAfter))
	})

	t.Run("UpstreamConfirmationWins", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamConfirmationNotOnOrAfter = tb.now.Add(45 * time.Minute)
		tb.proxy.Policy.ValidDuration = 3 * time.Hour
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		bound := tb.now.Add(45 * time.Minute)
		assert.Check(t, is.DeepEqual(bound, assertion.Conditions.NotOnOrAfter))
		assert.Check(t, is.DeepEqual(bound, *assertion.AuthnStatements[0].SessionNotOnOrAfter))
	})

	t.Run("UpstreamSessionWins", func(t *testing.T) {
		tb := newProxyTestbed(t)
		sessionEnd := tb.now.Add(20 * time.Minute)
		tb.upstreamSessionNotOnOrAfter = &sessionEnd
		grant := tb.verify(t, tb.proxy)
		assertion, _, _ := tb.issue(t, tb.proxy, tb.sp1, grant)
		assert.Check(t, is.DeepEqual(sessionEnd, assertion.Conditions.NotOnOrAfter))
		assert.Check(t, is.DeepEqual(sessionEnd, *assertion.AuthnStatements[0].SessionNotOnOrAfter))
	})

	t.Run("EqualIsExpired", func(t *testing.T) {
		// A bound is not valid at the instant it names. ParseResponse
		// still accepts these assertions (its clock skew allows the
		// boundary), but the proxy's strict policy refuses them.
		t.Run("Conditions", func(t *testing.T) {
			tb := newProxyTestbed(t)
			tb.upstreamConditionsNotOnOrAfter = tb.now
			r, requestID := tb.upstreamResponse(t)
			_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
			assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
			assert.Check(t, is.ErrorIs(err, ErrExpired))
		})
		t.Run("SubjectConfirmation", func(t *testing.T) {
			tb := newProxyTestbed(t)
			tb.upstreamConfirmationNotOnOrAfter = tb.now
			r, requestID := tb.upstreamResponse(t)
			_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
			assert.Check(t, is.ErrorIs(err, ErrExpired))
		})
		t.Run("Session", func(t *testing.T) {
			tb := newProxyTestbed(t)
			sessionEnd := tb.now
			tb.upstreamSessionNotOnOrAfter = &sessionEnd
			r, requestID := tb.upstreamResponse(t)
			_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
			assert.Check(t, is.ErrorIs(err, ErrExpired))
		})
	})

	t.Run("EqualIsExpiredAtIssuance", func(t *testing.T) {
		tb := newProxyTestbed(t)
		// The upstream bounds leave 30 minutes, as does the local policy.
		tb.upstreamConditionsNotOnOrAfter = tb.now.Add(30 * time.Minute)
		tb.upstreamConfirmationNotOnOrAfter = tb.now.Add(30 * time.Minute)
		sessionEnd := tb.now.Add(30 * time.Minute)
		tb.upstreamSessionNotOnOrAfter = &sessionEnd
		grant := tb.verify(t, tb.proxy)
		// By the time the proxy issues, the remaining validity has run
		// out: the bound equals the current time.
		tb.proxyIDP.Clock = dsig.NewFakeClockAt(tb.now.Add(30 * time.Minute))
		req, _ := tb.downstreamRequest(t, tb.sp1)
		err := tb.proxy.MakeProxiedAssertion(req, grant)
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
		assert.Check(t, is.ErrorIs(err, ErrExpired))
	})

	t.Run("MissingSessionBound", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamSessionNotOnOrAfter = nil
		r, requestID := tb.upstreamResponse(t)
		_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
		assert.Check(t, is.ErrorIs(err, ErrMissingElement))
	})

	t.Run("MissingConditionsBound", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamConditionsNotOnOrAfter = time.Time{}
		r, requestID := tb.upstreamResponse(t)
		_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
		assert.Check(t, is.ErrorIs(err, ErrMissingElement))
	})

	t.Run("MissingConfirmationBound", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.upstreamConfirmationNotOnOrAfter = time.Time{}
		r, requestID := tb.upstreamResponse(t)
		// A bearer SubjectConfirmationData without NotOnOrAfter is
		// rejected already by ParseResponse.
		_, err := tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
		assert.Check(t, is.ErrorIs(err, ErrExpired))
	})

	t.Run("MissingLocalValidity", func(t *testing.T) {
		tb := newProxyTestbed(t)
		tb.proxy.Policy.ValidDuration = 0
		grant := tb.verify(t, tb.proxy)
		req, _ := tb.downstreamRequest(t, tb.sp1)
		err := tb.proxy.MakeProxiedAssertion(req, grant)
		assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
	})
}

// TestProxyDelegationTwoHops delegates twice in a row: the upstream IdP
// allows two indirections, the proxy issues an assertion to itself and
// verifies it as the upstream of a second hop, and the second assertion
// goes to a downstream service provider with the count used up.
func TestProxyDelegationTwoHops(t *testing.T) {
	tb := newProxyTestbed(t)
	tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(2)}

	// The proxy's second ServiceProvider faces the proxy's own IdP, for
	// the second hop.
	proxySP2 := &ServiceProvider{
		Key:         tb.proxySP.Key,
		Certificate: tb.proxySP.Certificate,
		MetadataURL: tb.proxySP.MetadataURL,
		AcsURL:      tb.proxySP.AcsURL,
		IDPMetadata: tb.proxyIDP.Metadata(),
		Clock:       dsig.NewFakeClockAt(tb.now),
		Rand:        tb.randReader,
	}
	proxy2 := &IdentityProxy{
		ServiceProvider:  proxySP2,
		IdentityProvider: tb.proxyIDP,
		Policy:           tb.proxy.Policy,
	}

	// First hop: the proxy verifies the upstream login and issues an
	// assertion to itself.
	grant0 := tb.verify(t, tb.proxy)
	req1, requestID1 := tb.downstreamRequest(t, proxySP2)
	assert.Check(t, tb.proxy.MakeProxiedAssertion(req1, grant0))
	hop1 := responseRequest(t, req1, proxySP2.AcsURL)

	assertion1, err := proxySP2.ParseResponse(hop1, []string{requestID1})
	assert.Check(t, err)
	assert.Assert(t, assertion1.Conditions.ProxyRestriction.Count != nil)
	assert.Check(t, is.Equal(1, *assertion1.Conditions.ProxyRestriction.Count))

	// Second hop: the proxy verifies its own assertion and issues to the
	// downstream service provider.
	grant1, err := proxy2.VerifyUpstreamResponse(hop1, []string{requestID1})
	assert.Check(t, err)
	assertion2, _, _ := tb.issue(t, proxy2, tb.sp1, grant1)
	assert.Check(t, is.Equal("alice", assertion2.Subject.NameID.Value))
	assert.Assert(t, assertion2.Conditions.ProxyRestriction.Count != nil)
	assert.Check(t, is.Equal(0, *assertion2.Conditions.ProxyRestriction.Count))

	// A third hop is forbidden: the count is used up.
	req3, requestID3 := tb.downstreamRequest(t, proxySP2)
	assert.Check(t, proxy2.MakeProxiedAssertion(req3, grant1))
	hop3 := responseRequest(t, req3, proxySP2.AcsURL)
	_, err = proxy2.VerifyUpstreamResponse(hop3, []string{requestID3})
	assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
}

// TestProxyDelegationCorruptedSignature rejects tampered responses at both
// verification steps.
func TestProxyDelegationCorruptedSignature(t *testing.T) {
	tb := newProxyTestbed(t)

	// A tampered upstream response fails the proxy's ParseResponse
	// signature check.
	r, requestID := tb.upstreamResponse(t)
	tampered := tamperedResponseRequest(t, r, "upstream-idp.example.com", "evil-idp.example.com")
	_, err := tb.proxy.VerifyUpstreamResponse(tampered, []string{requestID})
	assert.Check(t, is.ErrorIs(err, ErrInvalidSignature))

	// A tampered proxy response fails the downstream service provider's
	// signature check.
	grant := tb.verify(t, tb.proxy)
	req, downstreamRequestID := tb.downstreamRequest(t, tb.sp1)
	assert.Check(t, tb.proxy.MakeProxiedAssertion(req, grant))
	downstreamResponse := responseRequest(t, req, tb.sp1.AcsURL)
	tampered = tamperedResponseRequest(t, downstreamResponse, ">alice<", ">mallory<")
	_, err = tb.sp1.ParseResponse(tampered, []string{downstreamRequestID})
	assert.Check(t, is.ErrorIs(err, ErrInvalidSignature))
}

// TestProxyDelegationUnauthorizedSP refuses to issue for a service provider
// the upstream ProxyRestriction does not allow, and for one the proxy is
// not configured for at all.
func TestProxyDelegationUnauthorizedSP(t *testing.T) {
	tb := newProxyTestbed(t)
	// The upstream allows proxying only to the proxy itself, not to any
	// downstream service provider.
	tb.upstreamProxyRestriction = &ProxyRestriction{
		Audiences: []Audience{{Value: tb.proxySP.MetadataURL.String()}},
	}
	grant := tb.verify(t, tb.proxy)

	req, _ := tb.downstreamRequest(t, tb.sp1)
	err := tb.proxy.MakeProxiedAssertion(req, grant)
	assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
	assert.Check(t, is.ErrorIs(err, ErrAudienceMismatch))

	// A service provider the proxy is not configured for cannot even make
	// a validated request.
	sp3 := &ServiceProvider{
		MetadataURL: mustParseURL("https://sp3.example.com/saml/metadata"),
		AcsURL:      mustParseURL("https://sp3.example.com/saml/acs"),
		Clock:       dsig.NewFakeClockAt(tb.now),
	}
	authnRequest, err := sp3.MakeAuthenticationRequest(tb.proxyIDP.SSOURL.String(), HTTPPostBinding, HTTPPostBinding)
	assert.Check(t, err)
	req3 := postSAMLRequest(t, tb.proxyIDP, authnRequest)
	err = req3.Validate()
	assert.Check(t, is.ErrorIs(err, ErrUnknownServiceProvider))
}

// TestProxyDelegationRequiresVerifiedGrant: the issuance entry accepts only
// a ProxyGrant from VerifyUpstreamResponse. Without proxy permission there
// is no grant, and a zero or foreign grant is refused, so a caller cannot
// delegate a login by assembling an assertion or an ordinary Session
// itself.
func TestProxyDelegationRequiresVerifiedGrant(t *testing.T) {
	tb := newProxyTestbed(t)

	req, _ := tb.downstreamRequest(t, tb.sp1)

	err := tb.proxy.MakeProxiedAssertion(req, nil)
	assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))

	err = tb.proxy.MakeProxiedAssertion(req, &ProxyGrant{})
	assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))

	// A grant is bound to the IdentityProvider it was verified for: a
	// request made to another IdP is refused.
	grant := tb.verify(t, tb.proxy)
	otherIDP := &IdentityProvider{
		Key:         tb.proxyIDP.Key,
		Certificate: tb.proxyIDP.Certificate,
		Logger:      logger.DefaultLogger,
		MetadataURL: mustParseURL("https://other-idp.example.com/saml/metadata"),
		SSOURL:      mustParseURL("https://other-idp.example.com/saml/sso"),
		Clock:       dsig.NewFakeClockAt(tb.now),
	}
	otherReq := &IdpAuthnRequest{
		IDP:                     otherIDP,
		Request:                 req.Request,
		ServiceProviderMetadata: req.ServiceProviderMetadata,
		ACSEndpoint:             req.ACSEndpoint,
		Now:                     tb.now,
	}
	err = tb.proxy.MakeProxiedAssertion(otherReq, grant)
	assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))

	// The verified upstream assertion is not modified by any of this.
	assert.Check(t, is.Equal("alice", grant.assertion.Subject.NameID.Value))
	assert.Check(t, grant.assertion.Conditions.ProxyRestriction == nil)
}

// TestProxyDelegationNoProxyPermissionCannotUseSession documents that
// without proxy permission there is no grant to issue from: an upstream
// assertion with Count 0 is verified as a login (ParseResponse accepts it)
// but VerifyUpstreamResponse refuses to make it delegable.
func TestProxyDelegationNoProxyPermissionCannotUseSession(t *testing.T) {
	tb := newProxyTestbed(t)
	tb.upstreamProxyRestriction = &ProxyRestriction{Count: intPtr(0)}

	r, requestID := tb.upstreamResponse(t)
	// The assertion itself is a valid login for the proxy...
	_, err := tb.proxySP.ParseResponse(r, []string{requestID})
	assert.Check(t, err)
	// ...but it cannot be delegated.
	_, err = tb.proxy.VerifyUpstreamResponse(r, []string{requestID})
	assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))

	// And the entry point offers no way around that with a Session: the
	// only input MakeProxiedAssertion accepts is a ProxyGrant.
	req, _ := tb.downstreamRequest(t, tb.sp1)
	err = tb.proxy.MakeProxiedAssertion(req, &ProxyGrant{})
	assert.Check(t, is.ErrorIs(err, ErrProxyDelegation))
	assert.Assert(t, req.Assertion == nil)
	assert.Assert(t, req.AssertionEl == nil)
}
