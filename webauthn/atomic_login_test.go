package webauthn

import (
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/sha256"
	"encoding/asn1"
	"encoding/base64"
	"encoding/binary"
	"encoding/json"
	"errors"
	"math/big"
	"sync"
	"testing"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"

	"github.com/go-webauthn/webauthn/protocol"
	"github.com/go-webauthn/webauthn/protocol/webauthncbor"
)

const (
	testAtomicRPID   = "example.com"
	testAtomicOrigin = "https://example.com"
)

// ecdsaSignature is the ASN.1 structure expected by the ES256 verification path.
type ecdsaSignature struct {
	R, S *big.Int
}

// testAuthenticator is a software authenticator that holds a real P-256 key and produces correctly signed
// assertions. It never touches a real authenticator or a network service.
type testAuthenticator struct {
	key            *ecdsa.PrivateKey
	credentialID   []byte
	backupEligible bool
}

func newTestAuthenticator(t *testing.T, backupEligible bool) *testAuthenticator {
	t.Helper()

	key, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	require.NoError(t, err)

	credentialID := make([]byte, 32)
	_, err = rand.Read(credentialID)
	require.NoError(t, err)

	return &testAuthenticator{key: key, credentialID: credentialID, backupEligible: backupEligible}
}

func (a *testAuthenticator) cosePublicKey(t *testing.T) []byte {
	t.Helper()

	pub := a.key.PublicKey

	coseKey := map[int64]any{
		1:  int64(2),  // kty: EC2.
		3:  int64(-7), // alg: ES256.
		-1: int64(1),  // crv: P-256.
		-2: pub.X.FillBytes(make([]byte, 32)),
		-3: pub.Y.FillBytes(make([]byte, 32)),
	}

	raw, err := webauthncbor.Marshal(coseKey)
	require.NoError(t, err)

	return raw
}

func (a *testAuthenticator) credential(t *testing.T, counter uint32, backupState bool) Credential {
	t.Helper()

	return Credential{
		ID:              append([]byte(nil), a.credentialID...),
		PublicKey:       a.cosePublicKey(t),
		AttestationType: "none",
		Transport:       []protocol.AuthenticatorTransport{protocol.USB},
		Flags: CredentialFlags{
			UserPresent:    true,
			BackupEligible: a.backupEligible,
			BackupState:    backupState,
		},
		Authenticator: Authenticator{
			AAGUID:    make([]byte, 16),
			SignCount: counter,
		},
	}
}

type assertionParams struct {
	challenge        string
	userID           []byte
	counter          uint32
	backupEligible   bool
	backupState      bool
	corruptSignature bool
}

// assertion builds a complete CredentialAssertionResponse with a valid ES256 signature over authData || clientDataHash
// and parses it through the same entry point a real handler would use.
func (a *testAuthenticator) assertion(t *testing.T, params assertionParams) *protocol.ParsedCredentialAssertionData {
	t.Helper()

	rpIDHash := sha256.Sum256([]byte(testAtomicRPID))

	flags := byte(protocol.FlagUserPresent)

	if params.backupEligible {
		flags |= byte(protocol.FlagBackupEligible)
	}

	if params.backupState {
		flags |= byte(protocol.FlagBackupState)
	}

	authData := make([]byte, 37)
	copy(authData[:32], rpIDHash[:])
	authData[32] = flags
	binary.BigEndian.PutUint32(authData[33:37], params.counter)

	clientDataJSON, err := json.Marshal(map[string]string{
		"type":      string(protocol.AssertCeremony),
		"challenge": params.challenge,
		"origin":    testAtomicOrigin,
	})
	require.NoError(t, err)

	clientDataHash := sha256.Sum256(clientDataJSON)

	signatureInput := make([]byte, 0, len(authData)+len(clientDataHash))
	signatureInput = append(signatureInput, authData...)
	signatureInput = append(signatureInput, clientDataHash[:]...)

	signatureHash := sha256.Sum256(signatureInput)

	r, s, err := ecdsa.Sign(rand.Reader, a.key, signatureHash[:])
	require.NoError(t, err)

	signature, err := asn1.Marshal(ecdsaSignature{R: r, S: s})
	require.NoError(t, err)

	if params.corruptSignature {
		signature[len(signature)-1] ^= 0xff
	}

	body, err := json.Marshal(map[string]any{
		"id":    base64.RawURLEncoding.EncodeToString(a.credentialID),
		"type":  string(protocol.PublicKeyCredentialType),
		"rawId": base64.RawURLEncoding.EncodeToString(a.credentialID),
		"response": map[string]string{
			"clientDataJSON":    base64.RawURLEncoding.EncodeToString(clientDataJSON),
			"authenticatorData": base64.RawURLEncoding.EncodeToString(authData),
			"signature":         base64.RawURLEncoding.EncodeToString(signature),
			"userHandle":        base64.RawURLEncoding.EncodeToString(params.userID),
		},
	})
	require.NoError(t, err)

	parsed, err := protocol.ParseCredentialRequestResponseBytes(body)
	require.NoError(t, err)

	return parsed
}

