// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: © 2015 LabStack LLC and Echo contributors

package echo_test

import (
	"bytes"
	"encoding/json"
	"errors"
	"mime/multipart"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"

	"github.com/labstack/echo/v5"
)

// Compile-time assertion that the default binder exposes the traced API.
var _ echo.TraceBinder = (*echo.DefaultBinder)(nil)

// TraceDocumentRequest is the canonical three-source request object from the
// task spec: one field carries path/query/json tags at once, plus a sensitive
// field whose raw value must never appear in the trace.
type TraceDocumentRequest struct {
	DocumentID string `path:"documentID" param:"documentID" query:"documentID" json:"documentID"`
	Display    string `query:"display" json:"display"`
	Password   string `json:"password"`
}

func newTraceTestContext(t *testing.T, method, target, body, contentType string, pathValues ...echo.PathValue) (*echo.Context, *httptest.ResponseRecorder, *echo.Echo) {
	t.Helper()
	var req *http.Request
	if body != "" {
		req = httptest.NewRequest(method, target, strings.NewReader(body))
	} else {
		req = httptest.NewRequest(method, target, nil)
	}
	if contentType != "" {
		req.Header.Set(echo.HeaderContentType, contentType)
	}
	rec := httptest.NewRecorder()
	e := echo.New()
	c := e.NewContext(req, rec)
	if len(pathValues) > 0 {
		c.SetPathValues(echo.PathValues(pathValues))
	}
	return c, rec, e
}

// TestBindWithTrace_ThreeSourceConflict verifies path -> query -> body order,
// the per-field override history and the global occurrence order for a request
// object that tags the same field for all three sources.
func TestBindWithTrace_ThreeSourceConflict(t *testing.T) {
	body := `{"documentID":"body-doc","display":"compact","password":"super-secret-123"}`
	c, _, _ := newTraceTestContext(t, http.MethodGet,
		"/documents/doc-path?documentID=query-doc&display=full",
		body, echo.MIMEApplicationJSON,
		echo.PathValue{Name: "documentID", Value: "doc-path"})

	var req TraceDocumentRequest
	trace, err := c.BindWithTrace(&req)
	require.NoError(t, err)
	require.NotNil(t, trace)

	// Default traced binding keeps the legacy last-source-wins precedence.
	assert.Equal(t, "body-doc", req.DocumentID)
	assert.Equal(t, "compact", req.Display)
	assert.Equal(t, "super-secret-123", req.Password)

	doc := trace.Field("DocumentID")
	require.NotNil(t, doc, "canonical path field must be indexed")
	require.Len(t, doc.Occurrences, 3, "path/query/json each occur once")
	assert.Equal(t, echo.BindSourcePath, doc.Occurrences[0].Source)
	assert.Equal(t, echo.BindPresenceValue, doc.Occurrences[0].Presence)
	assert.Equal(t, echo.BindSourceQuery, doc.Occurrences[1].Source)
	assert.Equal(t, echo.BindPresenceValue, doc.Occurrences[1].Presence)
	assert.Equal(t, echo.BindSourceJSON, doc.Occurrences[2].Source)
	assert.Equal(t, echo.BindPresenceValue, doc.Occurrences[2].Presence)
	// Global orders follow phase then struct declaration order:
	// DocumentID/path=1, DocumentID/query=2, Display/query=3,
	// DocumentID/json=4, Display/json=5, Password/json=6.
	assert.Equal(t, []int{1, 2, 4}, []int{doc.Occurrences[0].Order, doc.Occurrences[1].Order, doc.Occurrences[2].Order})
	require.NotNil(t, doc.Final)
	assert.Equal(t, echo.BindSourceJSON, doc.Final.Source)
	assert.Equal(t, 4, doc.Final.Order)
	assert.Equal(t, echo.BindSourceJSON, trace.FinalSource("DocumentID"))

	display := trace.FindField("display")
	require.NotNil(t, display)
	require.Len(t, display.Occurrences, 2)
	assert.Equal(t, echo.BindSourceQuery, display.Occurrences[0].Source)
	assert.Equal(t, echo.BindSourceJSON, display.Occurrences[1].Source)
	assert.Equal(t, "Display", display.FieldPath)
	assert.Equal(t, []int{3, 5}, []int{display.Occurrences[0].Order, display.Occurrences[1].Order})

	// Global records are numbered consecutively in processing order.
	require.Len(t, trace.Records, 6)
	for i, rec := range trace.Records {
		assert.Equal(t, i+1, rec.Order, "orders must be monotonic and gap-free")
		assert.NotEmpty(t, rec.FieldPath)
		assert.NotEmpty(t, rec.Source)
	}
	assert.Equal(t, "Password", trace.Records[5].FieldPath)
	assert.Equal(t, echo.BindSourceJSON, trace.Records[5].Source)

	// The trace must not contain raw values, especially secrets.
	rawTrace, err := json.Marshal(trace)
	require.NoError(t, err)
	traceJSON := string(rawTrace)
	for _, secret := range []string{"super-secret-123", "body-doc", "query-doc", "doc-path", "compact", "full"} {
		assert.NotContains(t, traceJSON, secret, "trace must not record raw value %q", secret)
	}
}

