// Contract tests for content.NegotiatedResponse.
//
// These tests drive real HTTP requests through routing.Router.ServeHTTP with
// httptest request/recorder pairs and record every assertion through
// taskcheck, as required by task_support/README.md.

package contract_test

import (
	"encoding/json"
	"encoding/xml"
	"errors"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"

	routing "github.com/go-ozzo/ozzo-routing/v2"
	"github.com/go-ozzo/ozzo-routing/v2/content"
	"github.com/go-ozzo/ozzo-routing/v2/fault"
	"github.com/go-ozzo/ozzo-routing/v2/task_support/taskcheck"
)

// contractItem is the structured success payload used across the contract tests.
type contractItem struct {
	Name string `json:"name" xml:"name"`
	OK   bool   `json:"ok" xml:"ok"`
}

// contractErrorBody is the status/message error representation required by the
// negotiated error format.
type contractErrorBody struct {
	Status  int    `json:"status" xml:"status"`
	Message string `json:"message" xml:"message"`
}

const (
	// flakyMIME is a registered DataWriter whose first write (the success
	// document) emits a partial fragment and fails; later writes (the error
	// envelope) are encoded as JSON.
	flakyMIME = "application/x-contract-flaky"
	// brokenMIME is a registered DataWriter that emits a fragment and fails
	// on every write, including the error envelope.
	brokenMIME = "application/x-contract-broken"
)

type partialRecoverWriter struct {
	mu      sync.Mutex
	Calls   int
	MIME    string
	Partial string
	Err     error
}

func (w *partialRecoverWriter) SetHeader(res http.ResponseWriter) {
	res.Header().Set("Content-Type", w.MIME)
}

func (w *partialRecoverWriter) Write(res http.ResponseWriter, data interface{}) error {
	w.mu.Lock()
	w.Calls++
	call := w.Calls
	w.mu.Unlock()

	if call == 1 {
		_, _ = res.Write([]byte(w.Partial))
		return w.Err
	}
	return json.NewEncoder(res).Encode(data)
}

type alwaysBrokenWriter struct {
	mu       sync.Mutex
	Calls    int
	MIME     string
	Fragment string
}

func (w *alwaysBrokenWriter) SetHeader(res http.ResponseWriter) {
	res.Header().Set("Content-Type", w.MIME)
}

func (w *alwaysBrokenWriter) Write(res http.ResponseWriter, data interface{}) error {
	w.mu.Lock()
	w.Calls++
	w.mu.Unlock()
	_, _ = res.Write([]byte(w.Fragment))
	return errors.New("broken encoder failure")
}

var (
	registerWritersOnce sync.Once
	flakyWriter         = &partialRecoverWriter{MIME: flakyMIME, Partial: "FLAKY_PARTIAL_FRAGMENT_", Err: errors.New("flaky encode failed")}
	brokenWriter        = &alwaysBrokenWriter{MIME: brokenMIME, Fragment: "BROKEN_PARTIAL_FRAGMENT_"}
)

func registerContractWriters() {
	registerWritersOnce.Do(func() {
		content.DataWriters[flakyMIME] = flakyWriter
		content.DataWriters[brokenMIME] = brokenWriter
	})
}

// doRequest sends a GET request with the given Accept header. When accept is
// empty no Accept header is set, which the negotiator treats as "*/*".
func doRequest(r *routing.Router, target, accept string) *httptest.ResponseRecorder {
	req := httptest.NewRequest(http.MethodGet, target, nil)
	if accept != "" {
		req.Header.Set("Accept", accept)
	}
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	return w
}

func requestWithAcceptValue(r *routing.Router, target, acceptValue string) *httptest.ResponseRecorder {
	req := httptest.NewRequest(http.MethodGet, target, nil)
	req.Header.Set("Accept", acceptValue)
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	return w
}