type atomicFixture struct {
	webAuthn *WebAuthn
	store    *MemoryAtomicLoginStore
	user     *defaultUser
	auth     *testAuthenticator
	userID   []byte
}

func newAtomicFixture(t *testing.T, backupEligible bool, storedCounter uint32) *atomicFixture {
	t.Helper()

	webAuthn, err := New(&Config{
		RPID:          testAtomicRPID,
		RPDisplayName: "Atomic Login Test",
		RPOrigins:     []string{testAtomicOrigin},
	})
	require.NoError(t, err)

	userID := []byte("atomic-login-user-1234")
	auth := newTestAuthenticator(t, backupEligible)
	credential := auth.credential(t, storedCounter, false)

	user := &defaultUser{
		id:          append([]byte(nil), userID...),
		credentials: []Credential{credential},
	}

	store := NewMemoryAtomicLoginStore()
	store.PutUser(user)
	store.PutCredential(credential, 0)

	return &atomicFixture{
		webAuthn: webAuthn,
		store:    store,
		user:     user,
		auth:     auth,
		userID:   userID,
	}
}

func (f *atomicFixture) putSession(t *testing.T, challenge string) SessionData {
	t.Helper()

	session := SessionData{
		Challenge:            challenge,
		RelyingPartyID:       testAtomicRPID,
		UserID:               append([]byte(nil), f.userID...),
		AllowedCredentialIDs: [][]byte{append([]byte(nil), f.auth.credentialID...)},
		UserVerification:     protocol.VerificationDiscouraged,
	}

	f.store.PutSession(session)

	return session
}

func newAtomicChallenge(t *testing.T) string {
	t.Helper()

	raw := make([]byte, 32)
	_, err := rand.Read(raw)
	require.NoError(t, err)

	return base64.RawURLEncoding.EncodeToString(raw)
}

// requireAssertionSignatureError asserts that err is the assertion signature protocol error. WithDetails returns a
// copy of the sentinel, so the error type is checked via errors.As rather than identity.
func requireAssertionSignatureError(t *testing.T, err error) {
	t.Helper()

	var protoErr *protocol.Error
	require.True(t, errors.As(err, &protoErr), "expected a protocol error, got %v", err)
	assert.Equal(t, protocol.ErrAssertionSignature.Type, protoErr.Type)
}

// gate is a two-phase barrier: a store hook closes reached when it fires and blocks on proceed until the test releases
// it. All interleavings in these tests are driven by these channels; no timed sleeps are used.
type gate struct {
	reached chan struct{}
	proceed chan struct{}
	once    sync.Once
}

func newGate() *gate {
	return &gate{
		reached: make(chan struct{}),
		proceed: make(chan struct{}),
	}
}

func (g *gate) wait() <-chan struct{} {
	g.once.Do(func() {
		close(g.reached)
	})

	return g.proceed
}

func (g *gate) release() {
	close(g.proceed)
}

