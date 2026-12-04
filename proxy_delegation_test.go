package saml

import (
	"context"
	"crypto/rand"
	"crypto/rsa"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/base64"
	"errors"
	"math/big"
	"net/http"
	"net/url"
	"os"
	"strings"
	"testing"
	"time"

	"github.com/beevik/etree"
	dsig "github.com/russellhaering/goxmldsig"
	"gotest.tools/v3/assert"

	"github.com/crewjam/saml/logger"
)

// proxyDelegationNow is the fixed clock all in-process entities share. The
// generated certificates are valid around it, and every time-bound test
// derives its boundaries from it.
var proxyDelegationNow = time.Date(2026, 1, 1, 12, 0, 0, 0, time.UTC)

const (
	pdUpstreamEntityID = "https://upstream-idp.example.com"
	pdProxyEntityID    = "https://proxy.example.com"
	pdSP1EntityID      = "https://sp1.example.com"
	pdSP2EntityID      = "https://sp2.example.com"
)

type pdKeyPair struct {
	key  *rsa.PrivateKey
	cert *x509.Certificate
}

func pdMustURL(raw string) url.URL {
	u, err := url.Parse(raw)
	if err != nil {
		panic(err)
	}
	return *u
}

func pdMustKeyPair(commonName string) *pdKeyPair {
	key, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		panic(err)
	}
	serial, err := rand.Int(rand.Reader, new(big.Int).Lsh(big.NewInt(1), 128))
	if err != nil {
		panic(err)
	}
	tmpl := &x509.Certificate{
		SerialNumber:          serial,
		Subject:               pkix.Name{CommonName: commonName, Organization: []string{"proxy-delegation-test"}},
		NotBefore:             proxyDelegationNow.Add(-24 * time.Hour),
		NotAfter:              proxyDelegationNow.Add(10 * 365 * 24 * time.Hour),
		KeyUsage:              x509.KeyUsageDigitalSignature | x509.KeyUsageKeyEncipherment | x509.KeyUsageCertSign,
		ExtKeyUsage:           []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth, x509.ExtKeyUsageClientAuth},
		BasicConstraintsValid: true,
		IsCA:                  true,
	}
	der, err := x509.CreateCertificate(rand.Reader, tmpl, tmpl, &key.PublicKey, key)
	if err != nil {
		panic(err)
	}
	cert, err := x509.ParseCertificate(der)
	if err != nil {
		panic(err)
	}
	return &pdKeyPair{key: key, cert: cert}
}

// pdKeys are generated once for the whole test binary: the four parties of
// the fixture (upstream IDP, proxy, downstream SP1 which also acts as the
// second-hop issuer in the chain test, and downstream SP2).
var pdKeys = struct {
	upstream *pdKeyPair
	proxy    *pdKeyPair
	sp1      *pdKeyPair
	sp2      *pdKeyPair
}{
	upstream: pdMustKeyPair("pd-upstream-idp"),
	proxy:    pdMustKeyPair("pd-proxy"),
	sp1:      pdMustKeyPair("pd-sp1"),
	sp2:      pdMustKeyPair("pd-sp2"),
}

// pdSPProvider serves the configured downstream metadata to an IDP.
type pdSPProvider struct {
	metas map[string]*EntityDescriptor
}

func (p *pdSPProvider) GetServiceProvider(_ *http.Request, serviceProviderID string) (*EntityDescriptor, error) {
	if meta, ok := p.metas[serviceProviderID]; ok {
		return meta, nil
	}
	return nil, os.ErrNotExist
}

// pdForbiddenMaker fails the test if the delegation entry ever falls back
// to the ordinary session-based AssertionMaker path.
type pdForbiddenMaker struct{ t *testing.T }

func (m pdForbiddenMaker) MakeAssertion(_ *IdpAuthnRequest, _ *Session) error {
	m.t.Errorf("proxy delegation entry must build the restricted assertion itself and must not call AssertionMaker")
	return errors.New("AssertionMaker must not be used for proxy delegation")
}

// pdForbiddenSession fails the test if the entry tries to establish a
// ordinary Session before issuing the delegated assertion.
type pdForbiddenSession struct{ t *testing.T }

func (s pdForbiddenSession) GetSession(http.ResponseWriter, *http.Request, *IdpAuthnRequest) *Session {
	s.t.Errorf("proxy delegation entry must not create or look up a Session")
	return nil
}

// pdFixture is the in-process cast: one upstream IDP, one proxy with both
// SP and IDP roles, and two downstream SPs. No network listener is used;
// every message is signed and passed through ParseResponse in process.
type pdFixture struct {
	t     *testing.T
	now   time.Time
	clock *dsig.Clock

	upstreamIDP *IdentityProvider
	proxySP     *ServiceProvider
	proxyIDP    *IdentityProvider
	sp1SP       *ServiceProvider
	sp1IDP      *IdentityProvider
	sp2SP       *ServiceProvider

	proxySPMeta  *EntityDescriptor
	proxyIDPMeta *EntityDescriptor
	sp1Meta      *EntityDescriptor
	sp2Meta      *EntityDescriptor
	sp1IDPMeta   *EntityDescriptor
}

