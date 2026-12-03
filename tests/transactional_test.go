package tests

import (
	"errors"
	"reflect"
	"strings"
	"testing"

	"github.com/gorilla/securecookie"
)

// TestDecodeMultiTransactional_FixedCookies runs the gob and JSON happy
// paths against the committed fixed cookies, using the real Codecs that
// issued them and a business validation callback over the decoded structure.
func TestDecodeMultiTransactional_FixedCookies(t *testing.T) {
	cases := []struct {
		name   string
		cookie string
		codec  securecookie.Codec
		want   sessionData
	}{
		{
			name:   "gob",
			cookie: fixedGobCookie,
			codec:  gobFixtureCodec(),
			want: sessionData{
				Theme: "gob-violet",
				Tags:  []string{"gob-tag-1", "gob-tag-2"},
				Attrs: map[string]string{"gob-k": "gob-v"},
			},
		},
		{
			name:   "json",
			cookie: fixedJSONCookie,
			codec:  jsonFixtureCodec(),
			want: sessionData{
				Theme: "json-indigo",
				Tags:  []string{"json-tag-1", "json-tag-2"},
				Attrs: map[string]string{"json-k": "json-v"},
			},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			var got sessionData
			var callbackSaw *sessionData
			validate := func(staging *sessionData) error {
				callbackSaw = staging
				return okValidator(tc.want)(staging)
			}

			if err := securecookie.DecodeMultiTransactional(
				cookieName, tc.cookie, &got, validate, tc.codec,
			); err != nil {
				t.Fatalf("DecodeMultiTransactional returned error: %v", err)
			}
			if !reflect.DeepEqual(got, tc.want) {
				t.Fatalf("published target = %#v, want %#v", got, tc.want)
			}
			if callbackSaw == nil {
				t.Fatal("validation callback was not invoked")
			}
			if callbackSaw.Theme != tc.want.Theme {
				t.Fatalf("callback staging theme = %q, want %q", callbackSaw.Theme, tc.want.Theme)
			}

			// The optional validator may be omitted: decode success alone
			// publishes the staging value.
			var noValidate sessionData
			if err := securecookie.DecodeMultiTransactional(
				cookieName, tc.cookie, &noValidate, nil, tc.codec,
			); err != nil {
				t.Fatalf("decode without validator returned error: %v", err)
			}
			if !reflect.DeepEqual(noValidate, tc.want) {
				t.Fatalf("no-validator target = %#v, want %#v", noValidate, tc.want)
			}
		})
	}
}

// TestDecodeMulti_FixedCookiesLegacyEntry confirms the unchanged old entry
// still accepts the same fixed cookies in the same codec order rules.
func TestDecodeMulti_FixedCookiesLegacyEntry(t *testing.T) {
	var gobGot sessionData
	if err := securecookie.DecodeMulti(cookieName, fixedGobCookie, &gobGot, gobFixtureCodec()); err != nil {
		t.Fatalf("legacy DecodeMulti gob: %v", err)
	}
	if gobGot.Theme != "gob-violet" || len(gobGot.Tags) != 2 || gobGot.Attrs["gob-k"] != "gob-v" {
		t.Fatalf("legacy gob decode mismatch: %#v", gobGot)
	}

	var jsonGot sessionData
	if err := securecookie.DecodeMulti(cookieName, fixedJSONCookie, &jsonGot, jsonFixtureCodec()); err != nil {
		t.Fatalf("legacy DecodeMulti json: %v", err)
	}
	if jsonGot.Theme != "json-indigo" || len(jsonGot.Tags) != 2 || jsonGot.Attrs["json-k"] != "json-v" {
		t.Fatalf("legacy json decode mismatch: %#v", jsonGot)
	}
}