// TestBindWithTrace_PolicyDeniesPathOverrideByBody is the headline business
// rule from the spec: the path-owned documentID cannot be rewritten by the
// JSON body, while the body is allowed to override the query display option.
func TestBindWithTrace_PolicyDeniesPathOverrideByBody(t *testing.T) {
	body := `{"documentID":"body-doc","display":"compact"}`
	c, _, _ := newTraceTestContext(t, http.MethodGet,
		"/documents/doc-path?documentID=query-doc&display=full",
		body, echo.MIMEApplicationJSON,
		echo.PathValue{Name: "documentID", Value: "doc-path"})

	req := &TraceDocumentRequest{DocumentID: "PREEXISTING-DOC", Display: "PRE-DISPLAY"}
	policy := echo.DenyOverrides(echo.OverrideRule{
		Field: "DocumentID", From: echo.BindSourcePath, To: echo.BindSourceJSON,
	})

	trace, err := c.BindWithTrace(req, echo.WithOverridePolicy(policy))
	require.Error(t, err)

	var overrideErr *echo.BindOverrideError
	require.True(t, errors.As(err, &overrideErr), "expected *BindOverrideError, got %T: %v", err, err)
	assert.Equal(t, "DocumentID", overrideErr.BindFieldPath())
	assert.Equal(t, "documentID", overrideErr.WireName)
	assert.Equal(t, echo.BindSourceJSON, overrideErr.Source)
	assert.Equal(t, echo.BindSourceQuery, overrideErr.FromSource, "query was the last winner before the body attempt")
	assert.Equal(t, 4, overrideErr.Order)
	assert.True(t, errors.Is(err, echo.ErrBindOverrideDenied))

	var pathErr echo.BindPathError
	require.True(t, errors.As(err, &pathErr))
	assert.Equal(t, "DocumentID", pathErr.BindFieldPath())

	// Atomicity: the target keeps its pre-call content.
	assert.Equal(t, "PREEXISTING-DOC", req.DocumentID)
	assert.Equal(t, "PRE-DISPLAY", req.Display)
	assert.Empty(t, req.Password)

	// The partial trace explains the history that led to the denial; the
	// rejected occurrence itself is not appended.
	require.NotNil(t, trace)
	doc := trace.Field("DocumentID")
	require.NotNil(t, doc)
	require.Len(t, doc.Occurrences, 2)
	assert.Equal(t, echo.BindSourcePath, doc.Occurrences[0].Source)
	assert.Equal(t, echo.BindSourceQuery, doc.Occurrences[1].Source)
}

