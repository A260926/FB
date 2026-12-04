package webauthn

import (
	"bytes"
	"context"
	"time"

	"github.com/go-webauthn/webauthn/protocol"
)

// AtomicLogin validates an assertion and, only when every validation step succeeds, consumes the challenge and stores
// the new credential state in a single atomic commit via [AtomicLoginStore]. Unlike [WebAuthn.FinishLogin] and
// [WebAuthn.ValidateLogin], this entry point guarantees that:
//
//   - a challenge can be completed successfully at most once: concurrent attempts completing the same challenge race
//     in the store and exactly one of them commits, the losers receive an error wrapping
//     [ErrChallengeAlreadyConsumed] without re-running the storage write;
//   - the credential record is updated only when its version is still the one that was read, otherwise the caller
//     receives an error wrapping [ErrCredentialVersionConflict] and may retry the whole attempt with a fresh read;
//   - signature failures, user mismatches and storage failures never consume the challenge and never modify the
//     credential.
//
// The challenge value, origin, RP ID, user ownership and signature are verified with the same logic as
// [WebAuthn.ValidateLogin]. The counter policy of the legacy entry points is intentionally left untouched; see
// [AtomicLoginResult.CounterNotAdvanced] for the policy applied here.
func (webauthn *WebAuthn) AtomicLogin(ctx context.Context, store AtomicLoginStore, userID, challenge string, parsedResponse *protocol.ParsedCredentialAssertionData) (result *AtomicLoginResult, err error) {
	if store == nil {
		return nil, protocol.ErrBadRequest.WithDetails("An AtomicLoginStore must be provided to perform an atomic login")
	}

	if parsedResponse == nil {
		return nil, protocol.ErrBadRequest.WithDetails("No parsed assertion response given")
	}

	if len(userID) == 0 {
		return nil, protocol.ErrBadRequest.WithDetails("A user ID must be provided to perform an atomic login")
	}

	if len(challenge) == 0 {
		return nil, protocol.ErrBadRequest.WithDetails("A challenge must be provided to perform an atomic login")
	}

	if len(parsedResponse.RawID) == 0 {
		return nil, protocol.ErrBadRequest.WithDetails("The assertion response does not identify a credential")
	}

	// Read the user, session and credential version from the store in one place so the commit can compare against an
	// immutable snapshot.
	read, err := store.GetLoginData(ctx, userID, challenge, parsedResponse.RawID)
	if err != nil {
		return nil, err
	}

	if read.User == nil {
		return nil, protocol.ErrBadRequest.WithDetails("The store did not return a user for the atomic login")
	}

	// User ownership: the user stored for the ceremony must be the user requested and must own the session.
	if string(read.User.WebAuthnID()) != userID {
		return nil, protocol.ErrBadRequest.WithDetails("ID mismatch for the requested User and stored User")
	}

	if !bytes.Equal(read.User.WebAuthnID(), read.Session.UserID) {
		return nil, protocol.ErrBadRequest.WithDetails("ID mismatch for User and Session")
	}

	if !read.Session.Expires.IsZero() && read.Session.Expires.Before(time.Now()) {
		return nil, protocol.ErrBadRequest.WithDetails("Session has Expired")
	}

	// Re-run the full assertion validation (allow list ownership, user handle, challenge value, origin/RP ID checks
	// and the cryptographic signature) against the snapshot. Nothing is persisted before this succeeds. The
	// credential returned here uses the legacy counter policy and is discarded; the atomic counter rules below are
	// applied to an independent copy.
	if _, err = webauthn.validateLogin(read.User, read.Session, parsedResponse); err != nil {
		return nil, err
	}

	// Rebuild the updated record from the stored snapshot so the commit never depends on caller-owned memory.
	stored := cloneCredential(&read.Credential)

	authData := parsedResponse.Response.AuthenticatorData
	newCounter := authData.Counter
	storedCounter := stored.Authenticator.SignCount

	// BackupEligible is an immutable property of the credential: validateLogin already rejects a change, but enforce it
	// again here so the atomic policy cannot be bypassed by a future refactor.
	if stored.Flags.BackupEligible != authData.Flags.HasBackupEligible() {
		return nil, protocol.ErrBadRequest.WithDetails("Backup Eligible flag inconsistency detected during login validation")
	}

	// The invalid combination BE=0 and BS=1 is rejected by validateLogin as well.
	if !authData.Flags.HasBackupEligible() && authData.Flags.HasBackupState() {
		return nil, protocol.ErrBadRequest.WithDetails("Backup State Flag is true but Backup Eligible flag is false which is invalid")
	}

	counterNotAdvanced := false

	switch {
	case stored.Flags.BackupEligible:
		// Synchronisable credentials may legitimately keep the same counter across devices. A non-advancing counter is
		// therefore only a risk signal; the persisted counter takes the larger of the stored and verified values so it
		// can never move backwards.
		counterNotAdvanced = newCounter <= storedCounter

		if newCounter > storedCounter {
			stored.Authenticator.SignCount = newCounter
		}
	default:
		// Hardware credentials: the counter must strictly advance, except that an all-zero authenticator may keep its
		// zero counter. A non-zero stored counter must never return to zero.
		if storedCounter == 0 && newCounter == 0 {
			break
		}

		if newCounter <= storedCounter {
			return nil, protocol.ErrBadRequest.WithDetails("The assertion signature counter did not advance as required").WithInfo(
				"Stored counter must be strictly less than the counter in the assertion")
		}

		stored.Authenticator.SignCount = newCounter
	}

	// BackupState may change with a verified response; the other flags follow the authenticator data as well.
	stored.Flags.UserPresent = authData.Flags.HasUserPresent()
	stored.Flags.UserVerified = authData.Flags.HasUserVerified()
	stored.Flags.BackupEligible = authData.Flags.HasBackupEligible()
	stored.Flags.BackupState = authData.Flags.HasBackupState()

	// Single atomic commit: the store only succeeds when the challenge is still unconsumed and the credential version
	// is unchanged. A failure here leaves both records untouched.
	if err = store.CommitAtomicLogin(ctx, challenge, read.Version, stored); err != nil {
		return nil, err
	}

	// Return an independent copy so callers cannot mutate the slice-backed state held by the store.
	result = &AtomicLoginResult{
		UserID:             append([]byte(nil), userID...),
		CredentialID:       append([]byte(nil), stored.ID...),
		Credential:         cloneCredential(stored),
		CounterNotAdvanced: counterNotAdvanced,
	}

	return result, nil
}

// cloneCredential returns a deep copy of credential so that slice fields never share backing arrays with the value
// stored by an [AtomicLoginStore] implementation.
func cloneCredential(credential *Credential) *Credential {
	if credential == nil {
		return nil
	}

	clone := *credential

	clone.ID = append([]byte(nil), credential.ID...)
	clone.PublicKey = append([]byte(nil), credential.PublicKey...)

	if credential.Transport != nil {
		clone.Transport = append([]protocol.AuthenticatorTransport(nil), credential.Transport...)
	}

	clone.Authenticator.AAGUID = append([]byte(nil), credential.Authenticator.AAGUID...)

	clone.Attestation.ClientDataJSON = append([]byte(nil), credential.Attestation.ClientDataJSON...)
	clone.Attestation.ClientDataHash = append([]byte(nil), credential.Attestation.ClientDataHash...)
	clone.Attestation.AuthenticatorData = append([]byte(nil), credential.Attestation.AuthenticatorData...)
	clone.Attestation.Object = append([]byte(nil), credential.Attestation.Object...)

	return &clone
}
