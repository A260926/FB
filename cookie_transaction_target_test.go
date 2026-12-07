// Copyright 2014-2019 Liu Dong <ddliuhb@gmail.com>.
// Licensed under the MIT license.

package httpclient

import (
	"context"
	"errors"
	"io"
	"io/ioutil"
	"net/http"
	"net/http/cookiejar"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/ddliu/go-httpclient/task_support/taskcheck"
)

// ctGate is a rendezvous point between the test and an HTTP handler. The
// handler announces arrival, then waits until the test releases it. This lets
// the test control exactly when a response is produced, without sleeping.
type ctGate struct {
	once     sync.Once
	arrived  chan struct{}
	release  chan struct{}
	released chan struct{}
}

func newCTGate() *ctGate {
	return &ctGate{
		arrived:  make(chan struct{}, 1),
		release:  make(chan struct{}),
		released: make(chan struct{}),
	}
}

// arrive is called from a handler. It never blocks past a release, so a
// cleanup that releases every gate always unblocks handlers.
func (g *ctGate) arrive() {
	select {
	case g.arrived <- struct{}{}:
	case <-g.release:
		return
	}
	<-g.release
	g.once.Do(func() { close(g.released) })
}

func (g *ctGate) open() {
	g.once.Do(func() { close(g.release) })
}

func (g *ctGate) awaitArrival(t *testing.T) {
	t.Helper()
	select {
	case <-g.arrived:
	case <-g.released:
		t.Fatal("transaction finished before reaching the barrier")
	case <-time.After(5 * time.Second):
		t.Fatal("timed out waiting for request to reach the barrier")
	}
}

func ctReleaseGates(gates ...*ctGate) {
	for _, g := range gates {
		if g != nil {
			g.open()
		}
	}
}

func ctWaitSignal(t *testing.T, ch <-chan struct{}, what string) {
	t.Helper()
	select {
	case <-ch:
	case <-time.After(5 * time.Second):
		t.Fatal("timed out waiting for " + what)
	}
}

func ctWaitHeader(t *testing.T, ch <-chan string) string {
	t.Helper()
	select {
	case value := <-ch:
		return value
	case <-time.After(5 * time.Second):
		t.Fatal("timed out waiting for request header")
	}
	return ""
}

func ctCookieValues(client *HttpClient, rawURL, name string) []string {
	var values []string
	for _, cookie := range client.Cookies(rawURL) {
		if cookie.Name == name {
			values = append(values, cookie.Value)
		}
	}
	return values
}

func ctHasCookie(client *HttpClient, rawURL, name, value string) bool {
	for _, got := range ctCookieValues(client, rawURL, name) {
		if got == value {
			return true
		}
	}
	return false
}

func ctDrainBody(t *testing.T, res *Response) {
	t.Helper()
	if res == nil || res.Response == nil || res.Body == nil {
		return
	}
	_, _ = io.Copy(ioutil.Discard, res.Body)
	_ = res.Body.Close()
}