func checkJSONError(c *taskcheck.C, w *httptest.ResponseRecorder, wantStatus int, wantMessage string) {
	body := w.Body.String()
	c.Check(w.Code == wantStatus, "JSON error status = %d, want %d (body=%s)", w.Code, wantStatus, body)
	var env contractErrorBody
	err := json.Unmarshal(w.Body.Bytes(), &env)
	c.Check(err == nil, "error body must be valid JSON: %v (raw=%s)", err, body)
	c.Check(env.Status == wantStatus, "JSON error envelope status = %d, want %d", env.Status, wantStatus)
	c.Check(env.Message == wantMessage, "JSON error envelope message = %q, want %q", env.Message, wantMessage)
	c.Check(strings.Count(body, `"status"`) == 1, "exactly one JSON error document must be emitted: %s", body)
}

func checkXMLError(c *taskcheck.C, w *httptest.ResponseRecorder, wantStatus int, wantMessage string) {
	body := w.Body.String()
	c.Check(w.Code == wantStatus, "XML error status = %d, want %d (body=%s)", w.Code, wantStatus, body)
	var env contractErrorBody
	err := xml.Unmarshal(w.Body.Bytes(), &env)
	c.Check(err == nil, "error body must be valid XML: %v (raw=%s)", err, body)
	c.Check(env.Status == wantStatus, "XML error envelope status = %d, want %d", env.Status, wantStatus)
	c.Check(env.Message == wantMessage, "XML error envelope message = %q, want %q", env.Message, wantMessage)
	c.Check(strings.Contains(body, "<status>"), "XML error representation contains status: %s", body)
	c.Check(strings.Contains(body, "<message>"), "XML error representation contains message: %s", body)
}

