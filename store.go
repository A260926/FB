// Copyright 2012 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package sessions

import (
	"encoding/base32"
	"errors"
	"net/http"
	"os"
	"path/filepath"
	"sync"
	"time"

	"github.com/gorilla/securecookie"
)

const (
	// File name prefix for session files.
	sessionFilePrefix = "session_"
)

// Errors returned by the migration entry points.
var (
	// ErrMigrationUnsupported indicates that a session cannot be migrated
	// safely: its store MaxAge is not positive, it was not decoded by a codec
	// that can prove the original issuance time, or the codec cannot re-issue
	// it under the primary codec.
	ErrMigrationUnsupported = errors.New("sessions: session migration is not supported")

	// ErrMigrationExpired indicates that the session's absolute deadline has
	// already been reached. No usable credential is written in that case.
	ErrMigrationExpired = errors.New("sessions: session migration deadline has expired")
)

// sessionMigration records how a session was decoded and what is needed to
// re-issue it under the primary codec without extending its lifetime.
type sessionMigration struct {
	codec      securecookie.Codec
	codecIndex int
	// issued is the authenticated original issuance time reported by the
	// codec that successfully decoded the cookie.
	issued int64
	// deadline is an earlier absolute deadline carried as signed metadata by
	// a previous migration, or zero when there is none.
	deadline int64
}

// migratingStore is implemented by stores that support explicit credential
// migration.
type migratingStore interface {
	Migrate(r *http.Request, w http.ResponseWriter, session *Session) error
}

// Store is an interface for custom session stores.
//
// See CookieStore and FilesystemStore for examples.
type Store interface {
	// Get should return a cached session.
	Get(r *http.Request, name string) (*Session, error)

	// New should create and return a new session.
	//
	// Note that New should never return a nil session, even in the case of
	// an error if using the Registry infrastructure to cache the session.
	New(r *http.Request, name string) (*Session, error)

	// Save should persist session to the underlying store implementation.
	Save(r *http.Request, w http.ResponseWriter, s *Session) error
}

// CookieStore ----------------------------------------------------------------

// NewCookieStore returns a new CookieStore.
//
// Keys are defined in pairs to allow key rotation, but the common case is
// to set a single authentication key and optionally an encryption key.
//
// The first key in a pair is used for authentication and the second for
// encryption. The encryption key can be set to nil or omitted in the last
// pair, but the authentication key is required in all pairs.
//
// It is recommended to use an authentication key with 32 or 64 bytes.
// The encryption key, if set, must be either 16, 24, or 32 bytes to select
// AES-128, AES-192, or AES-256 modes.
func NewCookieStore(keyPairs ...[]byte) *CookieStore {
	cs := &CookieStore{
		Codecs: securecookie.CodecsFromPairs(keyPairs...),
		Options: &Options{
			Path:     "/",
			MaxAge:   86400 * 30,
			SameSite: http.SameSiteNoneMode,
			Secure:   true,
		},
	}

	cs.MaxAge(cs.Options.MaxAge)
	return cs
}

// CookieStore stores sessions using secure cookies.
type CookieStore struct {
	Codecs  []securecookie.Codec
	Options *Options // default configuration
}

// Get returns a session for the given name after adding it to the registry.
//
// It returns a new session if the sessions doesn't exist. Access IsNew on
// the session to check if it is an existing session or a new one.
//
// It returns a new session and an error if the session exists but could
// not be decoded.
func (s *CookieStore) Get(r *http.Request, name string) (*Session, error) {
	return GetRegistry(r).Get(s, name)
}

// New returns a session for the given name without adding it to the registry.
//
// The difference between New() and Get() is that calling New() twice will
// decode the session data twice, while Get() registers and reuses the same
// decoded session after the first call.
func (s *CookieStore) New(r *http.Request, name string) (*Session, error) {
	session := NewSession(s, name)
	opts := *s.Options
	session.Options = &opts
	session.IsNew = true
	var err error
	if c, errCookie := r.Cookie(name); errCookie == nil {
		err = s.decodeCookie(session, name, c.Value)
		if err == nil {
			session.IsNew = false
		}
	}
	return session, err
}

