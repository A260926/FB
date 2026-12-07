// Copyright 2016 Qiang Xue. All rights reserved.
// Use of this source code is governed by a MIT-style
// license that can be found in the LICENSE file.

package routing

import (
	"errors"
	"net"
	"strings"
)

const (
	hostExact = iota // the host scope matches a single exact domain name
	hostParam        // the host scope matches a domain with one parameterized leftmost label
)

// hostScope stores the routes sharing the same host condition.
// The zero-condition default group is also represented by a hostScope.
type hostScope struct {
	kind   int
	host   string // exact normalized domain name for hostExact scopes
	suffix string // lowercased suffix starting with a dot, e.g. ".example.test", for hostParam scopes
	param  string // name of the leftmost label parameter, for hostParam scopes

	stores    map[string]routeStore // route stores indexed by HTTP method
	maxParams int                   // maximum number of path parameters among the routes in this scope
}

// newHostScope creates an empty hostScope.
func newHostScope(kind int, host, suffix, param string) *hostScope {
	return &hostScope{
		kind:   kind,
		host:   host,
		suffix: suffix,
		param:  param,
		stores: make(map[string]routeStore),
	}
}

// find returns the handlers and path parameter names registered in this scope for the method and path.
// The notFound handlers are returned when nothing matches.
func (s *hostScope) find(method, path string, pvalues []string, notFound []Handler) ([]Handler, []string) {
	var hh interface{}
	var pnames []string
	if store := s.stores[method]; store != nil {
		hh, pnames = store.Get(path, pvalues)
	}
	if hh != nil {
		return hh.([]Handler), pnames
	}
	return notFound, pnames
}

// findAllowedMethods returns the methods that have a route matching the given path within this scope.
func (s *hostScope) findAllowedMethods(path string) map[string]bool {
	methods := make(map[string]bool)
	pvalues := make([]string, s.maxParams)
	for m, store := range s.stores {
		if handlers, _ := store.Get(path, pvalues); handlers != nil {
			methods[m] = true
		}
	}
	return methods
}

// registerHostScope parses a host pattern and registers a new host scope on the router.
// It panics on illegal patterns and conflicting scopes without touching any existing route.
func (r *Router) registerHostScope(pattern string) *hostScope {
	kind, host, suffix, param, err := parseHostPattern(pattern)
	if err != nil {
		panic("ozzo-routing: " + err.Error())
	}
	for _, s := range r.hostScopes {
		if kind == hostExact {
			if s.kind == hostExact && s.host == host {
				panic("ozzo-routing: duplicate host group \"" + pattern + "\"")
			}
		} else if s.kind == hostParam && s.suffix == suffix {
			// two parameterized patterns with the same suffix match the same hosts,
			// regardless of their parameter names
			panic("ozzo-routing: host group \"" + pattern + "\" conflicts with an existing parameterized host group")
		}
	}
	scope := newHostScope(kind, host, suffix, param)
	r.hostScopes = append(r.hostScopes, scope)
	return scope
}

// scopeForHost selects the unique host scope matching the given request host.
// Exact domains take precedence over parameterized ones, which take precedence
// over the default group. The returned string carries the parameter value for
// parameterized scopes.
func (r *Router) scopeForHost(reqHost string) (*hostScope, string) {
	host := normalizeRequestHost(reqHost)
	for _, s := range r.hostScopes {
		if s.kind == hostExact && s.host == host {
			return s, ""
		}
	}
	for _, s := range r.hostScopes {
		if s.kind == hostParam && strings.HasSuffix(host, s.suffix) {
			// the parameter is the single leftmost label: non-empty and without dots
			label := host[:len(host)-len(s.suffix)]
			if label != "" && strings.IndexByte(label, '.') < 0 {
				return s, label
			}
		}
	}
	return r.defaultScope(), ""
}

// defaultScope returns the scope holding routes without a host condition.
func (r *Router) defaultScope() *hostScope {
	return r.RouteGroup.host
}

// normalizeRequestHost canonicalizes a request host for matching: an optional port
// is stripped, a single trailing dot removed and the domain name lowercased.
func normalizeRequestHost(host string) string {
	if h, _, err := net.SplitHostPort(host); err == nil {
		host = h
	}
	host = strings.TrimSuffix(host, ".")
	return strings.ToLower(host)
}

// parseHostPattern validates a host pattern and breaks it into matching data.
// Only ASCII DNS domain names and an optional single-parameter leftmost label
// in the form of "<name>." are supported.
func parseHostPattern(pattern string) (kind int, host, suffix, param string, err error) {
	if pattern == "" {
		return 0, "", "", "", errors.New("host pattern must not be empty")
	}
	if strings.ContainsAny(pattern, "/?#") || strings.Contains(pattern, "..") {
		return 0, "", "", "", errors.New("invalid host pattern \"" + pattern + "\"")
	}

	if strings.IndexByte(pattern, '<') >= 0 || strings.IndexByte(pattern, '>') >= 0 {
		dot := strings.IndexByte(pattern, '.')
		gt := strings.IndexByte(pattern, '>')
		// the parameter token must be the whole leftmost label: "<name>."
		if pattern[0] != '<' || gt < 0 || dot < 0 || gt+1 != dot {
			return 0, "", "", "", errors.New("the host parameter must be the single leftmost label in the form \"<name>\": \"" + pattern + "\"")
		}
		name := pattern[1:gt]
		if !isParamName(name) {
			return 0, "", "", "", errors.New("invalid host parameter name \"" + name + "\"")
		}
		rest := pattern[dot+1:]
		if strings.ContainsAny(rest, "<>") || !validDomainLabels(rest) {
			return 0, "", "", "", errors.New("invalid domain name in host pattern \"" + pattern + "\"")
		}
		return hostParam, "", strings.ToLower("." + rest), name, nil
	}

	if !validDomainLabels(pattern) {
		return 0, "", "", "", errors.New("invalid host pattern \"" + pattern + "\"")
	}
	return hostExact, strings.ToLower(pattern), "", "", nil
}

// validDomainLabels checks whether s is a non-empty sequence of valid ASCII DNS labels.
func validDomainLabels(s string) bool {
	if len(s) == 0 || len(s) > 253 {
		return false
	}
	for _, label := range strings.Split(s, ".") {
		if !validLabel(label) {
			return false
		}
	}
	return true
}

// validLabel checks a single ASCII DNS label: letters, digits and hyphens,
// no leading or trailing hyphen, at most 63 characters.
func validLabel(label string) bool {
	if l := len(label); l == 0 || l > 63 || label[0] == '-' || label[l-1] == '-' {
		return false
	}
	for i := 0; i < len(label); i++ {
		c := label[i]
		if !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-') {
			return false
		}
	}
	return true
}

// isParamName checks whether s is a non-empty ASCII identifier.
func isParamName(s string) bool {
	if s == "" {
		return false
	}
	for i := 0; i < len(s); i++ {
		c := s[i]
		isLetter := (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'
		isDigit := c >= '0' && c <= '9'
		if i == 0 && !isLetter {
			return false
		}
		if !isLetter && !isDigit {
			return false
		}
	}
	return true
}

// pathParamNames returns the names of the "<name>" or "<name:...>" tokens in a path.
func pathParamNames(path string) []string {
	var names []string
	for i := 0; i < len(path); i++ {
		if path[i] != '<' {
			continue
		}
		start := i + 1
		j := start
		for j < len(path) && path[j] != '>' && path[j] != ':' {
			j++
		}
		names = append(names, path[start:j])
		for j < len(path) && path[j] != '>' {
			j++
		}
		i = j
	}
	return names
}