// TestNegotiation covers format selection: normal JSON/XML, wildcards and q
// ordering, the explicit q=0 exclusion rule, no-match 406, and Vary merging.
func TestNegotiation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		r := routing.New()
		r.Use(content.NegotiatedResponse(content.JSON, content.XML))

		guardCalled := false
		r.Get("/data", func(c *routing.Context) error {
			return c.Write(contractItem{Name: "board", OK: true})
		})
		r.Get("/guard", func(c *routing.Context) error {
			guardCalled = true
			return c.Write(contractItem{Name: "guard"})
		})
		r.Get("/vary-one", func(c *routing.Context) error {
			c.Response.Header().Set("Vary", "X-Custom")
			return c.Write(contractItem{Name: "vary"})
		})
		r.Get("/vary-multi", func(c *routing.Context) error {
			c.Response.Header().Add("Vary", "X-One")
			c.Response.Header().Add("Vary", "X-Two")
			return c.Write(contractItem{Name: "vary"})
		})
		r.Get("/vary-star", func(c *routing.Context) error {
			c.Response.Header().Set("Vary", "*")
			return c.Write(contractItem{Name: "star"})
		})

		// No Accept header -> empty Accept is "*/*" -> first format (JSON).
		w := doRequest(r, "/data", "")
		c.Check(w.Code == http.StatusOK, "default Accept: status = %d, want 200", w.Code)
		c.Check(w.Header().Get("Content-Type") == "application/json", "default Accept selects JSON, Content-Type=%q", w.Header().Get("Content-Type"))
		var item contractItem
		c.Check(json.Unmarshal(w.Body.Bytes(), &item) == nil && item.Name == "board" && item.OK,
			"default Accept returns JSON item, body=%s", w.Body.String())
		c.Check(strings.Contains(w.Header().Get("Vary"), "Accept"), "default response merges Vary: Accept, Vary=%q", w.Header().Get("Vary"))

		// Explicit JSON.
		w = doRequest(r, "/data", content.JSON)
		c.Check(w.Code == http.StatusOK, "explicit JSON: status = %d", w.Code)
		c.Check(strings.HasPrefix(w.Header().Get("Content-Type"), content.JSON), "explicit JSON Content-Type=%q", w.Header().Get("Content-Type"))
		item = contractItem{}
		c.Check(json.Unmarshal(w.Body.Bytes(), &item) == nil && item.Name == "board", "explicit JSON body, body=%s", w.Body.String())

		// Explicit XML uses the registered XML writer header and document.
		w = doRequest(r, "/data", content.XML)
		c.Check(w.Code == http.StatusOK, "explicit XML: status = %d", w.Code)
		c.Check(w.Header().Get("Content-Type") == "application/xml; charset=UTF-8", "exact XML Content-Type=%q", w.Header().Get("Content-Type"))
		c.Check(strings.Contains(w.Body.String(), "<name>board</name>"), "XML body contains name element: %s", w.Body.String())
		c.Check(strings.Contains(w.Body.String(), "<ok>true</ok>"), "XML body contains ok element: %s", w.Body.String())
		var xmlItem contractItem
		c.Check(xml.Unmarshal(w.Body.Bytes(), &xmlItem) == nil && xmlItem.Name == "board", "XML body parses as item: %s", w.Body.String())
		c.Check(strings.Contains(w.Header().Get("Vary"), "Accept"), "XML response merges Vary: Accept, Vary=%q", w.Header().Get("Vary"))

		// "*/*" ties all candidates at specificity 0 -> formats order picks JSON.
		w = doRequest(r, "/data", "*/*")
		c.Check(w.Header().Get("Content-Type") == "application/json", "*/* selects first format JSON, Content-Type=%q", w.Header().Get("Content-Type"))

		// "application/*" matches both candidates at type-wildcard specificity -> order picks JSON.
		w = doRequest(r, "/data", "application/*")
		c.Check(w.Header().Get("Content-Type") == "application/json", "application/* tie broken by formats order -> JSON, Content-Type=%q", w.Header().Get("Content-Type"))

		// The spec's decisive exclusion case: exact JSON q=0 wins JSON's most
		// specific tier and excludes it; XML survives via "*/*;q=1".
		w = doRequest(r, "/data", "application/json;q=0,*/*;q=1")
		c.Check(w.Code == http.StatusOK, "q=0 exclusion case still serves 200 (XML), got %d body=%s", w.Code, w.Body.String())
		c.Check(strings.HasPrefix(w.Header().Get("Content-Type"), content.XML),
			"application/json;q=0 must exclude JSON and select XML, Content-Type=%q body=%s", w.Header().Get("Content-Type"), w.Body.String())
		c.Check(strings.Contains(w.Body.String(), "<name>board</name>"), "q=0 exclusion case returns XML document: %s", w.Body.String())

		// Higher q wins when specificity is equal.
		w = doRequest(r, "/data", "application/xml;q=0.9, application/json;q=0.8")
		c.Check(strings.HasPrefix(w.Header().Get("Content-Type"), content.XML), "higher q selects XML, Content-Type=%q", w.Header().Get("Content-Type"))

		// Equal q: more specific match wins (exact JSON over application/*).
		w = doRequest(r, "/data", "application/json;q=0.9, application/*;q=0.9")
		c.Check(w.Header().Get("Content-Type") == "application/json", "equal q prefers exact match -> JSON, Content-Type=%q", w.Header().Get("Content-Type"))

		// A blank Accept header value is treated as "*/*".
		w = requestWithAcceptValue(r, "/data", "   ")
		c.Check(w.Code == http.StatusOK && w.Header().Get("Content-Type") == "application/json",
			"blank Accept treated as */* -> JSON, code=%d ct=%q", w.Code, w.Header().Get("Content-Type"))

		// q=0 on the only matching candidate -> empty 406 and business skipped.
		guardCalled = false
		w = doRequest(r, "/guard", "application/json;q=0")
		c.Check(w.Code == http.StatusNotAcceptable, "q=0 only candidate -> 406, got %d", w.Code)
		c.Check(w.Body.Len() == 0, "406 body must be empty, got %q", w.Body.String())
		c.Check(!guardCalled, "business handler must not run when no candidate is acceptable")
		c.Check(strings.Contains(w.Header().Get("Vary"), "Accept"), "406 response also merges Vary: Accept, Vary=%q", w.Header().Get("Vary"))

		// Completely unsupported media type -> empty 406 and business skipped.
		guardCalled = false
		w = doRequest(r, "/guard", "image/png")
		c.Check(w.Code == http.StatusNotAcceptable, "no matching range -> 406, got %d", w.Code)
		c.Check(w.Body.Len() == 0, "no-match 406 body must be empty, got %q", w.Body.String())
		c.Check(!guardCalled, "business handler must not run on no-match 406")

		// Existing single Vary token is preserved and Accept is appended.
		w = doRequest(r, "/vary-one", "")
		vary := w.Header().Get("Vary")
		c.Check(strings.Contains(vary, "X-Custom") && strings.Contains(vary, "Accept"),
			"existing Vary token preserved with Accept merged: %q", vary)
		c.Check(strings.Index(vary, "X-Custom") >= 0 && strings.Index(vary, "Accept") > strings.Index(vary, "X-Custom"),
			"existing Vary token keeps its position before appended Accept: %q", vary)

		// Multiple existing Vary header tokens are all retained.
		w = doRequest(r, "/vary-multi", "")
		vary = w.Header().Get("Vary")
		c.Check(strings.Contains(vary, "X-One") && strings.Contains(vary, "X-Two") && strings.Contains(vary, "Accept"),
			"all existing Vary tokens retained with Accept: %q", vary)

		// "Vary: *" is left exactly as-is (Accept is not appended).
		w = doRequest(r, "/vary-star", "")
		vary = strings.TrimSpace(w.Header().Get("Vary"))
		c.Check(vary == "*", "Vary: * preserved unchanged, got %q", vary)
		c.Check(!strings.Contains(vary, "Accept"), "wildcard Vary must not gain an Accept token: %q", vary)

		// No formats argument defaults to JSON only.
		rDefault := routing.New()
		rDefault.Use(content.NegotiatedResponse())
		rDefault.Get("/d", func(c *routing.Context) error {
			return c.Write(contractItem{Name: "default"})
		})
		w = doRequest(rDefault, "/d", "")
		c.Check(w.Code == http.StatusOK && w.Header().Get("Content-Type") == "application/json",
			"NegotiatedResponse() defaults to JSON, code=%d ct=%q", w.Code, w.Header().Get("Content-Type"))
		w = doRequest(rDefault, "/d", content.XML)
		c.Check(w.Code == http.StatusNotAcceptable, "JSON-only default negotiator rejects XML with 406, got %d", w.Code)

		// Formats must reference registered DataWriters.
		panicked := false
		func() {
			defer func() {
				if recover() != nil {
					panicked = true
				}
			}()
			content.NegotiatedResponse("application/x-not-registered")
		}()
		c.Check(panicked, "unregistered format panics at construction")
	})
}

