// Copyright 2026 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package securecookie

import (
	"errors"
	"fmt"
	"strings"
)

// TxClass is the sanitized classification of a single failed codec attempt
// made by DecodeMultiTransactional.
//
// The classification never carries the original codec error text: it is only
// a fixed category used to decide how to handle the failure (for example,
// rejecting the request versus fixing deployment configuration).
type TxClass int

const (
	// TxClassConfig marks a failure caused by configuration or usage, such as
	// a codec reporting IsUsage (missing or invalid keys, a misconfigured
	// serializer). These failures are usually deployment errors rather than
	// untrusted cookie input.
	TxClassConfig TxClass = iota + 1

	// TxClassDecode marks a failure to authenticate, decrypt or deserialize
	// the cookie. The cookie is untrusted input and such failures are
	// expected in normal operation.
	TxClassDecode

	// TxClassInternal marks an unexpected failure reported by a codec as
	// internal (IsInternal). It indicates a problem inside the codec or the
	// securecookie implementation rather than bad cookie input.
	TxClassInternal
)

// String returns the fixed, machine- and log-safe label of the class. The
// returned text never contains the underlying error or cookie content.
func (c TxClass) String() string {
	switch c {
	case TxClassConfig:
		return "config"
	case TxClassDecode:
		return "decode"
	case TxClassInternal:
		return "internal"
	default:
		return "unknown"
	}
}

// TxCodecFailure is the sanitized record of one codec attempt that failed
// before a value could be published.
//
// It is safe to include TxCodecFailure values in audit logs: they contain
// only the 1-based position of the codec in the supplied order and its
// fixed classification. The original codec error and the cookie value are
// deliberately not retained.
type TxCodecFailure struct {
	// Codec is the 1-based position of the codec in the order passed to
	// DecodeMultiTransactional.
	Codec int

	// Class is the sanitized classification of the failure.
	Class TxClass
}

// TxAllFailedError is returned by DecodeMultiTransactional when every codec
// was tried and none of them produced a value that passed both decoding and
// the optional business validation.
//
// Because a codec that decoded successfully but failed validation stops the
// sequence immediately, an error of this type means every codec attempt
// failed at the codec stage (authentication, decryption or deserialization).
//
// The Error() text contains only the fixed failure description, the codec
// positions and the per-attempt classes. It never includes the original
// codec error text or the cookie content, so it is safe for default error
// reporting and audit output.
type TxAllFailedError struct {
	// Failures holds one sanitized record per attempted codec, in order.
	Failures []TxCodecFailure
}

// Error implements error with a sanitized, fixed-format message.
func (e *TxAllFailedError) Error() string {
	var b strings.Builder
	b.WriteString("securecookie: transactional decode failed: all codecs failed")
	for _, f := range e.Failures {
		fmt.Fprintf(&b, "; codec #%d: %s", f.Codec, f.Class)
	}
	return b.String()
}

// IsUsage reports whether any failed attempt was classified as a
// configuration/usage error. See Error.
func (e *TxAllFailedError) IsUsage() bool { return e.hasClass(TxClassConfig) }

// IsDecode reports whether any failed attempt was classified as a decode
// error. See Error.
func (e *TxAllFailedError) IsDecode() bool { return e.hasClass(TxClassDecode) }

// IsInternal reports whether any failed attempt was classified as an
// internal error. See Error.
func (e *TxAllFailedError) IsInternal() bool { return e.hasClass(TxClassInternal) }

// Cause always returns nil: the underlying codec errors are intentionally
// discarded to keep the returned error and audit output free of raw error
// text and cookie content. Use the per-attempt TxCodecFailure.Class for
// classification.
func (e *TxAllFailedError) Cause() error { return nil }

func (e *TxAllFailedError) hasClass(class TxClass) bool {
	for _, f := range e.Failures {
		if f.Class == class {
			return true
		}
	}
	return false
}

// TxValidationError is the distinct terminal state returned by
// DecodeMultiTransactional when a codec successfully authenticated and
// decoded the cookie into the staging value, but the optional business
// validation callback rejected that value.
//
// When this error is returned the codec sequence was stopped: codecs later
// in the order were not tried, and a business rejection is never backed up
// by another serializer. The caller's target is left untouched because
// publication happens only after the callback returns nil.
//
// Error() contains only the fixed description and the position of the codec
// that decoded the rejected value. The callback's own error is available via
// Cause/Unwrap for programmatic inspection (for example errors.Is); it is not
// rendered into Error() and therefore does not leak into default or audit
// text.
type TxValidationError struct {
	// Codec is the 1-based position of the codec that decoded the value
	// which the business validation rejected.
	Codec int

	// cause is the error returned by the validation callback. It is kept
	// out of the sanitized Error() text.
	cause error
}

// Error implements error with a sanitized, fixed-format message.
func (e *TxValidationError) Error() string {
	return fmt.Sprintf(
		"securecookie: transactional decode failed: codec #%d decoded successfully but business validation rejected the staging value; no further codec was attempted",
		e.Codec,
	)
}

// IsUsage returns false: the cookie was authenticated and decoded; the
// rejection came from the business check.
func (e *TxValidationError) IsUsage() bool { return false }

// IsDecode returns true so that existing error handling that treats decode
// failures as "reject the request" also handles business rejections. Use
// errors.As to *TxValidationError for the distinct business-rejection
// state.
func (e *TxValidationError) IsDecode() bool { return true }

// IsInternal returns false.
func (e *TxValidationError) IsInternal() bool { return false }