func newPDFixture(t *testing.T) *pdFixture {
	t.Helper()
	clock := dsig.NewFakeClockAt(proxyDelegationNow)

	upstreamIDP := &IdentityProvider{
		Key:         pdKeys.upstream.key,
		Certificate: pdKeys.upstream.cert,
		Logger:      logger.DefaultLogger,
		MetadataURL: pdMustURL(pdUpstreamEntityID),
		SSOURL:      pdMustURL(pdUpstreamEntityID + "/sso"),
		Clock:       clock,
	}

	proxySP := &ServiceProvider{
		EntityID:     pdProxyEntityID,
		Key:          pdKeys.proxy.key,
		Certificate:  pdKeys.proxy.cert,
		KeyOnlySigns: true, // publish only a signing key: keep assertions plaintext and signatures observable
		MetadataURL:  pdMustURL(pdProxyEntityID + "/metadata"),
		AcsURL:       pdMustURL(pdProxyEntityID + "/acs"),
		IDPMetadata:  upstreamIDP.Metadata(),
		Clock:        clock,
	}

	proxyIDP := &IdentityProvider{
		Key:             pdKeys.proxy.key,
		Certificate:     pdKeys.proxy.cert,
		Logger:          logger.DefaultLogger,
		MetadataURL:     pdMustURL(pdProxyEntityID), // the proxy's SP and IDP roles share one entity ID
		SSOURL:          pdMustURL(pdProxyEntityID + "/sso"),
		Clock:           clock,
		AssertionMaker:  pdForbiddenMaker{t: t},
		SessionProvider: pdForbiddenSession{t: t},
	}
	proxyIDPMeta := proxyIDP.Metadata()

	sp1SP := &ServiceProvider{
		EntityID:     pdSP1EntityID,
		Key:          pdKeys.sp1.key,
		Certificate:  pdKeys.sp1.cert,
		KeyOnlySigns: true,
		MetadataURL:  pdMustURL(pdSP1EntityID + "/metadata"),
		AcsURL:       pdMustURL(pdSP1EntityID + "/acs"),
		IDPMetadata:  proxyIDPMeta,
		Clock:        clock,
	}
	sp2SP := &ServiceProvider{
		EntityID:     pdSP2EntityID,
		Key:          pdKeys.sp2.key,
		Certificate:  pdKeys.sp2.cert,
		KeyOnlySigns: true,
		MetadataURL:  pdMustURL(pdSP2EntityID + "/metadata"),
		AcsURL:       pdMustURL(pdSP2EntityID + "/acs"),
		IDPMetadata:  proxyIDPMeta,
		Clock:        clock,
	}

	sp1Meta := sp1SP.Metadata()
	sp2Meta := sp2SP.Metadata()
	proxySPMeta := proxySP.Metadata()

	proxyIDP.ServiceProviderProvider = &pdSPProvider{metas: map[string]*EntityDescriptor{
		pdSP1EntityID: sp1Meta,
		pdSP2EntityID: sp2Meta,
	}}

	// sp1IDP is the second-hop issuer in the two-hop chain: SP1's key and
	// entity ID carry an IDP role that trusts/Issues to SP2.
	sp1IDP := &IdentityProvider{
		Key:         pdKeys.sp1.key,
		Certificate: pdKeys.sp1.cert,
		Logger:      logger.DefaultLogger,
		MetadataURL: pdMustURL(pdSP1EntityID),
		SSOURL:      pdMustURL(pdSP1EntityID + "/sso"),
		Clock:       clock,
		ServiceProviderProvider: &pdSPProvider{metas: map[string]*EntityDescriptor{
			pdSP2EntityID: sp2Meta,
		}},
	}
	sp1IDPMeta := sp1IDP.Metadata()

	return &pdFixture{
		t:            t,
		now:          proxyDelegationNow,
		clock:        clock,
		upstreamIDP:  upstreamIDP,
		proxySP:      proxySP,
		proxyIDP:     proxyIDP,
		sp1SP:        sp1SP,
		sp1IDP:       sp1IDP,
		sp2SP:        sp2SP,
		proxySPMeta:  proxySPMeta,
		proxyIDPMeta: proxyIDPMeta,
		sp1Meta:      sp1Meta,
		sp2Meta:      sp2Meta,
		sp1IDPMeta:   sp1IDPMeta,
	}
}

func pdIntPtr(v int) *int { return &v }

// pdUpstreamSpec describes the upstream assertion the upstream IDP signs
// for the proxy.
type pdUpstreamSpec struct {
	RequestID string
	Now       time.Time

	// Restriction emits a Conditions/ProxyRestriction element.
	Restriction bool
	// Count is the ProxyRestriction Count; nil omits the attribute.
	Count     *int
	Audiences []string

	ConditionsEnd       time.Time // zero => now+1h unless OmitConditionsEnd
	ConfirmationEnd     time.Time // zero => now+1h unless OmitConfirmationEnd
	SessionEnd          *time.Time
	OmitConditionsEnd   bool
	OmitConfirmationEnd bool
	OmitSession         bool

	NameID string
}

// mintUpstream produces a real signed SAML Response from the upstream IDP
// through IdpAuthnRequest.MakeResponse (and thus MakeAssertionEl), with the
// ProxyRestriction and time bounds the test scenario needs.
func (f *pdFixture) mintUpstream(t *testing.T, spec pdUpstreamSpec) []byte {
	t.Helper()
	now := spec.Now
	if now.IsZero() {
		now = f.now
	}
	defaultEnd := now.Add(time.Hour)
	condEnd := spec.ConditionsEnd
	if condEnd.IsZero() {
		if !spec.OmitConditionsEnd {
			condEnd = defaultEnd
		}
	}
	scdEnd := spec.ConfirmationEnd
	if scdEnd.IsZero() {
		if !spec.OmitConfirmationEnd {
			scdEnd = defaultEnd
		}
	}
	var sessionEnd *time.Time
	if !spec.OmitSession {
		if spec.SessionEnd != nil {
			end := *spec.SessionEnd
			sessionEnd = &end
		} else {
			end := defaultEnd
			sessionEnd = &end
		}
	}

	var restriction *ProxyRestriction
	if spec.Restriction {
		restriction = &ProxyRestriction{Count: spec.Count}
		for _, audience := range spec.Audiences {
			restriction.Audiences = append(restriction.Audiences, Audience{Value: audience})
		}
	}

	nameID := spec.NameID
	if nameID == "" {
		nameID = "alice@upstream.example"
	}
	attributes := []Attribute{
		{
			Name:         "urn:oid:0.9.2342.19200300.100.1.3",
			NameFormat:   "urn:oasis:names:tc:SAML:2.0:attrname-format:uri",
			FriendlyName: "mail",
			Values:       []AttributeValue{{Type: "xs:string", Value: "alice@upstream.example"}},
		},
		{
			Name:       "urn:oid:1.3.6.1.1.1.1.1",
			NameFormat: "urn:oasis:names:tc:SAML:2.0:attrname-format:uri",
			Values:     []AttributeValue{{Type: "xs:string", Value: "alice"}},
		},
	}

	assertion := &Assertion{
		ID:           "id-pd-up-" + spec.RequestID,
		IssueInstant: now,
		Version:      "2.0",
		Issuer: Issuer{
			Format: "urn:oasis:names:tc:SAML:2.0:nameid-format:entity",
			Value:  pdUpstreamEntityID,
		},
		Subject: &Subject{
			NameID: &NameID{
				Format: "urn:oasis:names:tc:SAML:1.1:nameid-format:emailAddress",
				Value:  nameID,
			},
			SubjectConfirmations: []SubjectConfirmation{{
				Method: bearerSubjectConfirmationMethod,
				SubjectConfirmationData: &SubjectConfirmationData{
					NotOnOrAfter: scdEnd,
					Recipient:    f.proxySP.AcsURL.String(),
					InResponseTo: spec.RequestID,
				},
			}},
		},
		Conditions: &Conditions{
			NotBefore:    now.Add(-time.Minute),
			NotOnOrAfter: condEnd,
			AudienceRestrictions: []AudienceRestriction{{
				Audience: Audience{Value: pdProxyEntityID},
			}},
			ProxyRestriction: restriction,
		},
		AuthnStatements: []AuthnStatement{{
			AuthnInstant:        now.Add(-time.Minute),
			SessionIndex:        "pd-upstream-session-" + spec.RequestID,
			SessionNotOnOrAfter: sessionEnd,
			AuthnContext: AuthnContext{
				AuthnContextClassRef: &AuthnContextClassRef{Value: string(AuthnContextPasswordProtectedTransport)},
			},
		}},
		AttributeStatements: []AttributeStatement{{Attributes: attributes}},
	}

	meta := f.proxySPMeta
	var acs *IndexedEndpoint
	for i := range meta.SPSSODescriptors[0].AssertionConsumerServices {
		endpoint := &meta.SPSSODescriptors[0].AssertionConsumerServices[i]
		if endpoint.Binding == HTTPPostBinding {
			acs = endpoint
			break
		}
	}
	assert.Assert(t, acs != nil, "proxy SP metadata must publish an HTTP-POST ACS")

	req := &IdpAuthnRequest{
		IDP:                     f.upstreamIDP,
		Now:                     now,
		Request:                 AuthnRequest{ID: spec.RequestID, Version: "2.0", IssueInstant: now, Issuer: &Issuer{Format: "urn:oasis:names:tc:SAML:2.0:nameid-format:entity", Value: pdProxyEntityID}, Destination: f.upstreamIDP.SSOURL.String()},
		ServiceProviderMetadata: meta,
		SPSSODescriptor:         &meta.SPSSODescriptors[0],
		ACSEndpoint:             acs,
		Assertion:               assertion,
	}
	assert.NilError(t, req.MakeResponse())

	doc := etree.NewDocument()
	doc.SetRoot(req.ResponseEl)
	buf, err := doc.WriteToBytes()
	assert.NilError(t, err)
	return buf
}