func TestAtomicLoginSuccess(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challenge := newAtomicChallenge(t)
	f.putSession(t, challenge)

	parsed := f.auth.assertion(t, assertionParams{
		challenge:      challenge,
		userID:         f.userID,
		counter:        2,
		backupEligible: false,
	})

	result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	require.NoError(t, err)
	require.NotNil(t, result)

	assert.Equal(t, f.userID, result.UserID)
	assert.Equal(t, f.auth.credentialID, result.CredentialID)
	assert.Equal(t, uint32(2), result.Credential.Authenticator.SignCount)
	assert.False(t, result.CounterNotAdvanced)
	assert.False(t, result.Credential.Flags.BackupEligible)
	assert.True(t, result.Credential.Flags.UserPresent)

	assert.True(t, f.store.IsChallengeConsumed(challenge))

	stored, version, ok := f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint64(1), version)
	assert.Equal(t, uint32(2), stored.Authenticator.SignCount)
	assert.Equal(t, 1, f.store.CommitCalls())
}

func TestAtomicLoginBadSignature(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challenge := newAtomicChallenge(t)
	f.putSession(t, challenge)

	parsed := f.auth.assertion(t, assertionParams{
		challenge:        challenge,
		userID:           f.userID,
		counter:          2,
		backupEligible:   false,
		corruptSignature: true,
	})

	result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	require.Error(t, err)
	assert.Nil(t, result)
	requireAssertionSignatureError(t, err)

	// A failed signature must not consume the challenge and must not reach the commit path at all.
	assert.False(t, f.store.IsChallengeConsumed(challenge))
	assert.Equal(t, 0, f.store.CommitCalls())

	stored, version, ok := f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint64(0), version)
	assert.Equal(t, uint32(1), stored.Authenticator.SignCount)

	// The unconsumed challenge still completes a full, successful login when retried with a valid assertion.
	retry := f.auth.assertion(t, assertionParams{
		challenge:      challenge,
		userID:         f.userID,
		counter:        2,
		backupEligible: false,
	})

	result, err = f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, retry)
	require.NoError(t, err)
	require.NotNil(t, result)
	assert.True(t, f.store.IsChallengeConsumed(challenge))
	assert.Equal(t, 2, f.store.GetLoginDataCalls())
}

func TestAtomicLoginUserMismatch(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challenge := newAtomicChallenge(t)
	session := f.putSession(t, challenge)

	// Rewrite the session so it belongs to another user; the stored user no longer owns it.
	session.UserID = []byte("some-other-user")
	f.store.PutSession(session)

	parsed := f.auth.assertion(t, assertionParams{
		challenge:      challenge,
		userID:         f.userID,
		counter:        2,
		backupEligible: false,
	})

	result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	require.Error(t, err)
	assert.Nil(t, result)

	assert.False(t, f.store.IsChallengeConsumed(challenge))
	assert.Equal(t, 0, f.store.CommitCalls())

	stored, _, ok := f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint32(1), stored.Authenticator.SignCount)
}

func TestAtomicLoginHardwareCounterPolicy(t *testing.T) {
	t.Run("ZeroCountersAllowed", func(t *testing.T) {
		f := newAtomicFixture(t, false, 0)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        0,
			backupEligible: false,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.NoError(t, err)
		assert.Equal(t, uint32(0), result.Credential.Authenticator.SignCount)
		assert.False(t, result.CounterNotAdvanced)
		assert.True(t, f.store.IsChallengeConsumed(challenge))
	})

	t.Run("StoredNonZeroReturningToZeroRejected", func(t *testing.T) {
		f := newAtomicFixture(t, false, 2)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        0,
			backupEligible: false,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.Error(t, err)
		assert.Nil(t, result)
		assert.False(t, f.store.IsChallengeConsumed(challenge))
		assert.Equal(t, 0, f.store.CommitCalls())

		stored, version, ok := f.store.StoredCredential(f.auth.credentialID)
		require.True(t, ok)
		assert.Equal(t, uint32(2), stored.Authenticator.SignCount)
		assert.Equal(t, uint64(0), version)
	})

	t.Run("NonAdvancingNonZeroCounterRejected", func(t *testing.T) {
		f := newAtomicFixture(t, false, 3)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        3,
			backupEligible: false,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.Error(t, err)
		assert.Nil(t, result)
		assert.False(t, f.store.IsChallengeConsumed(challenge))
		assert.Equal(t, 0, f.store.CommitCalls())
	})
}

