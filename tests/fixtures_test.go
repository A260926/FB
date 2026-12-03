package tests

// Regression suite for the transactional decode entry point added to
// github.com/gorilla/securecookie during the gob -> JSON migration window.
//
// Run from the repository root:
//
//	go test -count=1 -v ./tests
//
// or directly from this directory:
//
//	cd tests && go test -count=1 -v

import (
	"errors"
	"fmt"
	"sync/atomic"

	"github.com/gorilla/securecookie"
)

// cookieName is the name bound into the MAC of every fixed fixture cookie.
const cookieName = "session"

// Fixed, committed keys. They are test-only constants; the cookies below
// were issued with these exact keys by the real SecureCookie implementation.
const (
	fixtureGobHashKey  = "0123456789abcdef0123456789abcdef" // 32 bytes
	fixtureGobBlockKey = "abcdef0123456789abcdef0123456789" // 32 bytes (AES-256)
	fixtureJSONHashKey = "fedcba9876543210fedcba9876543210" // 32 bytes
	fixtureJSONBlockK  = "11112222333344445555666677778888" // 32 bytes (AES-256)
)

// Fixed test cookies issued once with the real codecs (hash + AES block key,
// MaxAge(0) so the pinned payloads never expire). They are intentionally
// literal constants so the regression does not depend on random keys or
// wall-clock issuance.
const (
	// fixedGobCookie carries a sessionData encoded with the default GobEncoder
	// by the gob fixture codec.
	fixedGobCookie = "MTc5NjMxNDc5OXxHU0xvVDRyTG9qYkdqSEd6X0NWaElmeUZhWWtleFNud3JtN2ZnNnV5U3ZXYjJPSGlCeGpEYW1kQzVXelk0YzIxNExCYzN0MFkwR1Blck40Qm9GQjh1NTVKdE42WURfX3lIUmg1MTRTZkt1ajRQajZSQ2k1WEdyNzBrMGI2ajg0TTNZSVJnSnlsWF90N2lvMmNaTENHZURXdXZBSFpVYjllVE94eEphVWs0aVVJdmo5TXotRmZDbXJQaUtocGk2emhIa29WNUNsRVJJSmpRSWl5eE9xeGVCRk8zbjJCY0NyNlRhajR3MURBSmNZZ3NKakhzQT09fLo-7h51qPhI0eYIGnjrYdfpTBjtTdTs47GpLAnyQvnw"

	// fixedJSONCookie carries a sessionData encoded with JSONEncoder by the
	// JSON fixture codec.
	fixedJSONCookie = "MTc5NjMxNDc5OXxHYTl4SlhDYk9OVDVPeDR1YWg0blQ3TVF0RHJQeGNsQ2RqSDNsZTZ4UC1yVXFUUkJ3cmNlMWlIc3RldHIyMzhjdkl3TVlfVlBOTDM2dlNZZnRCNEpUU0Y4SktLT2lRMWZtUTNvT01ia1hlTWFsMk5MdU5lUW1HOGZBdmxZcEtYSHVVZVgzLWF1VGc9PXzyUD4uPAdSCfCsUDSRBv0N_4p3p0CZftzXZh4v3hOT8g=="
)

// secretMarkers are unique strings embedded in raw stub errors and in a
// synthetic cookie value. The transactional error text must never contain
// them.
const (
	rawConfigMarker   = "RAW-CONFIG-DETAIL-MARKER-7f3a"
	rawDecodeMarker   = "RAW-CODEC-DECODE-DETAIL-MARKER-9c2e"
	rawInternalMarker = "RAW-INTERNAL-DETAIL-MARKER-4b1d"
	rawStubMarker     = "STUB-RAW-ERROR-MARKER-2a8f"
	secretCookieValue = "SECRET-COOKIE-PAYLOAD-MARKER-do-not-leak"
)

// errBusinessRejected is the sentinel returned by the business validation
// callback in rejection tests.
var errBusinessRejected = errors.New("business structure check rejected the session")

// sessionData is the new-session object whose field structure the business
// check wants to accept. Its shape matches the payloads baked into the
// fixed cookies field-for-field (Go field names for gob, json tags for JSON).
type sessionData struct {
	Theme string            `json:"theme"`
	Tags  []string          `json:"tags"`
	Attrs map[string]string `json:"attrs"`
}

// gobFixtureCodec returns the real SecureCookie that issued fixedGobCookie.
// MaxAge(0) disables expiry checks so the pinned cookie stays valid.
func gobFixtureCodec() *securecookie.SecureCookie {
	return securecookie.New([]byte(fixtureGobHashKey), []byte(fixtureGobBlockKey)).MaxAge(0)
}