// pdDelegate runs the independent proxy issuance entry with the fixture's
// proxy SP/IDP roles.
func (f *pdFixture) pdDelegate(t *testing.T, in ProxyDelegationInput) (*ProxyDelegationResult, error) {
	t.Helper()
	d := &ProxyDelegator{ServiceProvider: f.proxySP, IdentityProvider: f.proxyIDP}
	return d.IssueDelegatedAssertion(in)
}

// pdDelegateWith roles runs the entry with explicit verifying SP and
// signing IDP (used by the two-hop chain).
func pdDelegateWith(t *testing.T, sp *ServiceProvider, idp *IdentityProvider, in ProxyDelegationInput) (*ProxyDelegationResult, error) {
	t.Helper()
	d := &ProxyDelegator{ServiceProvider: sp, IdentityProvider: idp}
	return d.IssueDelegatedAssertion(in)
}

// pdWrapResponse wraps a signed assertion element in an otherwise unsigned
// SAML Response addressed to the given ACS, the shape a downstream SP's
// ParseResponse accepts because the assertion itself is signed.
func pdWrapResponse(t *testing.T, issuerEntityID, inResponseTo, destination string, issueInstant time.Time, assertionEl *etree.Element) []byte {
	t.Helper()
	response := &Response{
		ID:           "id-pd-resp-" + inResponseTo,
		InResponseTo: inResponseTo,
		Version:      "2.0",
		IssueInstant: issueInstant,
		Destination:  destination,
		Issuer:       &Issuer{Format: "urn:oasis:names:tc:SAML:2.0:nameid-format:entity", Value: issuerEntityID},
		Status:       Status{StatusCode: StatusCode{Value: StatusSuccess}},
	}
	el := response.Element()
	el.AddChild(assertionEl)
	doc := etree.NewDocument()
	doc.SetRoot(el)
	buf, err := doc.WriteToBytes()
	assert.NilError(t, err)
	return buf
}

// pdParseErr posts responseXML to sp's ACS over the HTTP-POST binding and
// runs the real ParseResponse validation.
func pdParseErr(sp *ServiceProvider, responseXML []byte, requestIDs ...string) (*Assertion, error) {
	form := url.Values{}
	form.Set("SAMLResponse", base64.StdEncoding.EncodeToString(responseXML))
	req, err := http.NewRequestWithContext(context.Background(), http.MethodPost, sp.AcsURL.String(), strings.NewReader(form.Encode()))
	if err != nil {
		return nil, err
	}
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	if err := req.ParseForm(); err != nil {
		return nil, err
	}
	return sp.ParseResponse(req, requestIDs)
}

func pdParse(t *testing.T, sp *ServiceProvider, responseXML []byte, requestIDs ...string) *Assertion {
	t.Helper()
	assertion, err := pdParseErr(sp, responseXML, requestIDs...)
	assert.NilError(t, err)
	return assertion
}

// pdPrivateErr unwraps the *InvalidResponseError ParseResponse returns to
// the classified underlying error, so tests can match the package sentinels.
func pdPrivateErr(err error) error {
	var invalid *InvalidResponseError
	if errors.As(err, &invalid) {
		return invalid.PrivateErr
	}
	return err
}

func pdFlipFirstSignatureValue(t *testing.T, sigEl *etree.Element) {
	t.Helper()
	valueEl, err := findChild(sigEl, dsig.Namespace, "SignatureValue")
	assert.NilError(t, err)
	assert.Assert(t, valueEl != nil)
	raw := []byte(strings.TrimSpace(valueEl.Text()))
	assert.Assert(t, len(raw) > 4)
	for i := range raw {
		if raw[i] != '=' {
			if raw[i] == 'A' {
				raw[i] = 'B'
			} else {
				raw[i] = 'A'
			}
			break
		}
	}
	valueEl.SetText(string(raw))
}

// pdCorruptResponseSignature corrupts the Response-level signature (the
// first ds:Signature direct child of the Response root).
func pdCorruptResponseSignature(t *testing.T, responseXML []byte) []byte {
	t.Helper()
	doc := etree.NewDocument()
	assert.NilError(t, doc.ReadFromBytes(responseXML))
	root := doc.Root()
	sigEl, err := findChild(root, dsig.Namespace, "Signature")
	assert.NilError(t, err)
	assert.Assert(t, sigEl != nil)
	pdFlipFirstSignatureValue(t, sigEl)
	buf, err := doc.WriteToBytes()
	assert.NilError(t, err)
	return buf
}

// pdCorruptAssertionSignature corrupts the signature of the first
// saml:Assertion direct child of the Response root.
func pdCorruptAssertionSignature(t *testing.T, responseXML []byte) []byte {
	t.Helper()
	doc := etree.NewDocument()
	assert.NilError(t, doc.ReadFromBytes(responseXML))
	assertionEls, err := findChildren(doc.Root(), samlAssertionNamespace, "Assertion")
	assert.NilError(t, err)
	assert.Assert(t, len(assertionEls) == 1)
	sigEl, err := findChild(assertionEls[0], dsig.Namespace, "Signature")
	assert.NilError(t, err)
	assert.Assert(t, sigEl != nil)
	pdFlipFirstSignatureValue(t, sigEl)
	buf, err := doc.WriteToBytes()
	assert.NilError(t, err)
	return buf
}