// TestDecodeMulti_OrderFallback mirrors task_support/baseline.sh inside the
// regression suite: codecs are tried in order and the first matching codec
// wins. The first codec uses an unrelated key/serializer and fails; the
// second is the issuer.
func TestDecodeMulti_OrderFallback(t *testing.T) {
	wrongKeyJSON := securecookie.New(
		[]byte("00000000000000000000000000000000"), nil,
	).MaxAge(0).SetSerializer(securecookie.JSONEncoder{})

	var got sessionData
	if err := securecookie.DecodeMulti(
		cookieName, fixedJSONCookie, &got, wrongKeyJSON, jsonFixtureCodec(),
	); err != nil {
		t.Fatalf("legacy DecodeMulti order fallback failed: %v", err)
	}
	if got.Theme != "json-indigo" {
		t.Fatalf("fallback target theme = %q, want json-indigo", got.Theme)
	}

	// Mixed gob/JSON ordering with the gob cookie: a JSON codec holding the
	// JSON keys cannot authenticate the gob cookie (different hash key), so
	// the gob codec later in the order publishes.
	var mixed sessionData
	jsonKeys := jsonFixtureCodec()
	if err := securecookie.DecodeMulti(
		cookieName, fixedGobCookie, &mixed, jsonKeys, gobFixtureCodec(),
	); err != nil {
		t.Fatalf("legacy DecodeMulti mixed order failed: %v", err)
	}
	if mixed.Theme != "gob-violet" {
		t.Fatalf("mixed-order target theme = %q, want gob-violet", mixed.Theme)
	}
}

// TestDecodeMultiTransactional_OrderFallback verifies the new entry keeps
// the same try-in-order rule with transactional staging.
func TestDecodeMultiTransactional_OrderFallback(t *testing.T) {
	wrongKeyJSON := securecookie.New(
		[]byte("99999999999999999999999999999999"), nil,
	).MaxAge(0).SetSerializer(securecookie.JSONEncoder{})

	var got sessionData
	if err := securecookie.DecodeMultiTransactional(
		cookieName, fixedGobCookie, &got, okValidator(sessionData{
			Theme: "gob-violet",
			Tags:  []string{"gob-tag-1", "gob-tag-2"},
			Attrs: map[string]string{"gob-k": "gob-v"},
		}), wrongKeyJSON, gobFixtureCodec(),
	); err != nil {
		t.Fatalf("transactional order fallback failed: %v", err)
	}
	if got.Theme != "gob-violet" {
		t.Fatalf("fallback target theme = %q, want gob-violet", got.Theme)
	}
}

// TestDecodeMultiTransactional_FailingStubWritesDiscarded is the core
// isolation check: a Codec double that writes ordinary struct fields
// (including a nested slice and map) and then returns an error must not
// leave those writes in the caller's target.
func TestDecodeMultiTransactional_FailingStubWritesDiscarded(t *testing.T) {
	stub := &mutatingFailingCodec{}

	// Case 1: the failing stub is tried first and mutates its staging object;
	// the real gob codec second succeeds and is the only value published.
	var got sessionData
	want := sessionData{
		Theme: "gob-violet",
		Tags:  []string{"gob-tag-1", "gob-tag-2"},
		Attrs: map[string]string{"gob-k": "gob-v"},
	}
	if err := securecookie.DecodeMultiTransactional(
		cookieName, fixedGobCookie, &got, nil, stub, gobFixtureCodec(),
	); err != nil {
		t.Fatalf("expected success after stub failure, got %v", err)
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("target = %#v, want %#v (stub partial state leaked)", got, want)
	}
	if _, leaked := got.Attrs["stub-partial-key"]; leaked {
		t.Fatalf("discarded stub nested map entered target: %#v", got.Attrs)
	}
	if len(got.Tags) == 1 && got.Tags[0] == "stub-partial-tag" {
		t.Fatalf("discarded stub nested slice entered target: %#v", got.Tags)
	}
	if stub.calls != 1 {
		t.Fatalf("stub calls = %d, want 1", stub.calls)
	}
	if len(stub.seenDsts) == 1 && stub.seenDsts[0] == &got {
		t.Fatal("stub decoded directly into the caller target, not staging")
	}

	// Case 2: the stub is the only codec and all codecs fail. The caller's
	// pre-existing target (with its own nested map and slice) must be
	// exactly preserved.
	existing := sessionData{
		Theme: "keep-me",
		Tags:  []string{"keep-tag"},
		Attrs: map[string]string{"keep-k": "keep-v"},
	}
	err := securecookie.DecodeMultiTransactional(
		cookieName, fixedGobCookie, &existing, nil, stub,
	)
	var allFailed *securecookie.TxAllFailedError
	if !errors.As(err, &allFailed) {
		t.Fatalf("want *TxAllFailedError, got %T: %v", err, err)
	}
	if wantExisting := (sessionData{
		Theme: "keep-me",
		Tags:  []string{"keep-tag"},
		Attrs: map[string]string{"keep-k": "keep-v"},
	}); !reflect.DeepEqual(existing, wantExisting) {
		t.Fatalf("target mutated after total failure: %#v", existing)
	}
	if _, leaked := existing.Attrs["stub-partial-key"]; leaked {
		t.Fatalf("stub nested map leaked into untouched target: %#v", existing.Attrs)
	}
	if len(existing.Tags) != 1 || existing.Tags[0] != "keep-tag" {
		t.Fatalf("stub nested slice replaced target slice: %#v", existing.Tags)
	}
	if stub.calls != 2 {
		t.Fatalf("stub calls = %d, want 2", stub.calls)
	}
}