// TestCookieTransactionChain covers the multi-hop lifecycle: private cookies
// during 302/307 redirects, commit before the final body is read, rollback on
// 5xx, redirect policy rejection, network errors and cancellation, the
// original response/error contracts, and option validation.
func TestCookieTransactionChain(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		middle := newCTGate()
		final := newCTGate()
		cancelGate := newCTGate()
		middleHeader := make(chan string, 1)
		finalHeader := make(chan string, 1)
		cancelArrived := make(chan struct{}, 1)

		server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			switch r.URL.Path {
			case "/login":
				http.SetCookie(w, &http.Cookie{Name: "hop1", Value: "one", Path: "/"})
				http.Redirect(w, r, "/middle", http.StatusFound)
			case "/middle":
				middleHeader <- r.Header.Get("Cookie")
				middle.arrive()
				http.SetCookie(w, &http.Cookie{Name: "hop2", Value: "two", Path: "/"})
				http.Redirect(w, r, "/final", http.StatusTemporaryRedirect)
			case "/final":
				finalHeader <- r.Header.Get("Cookie")
				http.SetCookie(w, &http.Cookie{Name: "done", Value: "yes", Path: "/"})
				w.Header().Set("Content-Type", "text/plain")
				w.WriteHeader(http.StatusOK)
				// Flush the headers, then hold the body. Do must return and
				// commit the cookies while the body is still unread here.
				if f, ok := w.(http.Flusher); ok {
					f.Flush()
				}
				final.arrive()
				_, _ = io.WriteString(w, "late body")
			case "/fail":
				http.SetCookie(w, &http.Cookie{Name: "fail", Value: "no", Path: "/"})
				http.SetCookie(w, &http.Cookie{Name: "done", Value: "clobbered", Path: "/"})
				w.WriteHeader(http.StatusInternalServerError)
				_, _ = io.WriteString(w, "server error")
			case "/set-ok":
				http.SetCookie(w, &http.Cookie{Name: "kept", Value: "yes", Path: "/"})
				w.WriteHeader(http.StatusOK)
			case "/policy":
				http.SetCookie(w, &http.Cookie{Name: "policy", Value: "no", Path: "/"})
				http.Redirect(w, r, "/policy-end", http.StatusFound)
			case "/policy-end":
				w.WriteHeader(http.StatusOK)
			case "/net-start":
				http.SetCookie(w, &http.Cookie{Name: "net", Value: "no", Path: "/"})
				http.Redirect(w, r, "http://127.0.0.1:1/never", http.StatusFound)
			case "/cancel-start":
				http.SetCookie(w, &http.Cookie{Name: "cancel", Value: "no", Path: "/"})
				http.Redirect(w, r, "/cancel-block", http.StatusFound)
			case "/cancel-block":
				cancelArrived <- struct{}{}
				cancelGate.arrive()
				w.WriteHeader(http.StatusOK)
			case "/ok":
				w.WriteHeader(http.StatusOK)
			default:
				w.WriteHeader(http.StatusNotFound)
			}
		}))
		// Registered before the gate cleanup, so gates open first and Close
		// cannot wait forever on a blocked handler.
		t.Cleanup(server.Close)
		t.Cleanup(func() { ctReleaseGates(middle, final, cancelGate) })

		base := server.URL
		client := NewHttpClient()

		type result struct {
			res *Response
			err error
		}

		// --- multi hop, successful 2xx transaction ---
		client.WithOption(OPT_COOKIE_TRANSACTION, true).
			WithCookie(&http.Cookie{Name: "pre", Value: "start", Path: "/"})
		done := make(chan result, 1)
		go func() {
			res, err := client.Get(base + "/login")
			done <- result{res, err}
		}()

		reqHeader := ctWaitHeader(t, middleHeader)
		c.Check(strings.Contains(reqHeader, "hop1=one"), "middle hop should carry hop1: %q", reqHeader)
		c.Check(strings.Contains(reqHeader, "pre=start"), "middle hop should carry WithCookie: %q", reqHeader)
		// Nothing may be visible in the shared jar while the transaction runs.
		c.Check(!ctHasCookie(client, base, "hop1", "one"), "hop1 leaked into shared jar mid-flight")
		c.Check(!ctHasCookie(client, base, "pre", "start"), "WithCookie leaked into shared jar mid-flight")

		middle.open()
		reqHeader = ctWaitHeader(t, finalHeader)
		c.Check(strings.Contains(reqHeader, "hop1=one"), "final hop should carry hop1: %q", reqHeader)
		c.Check(strings.Contains(reqHeader, "hop2=two"), "final hop should carry hop2: %q", reqHeader)
		c.Check(strings.Contains(reqHeader, "pre=start"), "final hop should carry WithCookie: %q", reqHeader)

		got := <-done
		c.Check(got.err == nil, "successful chain error: %v", got.err)
		if got.err == nil && got.res != nil && got.res.Response != nil {
			c.Check(got.res.StatusCode == http.StatusOK, "status = %d", got.res.StatusCode)
			// Commit happens before returning to the caller and before the
			// final body is read.
			c.Check(ctHasCookie(client, base, "done", "yes"), "final cookie not committed before body read")
			c.Check(ctHasCookie(client, base, "hop1", "one"), "hop1 not committed")
			c.Check(ctHasCookie(client, base, "hop2", "two"), "hop2 not committed")
			c.Check(ctHasCookie(client, base, "pre", "start"), "WithCookie not committed")
			final.open()
			body, err := got.res.ToString()
			c.Check(err == nil, "body read error: %v", err)
			c.Check(body == "late body", "body = %q", body)
		} else {
			final.open()
		}

		// --- a 5xx from the same client must roll back and preserve a
		// previously committed cookie ---
		res, err := client.WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/fail")
		c.Check(err == nil, "5xx should not produce an error: %v", err)
		if err == nil && res != nil && res.Response != nil {
			c.Check(res.StatusCode == http.StatusInternalServerError, "status = %d", res.StatusCode)
			ctDrainBody(t, res)
		}
		c.Check(!ctHasCookie(client, base, "fail", "no"), "5xx cookie leaked")
		c.Check(ctHasCookie(client, base, "done", "yes"), "failed transaction overwrote a committed cookie")

		// --- redirect policy rejection rolls back ---
		client = NewHttpClient()
		client.Defaults(Map{OPT_FOLLOWLOCATION: false})
		res, err = client.WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/policy")
		c.Check(err != nil, "redirect policy rejection should error")
		c.Check(IsRedirectError(err), "expected redirect policy error, got %v", err)
		if res != nil && res.Response != nil {
			c.Check(res.StatusCode == http.StatusFound, "status = %d", res.StatusCode)
			ctDrainBody(t, res)
		}
		c.Check(!ctHasCookie(client, base, "policy", "no"), "policy cookie leaked")

		// --- network error rolls back ---
		client = NewHttpClient()
		res, err = client.WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/net-start")
		c.Check(err != nil, "network error should be returned")
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(!ctHasCookie(client, base, "net", "no"), "network error cookie leaked")

		// --- context cancellation before commit rolls back ---
		client = NewHttpClient()
		ctx, cancel := context.WithCancel(context.Background())
		client.WithOption(OPT_COOKIE_TRANSACTION, true).
			WithOption(OPT_CONTEXT, ctx)
		done = make(chan result, 1)
		go func() {
			res, err := client.Get(base + "/cancel-start")
			done <- result{res, err}
		}()
		ctWaitSignal(t, cancelArrived, "cancellation barrier")
		c.Check(!ctHasCookie(client, base, "cancel", "no"), "cancel cookie visible before commit")
		// Cancel while the hop is still blocked. Do must abort on the context
		// without waiting for the blocked handler, so release is not needed
		// until afterwards.
		cancel()
		got = <-done
		c.Check(errors.Is(got.err, context.Canceled), "cancel should wrap context.Canceled: %v", got.err)
		if got.res != nil && got.res.Response != nil {
			ctDrainBody(t, got.res)
		}
		c.Check(!ctHasCookie(client, base, "cancel", "no"), "cancelled transaction committed cookies")

		// --- cancellation after a successful commit must not roll back ---
		client = NewHttpClient()
		ctx, cancel = context.WithCancel(context.Background())
		res, err = client.WithOption(OPT_COOKIE_TRANSACTION, true).
			WithOption(OPT_CONTEXT, ctx).
			Get(base + "/set-ok")
		c.Check(err == nil, "set-ok transaction: %v", err)
		if res != nil && res.Response != nil {
			c.Check(res.StatusCode == http.StatusOK, "status = %d", res.StatusCode)
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base, "kept", "yes"), "cookie should be committed")
		cancel()
		c.Check(ctHasCookie(client, base, "kept", "yes"), "cancellation after commit rolled back cookies")

		// --- option validation errors, and a later Begin works again ---
		disabled := NewHttpClient()
		disabled.Defaults(Map{OPT_COOKIEJAR: false})
		_, err = disabled.WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/ok")
		c.Check(err != nil, "disabled jar should return an error")
		c.Check(err != nil && (strings.Contains(err.Error(), "OPT_COOKIEJAR") ||
			strings.Contains(err.Error(), "cookie jar")), "error should be clear: %v", err)

		customJar, _ := cookiejar.New(nil)
		custom := NewHttpClient()
		custom.Defaults(Map{OPT_COOKIEJAR: customJar})
		_, err = custom.WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/ok")
		c.Check(err != nil, "custom jar should return an error")

		chain := NewHttpClient()
		_, err = chain.Begin().WithOption(OPT_COOKIEJAR, false).
			WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/ok")
		c.Check(err != nil, "Begin chain overriding OPT_COOKIEJAR should error")
		// The lock and one-time state must have been released.
		res, err = chain.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/ok")
		c.Check(err == nil, "Begin after failed transaction error: %v", err)
		if res != nil && res.Response != nil {
			c.Check(res.StatusCode == http.StatusOK, "status = %d", res.StatusCode)
			ctDrainBody(t, res)
		}

		// --- integer option, integer Map and string Map all enable it ---
		for _, enable := range []func(*HttpClient){
			func(hc *HttpClient) { hc.WithOption(OPT_COOKIE_TRANSACTION, true) },
			func(hc *HttpClient) { hc.WithOptions(Map{OPT_COOKIE_TRANSACTION: true}) },
			func(hc *HttpClient) { hc.WithOptions(Map{"OPT_COOKIE_TRANSACTION": true}) },
			func(hc *HttpClient) { hc.Defaults(Map{"OPT_COOKIE_TRANSACTION": true}) },
		} {
			hc := NewHttpClient()
			enable(hc)
			res, err = hc.Get(base + "/fail")
			c.Check(err == nil, "option form should be accepted: %v", err)
			if res != nil && res.Response != nil {
				ctDrainBody(t, res)
			}
			c.Check(!ctHasCookie(hc, base, "fail", "no"), "option form should roll back 5xx")
		}
	})
}