// Cause returns the error returned by the validation callback. It is not
// rendered into Error() so the default/audit text stays sanitized.
func (e *TxValidationError) Cause() error { return e.cause }

// Unwrap exposes the validation callback error so that errors.Is and
// errors.As can match business sentinel errors.
func (e *TxValidationError) Unwrap() error { return e.cause }

// IsTxValidation marks the error as a business validation rejection.
// It is provided as a convenience for type-switch style checks; prefer
// errors.As(err, &validationErr) for reliable matching.
func (e *TxValidationError) IsTxValidation() bool { return true }

// TxValidateFunc is the optional business validation hook for
// DecodeMultiTransactional.
//
// The callback receives a pointer to the private zero-value staging object
// of type T that the current codec decoded into. It runs after the codec
// has succeeded but before the decoded value is published to the caller's
// target. Return nil to accept the value; return a non-nil error to reject
// it. A non-nil error stops the codec sequence and produces a
// *TxValidationError.
//
// Restrictions on the staging object:
//
//   - The callback must treat staging as read-only input for validation
//     (or only perform synchronous, in-place normalization that is part of
//     accepting the value). It must not retain the staging pointer, or any
//     map/slice/pointer reachable from it, for use after the callback
//     returns. After a successful validation the value is copied into the
//     caller's target with a plain assignment, so reference-typed fields
//     (maps, slices, pointers) are shared with the published target; a
//     retained staging alias would let later code mutate published state
//     behind the caller's back.
//   - The callback must be synchronous and must not panic to signal
//     rejection: a panic is not recovered by DecodeMultiTransactional and
//     propagates to the caller, and in that case nothing is published.
//     Return an error instead of panicking for ordinary validation failures.
type TxValidateFunc[T any] func(staging *T) error

var errTxNilTarget = cookieError{
	typ: usageError,
	msg: "transactional decode: target must be a non-nil pointer to the session value",
}

// DecodeMultiTransactional decodes a cookie value using a group of codecs in
// order, publishing the result to dst only after a codec and the optional
// business validation both succeed.
//
// This is the transactional counterpart of DecodeMulti for the gob-to-JSON
// migration window: the SecureCookie authentication, key handling, signing
// and codec ordering rules are unchanged, and every codec is a real Codec
// (typically *SecureCookie) performing the usual verify/decrypt/deserialize
// pipeline. What differs is isolation:
//
//   - For each codec attempt the function allocates a fresh zero-value
//     staging object of the same type as the target (T). The codec decodes
//     into that staging object, never directly into dst.
//   - If the codec returns an error, its partial writes are confined to the
//     discarded staging object; the next codec receives its own fresh zero
//     staging object and the sequence continues in order.
//   - If the codec succeeds and validate is non-nil, validate runs against
//     the staging object. Only when it returns nil is the staging value
//     assigned to *dst as a whole. The caller's target is therefore never
//     left with partial or rejected intermediate state.
//   - If a codec decodes successfully but validate returns an error, the
//     sequence stops immediately and the returned error is
//     *TxValidationError; later codecs are not invoked and no other
//     serializer gets to back the rejection.
//   - If every codec fails at the codec stage, the returned error is
//     *TxAllFailedError with sanitized per-codec classes
//     (TxClassConfig/TxClassDecode/TxClassInternal).
//
// dst must be a non-nil pointer to the session value that will receive the
// decoded structure, for example &session where session is a struct value
// (T is the struct type). A nil dst is detected before any codec is called
// and reported as a usage error. Pass nil for validate to skip the business
// check and publish immediately after a successful decode.
//
// The validation callback receives the staging *T and must obey the
// lifetime restrictions documented on TxValidateFunc. A panic from the
// callback is not recovered and propagates unchanged; the target is not
// published.
func DecodeMultiTransactional[T any](
	name string,
	value string,
	dst *T,
	validate TxValidateFunc[T],
	codecs ...Codec,
) error {
	if len(codecs) == 0 {
		return errNoCodecs
	}
	// Invalid targets are rejected before any codec is invoked.
	if dst == nil {
		return errTxNilTarget
	}

	failures := make([]TxCodecFailure, 0, len(codecs))
	for i, codec := range codecs {
		// Fresh zero-value staging object of the target type for every
		// attempt; a failed attempt's mutations die with this value.
		staging := new(T)
		if err := codec.Decode(name, value, staging); err != nil {
			failures = append(failures, TxCodecFailure{
				Codec: i + 1,
				Class: classifyTxCodecError(err),
			})
			continue
		}

		if validate != nil {
			// A normal return is required before publication; a panic
			// propagates without reaching the assignment below.
			if err := validate(staging); err != nil {
				return &TxValidationError{Codec: i + 1, cause: err}
			}
		}

		// Atomic-from-the-caller's-perspective wholesale replacement:
		// the target is touched exactly once, after every gate passed.
		*dst = *staging
		return nil
	}

	return &TxAllFailedError{Failures: failures}
}

// classifyTxCodecError maps a codec error to a sanitized TxClass using the
// library's Error taxonomy when available. Plain errors from custom codecs
// are treated as decode failures: a codec that returned an error did not
// produce a usable cookie value.
func classifyTxCodecError(err error) TxClass {
	var classified Error
	if errors.As(err, &classified) {
		switch {
		case classified.IsInternal():
			return TxClassInternal
		case classified.IsUsage():
			return TxClassConfig
		default:
			return TxClassDecode
		}
	}
	return TxClassDecode
}