// TestBindWithTrace_PolicyAllowsBodyOverQueryDisplay proves the policy is
// field/source specific: the same path-lock rule does not block the body from
// overriding the query-supplied display option.
func TestBindWithTrace_PolicyAllowsBodyOverQueryDisplay(t *testing.T) {
	body := `{"display":"compact"}`
	c, _, _ := newTraceTestContext(t, http.MethodGet,
		"/documents/doc-path?display=full",
		body, echo.MIMEApplicationJSON,
		echo.PathValue{Name: "documentID", Value: "doc-path"})

	req := &TraceDocumentRequest{}
	policy := echo.DenyOverrides(echo.OverrideRule{
		Field: "DocumentID", From: echo.BindSourcePath, To: echo.BindSourceJSON,
	})

	trace, err := c.BindWithTrace(req, echo.WithOverridePolicy(policy))
	require.NoError(t, err)
	assert.Equal(t, "doc-path", req.DocumentID, "path value survives (body omitted the field)")
	assert.Equal(t, "compact", req.Display, "body may override query display")
	assert.Equal(t, echo.BindSourcePath, trace.FinalSource("DocumentID"))
	assert.Equal(t, echo.BindSourceJSON, trace.FinalSource("Display"))
}

// TestBindWithTrace_PolicyCanLockPathFieldAgainstQueryToo exercises a rule
// pair that rejects the query override of a path-owned field at phase 2.
func TestBindWithTrace_PolicyCanLockPathFieldAgainstQueryToo(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet,
		"/documents/doc-path?documentID=query-doc", "", "",
		echo.PathValue{Name: "documentID", Value: "doc-path"})

	req := &TraceDocumentRequest{DocumentID: "BEFORE"}
	policy := echo.DenyOverrides(
		echo.OverrideRule{Field: "DocumentID", From: echo.BindSourcePath, To: echo.BindSourceQuery},
		echo.OverrideRule{Field: "DocumentID", From: echo.BindSourcePath, To: echo.BindSourceJSON},
	)

	_, err := c.BindWithTrace(req, echo.WithOverridePolicy(policy))
	require.Error(t, err)
	var overrideErr *echo.BindOverrideError
	require.True(t, errors.As(err, &overrideErr))
	assert.Equal(t, "DocumentID", overrideErr.BindFieldPath())
	assert.Equal(t, echo.BindSourceQuery, overrideErr.Source)
	assert.Equal(t, echo.BindSourcePath, overrideErr.FromSource)
	assert.Equal(t, 2, overrideErr.Order)
	assert.Equal(t, "BEFORE", req.DocumentID, "target untouched on failure")
}

// TracePresenceRequest covers the four required presence distinctions plus
// pointer and pre-existing-value behavior.
type TracePresenceRequest struct {
	Note    *string `json:"note"`
	Missing *int    `json:"missing"`
	Count   int     `json:"count"`
	Name    string  `json:"name"`
	Flag    bool    `json:"flag"`
	Label   string  `query:"label"`
	Page    int     `query:"page"`
	Nick    *string `query:"nickname"`
}