// pdAssertDelegatedShape checks the structural contract of a successfully
// issued delegated assertion: the expected issuer, single selected audience,
// fresh downstream confirmation binding, and the decided ProxyRestriction
// output.
func pdAssertDelegatedShape(t *testing.T, result *ProxyDelegationResult, issuerEntityID, targetEntityID, downRequestID, recipient string, wantCount *int, wantAudiences []string) {
	t.Helper()
	a := result.Assertion
	assert.Assert(t, a != nil)
	assert.Assert(t, a.ID != "", "new assertion must have a fresh ID")
	assert.Equal(t, issuerEntityID, a.Issuer.Value)
	assert.Assert(t, a.Conditions != nil)

	assert.Equal(t, 1, len(a.Conditions.AudienceRestrictions), "downstream AudienceRestriction must grant only the selected SP")
	assert.Equal(t, targetEntityID, a.Conditions.AudienceRestrictions[0].Audience.Value)

	assert.Assert(t, a.Subject != nil && len(a.Subject.SubjectConfirmations) == 1)
	scd := a.Subject.SubjectConfirmations[0].SubjectConfirmationData
	assert.Assert(t, scd != nil)
	assert.Equal(t, recipient, scd.Recipient)
	assert.Equal(t, downRequestID, scd.InResponseTo)
	assert.Equal(t, "", scd.Address, "the upstream confirmation Address must not be reused")
	assert.Assert(t, !scd.NotOnOrAfter.IsZero())

	pr := a.Conditions.ProxyRestriction
	assert.Assert(t, pr != nil, "the output ProxyRestriction must be written")
	if wantCount == nil {
		assert.Assert(t, pr.Count == nil, "unlimited count must be omitted")
	} else {
		assert.Assert(t, pr.Count != nil)
		assert.Equal(t, *wantCount, *pr.Count)
	}
	gotAudiences := pdAudienceStrings(pr.Audiences)
	assert.DeepEqual(t, wantAudiences, gotAudiences)

	assert.Assert(t, len(a.AuthnStatements) == 1)
	assert.Assert(t, a.AuthnStatements[0].SessionNotOnOrAfter != nil)
	assert.Equal(t, result.Expires, *a.AuthnStatements[0].SessionNotOnOrAfter)
	assert.Equal(t, result.Expires, a.Conditions.NotOnOrAfter)
	assert.Equal(t, result.Expires, scd.NotOnOrAfter)
}

// pdAudienceStrings returns the audience values, normalizing an empty list
// to nil so DeepEqual against a nil want-list works.
func pdAudienceStrings(audiences []Audience) []string {
	if len(audiences) == 0 {
		return nil
	}
	got := make([]string, 0, len(audiences))
	for _, audience := range audiences {
		got = append(got, audience.Value)
	}
	return got
}

// pdAssertCarriedIdentity checks the principal and attributes carried from
// the verified upstream assertion into a downstream-verified assertion.
func pdAssertCarriedIdentity(t *testing.T, a *Assertion) {
	t.Helper()
	assert.Assert(t, a.Subject != nil && a.Subject.NameID != nil)
	assert.Equal(t, "alice@upstream.example", a.Subject.NameID.Value)
	var mail string
	for _, statement := range a.AttributeStatements {
		for _, attribute := range statement.Attributes {
			if attribute.Name == "urn:oid:0.9.2342.19200300.100.1.3" && len(attribute.Values) > 0 {
				mail = attribute.Values[0].Value
			}
		}
	}
	assert.Equal(t, "alice@upstream.example", mail)
}

func pdDelegationPolicy() ProxyDelegationPolicy {
	return DefaultProxyDelegationPolicy()
}

// TestProxyDelegation is the end-to-end in-process signed roundtrip: one
// upstream IDP signs an assertion for the proxy, the proxy verifies it with
// ParseResponse and issues a restricted assertion to each of two configured
// downstream SPs, each of which verifies the new signature and conditions.
func TestProxyDelegation(t *testing.T) {
	f := newPDFixture(t)
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:   "pd-up-main",
		Restriction: true,
		Count:       pdIntPtr(2),
		Audiences:   []string{pdSP1EntityID, pdSP2EntityID},
	})

	// Branch 1: proxy -> SP1.
	res1, err := f.pdDelegate(t, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-main"},
		Downstream:          f.sp1Meta,
		DownstreamRequestID: "pd-down-main-sp1",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.NilError(t, err)
	pdAssertDelegatedShape(t, res1, pdProxyEntityID, pdSP1EntityID, "pd-down-main-sp1", f.sp1SP.AcsURL.String(),
		pdIntPtr(1), []string{pdSP1EntityID, pdSP2EntityID})

	r1 := pdWrapResponse(t, pdProxyEntityID, "pd-down-main-sp1", f.sp1SP.AcsURL.String(), f.now, res1.AssertionEl)
	got1 := pdParse(t, f.sp1SP, r1, "pd-down-main-sp1")
	assert.Equal(t, res1.Assertion.ID, got1.ID)
	pdAssertCarriedIdentity(t, got1)
	assert.Assert(t, got1.Conditions.ProxyRestriction != nil && got1.Conditions.ProxyRestriction.Count != nil)
	assert.Equal(t, 1, *got1.Conditions.ProxyRestriction.Count)

	// Branch 2: the same verified upstream permission branches to SP2.
	res2, err := f.pdDelegate(t, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-main"},
		Downstream:          f.sp2Meta,
		DownstreamRequestID: "pd-down-main-sp2",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.NilError(t, err)
	pdAssertDelegatedShape(t, res2, pdProxyEntityID, pdSP2EntityID, "pd-down-main-sp2", f.sp2SP.AcsURL.String(),
		pdIntPtr(1), []string{pdSP1EntityID, pdSP2EntityID})

	r2 := pdWrapResponse(t, pdProxyEntityID, "pd-down-main-sp2", f.sp2SP.AcsURL.String(), f.now, res2.AssertionEl)
	got2 := pdParse(t, f.sp2SP, r2, "pd-down-main-sp2")
	assert.Equal(t, res2.Assertion.ID, got2.ID)
	pdAssertCarriedIdentity(t, got2)

	// Every issued assertion has its own new ID and none reuses the
	// upstream assertion ID.
	assert.Assert(t, res1.Assertion.ID != res2.Assertion.ID)
	assert.Assert(t, res1.Assertion.ID != "id-pd-up-pd-up-main")
	assert.Assert(t, res2.Assertion.ID != "id-pd-up-pd-up-main")
}

// TestProxyDelegationCountZero covers an upstream ProxyRestriction with
// Count=0: delegation is forbidden even though the upstream response itself
// is fully valid and verified.
func TestProxyDelegationCountZero(t *testing.T) {
	f := newPDFixture(t)
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:   "pd-up-count0",
		Restriction: true,
		Count:       pdIntPtr(0),
		Audiences:   []string{pdSP1EntityID},
	})

	// Precondition: the upstream response verifies at the proxy and the
	// zero count really is present in the verified assertion.
	up := pdParse(t, f.proxySP, upstreamXML, "pd-up-count0")
	assert.Assert(t, up.Conditions.ProxyRestriction != nil)
	assert.Assert(t, up.Conditions.ProxyRestriction.Count != nil)
	assert.Equal(t, 0, *up.Conditions.ProxyRestriction.Count)

	result, err := f.pdDelegate(t, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-count0"},
		Downstream:          f.sp1Meta,
		DownstreamRequestID: "pd-down-count0",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.Assert(t, result == nil)
	assert.Assert(t, err != nil)
	assert.Assert(t, errors.Is(err, ErrProxyDelegationDenied), "expected ErrProxyDelegationDenied, got %v", err)
}