func TestAtomicLoginSyncCredentialCounterPolicy(t *testing.T) {
	t.Run("EqualCounterIsRiskInfoAndKeepsStoredValue", func(t *testing.T) {
		f := newAtomicFixture(t, true, 5)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        5,
			backupEligible: true,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.NoError(t, err)
		assert.True(t, result.CounterNotAdvanced)
		assert.Equal(t, uint32(5), result.Credential.Authenticator.SignCount)

		stored, _, ok := f.store.StoredCredential(f.auth.credentialID)
		require.True(t, ok)
		assert.Equal(t, uint32(5), stored.Authenticator.SignCount)
	})

	t.Run("LowerCounterIsRiskInfoAndPersistsMaximum", func(t *testing.T) {
		f := newAtomicFixture(t, true, 5)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        3,
			backupEligible: true,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.NoError(t, err)
		assert.True(t, result.CounterNotAdvanced)
		assert.Equal(t, uint32(5), result.Credential.Authenticator.SignCount)
	})

	t.Run("HigherCounterPersistsNewValueWithoutRisk", func(t *testing.T) {
		f := newAtomicFixture(t, true, 5)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        8,
			backupEligible: true,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.NoError(t, err)
		assert.False(t, result.CounterNotAdvanced)
		assert.Equal(t, uint32(8), result.Credential.Authenticator.SignCount)
	})

	t.Run("BackupStateFollowsVerifiedResponse", func(t *testing.T) {
		f := newAtomicFixture(t, true, 5)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        6,
			backupEligible: true,
			backupState:    true,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.NoError(t, err)
		assert.True(t, result.Credential.Flags.BackupState)
		assert.True(t, result.Credential.Flags.BackupEligible)

		stored, _, ok := f.store.StoredCredential(f.auth.credentialID)
		require.True(t, ok)
		assert.True(t, stored.Flags.BackupState)
	})

	t.Run("BackupEligibleCannotChange", func(t *testing.T) {
		f := newAtomicFixture(t, true, 5)

		challenge := newAtomicChallenge(t)
		f.putSession(t, challenge)

		// A response that drops the BE flag must be rejected even though the signature itself is valid.
		parsed := f.auth.assertion(t, assertionParams{
			challenge:      challenge,
			userID:         f.userID,
			counter:        6,
			backupEligible: false,
		})

		result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
		require.Error(t, err)
		assert.Nil(t, result)
		assert.False(t, f.store.IsChallengeConsumed(challenge))
		assert.Equal(t, 0, f.store.CommitCalls())

		stored, _, ok := f.store.StoredCredential(f.auth.credentialID)
		require.True(t, ok)
		assert.True(t, stored.Flags.BackupEligible)
	})
}

func TestAtomicLoginChallengeDoubleSpend(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challenge := newAtomicChallenge(t)
	f.putSession(t, challenge)

	// Both requests carry the same valid assertion for the same challenge.
	parsed := f.auth.assertion(t, assertionParams{
		challenge:      challenge,
		userID:         f.userID,
		counter:        2,
		backupEligible: false,
	})

	readGate := newGate()
	commitGate := newGate()

	f.store.Barriers = &MemoryAtomicLoginBarriers{
		AfterRead: func(string) <-chan struct{} {
			return readGate.wait()
		},
		BeforeCommit: func(string) <-chan struct{} {
			return commitGate.wait()
		},
	}

	var (
		wg        sync.WaitGroup
		first     *AtomicLoginResult
		firstErr  error
		second    *AtomicLoginResult
		secondErr error
	)

	wg.Add(2)

	go func() {
		defer wg.Done()
		first, firstErr = f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	}()

	go func() {
		defer wg.Done()
		second, secondErr = f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	}()

	// Wait until both requests hold their own snapshots, then let them race into the commit critical section.
	<-readGate.reached
	readGate.release()

	// One request is now parked inside the commit holding the lock; the other is waiting on the same lock.
	<-commitGate.reached
	commitGate.release()

	wg.Wait()

	// Exactly one request succeeds.
	if firstErr != nil {
		first, second = second, first
		firstErr, secondErr = secondErr, firstErr
	}

	require.NoError(t, firstErr)
	require.NotNil(t, first)
	require.Error(t, secondErr)
	assert.Nil(t, second)
	assert.True(t, errors.Is(secondErr, ErrChallengeAlreadyConsumed))

	// The challenge was consumed exactly once and the credential advanced exactly once.
	assert.True(t, f.store.IsChallengeConsumed(challenge))
	assert.Equal(t, 2, f.store.GetLoginDataCalls())
	assert.Equal(t, 2, f.store.CommitCalls())

	stored, version, ok := f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint32(2), stored.Authenticator.SignCount)
	assert.Equal(t, uint64(1), version)
}