// TestResponseTransaction verifies that response generation is staged until
// the chain completes: all write channels share one buffer, write order and
// the first status code are preserved on success, and failed responses discard
// success fragments (including encoder partial writes).
func TestResponseTransaction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		registerContractWriters()

		// Success path: c.WriteWithStatus, direct c.Response.Write and a
		// post-Next handler all stage into the same transaction in call order;
		// the first WriteHeader status (202) wins over a later 200.
		rOrder := routing.New()
		rOrder.Use(content.NegotiatedResponse(content.JSON, content.XML))
		rOrder.Get("/chain",
			func(c *routing.Context) error {
				// Post-Next processing in a downstream middleware.
				if err := c.Next(); err != nil {
					return err
				}
				_, err := c.Response.Write([]byte("|POST"))
				return err
			},
			func(c *routing.Context) error {
				if err := c.WriteWithStatus(contractItem{Name: "mid"}, http.StatusAccepted); err != nil {
					return err
				}
				c.Response.WriteHeader(http.StatusOK) // must be ignored: first status is 202
				_, _ = c.Response.Write([]byte("|DIRECT"))
				return nil
			},
		)
		w := doRequest(rOrder, "/chain", "")
		body := w.Body.String()
		c.Check(w.Code == http.StatusAccepted, "first status code 202 preserved, got %d", w.Code)
		c.Check(strings.HasPrefix(w.Header().Get("Content-Type"), content.JSON), "chain response uses negotiated JSON, ct=%q", w.Header().Get("Content-Type"))
		jsonStart := strings.Index(body, `{"name":"mid"`)
		directAt := strings.Index(body, "|DIRECT")
		postAt := strings.Index(body, "|POST")
		c.Check(jsonStart == 0, "JSON document is the first staged write: %q", body)
		c.Check(directAt > jsonStart && postAt > directAt, "write order JSON < direct write < post-Next write preserved: %q", body)
		c.Check(strings.Contains(w.Header().Get("Vary"), "Accept"), "successful transaction response merges Vary: Accept")

		// Business writes 201 plus a success document and then returns an
		// HTTPError: every success fragment and payload headers are discarded,
		// replaced by a negotiated JSON error document.
		rFail := routing.New()
		rFail.Use(content.NegotiatedResponse(content.JSON, content.XML))
		rFail.Get("/success-error", func(c *routing.Context) error {
			c.Response.Header().Set("Content-Length", "777")
			c.Response.Header().Set("Content-Encoding", "gzip")
			c.Response.Header().Set("ETag", `"deadbeef"`)
			c.Response.Header().Set("X-Keep", "business-header")
			c.Response.Header().Add("X-Multi", "one")
			if err := c.WriteWithStatus(contractItem{Name: "created"}, http.StatusCreated); err != nil {
				return err
			}
			return routing.NewHTTPError(http.StatusUnprocessableEntity, "boom-bad")
		})

		w = doRequest(rFail, "/success-error", content.JSON)
		body = w.Body.String()
		c.Check(w.Code == http.StatusUnprocessableEntity, "success-then-HTTPError JSON -> status 422, got %d", w.Code)
		c.Check(!strings.Contains(body, "created") && !strings.Contains(body, `"name"`), "201 success fragments discarded from JSON error response: %s", body)
		checkJSONError(c, w, http.StatusUnprocessableEntity, "boom-bad")
		headers := w.Header()
		c.Check(headers.Get("Content-Length") == "", "discarded success Content-Length removed, got %q", headers.Get("Content-Length"))
		c.Check(headers.Get("Content-Encoding") == "", "discarded success Content-Encoding removed, got %q", headers.Get("Content-Encoding"))
		c.Check(headers.Get("ETag") == "", "discarded success ETag removed, got %q", headers.Get("ETag"))
		c.Check(headers.Get("X-Keep") == "business-header", "unrelated business header retained, got %q", headers.Get("X-Keep"))
		c.Check(headers.Get("X-Multi") == "one", "other business header retained, got %q", headers.Get("X-Multi"))
		c.Check(strings.HasPrefix(headers.Get("Content-Type"), content.JSON), "error document keeps negotiated JSON type, ct=%q", headers.Get("Content-Type"))
		c.Check(strings.Contains(headers.Get("Vary"), "Accept"), "error response merges Vary: Accept")

		// Same failure composed as XML.
		w = doRequest(rFail, "/success-error", content.XML)
		body = w.Body.String()
		c.Check(w.Code == http.StatusUnprocessableEntity, "success-then-HTTPError XML -> status 422, got %d", w.Code)
		c.Check(!strings.Contains(body, "created") && !strings.Contains(body, "<name>"), "201 XML success fragments discarded: %s", body)
		checkXMLError(c, w, http.StatusUnprocessableEntity, "boom-bad")
		c.Check(w.Header().Get("X-Keep") == "business-header", "business headers retained on XML error path")
		c.Check(w.Header().Get("ETag") == "", "ETag removed on XML error path")

		// Data writer writes a partial fragment then fails on the success
		// document; the fragment is discarded and the error envelope is
		// encoded by the same negotiated writer on its next call.
		rPartial := routing.New()
		rPartial.Use(content.NegotiatedResponse(content.JSON, flakyMIME))
		rPartial.Get("/partial", func(c *routing.Context) error {
			return c.Write(contractItem{Name: "partial"})
		})
		flakyWriter.mu.Lock()
		flakyWriter.Calls = 0
		flakyWriter.mu.Unlock()

		w = doRequest(rPartial, "/partial", flakyMIME)
		body = w.Body.String()
		c.Check(w.Code == http.StatusInternalServerError, "encoder partial failure -> composed 500, got %d body=%s", w.Code, body)
		c.Check(!strings.Contains(body, flakyWriter.Partial), "partial encoder fragment discarded: %s", body)
		var env contractErrorBody
		c.Check(json.Unmarshal(w.Body.Bytes(), &env) == nil, "composed error envelope encoded after partial failure: %s", body)
		c.Check(env.Status == http.StatusInternalServerError && env.Message == "flaky encode failed",
			"plain encoder error renders as 500 with its message, got %+v", env)
		c.Check(w.Header().Get("Content-Type") == flakyMIME, "negotiated format retained for error document, ct=%q", w.Header().Get("Content-Type"))
		flakyWriter.mu.Lock()
		flakyCalls := flakyWriter.Calls
		flakyWriter.mu.Unlock()
		c.Check(flakyCalls == 2, "writer called once for success and once for the error envelope (no recursion), calls=%d", flakyCalls)

		// The error representation itself cannot be encoded: only an empty 500
		// is sent, representation headers are cleared, and encoding is not
		// retried recursively.
		rBroken := routing.New()
		rBroken.Use(content.NegotiatedResponse(brokenMIME))
		rBroken.Get("/broken", func(c *routing.Context) error {
			return c.Write(contractItem{Name: "x"})
		})
		brokenWriter.mu.Lock()
		brokenWriter.Calls = 0
		brokenWriter.mu.Unlock()

		w = doRequest(rBroken, "/broken", brokenMIME)
		c.Check(w.Code == http.StatusInternalServerError, "error encoding failure -> empty 500, got %d", w.Code)
		c.Check(w.Body.Len() == 0, "fallback 500 body must be empty, got %q", w.Body.String())
		c.Check(w.Header().Get("Content-Type") == "", "representation Content-Type cleared on fallback, got %q", w.Header().Get("Content-Type"))
		c.Check(w.Header().Get("Content-Length") == "", "Content-Length cleared on fallback, got %q", w.Header().Get("Content-Length"))
		c.Check(!strings.Contains(w.Body.String(), brokenWriter.Fragment), "broken writer fragment must not leak")
		c.Check(strings.Contains(w.Header().Get("Vary"), "Accept"), "Vary merge still applied to fallback 500, Vary=%q", w.Header().Get("Vary"))
		brokenWriter.mu.Lock()
		brokenCalls := brokenWriter.Calls
		brokenWriter.mu.Unlock()
		c.Check(brokenCalls == 2, "broken writer invoked once for success and once for envelope; no recursive retry, calls=%d", brokenCalls)
	})
}