// TestProxyDelegationCountOne covers Count=1: the one remaining proxy step
// is consumed by this issuance and the output carries Count=0, which the
// downstream SP accepts as a final assertion.
func TestProxyDelegationCountOne(t *testing.T) {
	f := newPDFixture(t)
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:   "pd-up-count1",
		Restriction: true,
		Count:       pdIntPtr(1),
		Audiences:   []string{pdSP1EntityID},
	})

	upBefore := pdParse(t, f.proxySP, upstreamXML, "pd-up-count1")
	assert.Equal(t, 1, *upBefore.Conditions.ProxyRestriction.Count)

	result, err := f.pdDelegate(t, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-count1"},
		Downstream:          f.sp1Meta,
		DownstreamRequestID: "pd-down-count1",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.NilError(t, err)
	pdAssertDelegatedShape(t, result, pdProxyEntityID, pdSP1EntityID, "pd-down-count1", f.sp1SP.AcsURL.String(),
		pdIntPtr(0), []string{pdSP1EntityID})

	responseXML := pdWrapResponse(t, pdProxyEntityID, "pd-down-count1", f.sp1SP.AcsURL.String(), f.now, result.AssertionEl)
	got := pdParse(t, f.sp1SP, responseXML, "pd-down-count1")
	assert.Equal(t, 0, *got.Conditions.ProxyRestriction.Count)
	pdAssertCarriedIdentity(t, got)

	// The verified upstream assertion was not modified: its count is still
	// one and its confirmation still names the proxy ACS.
	assert.Equal(t, 1, *upBefore.Conditions.ProxyRestriction.Count)
	assert.Equal(t, f.proxySP.AcsURL.String(), upBefore.Subject.SubjectConfirmations[0].SubjectConfirmationData.Recipient)
}

// TestProxyDelegationCountDefault covers a missing Count: the upstream does
// not limit the number of proxy steps, so the output omits Count; a local
// cap may tighten the unlimited budget and is decremented into the output.
func TestProxyDelegationCountDefault(t *testing.T) {
	t.Run("ProxyRestriction without Count is unlimited", func(t *testing.T) {
		f := newPDFixture(t)
		upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
			RequestID:   "pd-up-default-count",
			Restriction: true,
			Count:       nil,
			Audiences:   []string{pdSP1EntityID},
		})
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-default-count"},
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-default-count",
			Policy:              pdDelegationPolicy(),
			Now:                 f.now,
		})
		assert.NilError(t, err)
		pdAssertDelegatedShape(t, result, pdProxyEntityID, pdSP1EntityID, "pd-down-default-count", f.sp1SP.AcsURL.String(), nil, []string{pdSP1EntityID})
		responseXML := pdWrapResponse(t, pdProxyEntityID, "pd-down-default-count", f.sp1SP.AcsURL.String(), f.now, result.AssertionEl)
		pdParse(t, f.sp1SP, responseXML, "pd-down-default-count")
	})

	t.Run("no ProxyRestriction element is unlimited", func(t *testing.T) {
		f := newPDFixture(t)
		upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
			RequestID:   "pd-up-no-pr",
			Restriction: false,
		})
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-no-pr"},
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-no-pr",
			Policy:              pdDelegationPolicy(),
			Now:                 f.now,
		})
		assert.NilError(t, err)
		assert.Assert(t, result.Assertion.Conditions.ProxyRestriction != nil)
		assert.Assert(t, result.Assertion.Conditions.ProxyRestriction.Count == nil)
		assert.DeepEqual(t, []Audience(nil), result.Assertion.Conditions.ProxyRestriction.Audiences)
	})

	t.Run("local MaxProxyCount tightens an unlimited upstream", func(t *testing.T) {
		f := newPDFixture(t)
		upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
			RequestID:   "pd-up-local-cap",
			Restriction: true,
			Count:       nil,
		})
		policy := pdDelegationPolicy()
		policy.MaxProxyCount = pdIntPtr(1)
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-local-cap"},
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-local-cap",
			Policy:              policy,
			Now:                 f.now,
		})
		assert.NilError(t, err)
		pdAssertDelegatedShape(t, result, pdProxyEntityID, pdSP1EntityID, "pd-down-local-cap", f.sp1SP.AcsURL.String(), pdIntPtr(0), nil)
	})

	t.Run("local MaxProxyCount zero forbids issuance", func(t *testing.T) {
		f := newPDFixture(t)
		upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
			RequestID:   "pd-up-local-zero",
			Restriction: false,
		})
		policy := pdDelegationPolicy()
		policy.MaxProxyCount = pdIntPtr(0)
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-local-zero"},
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-local-zero",
			Policy:              policy,
			Now:                 f.now,
		})
		assert.Assert(t, result == nil)
		assert.Assert(t, errors.Is(err, ErrProxyDelegationDenied))
	})
}