// TestDecodeMulti_LegacyEntryPassesTargetDirectly is the contrast case that
// proves the stub actually writes through its destination: the old entry
// hands the caller target straight to the codec, so the same failing stub's
// partial map/slice writes are observable after the error. The new entry
// exists precisely to prevent this intermediate-state leak.
func TestDecodeMulti_LegacyEntryPassesTargetDirectly(t *testing.T) {
	stub := &mutatingFailingCodec{}
	target := sessionData{
		Theme: "before",
		Tags:  []string{"before-tag"},
		Attrs: map[string]string{"before-k": "before-v"},
	}

	err := securecookie.DecodeMulti(cookieName, fixedGobCookie, &target, stub)
	if err == nil {
		t.Fatal("legacy DecodeMulti expected the stub error")
	}
	var multi securecookie.MultiError
	if !errors.As(err, &multi) {
		t.Fatalf("legacy error = %T, want MultiError", err)
	}

	if target.Theme != "stub-partial-theme" {
		t.Fatalf("legacy entry did not expose stub struct write: theme=%q", target.Theme)
	}
	if target.Attrs["stub-partial-key"] != "stub-partial-value" {
		t.Fatalf("legacy entry leaked stub nested map: %#v", target.Attrs)
	}
	if len(target.Tags) != 1 || target.Tags[0] != "stub-partial-tag" {
		t.Fatalf("legacy entry leaked stub nested slice: %#v", target.Tags)
	}
}

// TestDecodeMultiTransactional_EachAttemptGetsFreshZeroStaging proves every
// codec attempt receives its own zero-value staging object of the target
// type.
func TestDecodeMultiTransactional_EachAttemptGetsFreshZeroStaging(t *testing.T) {
	probe1 := &stagingProbeCodec{}
	probe2 := &stagingProbeCodec{}

	var dst sessionData
	err := securecookie.DecodeMultiTransactional(
		cookieName, fixedGobCookie, &dst, nil, probe1, probe2,
	)
	var allFailed *securecookie.TxAllFailedError
	if !errors.As(err, &allFailed) {
		t.Fatalf("want *TxAllFailedError, got %T: %v", err, err)
	}
	if len(probe1.seenDsts) != 1 || len(probe2.seenDsts) != 1 {
		t.Fatalf("probe invocations: p1=%d p2=%d", len(probe1.seenDsts), len(probe2.seenDsts))
	}
	if probe1.seenDsts[0] == probe2.seenDsts[0] {
		t.Fatal("both codec attempts shared the same staging pointer")
	}
	if !probe1.zeroAtEntry[0] || !probe2.zeroAtEntry[0] {
		t.Fatalf("staging not zero at entry: p1=%v p2=%v", probe1.zeroAtEntry, probe2.zeroAtEntry)
	}
	if probe1.seenDsts[0] == &dst || probe2.seenDsts[0] == &dst {
		t.Fatal("a probe received the caller target instead of staging")
	}
}

// TestDecodeMultiTransactional_SuccessReplacesTargetWholesale verifies the
// publish is one whole-value assignment: stale fields and nested reference
// values in the caller target are replaced, not merged.
func TestDecodeMultiTransactional_SuccessReplacesTargetWholesale(t *testing.T) {
	target := sessionData{
		Theme: "stale-theme",
		Tags:  []string{"stale-tag"},
		Attrs: map[string]string{"stale-key": "stale-value", "gone-key": "gone-value"},
	}

	if err := securecookie.DecodeMultiTransactional(
		cookieName, fixedJSONCookie, &target, nil, jsonFixtureCodec(),
	); err != nil {
		t.Fatalf("decode failed: %v", err)
	}
	if target.Theme != "json-indigo" {
		t.Fatalf("theme = %q, want json-indigo", target.Theme)
	}
	if _, ok := target.Attrs["stale-key"]; ok {
		t.Fatalf("stale map entry survived wholesale replacement: %#v", target.Attrs)
	}
	if _, ok := target.Attrs["gone-key"]; ok {
		t.Fatalf("stale map entry survived wholesale replacement: %#v", target.Attrs)
	}
	if len(target.Tags) != 2 || target.Tags[0] != "json-tag-1" {
		t.Fatalf("stale slice survived wholesale replacement: %#v", target.Tags)
	}
}