// TestBindWithTrace_PresenceClasses verifies missing / explicit zero / empty
// string / JSON null are classified from the raw token, not from value diffs.
func TestBindWithTrace_PresenceClasses(t *testing.T) {
	existingNote := "existing-note"
	existingMissing := 99
	req := &TracePresenceRequest{
		Note:    &existingNote,
		Missing: &existingMissing,
		Count:   7,
		Name:    "pre-name",
		Flag:    true,
		Page:    9,
	}

	body := `{"note":null,"missing":42,"count":0,"name":"","flag":false}`
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/p?label=&page=0&nickname=", body, echo.MIMEApplicationJSON)

	trace, err := c.BindWithTrace(req)
	require.NoError(t, err)

	// JSON null assigns nil to the pointer (distinct from absent).
	assert.Nil(t, req.Note, "explicit JSON null must set *string to nil")
	// Explicit zero values overwrite non-zero pre-call values.
	assert.Equal(t, 0, req.Count)
	assert.False(t, req.Flag)
	// Empty JSON string.
	assert.Equal(t, "", req.Name)
	// A present non-zero JSON value binds normally.
	require.NotNil(t, req.Missing)
	assert.Equal(t, 42, *req.Missing)
	// Query empty string and explicit zero.
	assert.Equal(t, "", req.Label)
	assert.Equal(t, 0, req.Page)
	require.NotNil(t, req.Nick)
	assert.Equal(t, "", *req.Nick)

	assert.Equal(t, echo.BindPresenceNull, trace.Presence("Note", echo.BindSourceJSON))
	assert.Equal(t, echo.BindPresenceZero, trace.Presence("Count", echo.BindSourceJSON))
	assert.Equal(t, echo.BindPresenceEmpty, trace.Presence("Name", echo.BindSourceJSON))
	assert.Equal(t, echo.BindPresenceZero, trace.Presence("Flag", echo.BindSourceJSON))
	assert.Equal(t, echo.BindPresenceValue, trace.Presence("Missing", echo.BindSourceJSON))
	assert.Equal(t, echo.BindPresenceEmpty, trace.Presence("Label", echo.BindSourceQuery))
	assert.Equal(t, echo.BindPresenceZero, trace.Presence("Page", echo.BindSourceQuery))
	assert.Equal(t, echo.BindPresenceEmpty, trace.Presence("Nick", echo.BindSourceQuery))

	// Label has no json tag and the body has no label key: JSON is missing.
	assert.Equal(t, echo.BindPresenceAbsent, trace.Presence("Label", echo.BindSourceJSON))
	// A field never encountered in any source has no field trace.
	assert.Nil(t, trace.Field("NoSuchField"))

	// The zero/empty records are real assignments even though the final value
	// equals the Go zero value; the trace carries their occurrence history.
	count := trace.Field("Count")
	require.NotNil(t, count)
	require.Len(t, count.Occurrences, 1)
	assert.Equal(t, echo.BindPresenceZero, count.Occurrences[0].Presence)
}

// TraceConvertRequest exercises conversion failures across sources and types.
type TraceConvertRequest struct {
	Age  int       `query:"age" json:"age"`
	Name string    `query:"name" json:"name"`
	Nums []int     `query:"n" json:"nums"`
	Code TraceCode `path:"code" param:"code" json:"code"`
	When time.Time `query:"when"`
}

// TraceCode is a custom BindUnmarshaler (string-source conversion).
type TraceCode string

func (c *TraceCode) UnmarshalParam(param string) error {
	if param == "bad" {
		return errors.New("code must not be 'bad'")
	}
	*c = TraceCode(param)
	return nil
}

// TraceTextValue implements encoding.TextUnmarshaler.
type TraceTextValue struct{ V string }

func (v *TraceTextValue) UnmarshalText(text []byte) error {
	if string(text) == "invalid" {
		return errors.New("bad text value")
	}
	v.V = string(text)
	return nil
}

type TraceTextRequest struct {
	Token TraceTextValue `query:"token"`
}

func assertBindPathError(t *testing.T, err error, wantPath, wantWire string, wantSource echo.BindSource) *echo.BindFieldError {
	t.Helper()
	var fieldErr *echo.BindFieldError
	require.True(t, errors.As(err, &fieldErr), "expected *BindFieldError, got %T: %v", err, err)
	assert.Equal(t, wantPath, fieldErr.BindFieldPath())
	assert.Equal(t, wantWire, fieldErr.WireName)
	assert.Equal(t, wantSource, fieldErr.Source)
	var pathErr echo.BindPathError
	require.True(t, errors.As(err, &pathErr))
	assert.Equal(t, wantPath, pathErr.BindFieldPath())
	return fieldErr
}

// TestBindWithTrace_ConversionFailureQueryScalar verifies a scalar parse
// failure is located at the canonical path and rolls the target back.
func TestBindWithTrace_ConversionFailureQueryScalar(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/?age=not-a-number&name=ok", "", "")
	req := &TraceConvertRequest{Age: 42, Name: "keep"}

	trace, err := c.BindWithTrace(req)
	assertBindPathError(t, err, "Age", "age", echo.BindSourceQuery)
	assert.ErrorContains(t, err, "Age")
	// Atomic rollback: no commit happened.
	assert.Equal(t, 42, req.Age)
	assert.Equal(t, "keep", req.Name)
	require.NotNil(t, trace) // partial trace is returned alongside the error
}