func TestAtomicLoginCredentialVersionConflict(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challengeOne := newAtomicChallenge(t)
	challengeTwo := newAtomicChallenge(t)
	f.putSession(t, challengeOne)
	f.putSession(t, challengeTwo)

	assertionOne := f.auth.assertion(t, assertionParams{
		challenge:      challengeOne,
		userID:         f.userID,
		counter:        2,
		backupEligible: false,
	})

	assertionTwo := f.auth.assertion(t, assertionParams{
		challenge:      challengeTwo,
		userID:         f.userID,
		counter:        3,
		backupEligible: false,
	})

	readGateTwo := newGate()

	f.store.Barriers = &MemoryAtomicLoginBarriers{
		AfterRead: func(challenge string) <-chan struct{} {
			if challenge == challengeTwo {
				return readGateTwo.wait()
			}

			return nil
		},
	}

	// Request B takes its snapshot (credential version 0) first and parks while still holding only its own snapshot;
	// the read barrier is waited on outside the store lock, so request A can run synchronously.
	var wg sync.WaitGroup

	var resultTwo *AtomicLoginResult
	var errTwo error

	wg.Add(1)

	go func() {
		defer wg.Done()
		resultTwo, errTwo = f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challengeTwo, assertionTwo)
	}()

	<-readGateTwo.reached

	// Request A completes end to end while B is parked, advancing the credential version from 0 to 1.
	resultOne, errOne := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challengeOne, assertionOne)
	require.NoError(t, errOne)
	require.NotNil(t, resultOne)

	// Releasing B lets it run the full validation against its stale snapshot; its commit must fail on the version
	// comparison without consuming its challenge or overwriting the newer record.
	readGateTwo.release()

	wg.Wait()

	require.Error(t, errTwo)
	assert.Nil(t, resultTwo)
	assert.True(t, errors.Is(errTwo, ErrCredentialVersionConflict))
	assert.False(t, f.store.IsChallengeConsumed(challengeTwo))

	stored, version, ok := f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint32(2), stored.Authenticator.SignCount)
	assert.Equal(t, uint64(1), version)

	// Retrying the unconsumed challenge re-runs the complete validation: a corrupted assertion is rejected before any
	// commit, leaving the challenge unconsumed.
	readsBeforeRetry := f.store.GetLoginDataCalls()

	corruptRetry := f.auth.assertion(t, assertionParams{
		challenge:        challengeTwo,
		userID:           f.userID,
		counter:          3,
		backupEligible:   false,
		corruptSignature: true,
	})

	corruptResult, corruptErr := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challengeTwo, corruptRetry)
	require.Error(t, corruptErr)
	assert.Nil(t, corruptResult)
	requireAssertionSignatureError(t, corruptErr)
	assert.False(t, f.store.IsChallengeConsumed(challengeTwo))
	assert.Greater(t, f.store.GetLoginDataCalls(), readsBeforeRetry)

	// The valid assertion then succeeds against the fresh version and consumes the preserved challenge.
	resultTwo, errTwo = f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challengeTwo, assertionTwo)
	require.NoError(t, errTwo)
	require.NotNil(t, resultTwo)
	assert.True(t, f.store.IsChallengeConsumed(challengeTwo))

	stored, version, ok = f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint32(3), stored.Authenticator.SignCount)
	assert.Equal(t, uint64(2), version)
}