// TestProxyDelegationAudienceIntersection exercises the upstream audience
// allowlist, the local allowlist and their intersection, including an empty
// intersection and a target outside the intersection.
func TestProxyDelegationAudienceIntersection(t *testing.T) {
	cases := []struct {
		name           string
		upAudiences    []string // nil/empty with restriction=true means an empty upstream Audience list
		restriction    bool
		localAudiences []string
		target         string
		targetMeta     func(f *pdFixture) *EntityDescriptor
		targetSP       func(f *pdFixture) *ServiceProvider
		downRequestID  string
		wantDenied     bool
		wantOutputAuds []string
	}{
		{
			name:           "upstream list allows SP1",
			restriction:    true,
			upAudiences:    []string{pdSP1EntityID},
			target:         pdSP1EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp1Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp1SP },
			downRequestID:  "pd-aud-1",
			wantOutputAuds: []string{pdSP1EntityID},
		},
		{
			name:           "local policy narrows upstream list to SP1",
			restriction:    true,
			upAudiences:    []string{pdSP1EntityID, pdSP2EntityID},
			localAudiences: []string{pdSP1EntityID},
			target:         pdSP1EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp1Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp1SP },
			downRequestID:  "pd-aud-2",
			wantOutputAuds: []string{pdSP1EntityID},
		},
		{
			name:           "empty intersection fails directly",
			restriction:    true,
			upAudiences:    []string{pdSP1EntityID},
			localAudiences: []string{pdSP2EntityID},
			target:         pdSP2EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp2Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp2SP },
			downRequestID:  "pd-aud-3",
			wantDenied:     true,
		},
		{
			name:           "target outside intersection is denied",
			restriction:    true,
			upAudiences:    []string{pdSP1EntityID},
			localAudiences: []string{pdSP1EntityID, pdSP2EntityID},
			target:         pdSP2EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp2Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp2SP },
			downRequestID:  "pd-aud-4",
			wantDenied:     true,
		},
		{
			name:           "upstream unrestricted, local allowlist grants SP1",
			restriction:    true,
			upAudiences:    nil,
			localAudiences: []string{pdSP1EntityID},
			target:         pdSP1EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp1Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp1SP },
			downRequestID:  "pd-aud-5",
			wantOutputAuds: []string{pdSP1EntityID},
		},
		{
			name:           "upstream unrestricted, local allowlist denies SP2",
			restriction:    true,
			upAudiences:    nil,
			localAudiences: []string{pdSP1EntityID},
			target:         pdSP2EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp2Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp2SP },
			downRequestID:  "pd-aud-6",
			wantDenied:     true,
		},
		{
			name:           "both unrestricted grants SP2",
			restriction:    true,
			upAudiences:    nil,
			localAudiences: nil,
			target:         pdSP2EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp2Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp2SP },
			downRequestID:  "pd-aud-7",
			wantOutputAuds: nil,
		},
		{
			name:           "upstream list grants SP2 directly",
			restriction:    true,
			upAudiences:    []string{pdSP2EntityID},
			target:         pdSP2EntityID,
			targetMeta:     func(f *pdFixture) *EntityDescriptor { return f.sp2Meta },
			targetSP:       func(f *pdFixture) *ServiceProvider { return f.sp2SP },
			downRequestID:  "pd-aud-8",
			wantOutputAuds: []string{pdSP2EntityID},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			f := newPDFixture(t)
			upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
				RequestID:   "pd-up-aud-" + tc.downRequestID,
				Restriction: tc.restriction,
				Count:       pdIntPtr(3),
				Audiences:   tc.upAudiences,
			})
			policy := pdDelegationPolicy()
			policy.AllowedAudiences = tc.localAudiences

			result, err := f.pdDelegate(t, ProxyDelegationInput{
				UpstreamResponse:    upstreamXML,
				UpstreamRequestIDs:  []string{"pd-up-aud-" + tc.downRequestID},
				Downstream:          tc.targetMeta(f),
				DownstreamRequestID: tc.downRequestID,
				Policy:              policy,
				Now:                 f.now,
			})
			if tc.wantDenied {
				assert.Assert(t, result == nil)
				assert.Assert(t, errors.Is(err, ErrProxyDelegationDenied), "expected denial, got %v", err)
				return
			}
			assert.NilError(t, err)
			gotAuds := pdAudienceStrings(result.Assertion.Conditions.ProxyRestriction.Audiences)
			assert.DeepEqual(t, tc.wantOutputAuds, gotAuds)

			responseXML := pdWrapResponse(t, pdProxyEntityID, tc.downRequestID, tc.targetSP(f).AcsURL.String(), f.now, result.AssertionEl)
			pdParse(t, tc.targetSP(f), responseXML, tc.downRequestID)
		})
	}
}

// TestProxyDelegationTimeBoundEqualExpiry proves the new validity never
// crosses the earliest upstream bound and that NotOnOrAfter is exclusive:
// at exactly the boundary, a zero-skew downstream SP rejects the assertion
// as expired.
func TestProxyDelegationTimeBoundEqualExpiry(t *testing.T) {
	f := newPDFixture(t)
	boundary := f.now.Add(10 * time.Minute)

	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:       "pd-up-expiry",
		Restriction:     true,
		Count:           pdIntPtr(1),
		Audiences:       []string{pdSP1EntityID},
		ConditionsEnd:   boundary,
		ConfirmationEnd: boundary,
		SessionEnd:      &boundary,
	})

	policy := pdDelegationPolicy()
	policy.AssertionLifetime = time.Hour // the local cap is later than every upstream bound

	result, err := f.pdDelegate(t, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-expiry"},
		Downstream:          f.sp1Meta,
		DownstreamRequestID: "pd-down-expiry",
		Policy:              policy,
		Now:                 f.now,
	})
	assert.NilError(t, err)
	assert.Equal(t, boundary, result.Expires)
	pdAssertDelegatedShape(t, result, pdProxyEntityID, pdSP1EntityID, "pd-down-expiry", f.sp1SP.AcsURL.String(),
		pdIntPtr(0), []string{pdSP1EntityID})

	// Verify at the exact boundary with no clock skew and a generous issue
	// delay so the NotOnOrAfter equality is what rejects the assertion. The
	// SP's zero MaxClockSkew falls back to the package default (180s), so
	// pin the package skew to zero for this verification and restore it.
	oldMaxClockSkew := MaxClockSkew
	MaxClockSkew = 0
	t.Cleanup(func() { MaxClockSkew = oldMaxClockSkew })
	f.sp1SP.Clock = dsig.NewFakeClockAt(boundary)
	f.sp1SP.MaxIssueDelay = 24 * time.Hour

	responseXML := pdWrapResponse(t, pdProxyEntityID, "pd-down-expiry", f.sp1SP.AcsURL.String(), boundary, result.AssertionEl)
	_, err = pdParseErr(f.sp1SP, responseXML, "pd-down-expiry")
	assert.Assert(t, err != nil)
	private := pdPrivateErr(err)
	assert.Assert(t, errors.Is(private, ErrExpired), "expected ErrExpired at the NotOnOrAfter boundary, got %v", private)
}