// TestBindWithTrace_ConversionFailureJSON verifies JSON type errors are
// reported on the same canonical path scheme.
func TestBindWithTrace_ConversionFailureJSON(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/", `{"age":"abc"}`, echo.MIMEApplicationJSON)
	req := &TraceConvertRequest{Age: 7}

	_, err := c.BindWithTrace(req)
	assertBindPathError(t, err, "Age", "age", echo.BindSourceJSON)
	assert.Equal(t, 7, req.Age, "target untouched after JSON conversion failure")
}

// TestBindWithTrace_ConversionFailureSliceMidway ensures a failure while
// converting the second slice element is located at the slice field path and
// does not partially commit the slice.
func TestBindWithTrace_ConversionFailureSliceMidway(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/?n=1&n=bad&n=3", "", "")
	req := &TraceConvertRequest{Nums: []int{9}}

	_, err := c.BindWithTrace(req)
	assertBindPathError(t, err, "Nums", "n", echo.BindSourceQuery)
	assert.Equal(t, []int{9}, req.Nums, "pre-call slice must be preserved")
}

// TestBindWithTrace_CustomUnmarshalerFailure covers BindUnmarshaler on a path
// parameter and TextUnmarshaler on a query parameter, plus their happy path.
func TestBindWithTrace_CustomUnmarshalerFailure(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/items/bad", "", "",
		echo.PathValue{Name: "code", Value: "bad"})
	req := &TraceConvertRequest{}

	_, err := c.BindWithTrace(req)
	assertBindPathError(t, err, "Code", "code", echo.BindSourcePath)

	c2, _, _ := newTraceTestContext(t, http.MethodGet, "/?token=invalid", "", "")
	req2 := &TraceTextRequest{}
	_, err = c2.BindWithTrace(req2)
	assertBindPathError(t, err, "Token", "token", echo.BindSourceQuery)
	assert.Empty(t, req2.Token.V)

	// Happy path for the custom unmarshalers.
	c3, _, _ := newTraceTestContext(t, http.MethodGet, "/items/good-code?token=ok-text", "", "",
		echo.PathValue{Name: "code", Value: "good-code"})
	req3 := &TraceConvertRequest{}
	trace, err := c3.BindWithTrace(req3)
	require.NoError(t, err)
	assert.Equal(t, TraceCode("good-code"), req3.Code)
	require.NotNil(t, trace.Field("Code"))
}

// TraceEmbedA/TraceEmbedB are two anonymous embeds that promote the same wire
// names; the canonical Go path disambiguates them. The colliding wire name is
// declared explicitly for path/query; for JSON the fields rely on the
// encoding/json-style Go-name case-insensitive fallback ("ID" matches "id"),
// which keeps the fixture free of duplicate json tag values.
type TraceEmbedA struct {
	ID   string `path:"id" param:"id" query:"id"`
	TagA string `query:"tagA" json:"tagA"`
}

type TraceEmbedB struct {
	ID   string `path:"id" param:"id" query:"id"`
	TagB string `query:"tagB" json:"tagB"`
}

type TraceCollisionRequest struct {
	TraceEmbedA
	TraceEmbedB
	Top string `query:"top" json:"top"`
}

