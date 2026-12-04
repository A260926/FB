package webauthn

import (
	"context"
	"errors"
)

// Sentinel errors returned by the atomic login flow. Implementations of [AtomicLoginStore] should return these values
// (or errors wrapping them, use [errors.Is]) so callers can distinguish a retryable concurrency conflict from other
// storage failures.
var (
	// ErrChallengeAlreadyConsumed indicates that the challenge referenced by an atomic login attempt was already
	// consumed by a previous successful commit. The challenge has not been consumed again and the caller must start a
	// new ceremony.
	ErrChallengeAlreadyConsumed = errors.New("the login challenge has already been consumed")

	// ErrCredentialVersionConflict indicates that the credential record changed between the read performed by
	// [AtomicLoginStore.GetCredentialForLogin] and the atomic commit in
	// [AtomicLoginStore.CommitAtomicLogin]. The challenge remains unconsumed and the request may be retried with a
	// fresh read rather than replaying the response.
	ErrCredentialVersionConflict = errors.New("the credential record changed since it was read")
)

// AtomicLoginResult is the outcome of a fully verified [WebAuthn.AtomicLogin] attempt. The returned [Credential] is an
// independent copy: mutating it never affects the record held by the [AtomicLoginStore].
type AtomicLoginResult struct {
	// UserID is the user handle the assertion was validated against.
	UserID []byte

	// CredentialID is the identifier of the credential that produced the assertion.
	CredentialID []byte

	// Credential is the new credential state that was committed atomically with the challenge consumption.
	Credential *Credential

	// CounterNotAdvanced reports a risk signal for synchronisable credentials
	// ([Credential.Flags.BackupEligible] is true): the verified response did not advance the signature counter. The
	// login still succeeds, but the Relying Party may want to incorporate this into its risk scoring. It is always
	// false for hardware credentials.
	CounterNotAdvanced bool
}

// AtomicLoginRead bundles the values an [AtomicLoginStore] loads for an [WebAuthn.AtomicLogin] attempt. All byte
// slices are copied by the store before being returned, so later commits cannot mutate them.
type AtomicLoginRead struct {
	// User is the user account that owns the credential.
	User User

	// Session is the session data stored when the login ceremony began.
	Session SessionData

	// Credential is the credential record identified by the assertion's credential ID.
	Credential Credential

	// Version is the opaque version of the credential record as stored. It is passed back unchanged to
	// [AtomicLoginStore.CommitAtomicLogin], which uses it to detect concurrent modifications.
	Version any
}

// AtomicLoginStore is the storage contract for the [WebAuthn.AtomicLogin] entry point. Implementations perform the
// challenge consumption, the optimistic concurrency check on the credential and the credential update as a single
// atomic commit: either every change is visible or none of them are.
//
// All implementations MUST be safe for concurrent use.
type AtomicLoginStore interface {
	// GetLoginData loads the user, session data and credential (together with its current version) needed to validate
	// an assertion. It returns [context.Canceled] or [context.DeadlineExceeded] when the context ends, and an
	// implementation specific error when any of the referenced records cannot be found. Returning an error must not
	// consume the challenge or modify the credential.
	GetLoginData(ctx context.Context, userID, challenge string, credentialID []byte) (read AtomicLoginRead, err error)

	// CommitAtomicLogin applies a verified assertion in a single atomic operation. It must only succeed when all of the
	// following hold:
	//
	//   - the challenge is still recorded as unconsumed, in which case it is marked consumed exactly once; and
	//   - the stored credential version still equals expectedVersion, in which case the credential is replaced by
	//     updatedCredential and its version advances.
	//
	// It must return an error wrapping [ErrChallengeAlreadyConsumed] when the challenge was already consumed, and an
	// error wrapping [ErrCredentialVersionConflict] when the credential version no longer matches. On any error the
	// challenge consumption and credential update must both be rolled back: a failed commit consumes nothing and
	// overwrites nothing.
	CommitAtomicLogin(ctx context.Context, challenge string, expectedVersion any, updatedCredential *Credential) error
}