// TestProxyDelegationTwoHops runs a genuine chain: upstream IDP -> proxy P
// (hop 1, Count=2) -> SP1 acting as a second-hop proxy -> SP2 (hop 2). The
// count decrements 2 -> 1 -> 0 and the audience intersection propagates.
func TestProxyDelegationTwoHops(t *testing.T) {
	f := newPDFixture(t)

	// Hop 0: the upstream IDP issues to the proxy with Count=2 and two
	// allowed proxy audiences (SP1, the next-hop proxy, and SP2, the final
	// relying party).
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:   "pd-up-hop",
		Restriction: true,
		Count:       pdIntPtr(2),
		Audiences:   []string{pdSP1EntityID, pdSP2EntityID},
	})

	// Hop 1: proxy P verifies the upstream response and issues to SP1.
	res1, err := pdDelegateWith(t, f.proxySP, f.proxyIDP, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-hop"},
		Downstream:          f.sp1Meta,
		DownstreamRequestID: "pd-down-hop1",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.NilError(t, err)
	pdAssertDelegatedShape(t, res1, pdProxyEntityID, pdSP1EntityID, "pd-down-hop1", f.sp1SP.AcsURL.String(),
		pdIntPtr(1), []string{pdSP1EntityID, pdSP2EntityID})

	r1XML := pdWrapResponse(t, pdProxyEntityID, "pd-down-hop1", f.sp1SP.AcsURL.String(), f.now, res1.AssertionEl)
	hop1Assertion := pdParse(t, f.sp1SP, r1XML, "pd-down-hop1")
	assert.Equal(t, 1, *hop1Assertion.Conditions.ProxyRestriction.Count)
	assert.DeepEqual(t, []Audience{{Value: pdSP1EntityID}, {Value: pdSP2EntityID}}, hop1Assertion.Conditions.ProxyRestriction.Audiences)

	// Hop 2: SP1 plays the proxy role: its SP configuration verifies the
	// P-signed response, and its IDP role signs the new assertion to SP2.
	res2, err := pdDelegateWith(t, f.sp1SP, f.sp1IDP, ProxyDelegationInput{
		UpstreamResponse:    r1XML,
		UpstreamRequestIDs:  []string{"pd-down-hop1"},
		Downstream:          f.sp2Meta,
		DownstreamRequestID: "pd-down-hop2",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.NilError(t, err)
	pdAssertDelegatedShape(t, res2, pdSP1EntityID, pdSP2EntityID, "pd-down-hop2", f.sp2SP.AcsURL.String(),
		pdIntPtr(0), []string{pdSP1EntityID, pdSP2EntityID})

	// SP2 trusts the second-hop issuer (SP1's IDP role) for the final leg.
	f.sp2SP.IDPMetadata = f.sp1IDPMeta
	r2XML := pdWrapResponse(t, pdSP1EntityID, "pd-down-hop2", f.sp2SP.AcsURL.String(), f.now, res2.AssertionEl)
	hop2Assertion := pdParse(t, f.sp2SP, r2XML, "pd-down-hop2")
	pdAssertCarriedIdentity(t, hop2Assertion)
	assert.Equal(t, 0, *hop2Assertion.Conditions.ProxyRestriction.Count)
	assert.Equal(t, pdSP2EntityID, hop2Assertion.Conditions.AudienceRestrictions[0].Audience.Value)
	assert.Equal(t, f.sp2SP.AcsURL.String(), hop2Assertion.Subject.SubjectConfirmations[0].SubjectConfirmationData.Recipient)
	assert.Equal(t, "pd-down-hop2", hop2Assertion.Subject.SubjectConfirmations[0].SubjectConfirmationData.InResponseTo)

	// Three distinct assertion IDs across the chain; the original upstream
	// assertion was never modified.
	assert.Assert(t, res1.Assertion.ID != res2.Assertion.ID)
	assert.Assert(t, res1.Assertion.ID != "id-pd-up-pd-up-hop")
	assert.Assert(t, res2.Assertion.ID != "id-pd-up-pd-up-hop")
}

// TestProxyDelegationCorruptSignature covers both sides of the entry's
// signature boundary: a corrupted upstream signature makes the entry's
// ParseResponse verification fail, and a corrupted signature on the issued
// assertion makes the downstream SP reject it.
func TestProxyDelegationCorruptSignature(t *testing.T) {
	f := newPDFixture(t)
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:   "pd-up-sig",
		Restriction: true,
		Count:       pdIntPtr(1),
		Audiences:   []string{pdSP1EntityID},
	})

	t.Run("corrupted upstream signature is rejected by the entry", func(t *testing.T) {
		corrupt := pdCorruptResponseSignature(t, upstreamXML)
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    corrupt,
			UpstreamRequestIDs:  []string{"pd-up-sig"},
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-sig-up",
			Policy:              pdDelegationPolicy(),
			Now:                 f.now,
		})
		assert.Assert(t, result == nil)
		assert.Assert(t, err != nil)
		private := pdPrivateErr(err)
		assert.Assert(t, errors.Is(private, ErrInvalidSignature), "expected ErrInvalidSignature, got %v", private)
	})

	t.Run("corrupted issued assertion signature is rejected downstream", func(t *testing.T) {
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-sig"},
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-sig-down",
			Policy:              pdDelegationPolicy(),
			Now:                 f.now,
		})
		assert.NilError(t, err)
		responseXML := pdWrapResponse(t, pdProxyEntityID, "pd-down-sig-down", f.sp1SP.AcsURL.String(), f.now, result.AssertionEl)
		corrupt := pdCorruptAssertionSignature(t, responseXML)
		_, err = pdParseErr(f.sp1SP, corrupt, "pd-down-sig-down")
		assert.Assert(t, err != nil)
		private := pdPrivateErr(err)
		assert.Assert(t, errors.Is(private, ErrInvalidSignature), "expected ErrInvalidSignature, got %v", private)
	})
}

// TestProxyDelegationUnauthorizedSP shows that a downstream entity the
// upstream restriction (or the local policy) does not authorize never
// receives an assertion.
func TestProxyDelegationUnauthorizedSP(t *testing.T) {
	f := newPDFixture(t)

	t.Run("upstream audiences exclude SP2", func(t *testing.T) {
		upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
			RequestID:   "pd-up-unauth",
			Restriction: true,
			Count:       pdIntPtr(2),
			Audiences:   []string{pdSP1EntityID},
		})
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-unauth"},
			Downstream:          f.sp2Meta,
			DownstreamRequestID: "pd-down-unauth",
			Policy:              pdDelegationPolicy(),
			Now:                 f.now,
		})
		assert.Assert(t, result == nil)
		assert.Assert(t, errors.Is(err, ErrProxyDelegationDenied))
	})

	t.Run("local policy excludes SP2 even though upstream allows it", func(t *testing.T) {
		upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
			RequestID:   "pd-up-unauth-local",
			Restriction: true,
			Count:       pdIntPtr(2),
			Audiences:   []string{pdSP1EntityID, pdSP2EntityID},
		})
		policy := pdDelegationPolicy()
		policy.AllowedAudiences = []string{pdSP1EntityID}
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-unauth-local"},
			Downstream:          f.sp2Meta,
			DownstreamRequestID: "pd-down-unauth-local",
			Policy:              policy,
			Now:                 f.now,
		})
		assert.Assert(t, result == nil)
		assert.Assert(t, errors.Is(err, ErrProxyDelegationDenied))
	})

	// Sanity: SP2 is a configured, working downstream SP when authorized.
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:   "pd-up-auth-sp2",
		Restriction: true,
		Count:       pdIntPtr(1),
		Audiences:   []string{pdSP2EntityID},
	})
	result, err := f.pdDelegate(t, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-auth-sp2"},
		Downstream:          f.sp2Meta,
		DownstreamRequestID: "pd-down-auth-sp2",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.NilError(t, err)
	responseXML := pdWrapResponse(t, pdProxyEntityID, "pd-down-auth-sp2", f.sp2SP.AcsURL.String(), f.now, result.AssertionEl)
	pdParse(t, f.sp2SP, responseXML, "pd-down-auth-sp2")
}