// jsonFixtureCodec returns the real JSON SecureCookie that issued
// fixedJSONCookie.
func jsonFixtureCodec() *securecookie.SecureCookie {
	return securecookie.New([]byte(fixtureJSONHashKey), []byte(fixtureJSONBlockK)).
		MaxAge(0).
		SetSerializer(securecookie.JSONEncoder{})
}

// okValidator is a business validation callback that asserts the decoded
// session carries the expected fixture values.
func okValidator(want sessionData) func(*sessionData) error {
	return func(got *sessionData) error {
		if got.Theme != want.Theme {
			return fmt.Errorf("theme = %q, want %q", got.Theme, want.Theme)
		}
		if len(got.Tags) != len(want.Tags) {
			return fmt.Errorf("tags = %v, want %v", got.Tags, want.Tags)
		}
		for i := range want.Tags {
			if got.Tags[i] != want.Tags[i] {
				return fmt.Errorf("tags = %v, want %v", got.Tags, want.Tags)
			}
		}
		if len(got.Attrs) != len(want.Attrs) {
			return fmt.Errorf("attrs = %v, want %v", got.Attrs, want.Attrs)
		}
		for k, v := range want.Attrs {
			if got.Attrs[k] != v {
				return fmt.Errorf("attrs[%q] = %q, want %q", k, got.Attrs[k], v)
			}
		}
		return nil
	}
}

// mutatingFailingCodec is a Codec double that simulates a decoder which has
// already written partial results into its destination before failing. It
// writes ordinary struct fields, including a freshly allocated slice and
// map (nested reference types), and then returns a raw error containing a
// secret marker.
//
// Against the old DecodeMulti the writes land in the caller's target; the
// transactional entry must confine them to the discarded staging object.
type mutatingFailingCodec struct {
	calls    int
	seenDsts []*sessionData
}

func (c *mutatingFailingCodec) Encode(string, interface{}) (string, error) {
	return "", errors.New("mutatingFailingCodec does not encode")
}

func (c *mutatingFailingCodec) Decode(_, _ string, dst interface{}) error {
	c.calls++
	s, ok := dst.(*sessionData)
	if !ok {
		return fmt.Errorf("mutatingFailingCodec: unexpected destination type %T", dst)
	}
	c.seenDsts = append(c.seenDsts, s)

	// Partial decoder side effects into the staging object.
	s.Theme = "stub-partial-theme"
	s.Tags = []string{"stub-partial-tag"}
	s.Attrs = map[string]string{"stub-partial-key": "stub-partial-value"}

	return errors.New(rawStubMarker + ": decoder failed after partial writes")
}

// countingCodec records how many times Decode was invoked and returns a
// configurable error (nil means a successful no-op decode).
type countingCodec struct {
	calls     atomic.Int32
	decodeErr error
}

func (c *countingCodec) Encode(string, interface{}) (string, error) {
	return "", errors.New("countingCodec does not encode")
}

func (c *countingCodec) Decode(_, _ string, _ interface{}) error {
	c.calls.Add(1)
	return c.decodeErr
}

func (c *countingCodec) CallCount() int { return int(c.calls.Load()) }

// stagingProbeCodec records the destination pointer and whether it was a
// zero-value session at entry, then fails. Used to prove every attempt gets
// its own fresh zero staging object.
type stagingProbeCodec struct {
	seenDsts    []*sessionData
	zeroAtEntry []bool
}

func (c *stagingProbeCodec) Encode(string, interface{}) (string, error) {
	return "", errors.New("stagingProbeCodec does not encode")
}

func (c *stagingProbeCodec) Decode(_, _ string, dst interface{}) error {
	s, ok := dst.(*sessionData)
	if !ok {
		return fmt.Errorf("stagingProbeCodec: unexpected destination type %T", dst)
	}
	c.seenDsts = append(c.seenDsts, s)
	c.zeroAtEntry = append(c.zeroAtEntry,
		s.Theme == "" && s.Tags == nil && s.Attrs == nil)
	return errors.New("staging probe failure")
}

// classifiedCodec returns a fixed error from Decode without touching dst.
type classifiedCodec struct {
	err error
}

func (c *classifiedCodec) Encode(string, interface{}) (string, error) {
	return "", errors.New("classifiedCodec does not encode")
}

func (c *classifiedCodec) Decode(_, _ string, _ interface{}) error {
	return c.err
}

// stubClassifiedError implements securecookie.Error with a chosen class.
type stubClassifiedError struct {
	msg      string
	usage    bool
	decode   bool
	internal bool
}

func (e *stubClassifiedError) Error() string    { return e.msg }
func (e *stubClassifiedError) IsUsage() bool    { return e.usage }
func (e *stubClassifiedError) IsDecode() bool   { return e.decode }
func (e *stubClassifiedError) IsInternal() bool { return e.internal }
func (e *stubClassifiedError) Cause() error     { return nil }