// TestBindWithTrace_EmbeddedFieldNameCollision verifies duplicate promoted wire
// names in two anonymous embeds get distinct canonical field paths and full
// histories, and that a policy can target one embed's field alone.
func TestBindWithTrace_EmbeddedFieldNameCollision(t *testing.T) {
	body := `{"id":"body-id","tagA":"json-a","tagB":"json-b","top":"json-top"}`
	c, _, _ := newTraceTestContext(t, http.MethodGet,
		"/c/id-path?id=query-id&tagA=query-a&tagB=query-b&top=query-top",
		body, echo.MIMEApplicationJSON,
		echo.PathValue{Name: "id", Value: "id-path"})

	req := &TraceCollisionRequest{}
	trace, err := c.BindWithTrace(req)
	require.NoError(t, err)

	// Both embeds receive the same wire values (the traced walker resolves each
	// Go field path independently, like bindData's recursion).
	assert.Equal(t, "body-id", req.TraceEmbedA.ID)
	assert.Equal(t, "body-id", req.TraceEmbedB.ID)
	assert.Equal(t, "json-a", req.TraceEmbedA.TagA)
	assert.Equal(t, "json-b", req.TraceEmbedB.TagB)
	assert.Equal(t, "json-top", req.Top)

	aID := trace.Field("TraceEmbedA.ID")
	bID := trace.Field("TraceEmbedB.ID")
	require.NotNil(t, aID, "colliding embed A field must have a canonical path")
	require.NotNil(t, bID, "colliding embed B field must have a canonical path")
	require.Len(t, aID.Occurrences, 3)
	require.Len(t, bID.Occurrences, 3)
	assert.Equal(t, echo.BindSourcePath, aID.Occurrences[0].Source)
	assert.Equal(t, echo.BindSourceQuery, aID.Occurrences[1].Source)
	assert.Equal(t, echo.BindSourceJSON, aID.Occurrences[2].Source)
	assert.Equal(t, echo.BindSourcePath, bID.Occurrences[0].Source)
	assert.Equal(t, echo.BindSourceJSON, bID.Occurrences[2].Source)
	// Orders are globally increasing along each field's history.
	assert.Less(t, aID.Occurrences[0].Order, aID.Occurrences[1].Order)
	assert.Less(t, aID.Occurrences[1].Order, aID.Occurrences[2].Order)

	// A policy scoped to embed A's canonical path rejects only A's body
	// override; B's identical wire field is unaffected until the rollback.
	c2, _, _ := newTraceTestContext(t, http.MethodGet,
		"/c/id-path?id=query-id",
		`{"id":"body-id"}`, echo.MIMEApplicationJSON,
		echo.PathValue{Name: "id", Value: "id-path"})
	req2 := &TraceCollisionRequest{
		TraceEmbedA: TraceEmbedA{ID: "before-a"},
		TraceEmbedB: TraceEmbedB{ID: "before-b"},
	}
	policy := echo.DenyOverrides(echo.OverrideRule{
		Field: "TraceEmbedA.ID", From: echo.BindSourcePath, To: echo.BindSourceJSON,
	})
	_, err = c2.BindWithTrace(req2, echo.WithOverridePolicy(policy))
	require.Error(t, err)
	var overrideErr *echo.BindOverrideError
	require.True(t, errors.As(err, &overrideErr))
	assert.Equal(t, "TraceEmbedA.ID", overrideErr.BindFieldPath())
	// Whole bind rolled back: both embeds keep pre-call content.
	assert.Equal(t, "before-a", req2.TraceEmbedA.ID)
	assert.Equal(t, "before-b", req2.TraceEmbedB.ID)
}

// TracePtrEmbed is reached through a nil anonymous pointer embed.
type TracePtrEmbed struct {
	X string `query:"x" json:"x"`
}

type TracePtrEmbedRequest struct {
	*TracePtrEmbed
	Y string `query:"y" json:"y"`
}

// TestBindWithTrace_NilAnonymousPointerEmbed verifies nil anonymous pointer
// embeds are allocated and their promoted fields are traced with a path.
func TestBindWithTrace_NilAnonymousPointerEmbed(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/p?x=hello&y=world", "", "")
	req := &TracePtrEmbedRequest{} // nil *TracePtrEmbed

	trace, err := c.BindWithTrace(req)
	require.NoError(t, err)
	require.NotNil(t, req.TracePtrEmbed)
	assert.Equal(t, "hello", req.TracePtrEmbed.X)
	assert.Equal(t, "world", req.Y)

	field := trace.Field("TracePtrEmbed.X")
	require.NotNil(t, field)
	require.Len(t, field.Occurrences, 1)
	assert.Equal(t, echo.BindSourceQuery, field.Occurrences[0].Source)
	assert.Equal(t, "x", field.Occurrences[0].WireName)
}