// TestCookieTransactionMerge covers concurrent commit ordering and merging:
// distinct cookies from two successes both survive, later commits win for the
// same identity, late failures never overwrite successes, ordinary requests
// update the shared jar immediately, and path/deletion rules are preserved.
func TestCookieTransactionMerge(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		gates := map[string]*ctGate{
			"x":    newCTGate(),
			"y":    newCTGate(),
			"one":  newCTGate(),
			"two":  newCTGate(),
			"win":  newCTGate(),
			"lose": newCTGate(),
			"slow": newCTGate(),
		}

		server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			switch r.URL.Path {
			case "/chain-set":
				http.SetCookie(w, &http.Cookie{Name: "chain", Value: "1", Path: "/"})
				http.Redirect(w, r, "/chain-del", http.StatusFound)
				return
			case "/chain-del":
				http.SetCookie(w, &http.Cookie{Name: "chain", Value: "", Path: "/", MaxAge: -1})
				w.WriteHeader(http.StatusOK)
				return
			case "/warm":
				w.WriteHeader(http.StatusOK)
				return
			}

			query := r.URL.Query()
			if name := query.Get("name"); name != "" {
				cookie := &http.Cookie{Name: name, Value: query.Get("val"), Path: query.Get("path")}
				if query.Get("del") != "" {
					cookie.MaxAge = -1
				}
				http.SetCookie(w, cookie)
			}
			if also := query.Get("also"); also != "" {
				http.SetCookie(w, &http.Cookie{
					Name:  also,
					Value: query.Get("also-val"),
					Path:  query.Get("also-path"),
				})
			}
			if gateName := query.Get("gate"); gateName != "" {
				// Hold the response until the test releases this transaction,
				// so it stays uncommitted while the barrier is up.
				gates[gateName].arrive()
			}
			if query.Get("code") == "500" {
				w.WriteHeader(http.StatusInternalServerError)
				return
			}
			w.WriteHeader(http.StatusOK)
		}))
		t.Cleanup(server.Close)
		t.Cleanup(func() {
			for _, gate := range gates {
				gate.open()
			}
		})

		base := server.URL
		client := NewHttpClient()
		res, err := client.Get(base + "/warm")
		c.Check(err == nil, "warmup: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}

		type outcome struct {
			res *Response
			err error
		}
		start := func(path string) chan outcome {
			out := make(chan outcome, 1)
			go func() {
				res, err := client.Begin().
					WithOption(OPT_COOKIE_TRANSACTION, true).
					Get(base + path)
				out <- outcome{res, err}
			}()
			return out
		}
		await := func(out chan outcome) outcome {
			got := <-out
			if got.res != nil && got.res.Response != nil {
				ctDrainBody(t, got.res)
			}
			return got
		}

		// --- two concurrent successes with different identities both survive ---
		xOut := start("/set?name=x&val=1&path=/&gate=x")
		yOut := start("/set?name=y&val=1&path=/&gate=y")
		gates["x"].awaitArrival(t)
		gates["y"].awaitArrival(t)
		gates["x"].open()
		gates["y"].open()
		xGot := await(xOut)
		yGot := await(yOut)
		c.Check(xGot.err == nil, "x transaction error: %v", xGot.err)
		c.Check(yGot.err == nil, "y transaction error: %v", yGot.err)
		c.Check(ctHasCookie(client, base, "x", "1"), "x cookie missing")
		c.Check(ctHasCookie(client, base, "y", "1"), "y cookie missing")

		// --- same identity: the later commit wins ---
		oneOut := start("/set?name=ident&val=first&path=/&gate=one")
		twoOut := start("/set?name=ident&val=second&path=/&gate=two")
		gates["one"].awaitArrival(t)
		gates["two"].awaitArrival(t)
		gates["one"].open()
		oneGot := await(oneOut)
		gates["two"].open()
		twoGot := await(twoOut)
		c.Check(oneGot.err == nil && twoGot.err == nil, "identity transactions: %v %v", oneGot.err, twoGot.err)
		c.Check(ctHasCookie(client, base, "ident", "second"), "later commit should win, got %v",
			ctCookieValues(client, base, "ident"))

		// --- late failure never overwrites an earlier success ---
		winOut := start("/set?name=race&val=success&path=/&gate=win")
		loseOut := start("/set?name=race&val=failure&path=/&code=500&gate=lose")
		gates["win"].awaitArrival(t)
		gates["lose"].awaitArrival(t)
		gates["win"].open()
		winGot := await(winOut)
		gates["lose"].open()
		loseGot := await(loseOut)
		c.Check(winGot.err == nil, "winning transaction: %v", winGot.err)
		c.Check(loseGot.err == nil, "failing transaction should still return normally: %v", loseGot.err)
		c.Check(ctHasCookie(client, base, "race", "success"), "late failure overwrote success, got %v",
			ctCookieValues(client, base, "race"))

		// --- a plain request during an in-flight transaction is not wiped ---
		slowOut := start("/set?name=slow&val=tx&path=/&gate=slow")
		gates["slow"].awaitArrival(t)
		res, err = client.Get(base + "/set?name=plain&val=now&path=/")
		c.Check(err == nil, "plain request: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base, "plain", "now"), "plain update should be immediate")
		gates["slow"].open()
		slowGot := await(slowOut)
		c.Check(slowGot.err == nil, "slow transaction: %v", slowGot.err)
		c.Check(ctHasCookie(client, base, "plain", "now"), "transaction commit wiped a plain update")
		c.Check(ctHasCookie(client, base, "slow", "tx"), "slow transaction cookie missing")

		// --- same name, different paths, longest path sent first ---
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).
			Get(base + "/set?name=p&val=root&path=/&also=p&also-val=sub&also-path=/sub")
		c.Check(err == nil, "path transaction: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		subValues := ctCookieValues(client, base+"/sub/page", "p")
		c.Check(len(subValues) == 2 && subValues[0] == "sub", "longest path should be sent first: %v", subValues)
		c.Check(len(subValues) == 2 && subValues[1] == "root", "root path cookie missing: %v", subValues)
		rootOnly := ctCookieValues(client, base+"/other", "p")
		c.Check(len(rootOnly) == 1 && rootOnly[0] == "root", "path scoped cookie leaked to /other: %v", rootOnly)

		// --- default path derived from the receiving URL ---
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).
			Get(base + "/dir/deep/set?name=dp&val=1")
		c.Check(err == nil, "default path transaction: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base+"/dir/deep/next", "dp", "1"), "default path cookie missing under /dir/deep")
		c.Check(!ctHasCookie(client, base+"/dir/other", "dp", "1"), "default path cookie leaked above /dir/deep")

		// --- deletion inside a transaction ---
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).
			Get(base + "/set?name=victim&val=1&path=/")
		c.Check(err == nil, "victim transaction: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base, "victim", "1"), "victim should exist before deletion")
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).
			Get(base + "/set?name=victim&val=x&path=/&del=1")
		c.Check(err == nil, "deletion transaction: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(!ctHasCookie(client, base, "victim", "1"), "deletion did not remove cookie")
		c.Check(!ctHasCookie(client, base, "victim", "x"), "deletion recreated the cookie")
		c.Check(ctHasCookie(client, base, "x", "1"), "unrelated cookie lost during deletion")

		// --- a redirect chain deletes a cookie it received earlier ---
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/chain-set")
		c.Check(err == nil, "chain delete transaction: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(!ctHasCookie(client, base, "chain", "1"), "same-chain deletion should roll into the write set")
	})
}