// TestDecodeMultiTransactional_ValidationRejectionStopsSequence verifies the
// independent business-rejection state: a codec that decoded successfully
// but whose validation callback errors stops the loop, the next codec is
// never called, and the target is not published.
func TestDecodeMultiTransactional_ValidationRejectionStopsSequence(t *testing.T) {
	nextCodec := &countingCodec{}

	target := sessionData{
		Theme: "untouched-theme",
		Tags:  []string{"untouched-tag"},
		Attrs: map[string]string{"untouched-k": "untouched-v"},
	}

	err := securecookie.DecodeMultiTransactional(
		cookieName, fixedJSONCookie, &target,
		func(*sessionData) error { return errBusinessRejected },
		jsonFixtureCodec(), nextCodec,
	)

	var rejected *securecookie.TxValidationError
	if !errors.As(err, &rejected) {
		t.Fatalf("want *TxValidationError, got %T: %v", err, err)
	}
	if rejected.Codec != 1 {
		t.Fatalf("rejected.Codec = %d, want 1", rejected.Codec)
	}
	if nextCodec.CallCount() != 0 {
		t.Fatalf("later codec called %d times after business rejection", nextCodec.CallCount())
	}
	if !errors.Is(err, errBusinessRejected) {
		t.Fatal("validation callback error must remain reachable via errors.Is/Unwrap")
	}

	// Default error text is sanitized: no callback text, no cookie content.
	msg := err.Error()
	if strings.Contains(msg, errBusinessRejected.Error()) {
		t.Fatalf("callback error text leaked into default error: %s", msg)
	}
	if strings.Contains(msg, fixedJSONCookie) {
		t.Fatalf("cookie content leaked into default error: %s", msg)
	}
	if !strings.Contains(msg, "codec #1") {
		t.Fatalf("error text must identify codec index: %s", msg)
	}

	// The rejected state is classifiable through the package Error interface
	// as a decode-side rejection while remaining a distinct concrete type.
	var classified securecookie.Error
	if !errors.As(err, &classified) {
		t.Fatal("TxValidationError must implement securecookie.Error")
	}
	if !classified.IsDecode() {
		t.Fatal("business rejection should report IsDecode for reject-the-request handling")
	}
	if classified.IsUsage() || classified.IsInternal() {
		t.Fatal("business rejection must not classify as usage/internal")
	}

	// Target stays exactly as the caller left it.
	wantTarget := sessionData{
		Theme: "untouched-theme",
		Tags:  []string{"untouched-tag"},
		Attrs: map[string]string{"untouched-k": "untouched-v"},
	}
	if !reflect.DeepEqual(target, wantTarget) {
		t.Fatalf("target published despite rejection: %#v", target)
	}

	// And the rejection type must not be mistaken for the all-codecs-failed
	// aggregate.
	var allFailed *securecookie.TxAllFailedError
	if errors.As(err, &allFailed) {
		t.Fatal("validation rejection must not be reported as TxAllFailedError")
	}
}

// TestDecodeMultiTransactional_ValidationSuccessDoesNotTryLaterCodecs checks
// the symmetric control: a passing validation publishes from the first
// successful codec and later codecs are not invoked.
func TestDecodeMultiTransactional_ValidationSuccessDoesNotTryLaterCodecs(t *testing.T) {
	nextCodec := &countingCodec{}
	var got sessionData

	err := securecookie.DecodeMultiTransactional(
		cookieName, fixedJSONCookie, &got,
		okValidator(sessionData{
			Theme: "json-indigo",
			Tags:  []string{"json-tag-1", "json-tag-2"},
			Attrs: map[string]string{"json-k": "json-v"},
		}),
		jsonFixtureCodec(), nextCodec,
	)
	if err != nil {
		t.Fatalf("expected success, got %v", err)
	}
	if nextCodec.CallCount() != 0 {
		t.Fatalf("later codec called %d times after successful publish", nextCodec.CallCount())
	}
}