// decodeCookie decodes c.Value into session.Values and records the migration
// context: which codec succeeded and the authenticated issuance time it
// reported. It never guesses a timestamp for codecs that cannot provide one.
func (s *CookieStore) decodeCookie(session *Session, name, value string) error {
	if len(s.Codecs) == 0 {
		// Preserve the historical error from DecodeMulti.
		return securecookie.DecodeMulti(name, value, &session.Values)
	}
	var errMulti securecookie.MultiError
	for i, codec := range s.Codecs {
		m := sessionMigration{codec: codec, codecIndex: i}
		var err error
		if sc, ok := codec.(*securecookie.SecureCookie); ok {
			// DecodeWithMetadata verifies the signature, decrypts, enforces
			// both the codec MaxAge and any signed deadline, and returns the
			// original issuance time from the successfully authenticated
			// decode.
			m.issued, m.deadline, _, err = sc.DecodeWithMetadata(name, value, &session.Values)
		} else {
			err = codec.Decode(name, value, &session.Values)
		}
		if err != nil {
			errMulti = append(errMulti, err)
			continue
		}
		session.migration = &m
		return nil
	}
	return errMulti
}

// Save adds a single session to the response.
func (s *CookieStore) Save(r *http.Request, w http.ResponseWriter,
	session *Session) error {
	encoded, err := securecookie.EncodeMulti(session.Name(), session.Values,
		s.Codecs...)
	if err != nil {
		return err
	}
	http.SetCookie(w, NewCookie(session.Name(), encoded, session.Options))
	return nil
}

// Migrate re-issues a single session under the primary codec, preserving the
// original issuance time of the credential that was read. It is explicitly
// enabled per call and is independent of Save: it never renews the session,
// never changes Values, Options, IsNew or flashes, and produces no Set-Cookie
// for sessions that already use the primary codec.
//
// Call it from the handler after reading the session normally with Get, and
// before writing the response. Migration is per request and opt-in; nothing is
// migrated unless this (or Registry.Migrate / sessions.Migrate) is called.
//
//	session, err := store.Get(r, "session-name")
//	if err != nil { /* handle */ }
//	// ... read session.Values, use flashes ...
//	if err := store.Migrate(r, w, session); err != nil {
//	    // A failed migration writes no cookie; other response state is intact.
//	}
//
// Only sessions that were successfully decoded by a backend codec are eligible.
// The new credential is written with the primary codec only (Codecs[0]); if
// that codec fails, an error is returned and no cookie is written.
//
// The absolute deadline of the new credential is the earliest of:
//
//   - the session's previously recorded signed deadline, when one exists;
//   - the issuance time plus the effective MaxAge, where the effective MaxAge
//     is the store's positive MaxAge capped by the decoding codec's own shorter
//     positive MaxAge.
//
// The deadline is also recorded as signed metadata inside the credential, so a
// later decode by a codec with a longer MaxAge still expires at that absolute
// time. Repeated migrations across successive key rotations therefore never
// extend the original lifetime.
//
// If the deadline has already been reached, ErrMigrationExpired is returned and
// no cookie is written. Stores whose MaxAge is not positive, or that cannot
// provide a trustworthy issuance time (including arbitrary third-party codecs),
// return ErrMigrationUnsupported. Sessions that are new or already use the
// primary codec are left untouched and report a nil error. A session is
// migrated at most once per request; a repeated call returns the first outcome
// without writing another cookie.
//
// Migrate only writes the session cookie. It preserves any other response
// headers and any cookie under a different name.
func (s *CookieStore) Migrate(r *http.Request, w http.ResponseWriter, session *Session) error {
	if session == nil {
		return ErrMigrationUnsupported
	}
	if session.store != nil {
		if cs, ok := session.store.(*CookieStore); !ok || cs != s {
			// The session belongs to another store; use that store's entry
			// point if it has one.
			if m, ok := session.store.(migratingStore); ok {
				return m.Migrate(r, w, session)
			}
			return ErrMigrationUnsupported
		}
	}
	policy := storeMigrationPolicy{
		codecs:   s.Codecs,
		storeMax: s.Options.MaxAge,
	}
	_, err := migrateSession(r, w, session, policy)
	return err
}

// storeMigrationPolicy is the store-level input to migrateSession.
type storeMigrationPolicy struct {
	codecs []securecookie.Codec
	// storeMax is the store's configured MaxAge. Migration requires it to be
	// positive.
	storeMax int
}

