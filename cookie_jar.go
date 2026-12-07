// Copyright 2014-2019 Liu Dong <ddliuhb@gmail.com>.
// Licensed under the MIT license.

package httpclient

import (
	"fmt"
	"net/http"
	"net/http/cookiejar"
	"net/url"
	"sync"
	"time"
)

// cookieJarNow is a package internal clock seam. The managed cookie jar uses
// it to timestamp received cookies and to account for their lifetime. Tests
// inside the package may replace it to exercise expiry boundaries without
// sleeping.
var cookieJarNow = time.Now

// cookieRecord is one committed write to a cookie jar. A record is immutable
// once created, so snapshots can share it safely.
type cookieRecord struct {
	scheme  string
	host    string
	path    string
	at      time.Time
	cookies []*http.Cookie
}

func newCookieRecord(u *url.URL, cookies []*http.Cookie, at time.Time) *cookieRecord {
	if u == nil {
		return nil
	}
	var normalized []*http.Cookie
	for _, c := range cookies {
		if c == nil {
			continue
		}
		n := *c
		switch {
		case c.MaxAge < 0:
			// Explicit deletion. It never has a lifetime of its own.
			n = http.Cookie{Name: c.Name, Value: c.Value, Domain: c.Domain,
				Path: c.Path, MaxAge: -1}
		case c.MaxAge == 0 && !c.Expires.IsZero() && !c.Expires.After(at):
			// An Expires value already in the past when received is the
			// server's way of deleting a cookie, not a passive lifetime.
			n = http.Cookie{Name: c.Name, Value: c.Value, Domain: c.Domain,
				Path: c.Path, MaxAge: -1}
		}
		normalized = append(normalized, &n)
	}
	return &cookieRecord{
		scheme:  u.Scheme,
		host:    u.Host,
		path:    u.Path,
		at:      at,
		cookies: normalized,
	}
}

// replayedCookies prepares a record's cookies for insertion into a standard
// library jar. MaxAge is a relative lifetime measured from when the cookie was
// received (record.at), so it is converted to an absolute expiry against the
// wall clock net/http/cookiejar uses. A MaxAge cookie that has already run out
// becomes a deletion marker: it is absent from the view and is never renewed.
// Absolute Expires values are shifted from the logical clock used at receipt to
// the wall clock (a no-op when the default clock is in use).
func replayedCookies(r *cookieRecord, logicalNow, wallNow time.Time) []*http.Cookie {
	if len(r.cookies) == 0 {
		return nil
	}
	delta := wallNow.Sub(logicalNow)
	replayed := make([]*http.Cookie, 0, len(r.cookies))
	for _, c := range r.cookies {
		n := *c
		switch {
		case c.MaxAge > 0:
			// MaxAge takes precedence over Expires in the standard library.
			elapsed := logicalNow.Sub(r.at)
			if elapsed < 0 {
				elapsed = 0
			}
			remaining := time.Duration(c.MaxAge)*time.Second - elapsed
			if remaining <= 0 {
				n.MaxAge = -1
				n.Expires = time.Time{}
			} else {
				n.MaxAge = 0
				n.Expires = wallNow.Add(remaining)
			}
		case c.MaxAge == 0 && !c.Expires.IsZero():
			n.Expires = c.Expires.Add(delta)
		}
		replayed = append(replayed, &n)
	}
	return replayed
}

// liveWrites returns the part of a transaction's write set that is still
// meaningful at commit time. Cookies with a relative lifetime that ran out
// before the transaction committed are dropped: they must not be published and
// must not delete a newer value committed by another request. Explicit
// deletions are always kept.
func liveWrites(records []*cookieRecord, logicalNow time.Time) []*cookieRecord {
	var live []*cookieRecord
	for _, r := range records {
		if r == nil || len(r.cookies) == 0 {
			continue
		}
		cookies := make([]*http.Cookie, 0, len(r.cookies))
		for _, c := range r.cookies {
			if c.MaxAge > 0 {
				expires := r.at.Add(time.Duration(c.MaxAge) * time.Second)
				if !expires.After(logicalNow) {
					continue
				}
			}
			cookies = append(cookies, c)
		}
		if len(cookies) == 0 {
			continue
		}
		live = append(live, &cookieRecord{
			scheme:  r.scheme,
			host:    r.host,
			path:    r.path,
			at:      r.at,
			cookies: cookies,
		})
	}
	return live
}

// buildJar materializes a standard library cookie jar from a record log. All
// selection rules (domain/path matching, default paths, ordering, deletions
// and expiry) are left to net/http/cookiejar.
func buildJar(records []*cookieRecord) *cookiejar.Jar {
	jar, _ := cookiejar.New(nil)
	logicalNow := cookieJarNow()
	wallNow := time.Now()
	for _, r := range records {
		if r == nil || len(r.cookies) == 0 {
			continue
		}
		u := &url.URL{Scheme: r.scheme, Host: r.host, Path: r.path}
		jar.SetCookies(u, replayedCookies(r, logicalNow, wallNow))
	}
	return jar
}

// managedJar is the client's built in cookie jar. Instead of exposing raw
// net/http/cookiejar storage, it keeps an immutable log of writes. A log can
// be copied cheaply and replayed into a private standard library jar, which is
// what cookie transactions use for their independent snapshots.
//
// managedJar implements http.CookieJar. Its mutex is only held while the log
// slice is copied or appended; it is never held while materializing a jar,
// talking to the network or running hooks.
type managedJar struct {
	mu      sync.Mutex
	records []*cookieRecord
}