// TestDecodeMultiTransactional_AllFailedClassifications verifies the
// distinguishable config/decode/internal classification of the aggregate
// error and the strict sanitization of its text.
func TestDecodeMultiTransactional_AllFailedClassifications(t *testing.T) {
	codecs := []securecookie.Codec{
		&classifiedCodec{err: &stubClassifiedError{
			msg: rawConfigMarker + ": bad key", usage: true,
		}},
		&classifiedCodec{err: securecookie.ErrMacInvalid},
		&classifiedCodec{err: &stubClassifiedError{
			msg: rawInternalMarker + ": unexpected", internal: true,
		}},
		&classifiedCodec{err: errors.New(rawDecodeMarker + ": plain decoder failure")},
	}

	var dst sessionData
	err := securecookie.DecodeMultiTransactional(
		cookieName, secretCookieValue, &dst, nil, codecs...,
	)

	var allFailed *securecookie.TxAllFailedError
	if !errors.As(err, &allFailed) {
		t.Fatalf("want *TxAllFailedError, got %T: %v", err, err)
	}
	wantClasses := []securecookie.TxClass{
		securecookie.TxClassConfig,
		securecookie.TxClassDecode,
		securecookie.TxClassInternal,
		securecookie.TxClassDecode,
	}
	if len(allFailed.Failures) != len(wantClasses) {
		t.Fatalf("failures = %d, want %d", len(allFailed.Failures), len(wantClasses))
	}
	for i, wantClass := range wantClasses {
		f := allFailed.Failures[i]
		if f.Codec != i+1 {
			t.Errorf("failure[%d].Codec = %d, want %d", i, f.Codec, i+1)
		}
		if f.Class != wantClass {
			t.Errorf("failure[%d].Class = %s, want %s", i, f.Class, wantClass)
		}
	}

	msg := err.Error()
	for _, marker := range []string{
		rawConfigMarker, rawDecodeMarker, rawInternalMarker,
		"bad key", "plain decoder failure", secretCookieValue,
	} {
		if strings.Contains(msg, marker) {
			t.Fatalf("sanitized error text contains forbidden content %q:\n%s", marker, msg)
		}
	}
	for _, wantFragment := range []string{
		"codec #1: config", "codec #2: decode",
		"codec #3: internal", "codec #4: decode",
	} {
		if !strings.Contains(msg, wantFragment) {
			t.Fatalf("error text %q missing %q", msg, wantFragment)
		}
	}

	// The aggregate still participates in the package Error taxonomy with
	// any-match semantics like MultiError.
	var classified securecookie.Error
	if !errors.As(err, &classified) {
		t.Fatal("TxAllFailedError must implement securecookie.Error")
	}
	if !classified.IsUsage() || !classified.IsDecode() || !classified.IsInternal() {
		t.Fatalf("aggregate flags = usage:%v decode:%v internal:%v",
			classified.IsUsage(), classified.IsDecode(), classified.IsInternal())
	}
	if classified.Cause() != nil {
		t.Fatal("aggregate Cause must stay nil; raw causes are intentionally discarded")
	}
}

// TestDecodeMultiTransactional_RealCodecFailureClasses exercises the
// classification through the real SecureCookie pipeline rather than only
// doubles: a misconfigured codec reports usage/config; a wrong-key codec
// fails MAC verification as decode; a key-matched but serializer-mismatched
// codec fails deserialization as decode.
func TestDecodeMultiTransactional_RealCodecFailureClasses(t *testing.T) {
	misconfigured := securecookie.New(nil, nil) // hash key missing -> usage error
	wrongKey := securecookie.New(
		[]byte("00000000000000000000000000000000"),
		[]byte("00000000000000000000000000000000"),
	).MaxAge(0)
	jsonKeysWithGobSerializer := securecookie.New(
		[]byte(fixtureJSONHashKey), []byte(fixtureJSONBlockK),
	).MaxAge(0) // default GobEncoder against the JSON cookie

	var dst sessionData
	err := securecookie.DecodeMultiTransactional(
		cookieName, fixedGobCookie, &dst, nil, misconfigured, wrongKey,
	)
	var allFailed *securecookie.TxAllFailedError
	if !errors.As(err, &allFailed) {
		t.Fatalf("want *TxAllFailedError, got %T: %v", err, err)
	}
	if len(allFailed.Failures) != 2 {
		t.Fatalf("failures = %d, want 2: %+v", len(allFailed.Failures), allFailed.Failures)
	}
	if allFailed.Failures[0].Class != securecookie.TxClassConfig {
		t.Fatalf("misconfigured codec class = %s, want config", allFailed.Failures[0].Class)
	}
	if allFailed.Failures[1].Class != securecookie.TxClassDecode {
		t.Fatalf("wrong-key codec class = %s, want decode", allFailed.Failures[1].Class)
	}
	if strings.Contains(err.Error(), fixedGobCookie) {
		t.Fatalf("cookie content leaked into error text: %s", err.Error())
	}

	// Serializer mismatch with valid MAC/keys reaches deserialization and is
	// classified as a decode failure.
	err = securecookie.DecodeMultiTransactional(
		cookieName, fixedJSONCookie, &dst, nil, jsonKeysWithGobSerializer,
	)
	if !errors.As(err, &allFailed) {
		t.Fatalf("serializer mismatch want *TxAllFailedError, got %T: %v", err, err)
	}
	if len(allFailed.Failures) != 1 || allFailed.Failures[0].Class != securecookie.TxClassDecode {
		t.Fatalf("serializer mismatch failures = %+v, want single decode", allFailed.Failures)
	}
}