// TestProxyDelegationMissingTimeBound verifies the strict policy rejects an
// upstream assertion missing a required expiry bound, while the
// non-strict policy treats the missing bound as absent and still caps the
// new validity with the remaining bounds and the local lifetime.
func TestProxyDelegationMissingTimeBound(t *testing.T) {
	cases := []struct {
		name string
		spec pdUpstreamSpec
	}{
		{
			name: "missing SessionNotOnOrAfter",
			spec: pdUpstreamSpec{RequestID: "pd-up-no-session-end", Restriction: true, Count: pdIntPtr(1), Audiences: []string{pdSP1EntityID}, OmitSession: true},
		},
		{
			name: "missing Conditions NotOnOrAfter",
			spec: pdUpstreamSpec{RequestID: "pd-up-no-cond-end", Restriction: true, Count: pdIntPtr(1), Audiences: []string{pdSP1EntityID}, OmitConditionsEnd: true},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name+" strict rejected", func(t *testing.T) {
			f := newPDFixture(t)
			upstreamXML := f.mintUpstream(t, tc.spec)
			result, err := f.pdDelegate(t, ProxyDelegationInput{
				UpstreamResponse:    upstreamXML,
				UpstreamRequestIDs:  []string{tc.spec.RequestID},
				Downstream:          f.sp1Meta,
				DownstreamRequestID: "pd-down-missing-bound",
				Policy:              pdDelegationPolicy(),
				Now:                 f.now,
			})
			assert.Assert(t, result == nil)
			assert.Assert(t, errors.Is(err, ErrMissingElement), "expected ErrMissingElement, got %v", err)
		})
	}

	t.Run("non-strict tolerates missing SessionNotOnOrAfter", func(t *testing.T) {
		f := newPDFixture(t)
		upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
			RequestID:   "pd-up-nonstrict",
			Restriction: true,
			Count:       pdIntPtr(1),
			Audiences:   []string{pdSP1EntityID},
			OmitSession: true,
		})
		policy := ProxyDelegationPolicy{AssertionLifetime: 2 * time.Minute, StrictTimeBounds: false}
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  []string{"pd-up-nonstrict"},
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-nonstrict",
			Policy:              policy,
			Now:                 f.now,
		})
		assert.NilError(t, err)
		assert.Equal(t, f.now.Add(2*time.Minute), result.Expires)
		responseXML := pdWrapResponse(t, pdProxyEntityID, "pd-down-nonstrict", f.sp1SP.AcsURL.String(), f.now, result.AssertionEl)
		pdParse(t, f.sp1SP, responseXML, "pd-down-nonstrict")
	})
}

// TestProxyDelegationRequestIDBinding checks that the upstream response must
// answer one of the explicitly supplied request IDs: a mismatched or empty
// ID list is rejected by the ParseResponse verification inside the entry.
func TestProxyDelegationRequestIDBinding(t *testing.T) {
	f := newPDFixture(t)
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{
		RequestID:   "pd-up-reqbind",
		Restriction: true,
		Count:       pdIntPtr(1),
		Audiences:   []string{pdSP1EntityID},
	})

	for _, ids := range [][]string{
		{"pd-up-some-other-request"},
		nil,
		{},
	} {
		result, err := f.pdDelegate(t, ProxyDelegationInput{
			UpstreamResponse:    upstreamXML,
			UpstreamRequestIDs:  ids,
			Downstream:          f.sp1Meta,
			DownstreamRequestID: "pd-down-reqbind",
			Policy:              pdDelegationPolicy(),
			Now:                 f.now,
		})
		assert.Assert(t, result == nil)
		private := pdPrivateErr(err)
		assert.Assert(t, errors.Is(private, ErrRequestIDMismatch), "expected ErrRequestIDMismatch for ids=%v, got %v", ids, private)
	}

	// The matching ID binds correctly and issuance succeeds.
	result, err := f.pdDelegate(t, ProxyDelegationInput{
		UpstreamResponse:    upstreamXML,
		UpstreamRequestIDs:  []string{"pd-up-reqbind"},
		Downstream:          f.sp1Meta,
		DownstreamRequestID: "pd-down-reqbind",
		Policy:              pdDelegationPolicy(),
		Now:                 f.now,
	})
	assert.NilError(t, err)
	assert.Assert(t, result != nil)
}

// TestProxyDelegationInputValidation covers the explicit binding inputs:
// the entry never accepts a pre-assembled assertion and requires the
// verifying SP, signing IDP, response bytes and downstream entity.
func TestProxyDelegationInputValidation(t *testing.T) {
	f := newPDFixture(t)
	upstreamXML := f.mintUpstream(t, pdUpstreamSpec{RequestID: "pd-up-input", Restriction: false})

	_, err := (&ProxyDelegator{}).IssueDelegatedAssertion(ProxyDelegationInput{})
	assert.Assert(t, errors.Is(err, ErrProxyDelegationInput))

	_, err = (&ProxyDelegator{ServiceProvider: f.proxySP}).IssueDelegatedAssertion(ProxyDelegationInput{
		UpstreamResponse: upstreamXML,
		Downstream:       f.sp1Meta,
	})
	assert.Assert(t, errors.Is(err, ErrProxyDelegationInput), "signing IDP must be required")

	_, err = (&ProxyDelegator{IdentityProvider: f.proxyIDP}).IssueDelegatedAssertion(ProxyDelegationInput{
		UpstreamResponse: upstreamXML,
		Downstream:       f.sp1Meta,
	})
	assert.Assert(t, errors.Is(err, ErrProxyDelegationInput), "verifying SP must be required")

	_, err = (&ProxyDelegator{ServiceProvider: f.proxySP, IdentityProvider: f.proxyIDP}).IssueDelegatedAssertion(ProxyDelegationInput{
		Downstream: f.sp1Meta,
	})
	assert.Assert(t, errors.Is(err, ErrProxyDelegationInput), "upstream response bytes must be required")

	_, err = (&ProxyDelegator{ServiceProvider: f.proxySP, IdentityProvider: f.proxyIDP}).IssueDelegatedAssertion(ProxyDelegationInput{
		UpstreamResponse: upstreamXML,
	})
	assert.Assert(t, errors.Is(err, ErrProxyDelegationInput), "downstream entity must be required")

	badMeta := &EntityDescriptor{}
	_, err = (&ProxyDelegator{ServiceProvider: f.proxySP, IdentityProvider: f.proxyIDP}).IssueDelegatedAssertion(ProxyDelegationInput{
		UpstreamResponse: upstreamXML,
		Downstream:       badMeta,
	})
	assert.Assert(t, errors.Is(err, ErrProxyDelegationInput), "downstream entity ID must be required")
}
