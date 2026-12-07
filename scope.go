package scs

import (
	"context"
	"crypto/sha256"
	"encoding/base64"
	"errors"
	"io"
	"strconv"
	"strings"
)

// SessionScope binds a request to an isolated session namespace and its own
// cookie configuration. It is intended to be resolved once per request (for
// example from a tenant identity established by a trusted router) and treated
// as an immutable snapshot for the lifetime of that request.
type SessionScope struct {
	// Namespace identifies the session scope (e.g. a tenant). It must not be
	// empty. The namespace participates in every session store identity, so
	// the same browser token in different namespaces never resolves to the
	// same stored session.
	Namespace string

	// Cookie contains the complete cookie configuration for this scope. When a
	// scope is in use its values are applied verbatim and are never merged with
	// the SessionManager.Cookie defaults.
	Cookie SessionCookie
}

var (
	// ErrScopeNamespaceRequired is returned when a SessionScope has an empty
	// Namespace.
	ErrScopeNamespaceRequired = errors.New("scs: session scope namespace must not be empty")

	// ErrScopeCookieNameRequired is returned when a scoped cookie has no Name.
	ErrScopeCookieNameRequired = errors.New("scs: session scope cookie name must not be empty")

	// ErrScopeCookieName is returned when a scoped cookie Name contains
	// whitespace, control characters or any of the characters disallowed by
	// RFC 6265.
	ErrScopeCookieName = errors.New("scs: session scope cookie name contains invalid characters")

	// ErrScopeCookiePath is returned when a scoped cookie Path does not start
	// with "/" or contains control characters or a semicolon.
	ErrScopeCookiePath = errors.New("scs: session scope cookie path must start with \"/\" and must not contain control characters or semicolons")

	// ErrScopeCookieDomain is returned when a scoped cookie Domain is neither
	// empty (host-only) nor a net/http-acceptable domain. URLs, ports and
	// semicolons are not accepted.
	ErrScopeCookieDomain = errors.New("scs: session scope cookie domain must be empty or a valid domain name without URL scheme or port")

	// ErrScopeConflict is returned when an attempt is made to bind a different
	// SessionScope (or a different cookie configuration) to a context which
	// already carries a binding for this manager.
	ErrScopeConflict = errors.New("scs: a different session scope is already bound to this context")

	// ErrScopedIterationUnsupported is returned by Iterate when the supplied
	// context carries a session scope. Iterating all sessions is only available
	// without a scope, and the store is never contacted when this error is
	// returned. Match it with errors.Is.
	ErrScopedIterationUnsupported = errors.New("scs: Iterate is not supported on a context that carries a session scope")
)

// scopeContextKey is the unexported context key under which a scope binding is
// stored.
type scopeContextKey struct{}

// scopeBinding is the immutable snapshot attached to a request context. The
// manager reference ensures bindings only ever affect the SessionManager that
// created them.
type scopeBinding struct {
	manager *SessionManager
	scope   SessionScope
}

// validateSessionScope checks that the scope can safely be used for both
// cookie handling and store keying.
func validateSessionScope(scope SessionScope) error {
	if scope.Namespace == "" {
		return ErrScopeNamespaceRequired
	}
	if err := validateScopeCookieName(scope.Cookie.Name); err != nil {
		return err
	}
	if err := validateScopeCookiePath(scope.Cookie.Path); err != nil {
		return err
	}
	if err := validateScopeCookieDomain(scope.Cookie.Domain); err != nil {
		return err
	}
	return nil
}

func validateScopeCookieName(name string) error {
	if name == "" {
		return ErrScopeCookieNameRequired
	}
	for _, r := range name {
		if r <= 0x20 || r == 0x7f {
			return ErrScopeCookieName
		}
		switch r {
		case ' ', ',', ';', '\\', '=', ':':
			return ErrScopeCookieName
		}
	}
	return nil
}