// TestBindWithTrace_LegacyBindUnchanged ensures the classic Bind path still
// performs plain last-wins binding for the same three-tag object.
func TestBindWithTrace_LegacyBindUnchanged(t *testing.T) {
	body := `{"documentID":"body-doc","display":"body-display"}`
	c, _, _ := newTraceTestContext(t, http.MethodGet,
		"/documents/doc-path?documentID=query-doc&display=query-display",
		body, echo.MIMEApplicationJSON,
		echo.PathValue{Name: "documentID", Value: "doc-path"})

	var req TraceDocumentRequest
	require.NoError(t, c.Bind(&req))
	assert.Equal(t, "body-doc", req.DocumentID)
	assert.Equal(t, "body-display", req.Display)
}

// TestBind_LegacyBindRecognizesPathTag ensures the explicit `path` tag is an
// accepted alias of the historical `param` tag on the unchanged legacy Bind.
func TestBind_LegacyBindRecognizesPathTag(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/items/p-1", "", "",
		echo.PathValue{Name: "documentID", Value: "p-1"})

	var dst struct {
		DocumentID string `path:"documentID"`
	}
	require.NoError(t, c.Bind(&dst))
	assert.Equal(t, "p-1", dst.DocumentID)
}

// TracePlainBinder is a Binder that does not implement TraceBinder.
type TracePlainBinder struct{}

func (TracePlainBinder) Bind(_ *echo.Context, _ any) error { return nil }

// TestContext_BindWithTrace_UnsupportedBinder verifies the Context integration
// reports a clear error for third-party binders without the traced extension.
func TestContext_BindWithTrace_UnsupportedBinder(t *testing.T) {
	e := echo.New()
	e.Binder = TracePlainBinder{}
	req := httptest.NewRequest(http.MethodGet, "/?a=1", nil)
	c := e.NewContext(req, httptest.NewRecorder())

	var dst struct {
		A string `query:"a"`
	}
	trace, err := c.BindWithTrace(&dst)
	assert.Nil(t, trace)
	assert.ErrorIs(t, err, echo.ErrBindTraceUnsupported)
}

// TestBindWithTrace_InvalidTarget verifies target validation.
func TestBindWithTrace_InvalidTarget(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/", "", "")
	var s string
	_, err := c.BindWithTrace(s)
	require.Error(t, err)

	_, err = c.BindWithTrace(nil)
	require.Error(t, err)
}

// TestBindWithTrace_MapTarget verifies map destinations keep working and are
// traced per key, including a nil map that must be allocated and committed.
func TestBindWithTrace_MapTarget(t *testing.T) {
	c, _, _ := newTraceTestContext(t, http.MethodGet, "/?a=1&b=two", "", "")
	dst := map[string]string{}
	trace, err := c.BindWithTrace(&dst)
	require.NoError(t, err)
	assert.Equal(t, map[string]string{"a": "1", "b": "two"}, dst)
	require.Len(t, trace.Records, 2)
	assert.Equal(t, "a", trace.Records[0].FieldPath) // keys processed sorted
	assert.Equal(t, echo.BindSourceQuery, trace.Records[0].Source)
	assert.Equal(t, "b", trace.Records[1].FieldPath)

	var nilMap map[string]string
	c2, _, _ := newTraceTestContext(t, http.MethodGet, "/?x=", "", "")
	trace2, err := c2.BindWithTrace(&nilMap)
	require.NoError(t, err)
	assert.Equal(t, map[string]string{"x": ""}, nilMap)
	require.NotNil(t, trace2.Field("x"))
	assert.Equal(t, echo.BindPresenceEmpty, trace2.Presence("x", echo.BindSourceQuery))
}