// TestCookieTransactionLifetime covers expiry boundaries with a package clock
// seam: MaxAge lifetimes are measured from receipt and are never renewed by
// snapshot copies, commits or ordinary requests.
func TestCookieTransactionLifetime(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			switch r.URL.Path {
			case "/hop":
				http.SetCookie(w, &http.Cookie{Name: "hopshort", Value: "1", Path: "/", MaxAge: 6})
				http.Redirect(w, r, "/end", http.StatusTemporaryRedirect)
				return
			case "/end", "/ok":
				w.WriteHeader(http.StatusOK)
				return
			}
			q := r.URL.Query()
			if name := q.Get("name"); name != "" {
				cookie := &http.Cookie{Name: name, Value: q.Get("val"), Path: "/"}
				if age, err := time.ParseDuration(q.Get("age")); err == nil {
					cookie.MaxAge = int(age.Seconds())
				}
				http.SetCookie(w, cookie)
			}
			w.WriteHeader(http.StatusOK)
		}))
		t.Cleanup(server.Close)

		base := server.URL

		oldNow := cookieJarNow
		defer func() { cookieJarNow = oldNow }()

		var clock int64 = 1700000000 // fixed logical instant
		cookieJarNow = func() time.Time { return time.Unix(clock, 0) }

		client := NewHttpClient()
		res, err := client.Get(base + "/ok")
		c.Check(err == nil, "lifetime warmup: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}

		// A short lived cookie set by an ordinary request...
		res, err = client.Get(base + "/set?name=short&val=1&age=10s")
		c.Check(err == nil, "short plain set: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base, "short", "1"), "short cookie should be present at receipt")

		// ...must not be renewed when another transaction replays the jar.
		clock += 3
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/ok")
		c.Check(err == nil, "replay transaction: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base, "short", "1"), "short cookie expired after 3s")
		clock += 9 // twelve seconds since receipt
		c.Check(!ctHasCookie(client, base, "short", "1"), "short cookie was renewed by replay")

		// A transaction cookie's MaxAge is measured from receipt and survives
		// commit without renewal.
		clock += 1
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).
			Get(base + "/set?name=txshort&val=1&age=10s")
		c.Check(err == nil, "transaction short set: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base, "txshort", "1"), "transaction cookie should be committed")
		clock += 3
		c.Check(ctHasCookie(client, base, "txshort", "1"), "transaction cookie expired too early")
		clock += 9 // twelve seconds since receipt
		c.Check(!ctHasCookie(client, base, "txshort", "1"), "transaction cookie was renewed by commit/replay")

		// Expiry inside a redirect chain is also anchored to receipt.
		clock += 1
		res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).Get(base + "/hop")
		c.Check(err == nil, "hop lifetime transaction: %v", err)
		if res != nil && res.Response != nil {
			ctDrainBody(t, res)
		}
		c.Check(ctHasCookie(client, base, "hopshort", "1"), "hop cookie should be committed")
		clock += 2
		c.Check(ctHasCookie(client, base, "hopshort", "1"), "hop cookie expired too early")
		clock += 5 // seven seconds since receipt, MaxAge was six
		c.Check(!ctHasCookie(client, base, "hopshort", "1"), "hop cookie was renewed by commit")

		// Replaying a log does not lose live cookies.
		clock += 1
		for _, pair := range [][2]string{{"first", "1"}, {"second", "2"}} {
			res, err = client.Begin().WithOption(OPT_COOKIE_TRANSACTION, true).
				Get(base + "/set?name=" + pair[0] + "&val=" + pair[1])
			c.Check(err == nil, "ordering set: %v", err)
			if res != nil && res.Response != nil {
				ctDrainBody(t, res)
			}
		}
		values := ctCookieValues(client, base, "first")
		c.Check(len(values) == 1 && values[0] == "1", "first cookie lost: %v", values)
		values = ctCookieValues(client, base, "second")
		c.Check(len(values) == 1 && values[0] == "2", "second cookie lost: %v", values)
	})
}