// TestErrorComposition verifies identical negotiated error output for both
// fault.ErrorHandler placements (with conversion functions), for plain errors,
// for the Router fallback, and isolation across consecutive requests on one
// pooled Router/Context.
func TestErrorComposition(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		registerContractWriters()

		converter := func(prefix string) fault.ConvertErrorFunc {
			return func(_ *routing.Context, err error) error {
				return routing.NewHTTPError(http.StatusTeapot, prefix+err.Error())
			}
		}
		failingRoute := func(c *routing.Context) error {
			if err := c.WriteWithStatus(contractItem{Name: "success-fragment"}, http.StatusCreated); err != nil {
				return err
			}
			return routing.NewHTTPError(http.StatusUnprocessableEntity, "original-bad")
		}

		// E1: fault.ErrorHandler registered BEFORE NegotiatedResponse, with a
		// conversion function; JSON request.
		rBefore := routing.New()
		rBefore.Use(fault.ErrorHandler(nil, converter("converted:")))
		rBefore.Use(content.NegotiatedResponse(content.JSON, content.XML))
		rBefore.Get("/e", failingRoute)

		w := doRequest(rBefore, "/e", content.JSON)
		c.Check(w.Code == http.StatusTeapot, "fault-before+converter JSON uses converted status 418, got %d body=%s", w.Code, w.Body.String())
		checkJSONError(c, w, http.StatusTeapot, "converted:original-bad")
		c.Check(!strings.Contains(w.Body.String(), "success-fragment"), "fault-before JSON discards staged success fragment: %s", w.Body.String())
		c.Check(strings.HasPrefix(w.Header().Get("Content-Type"), content.JSON), "fault-before JSON Content-Type=%q", w.Header().Get("Content-Type"))
		c.Check(strings.Contains(w.Header().Get("Vary"), "Accept"), "fault-before JSON Vary merged")

		// E1b: same topology, XML request.
		w = doRequest(rBefore, "/e", content.XML)
		c.Check(w.Code == http.StatusTeapot, "fault-before+converter XML uses converted status 418, got %d", w.Code)
		checkXMLError(c, w, http.StatusTeapot, "converted:original-bad")
		c.Check(!strings.Contains(w.Body.String(), "success-fragment"), "fault-before XML discards staged success fragment: %s", w.Body.String())
		c.Check(strings.HasPrefix(w.Header().Get("Content-Type"), content.XML), "fault-before XML Content-Type=%q", w.Header().Get("Content-Type"))

		// E2: fault.ErrorHandler registered AFTER NegotiatedResponse, with a
		// conversion function; JSON and XML.
		rAfter := routing.New()
		rAfter.Use(content.NegotiatedResponse(content.JSON, content.XML))
		rAfter.Use(fault.ErrorHandler(nil, converter("after:")))
		rAfter.Get("/e", failingRoute)

		w = doRequest(rAfter, "/e", content.JSON)
		c.Check(w.Code == http.StatusTeapot, "fault-after+converter JSON uses converted status 418, got %d body=%s", w.Code, w.Body.String())
		checkJSONError(c, w, http.StatusTeapot, "after:original-bad")
		c.Check(!strings.Contains(w.Body.String(), "success-fragment"), "fault-after JSON discards staged success fragment")
		c.Check(strings.Count(w.Body.String(), `"status"`) == 1, "fault-after JSON emits exactly one error document")

		w = doRequest(rAfter, "/e", content.XML)
		c.Check(w.Code == http.StatusTeapot, "fault-after+converter XML uses converted status 418, got %d", w.Code)
		checkXMLError(c, w, http.StatusTeapot, "after:original-bad")
		c.Check(!strings.Contains(w.Body.String(), "success-fragment"), "fault-after XML discards staged success fragment")

		// E3: fault after, no converter, plain error -> 500 with Error() message.
		rPlainAfter := routing.New()
		rPlainAfter.Use(content.NegotiatedResponse(content.JSON))
		rPlainAfter.Use(fault.ErrorHandler(nil))
		rPlainAfter.Get("/plain", func(c *routing.Context) error {
			return errors.New("plain-boom")
		})
		w = doRequest(rPlainAfter, "/plain", "")
		c.Check(w.Code == http.StatusInternalServerError, "plain error via fault-after -> 500, got %d", w.Code)
		checkJSONError(c, w, http.StatusInternalServerError, "plain-boom")

		// E3b: fault before, no converter, plain error rendered as XML.
		rPlainBefore := routing.New()
		rPlainBefore.Use(fault.ErrorHandler(nil))
		rPlainBefore.Use(content.NegotiatedResponse(content.JSON, content.XML))
		rPlainBefore.Get("/plain", func(c *routing.Context) error {
			return errors.New("plain-boom-xml")
		})
		w = doRequest(rPlainBefore, "/plain", content.XML)
		c.Check(w.Code == http.StatusInternalServerError, "plain error via fault-before -> 500, got %d", w.Code)
		checkXMLError(c, w, http.StatusInternalServerError, "plain-boom-xml")

		// E4: no fault at all -> the Router fallback must produce the same
		// negotiated error format and a single output for unmatched routes.
		rFallback := routing.New()
		rFallback.Use(content.NegotiatedResponse(content.JSON, content.XML))
		rFallback.Get("/ok", func(c *routing.Context) error {
			return c.Write(contractItem{Name: "ok"})
		})

		w = doRequest(rFallback, "/missing", content.JSON)
		c.Check(w.Code == http.StatusNotFound, "Router fallback 404 JSON status, got %d", w.Code)
		checkJSONError(c, w, http.StatusNotFound, http.StatusText(http.StatusNotFound))
		c.Check(strings.Contains(w.Header().Get("Vary"), "Accept"), "Router fallback 404 merges Vary")

		w = doRequest(rFallback, "/missing", content.XML)
		c.Check(w.Code == http.StatusNotFound, "Router fallback 404 XML status, got %d", w.Code)
		checkXMLError(c, w, http.StatusNotFound, http.StatusText(http.StatusNotFound))

		w = doRequest(rFallback, "/ok", "")
		c.Check(w.Code == http.StatusOK && strings.Contains(w.Body.String(), `"name":"ok"`),
			"registered route still serves success around fallback requests, code=%d body=%s", w.Code, w.Body.String())

		// E5: consecutive requests on one Router (and its pooled Context) must
		// not carry staged data or negotiation results between requests.
		rIso := routing.New()
		rIso.Use(content.NegotiatedResponse(content.JSON, content.XML))
		rIso.Get("/item", func(c *routing.Context) error {
			return c.Write(contractItem{Name: "item"})
		})
		rIso.Get("/fail", func(c *routing.Context) error {
			_ = c.WriteWithStatus(contractItem{Name: "dirty"}, http.StatusCreated)
			return routing.NewHTTPError(http.StatusUnprocessableEntity, "iso-fail")
		})

		w1 := doRequest(rIso, "/item", content.XML)
		c.Check(w1.Code == 200 && strings.Contains(w1.Body.String(), "<name>item</name>"),
			"isolation req1 XML success: code=%d body=%s", w1.Code, w1.Body.String())

		w2 := doRequest(rIso, "/item", "")
		c.Check(w2.Code == 200 && w2.Header().Get("Content-Type") == "application/json" &&
			strings.Contains(w2.Body.String(), `"name":"item"`),
			"isolation req2 no Accept -> fresh JSON choice (no XML leakage): code=%d ct=%q body=%s",
			w2.Code, w2.Header().Get("Content-Type"), w2.Body.String())

		w3 := doRequest(rIso, "/item", "image/gif")
		c.Check(w3.Code == http.StatusNotAcceptable && w3.Body.Len() == 0,
			"isolation req3 unsupported Accept -> empty 406 with no leaked body: code=%d body=%q", w3.Code, w3.Body.String())

		w4 := doRequest(rIso, "/item", content.JSON)
		c.Check(w4.Code == 200 && strings.HasPrefix(w4.Header().Get("Content-Type"), content.JSON) &&
			strings.Contains(w4.Body.String(), `"name":"item"`),
			"isolation req4 JSON success after 406: code=%d body=%s", w4.Code, w4.Body.String())

		w5 := doRequest(rIso, "/fail", content.JSON)
		checkJSONError(c, w5, http.StatusUnprocessableEntity, "iso-fail")
		c.Check(!strings.Contains(w5.Body.String(), "dirty"), "isolation req5 failure discards its own 201 fragment")

		w6 := doRequest(rIso, "/item", content.XML)
		c.Check(w6.Code == 200 && strings.Contains(w6.Body.String(), "<name>item</name>") &&
			!strings.Contains(w6.Body.String(), "iso-fail"),
			"isolation req6 clean XML success after a failed request: code=%d body=%s", w6.Code, w6.Body.String())

		w7 := doRequest(rIso, "/fail", content.XML)
		checkXMLError(c, w7, http.StatusUnprocessableEntity, "iso-fail")

		w8 := doRequest(rIso, "/item", content.JSON)
		c.Check(w8.Code == 200 && strings.Contains(w8.Body.String(), `"name":"item"`) &&
			!strings.Contains(w8.Body.String(), "iso-fail"),
			"isolation req8 clean JSON success after XML failure: code=%d body=%s", w8.Code, w8.Body.String())
	})
}