// migrateSession performs the migration for one session and reports whether a
// Set-Cookie was written.
func migrateSession(r *http.Request, w http.ResponseWriter, session *Session, policy storeMigrationPolicy) (bool, error) {
	// A session handled earlier in this request must not write its cookie
	// again, even if the entry point is called repeatedly.
	if session.migrated {
		return false, session.migratedErr
	}

	m := session.migration
	// A session that is new, carries no decoded credential, or was already
	// signed with the primary codec is not migrated. These decisions are
	// idempotent and do not record an error.
	if session.IsNew || m == nil {
		return false, nil
	}
	// Already using the primary codec: keep the existing cookie untouched.
	if m.codecIndex == 0 {
		return false, nil
	}
	sc, ok := m.codec.(*securecookie.SecureCookie)
	if !ok {
		// Arbitrary third-party codecs cannot provide a trustworthy issuance
		// time; refuse rather than guess.
		session.migrated, session.migratedErr = true, ErrMigrationUnsupported
		return false, ErrMigrationUnsupported
	}
	if policy.storeMax <= 0 {
		// Without a positive lifetime there is no defensible deadline.
		session.migrated, session.migratedErr = true, ErrMigrationUnsupported
		return false, ErrMigrationUnsupported
	}
	if len(policy.codecs) == 0 {
		session.migrated, session.migratedErr = true, ErrMigrationUnsupported
		return false, ErrMigrationUnsupported
	}
	primary, ok := policy.codecs[0].(*securecookie.SecureCookie)
	if !ok {
		// A third-party primary cannot receive signed metadata and cannot be
		// used to re-issue a credential safely.
		session.migrated, session.migratedErr = true, ErrMigrationUnsupported
		return false, ErrMigrationUnsupported
	}
	// The effective lifetime is the store's positive MaxAge, capped by the
	// decoding codec's own positive MaxAge. A shorter old codec limit wins.
	age := int64(policy.storeMax)
	if codecAge := sc.MaxAgeSeconds(); codecAge > 0 && codecAge < age {
		age = codecAge
	}
	now := sc.Now()
	if now-m.issued >= age {
		session.migrated, session.migratedErr = true, ErrMigrationExpired
		return false, ErrMigrationExpired
	}
	deadline := m.issued + age
	// A signed deadline recorded by an earlier migration is never moved
	// forward, even if the current configuration would allow a longer life.
	if m.deadline > 0 && m.deadline < deadline {
		deadline = m.deadline
	}
	if m.deadline > 0 && now >= m.deadline {
		session.migrated, session.migratedErr = true, ErrMigrationExpired
		return false, ErrMigrationExpired
	}
	encoded, err := primary.EncodeWithMetadata(session.Name(), session.Values, m.issued, deadline)
	if err != nil {
		// Fail closed: if the primary codec cannot issue the credential, do
		// not fall back to any other codec and do not write a cookie.
		// The attempt is marked as handled so a repeat call is a no-op.
		session.migrated, session.migratedErr = true, err
		return false, err
	}
	// Record the deadline carried in the newly issued credential so a later
	// migration round—even within this same request—cannot move it forward.
	if m.deadline == 0 || deadline < m.deadline {
		m.deadline = deadline
	}
	session.migrated = true
	opts := *session.Options
	opts.MaxAge = int(deadline - now)
	http.SetCookie(w, migrationCookie(session.Name(), encoded, &opts, deadline, now))
	return true, nil
}

// migrationCookie builds the migrated Set-Cookie. The browser expiration is
// the absolute deadline computed from the preserved issuance time, and
// Max-Age is the remaining whole seconds from now.
func migrationCookie(name, value string, options *Options, deadline, now int64) *http.Cookie {
	cookie := newCookieFromOptions(name, value, options)
	cookie.Expires = time.Unix(deadline, 0).UTC()
	cookie.MaxAge = int(deadline - now)
	return cookie
}

// MaxAge sets the maximum age for the store and the underlying cookie
// implementation. Individual sessions can be deleted by setting Options.MaxAge
// = -1 for that session.
func (s *CookieStore) MaxAge(age int) {
	s.Options.MaxAge = age

	// Set the maxAge for each securecookie instance.
	for _, codec := range s.Codecs {
		if sc, ok := codec.(*securecookie.SecureCookie); ok {
			sc.MaxAge(age)
		}
	}
}

// FilesystemStore ------------------------------------------------------------

var fileMutex sync.RWMutex

// NewFilesystemStore returns a new FilesystemStore.
//
// The path argument is the directory where sessions will be saved. If empty
// it will use os.TempDir().
//
// See NewCookieStore() for a description of the other parameters.
func NewFilesystemStore(path string, keyPairs ...[]byte) *FilesystemStore {
	if path == "" {
		path = os.TempDir()
	}
	fs := &FilesystemStore{
		Codecs: securecookie.CodecsFromPairs(keyPairs...),
		Options: &Options{
			Path:   "/",
			MaxAge: 86400 * 30,
		},
		path: path,
	}

	fs.MaxAge(fs.Options.MaxAge)
	return fs
}