// TestBindWithTrace_HTTPEndToEnd runs the conflict + policy flow through a
// real Echo route with httptest.ResponseRecorder (no listening port).
func TestBindWithTrace_HTTPEndToEnd(t *testing.T) {
	e := echo.New()
	e.HTTPErrorHandler = echo.DefaultHTTPErrorHandler(true)

	type docRequest struct {
		DocumentID string `path:"documentID" query:"documentID" json:"documentID"`
		Display    string `query:"display" json:"display"`
	}

	var lastTrace *echo.BindTrace
	e.GET("/documents/:documentID", func(c *echo.Context) error {
		req := &docRequest{}
		trace, err := c.BindWithTrace(req, echo.WithOverridePolicy(echo.DenyOverrides(echo.OverrideRule{
			Field: "DocumentID", From: echo.BindSourcePath, To: echo.BindSourceJSON,
		})))
		if err != nil {
			return err
		}
		lastTrace = trace
		return c.JSON(http.StatusOK, map[string]any{
			"documentID": req.DocumentID,
			"display":    req.Display,
			"fields":     len(trace.Fields),
		})
	})

	// Allowed: body overrides query display; path documentID stays authoritative.
	okReq := httptest.NewRequest(http.MethodGet, "/documents/doc-1?display=query-mode",
		strings.NewReader(`{"display":"body-mode"}`))
	okReq.Header.Set(echo.HeaderContentType, echo.MIMEApplicationJSON)
	okRec := httptest.NewRecorder()
	e.ServeHTTP(okRec, okReq)
	assert.Equal(t, http.StatusOK, okRec.Code, okRec.Body.String())
	assert.Contains(t, okRec.Body.String(), `"documentID":"doc-1"`)
	assert.Contains(t, okRec.Body.String(), `"display":"body-mode"`)
	require.NotNil(t, lastTrace)
	assert.Equal(t, echo.BindSourceJSON, lastTrace.FinalSource("Display"))

	// Forbidden: body attempts to rewrite the path-owned documentID -> 409 with
	// the same field path in the error payload.
	badReq := httptest.NewRequest(http.MethodGet, "/documents/doc-2?display=query-mode",
		strings.NewReader(`{"documentID":"body-evil","display":"body-mode"}`))
	badReq.Header.Set(echo.HeaderContentType, echo.MIMEApplicationJSON)
	badRec := httptest.NewRecorder()
	e.ServeHTTP(badRec, badReq)
	assert.Equal(t, http.StatusConflict, badRec.Code)
	body := badRec.Body.String()
	assert.Contains(t, body, "DocumentID")
	assert.Contains(t, body, "documentID")
}

// TestBindWithTrace_MultipartForm verifies multipart fields and file headers
// flow through the traced engine with form-source records and canonical paths.
func TestBindWithTrace_MultipartForm(t *testing.T) {
	var buf bytes.Buffer
	writer := multipart.NewWriter(&buf)
	require.NoError(t, writer.WriteField("name", "doc-name"))
	fileWriter, err := writer.CreateFormFile("file", "report.txt")
	require.NoError(t, err)
	_, err = fileWriter.Write([]byte("hello file"))
	require.NoError(t, err)
	require.NoError(t, writer.Close())

	req := httptest.NewRequest(http.MethodPost, "/upload", &buf)
	req.Header.Set(echo.HeaderContentType, writer.FormDataContentType())
	rec := httptest.NewRecorder()
	c := echo.New().NewContext(req, rec)

	type uploadRequest struct {
		Name string                `form:"name"`
		File *multipart.FileHeader `form:"file"`
	}
	dst := &uploadRequest{}
	trace, err := c.BindWithTrace(dst)
	require.NoError(t, err)

	assert.Equal(t, "doc-name", dst.Name)
	require.NotNil(t, dst.File)
	assert.Equal(t, "report.txt", dst.File.Filename)

	nameField := trace.Field("Name")
	require.NotNil(t, nameField)
	require.Len(t, nameField.Occurrences, 1)
	assert.Equal(t, echo.BindSourceForm, nameField.Occurrences[0].Source)
	assert.Equal(t, "name", nameField.Occurrences[0].WireName)

	fileField := trace.Field("File")
	require.NotNil(t, fileField)
	require.Len(t, fileField.Occurrences, 1)
	assert.Equal(t, echo.BindSourceForm, fileField.Occurrences[0].Source)
	assert.Equal(t, "file", fileField.Occurrences[0].WireName)
}