func TestAtomicLoginCommitFailure(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challenge := newAtomicChallenge(t)
	f.putSession(t, challenge)

	parsed := f.auth.assertion(t, assertionParams{
		challenge:      challenge,
		userID:         f.userID,
		counter:        2,
		backupEligible: false,
	})

	storageErr := errors.New("simulated storage outage")

	var failOnce sync.Once

	f.store.FailCommit = func(string, any) error {
		var err error

		failOnce.Do(func() {
			err = storageErr
		})

		return err
	}

	result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	require.Error(t, err)
	assert.Nil(t, result)
	assert.ErrorIs(t, err, storageErr)

	// A failed commit consumes nothing and overwrites nothing.
	assert.False(t, f.store.IsChallengeConsumed(challenge))

	stored, version, ok := f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint32(1), stored.Authenticator.SignCount)
	assert.Equal(t, uint64(0), version)

	// Retrying the preserved challenge performs the full validation again: a damaged response fails verification.
	corruptRetry := f.auth.assertion(t, assertionParams{
		challenge:        challenge,
		userID:           f.userID,
		counter:          2,
		backupEligible:   false,
		corruptSignature: true,
	})

	corruptResult, corruptErr := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, corruptRetry)
	require.Error(t, corruptErr)
	assert.Nil(t, corruptResult)
	requireAssertionSignatureError(t, corruptErr)
	assert.False(t, f.store.IsChallengeConsumed(challenge))

	// The original valid assertion then commits once the storage failure has been cleared.
	result, err = f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	require.NoError(t, err)
	require.NotNil(t, result)
	assert.True(t, f.store.IsChallengeConsumed(challenge))

	stored, version, ok = f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, uint32(2), stored.Authenticator.SignCount)
	assert.Equal(t, uint64(1), version)
}

func TestAtomicLoginReturnedCredentialIsIndependent(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challenge := newAtomicChallenge(t)
	f.putSession(t, challenge)

	parsed := f.auth.assertion(t, assertionParams{
		challenge:      challenge,
		userID:         f.userID,
		counter:        2,
		backupEligible: false,
	})

	result, err := f.webAuthn.AtomicLogin(context.Background(), f.store, string(f.userID), challenge, parsed)
	require.NoError(t, err)

	// Mutate every slice-backed field of the returned credential; the stored record must remain untouched.
	result.Credential.ID[0] ^= 0xff
	result.Credential.PublicKey[0] ^= 0xff
	result.Credential.Transport = append(result.Credential.Transport, protocol.Internal)
	result.Credential.Authenticator.AAGUID[0] ^= 0xff
	result.Credential.Attestation.ClientDataJSON = append(result.Credential.Attestation.ClientDataJSON, 0x01)
	result.UserID[0] ^= 0xff
	result.CredentialID[0] ^= 0xff

	stored, _, ok := f.store.StoredCredential(f.auth.credentialID)
	require.True(t, ok)
	assert.Equal(t, f.auth.credentialID, stored.ID)
	assert.Equal(t, f.auth.cosePublicKey(t), stored.PublicKey)
	assert.Equal(t, []protocol.AuthenticatorTransport{protocol.USB}, stored.Transport)
	assert.Equal(t, make([]byte, 16), stored.Authenticator.AAGUID)
}

func TestAtomicLoginLegacyEntryPointCounterPolicyUnchanged(t *testing.T) {
	f := newAtomicFixture(t, false, 1)

	challenge := newAtomicChallenge(t)
	session := f.putSession(t, challenge)

	// Equal, non-zero counters: the legacy entry point keeps its clone-warning policy and does not reject the login.
	parsed := f.auth.assertion(t, assertionParams{
		challenge:      challenge,
		userID:         f.userID,
		counter:        1,
		backupEligible: false,
	})

	credential, err := f.webAuthn.ValidateLogin(f.user, session, parsed)
	require.NoError(t, err)
	require.NotNil(t, credential)
	assert.True(t, credential.Authenticator.CloneWarning)
	assert.Equal(t, uint32(1), credential.Authenticator.SignCount)

	// The legacy path never touches the atomic store.
	assert.False(t, f.store.IsChallengeConsumed(challenge))
	assert.Equal(t, 0, f.store.CommitCalls())
}