func newManagedJar() *managedJar {
	return &managedJar{}
}

func (j *managedJar) snapshotRecords() []*cookieRecord {
	j.mu.Lock()
	records := make([]*cookieRecord, len(j.records))
	copy(records, j.records)
	j.mu.Unlock()
	return records
}

// Cookies implements http.CookieJar.
func (j *managedJar) Cookies(u *url.URL) []*http.Cookie {
	return buildJar(j.snapshotRecords()).Cookies(u)
}

// SetCookies implements http.CookieJar. Ordinary (non transactional) requests
// publish immediately, exactly like the previous behavior.
func (j *managedJar) SetCookies(u *url.URL, cookies []*http.Cookie) {
	record := newCookieRecord(u, cookies, cookieJarNow())
	if record == nil || len(record.cookies) == 0 {
		return
	}
	j.mu.Lock()
	j.records = append(j.records, record)
	j.mu.Unlock()
}

// appendRecords merges a transaction's own write set into the shared jar. It
// only appends the records the transaction actually received; an old snapshot
// can never overwrite the shared jar wholesale.
func (j *managedJar) appendRecords(records []*cookieRecord) {
	if len(records) == 0 {
		return
	}
	j.mu.Lock()
	j.records = append(j.records, records...)
	j.mu.Unlock()
}

// cookieSnapshot is an independent view of a managed jar for a single request
// chain. It starts from the committed records captured before the request was
// sent. WithCookie and every hop's Set-Cookie only touch this view until the
// transaction is committed.
//
// The snapshot keeps both its active records (base plus local writes) and the
// write set that would be merged into the shared jar on success. The write set
// contains only items this request received or was explicitly given via
// WithCookie.
type cookieSnapshot struct {
	shared *managedJar

	mu     sync.Mutex
	base   []*cookieRecord
	local  []*cookieRecord
	writes []*cookieRecord
}

func (j *managedJar) beginTransaction() *cookieSnapshot {
	return &cookieSnapshot{
		shared: j,
		base:   j.snapshotRecords(),
	}
}

// Cookies implements http.CookieJar for the request's private view.
func (s *cookieSnapshot) Cookies(u *url.URL) []*http.Cookie {
	s.mu.Lock()
	records := make([]*cookieRecord, 0, len(s.base)+len(s.local))
	records = append(records, s.base...)
	records = append(records, s.local...)
	s.mu.Unlock()
	return buildJar(records).Cookies(u)
}

// SetCookies implements http.CookieJar for the request's private view. Every
// write is also remembered as part of the transaction's write set.
func (s *cookieSnapshot) SetCookies(u *url.URL, cookies []*http.Cookie) {
	record := newCookieRecord(u, cookies, cookieJarNow())
	if record == nil || len(record.cookies) == 0 {
		return
	}
	s.mu.Lock()
	s.local = append(s.local, record)
	s.writes = append(s.writes, record)
	s.mu.Unlock()
}

// commit publishes the transaction's own write set to the shared jar. Cookies
// whose relative lifetime ran out before commit are dropped instead of being
// published as stale values.
func (s *cookieSnapshot) commit() {
	s.mu.Lock()
	writes := make([]*cookieRecord, len(s.writes))
	copy(writes, s.writes)
	s.mu.Unlock()

	s.shared.appendRecords(liveWrites(writes, cookieJarNow()))
}

// cookieTransactionEnabled reads the boolean OPT_COOKIE_TRANSACTION option.
func cookieTransactionEnabled(options map[int]interface{}) (bool, error) {
	value, ok := options[OPT_COOKIE_TRANSACTION]
	if !ok {
		return false, nil
	}
	enabled, ok := value.(bool)
	if !ok {
		return false, fmt.Errorf("OPT_COOKIE_TRANSACTION must be bool")
	}
	return enabled, nil
}

// validateCookieTransaction checks, before anything is sent, that the
// transaction can use the client's built in default cookie jar.
func validateCookieTransaction(options map[int]interface{},
	oneTimeOptions map[int]interface{}, existingJar http.CookieJar) error {
	if _, overridden := oneTimeOptions[OPT_COOKIEJAR]; overridden {
		return fmt.Errorf("OPT_COOKIE_TRANSACTION does not support overriding " +
			"OPT_COOKIEJAR in a Begin chain")
	}

	jarOption, ok := options[OPT_COOKIEJAR]
	if !ok {
		return fmt.Errorf("OPT_COOKIE_TRANSACTION requires the built in cookie jar")
	}

	switch value := jarOption.(type) {
	case bool:
		if !value {
			return fmt.Errorf("OPT_COOKIE_TRANSACTION requires the built in " +
				"cookie jar, but OPT_COOKIEJAR is disabled")
		}
	case http.CookieJar:
		return fmt.Errorf("OPT_COOKIE_TRANSACTION does not support a custom " +
			"OPT_COOKIEJAR, only the built in default jar")
	default:
		return fmt.Errorf("OPT_COOKIE_TRANSACTION requires the built in cookie jar")
	}

	if existingJar != nil {
		if _, ok := existingJar.(*managedJar); !ok {
			return fmt.Errorf("OPT_COOKIE_TRANSACTION does not support a custom " +
				"cookie jar, only the built in default jar")
		}
	}

	return nil
}