// FilesystemStore stores sessions in the filesystem.
//
// It also serves as a reference for custom stores.
//
// This store is still experimental and not well tested. Feedback is welcome.
type FilesystemStore struct {
	Codecs  []securecookie.Codec
	Options *Options // default configuration
	path    string
}

// MaxLength restricts the maximum length of new sessions to l.
// If l is 0 there is no limit to the size of a session, use with caution.
// The default for a new FilesystemStore is 4096.
func (s *FilesystemStore) MaxLength(l int) {
	for _, c := range s.Codecs {
		if codec, ok := c.(*securecookie.SecureCookie); ok {
			codec.MaxLength(l)
		}
	}
}

// Get returns a session for the given name after adding it to the registry.
//
// See CookieStore.Get().
func (s *FilesystemStore) Get(r *http.Request, name string) (*Session, error) {
	return GetRegistry(r).Get(s, name)
}

// New returns a session for the given name without adding it to the registry.
//
// See CookieStore.New().
func (s *FilesystemStore) New(r *http.Request, name string) (*Session, error) {
	session := NewSession(s, name)
	opts := *s.Options
	session.Options = &opts
	session.IsNew = true
	var err error
	if c, errCookie := r.Cookie(name); errCookie == nil {
		err = securecookie.DecodeMulti(name, c.Value, &session.ID, s.Codecs...)
		if err == nil {
			err = s.load(session)
			if err == nil {
				session.IsNew = false
			}
		}
	}
	return session, err
}

var base32RawStdEncoding = base32.StdEncoding.WithPadding(base32.NoPadding)

// Save adds a single session to the response.
//
// If the Options.MaxAge of the session is <= 0 then the session file will be
// deleted from the store path. With this process it enforces the properly
// session cookie handling so no need to trust in the cookie management in the
// web browser.
func (s *FilesystemStore) Save(r *http.Request, w http.ResponseWriter,
	session *Session) error {
	// Delete if max-age is <= 0
	if session.Options.MaxAge <= 0 {
		if err := s.erase(session); err != nil && !os.IsNotExist(err) {
			return err
		}
		http.SetCookie(w, NewCookie(session.Name(), "", session.Options))
		return nil
	}

	if session.ID == "" {
		// Because the ID is used in the filename, encode it to
		// use alphanumeric characters only.
		session.ID = base32RawStdEncoding.EncodeToString(
			securecookie.GenerateRandomKey(32))
	}
	if err := s.save(session); err != nil {
		return err
	}
	encoded, err := securecookie.EncodeMulti(session.Name(), session.ID,
		s.Codecs...)
	if err != nil {
		return err
	}
	http.SetCookie(w, NewCookie(session.Name(), encoded, session.Options))
	return nil
}

// MaxAge sets the maximum age for the store and the underlying cookie
// implementation. Individual sessions can be deleted by setting Options.MaxAge
// = -1 for that session.
func (s *FilesystemStore) MaxAge(age int) {
	s.Options.MaxAge = age

	// Set the maxAge for each securecookie instance.
	for _, codec := range s.Codecs {
		if sc, ok := codec.(*securecookie.SecureCookie); ok {
			sc.MaxAge(age)
		}
	}
}

// save writes encoded session.Values to a file.
func (s *FilesystemStore) save(session *Session) error {
	encoded, err := securecookie.EncodeMulti(session.Name(), session.Values,
		s.Codecs...)
	if err != nil {
		return err
	}
	filename := filepath.Join(s.path, sessionFilePrefix+filepath.Base(session.ID))
	fileMutex.Lock()
	defer fileMutex.Unlock()
	return os.WriteFile(filename, []byte(encoded), 0600)
}

// load reads a file and decodes its content into session.Values.
func (s *FilesystemStore) load(session *Session) error {
	filename := filepath.Join(s.path, sessionFilePrefix+filepath.Base(session.ID))
	fileMutex.RLock()
	defer fileMutex.RUnlock()
	fdata, err := os.ReadFile(filepath.Clean(filename))
	if err != nil {
		return err
	}
	if err = securecookie.DecodeMulti(session.Name(), string(fdata),
		&session.Values, s.Codecs...); err != nil {
		return err
	}
	return nil
}

// delete session file
func (s *FilesystemStore) erase(session *Session) error {
	filename := filepath.Join(s.path, sessionFilePrefix+filepath.Base(session.ID))

	fileMutex.RLock()
	defer fileMutex.RUnlock()

	err := os.Remove(filename)
	return err
}