// TestDecodeMultiTransactional_InvalidTargetBeforeCodecs ensures invalid
// targets and empty codec lists are rejected before any Codec is invoked.
func TestDecodeMultiTransactional_InvalidTargetBeforeCodecs(t *testing.T) {
	calls := &countingCodec{}

	var nilDst *sessionData
	err := securecookie.DecodeMultiTransactional(
		cookieName, fixedGobCookie, nilDst, nil, calls,
	)
	var classified securecookie.Error
	if !errors.As(err, &classified) || !classified.IsUsage() {
		t.Fatalf("nil dst: want usage Error, got %T: %v", err, err)
	}
	if calls.CallCount() != 0 {
		t.Fatal("codec invoked before target validation")
	}
	if strings.Contains(err.Error(), fixedGobCookie) {
		t.Fatalf("cookie content leaked into target error: %s", err.Error())
	}

	// Explicit nil type argument.
	err = securecookie.DecodeMultiTransactional[sessionData](
		cookieName, fixedGobCookie, nil, nil, calls,
	)
	if !errors.As(err, &classified) || !classified.IsUsage() {
		t.Fatalf("explicit nil dst: want usage Error, got %T: %v", err, err)
	}
	if calls.CallCount() != 0 {
		t.Fatal("codec invoked before target validation (explicit nil)")
	}

	// No codecs: configuration error as with DecodeMulti, still no calls.
	var dst sessionData
	err = securecookie.DecodeMultiTransactional(cookieName, fixedGobCookie, &dst, nil)
	if !errors.As(err, &classified) || !classified.IsUsage() {
		t.Fatalf("empty codecs: want usage Error, got %T: %v", err, err)
	}
	if calls.CallCount() != 0 {
		t.Fatal("codec invoked with empty codec list")
	}
}

// TestDecodeMultiTransactional_CallbackPanicPropagates verifies the
// callback panic is not recovered/swallowed and that no publication happens
// when the validator panics.
func TestDecodeMultiTransactional_CallbackPanicPropagates(t *testing.T) {
	target := sessionData{
		Theme: "before-panic",
		Tags:  []string{"before-panic-tag"},
		Attrs: map[string]string{"before": "panic"},
	}

	panicValue := "validator-panic-marker"
	func() {
		defer func() {
			r := recover()
			if r == nil {
				t.Fatal("expected validator panic to propagate, but function returned normally")
			}
			s, ok := r.(string)
			if !ok || s != panicValue {
				t.Fatalf("recovered panic = %#v, want %q", r, panicValue)
			}
		}()
		_ = securecookie.DecodeMultiTransactional(
			cookieName, fixedJSONCookie, &target,
			func(*sessionData) error { panic(panicValue) },
			jsonFixtureCodec(),
		)
		t.Fatal("DecodeMultiTransactional returned instead of propagating the panic")
	}()

	wantTarget := sessionData{
		Theme: "before-panic",
		Tags:  []string{"before-panic-tag"},
		Attrs: map[string]string{"before": "panic"},
	}
	if !reflect.DeepEqual(target, wantTarget) {
		t.Fatalf("target published/mutated despite callback panic: %#v", target)
	}
}