func validateScopeCookiePath(path string) error {
	if !strings.HasPrefix(path, "/") {
		return ErrScopeCookiePath
	}
	for i := 0; i < len(path); i++ {
		c := path[i]
		if c < 0x20 || c == 0x7f || c == ';' {
			return ErrScopeCookiePath
		}
	}
	return nil
}

// validScopeCookieDomain mirrors the domain acceptance rules of net/http: the
// empty value means host-only, otherwise a domain name (optionally prefixed
// with ".") or an IPv4 literal is accepted. Anything containing a scheme,
// slashes, a port, a semicolon or control characters is rejected.
func validScopeCookieDomain(domain string) bool {
	if domain == "" {
		return true
	}
	if len(domain) > 255 {
		return false
	}

	d := domain
	if d[0] == '.' {
		d = d[1:]
	}
	if d == "" {
		return false
	}

	last := byte('.')
	partlen := 0
	for i := 0; i < len(d); i++ {
		c := d[i]
		switch {
		case 'a' <= c && c <= 'z', 'A' <= c && c <= 'Z', '0' <= c && c <= '9', c == '-', c == '_':
			partlen++
		case c == '.':
			if last == '.' || last == '-' {
				return false
			}
			partlen = 0
		default:
			return false
		}
		last = c
	}

	return last != '-' && partlen <= 63
}

func validateScopeCookieDomain(domain string) error {
	if !validScopeCookieDomain(domain) {
		return ErrScopeCookieDomain
	}
	return nil
}

// WithSessionScope binds scope to ctx and returns the resulting context. The
// binding only affects this SessionManager; the parent context's cancellation,
// deadline and values are preserved.
//
// Binding the same scope again returns the context unchanged so it can be
// reused. Once a session has been loaded under a scope, attempting to bind a
// different scope (including one with different cookie configuration) returns
// ErrScopeConflict rather than silently reusing another tenant's session.
func (s *SessionManager) WithSessionScope(ctx context.Context, scope SessionScope) (context.Context, error) {
	if existing, ok := ctx.Value(scopeContextKey{}).(*scopeBinding); ok && existing.manager == s {
		if existing.scope == scope {
			return ctx, nil
		}
		return nil, ErrScopeConflict
	}

	if err := validateSessionScope(scope); err != nil {
		return nil, err
	}

	return context.WithValue(ctx, scopeContextKey{}, &scopeBinding{
		manager: s,
		scope:   scope,
	}), nil
}

// scopeFromContext returns the binding owned by this manager, if any.
func (s *SessionManager) scopeFromContext(ctx context.Context) (*scopeBinding, bool) {
	binding, ok := ctx.Value(scopeContextKey{}).(*scopeBinding)
	if !ok || binding.manager != s {
		return nil, false
	}
	return binding, true
}

// scopeStoreKey maps a namespace/token pair to the key handed to the
// underlying store. The encoding is length-prefixed, so no pair of
// (namespace, token) values can be concatenated into the same key. When token
// hashing is enabled, the same encoding is fed through SHA-256 so the raw
// token never appears in the store key.
func (s *SessionManager) scopeStoreKey(ctx context.Context, token string) string {
	binding, ok := s.scopeFromContext(ctx)
	if !ok {
		if s.HashTokenInStore {
			return hashToken(token)
		}
		return token
	}

	namespace := binding.scope.Namespace
	lengthPrefix := strconv.Itoa(len(namespace))

	if s.HashTokenInStore {
		h := sha256.New()
		io.WriteString(h, lengthPrefix)
		h.Write([]byte{':'})
		io.WriteString(h, namespace)
		h.Write([]byte{0x1f}) // unit separator, cannot be confused by the length prefix
		io.WriteString(h, token)
		return base64.RawURLEncoding.EncodeToString(h.Sum(nil))
	}

	var b strings.Builder
	b.WriteString(lengthPrefix)
	b.WriteByte(':')
	b.WriteString(namespace)
	b.WriteByte(0x1f)
	b.WriteString(token)
	return b.String()
}
