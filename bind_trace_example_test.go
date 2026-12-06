// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: © 2015 LabStack LLC and Echo contributors

package echo_test

import (
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"

	"github.com/labstack/echo/v5"
)

// DocumentRequest is the first example request object: the same field carries
// path, query and json tags. A policy keeps the path-owned documentID authoritative
// against a JSON body, while the body is free to override the query display mode.
type DocumentRequest struct {
	DocumentID string `path:"documentID" query:"documentID" json:"documentID"`
	Display    string `query:"display" json:"display"`
}

// ExampleContext_BindWithTrace_documentRequest shows the opt-in traced bind
// with a source-override policy, including the forbidden-override rollback.
func ExampleContext_BindWithTrace_documentRequest() {
	newContext := func(target, body string, pathValues ...echo.PathValue) *echo.Context {
		req := httptest.NewRequest(http.MethodGet, target, strings.NewReader(body))
		req.Header.Set(echo.HeaderContentType, echo.MIMEApplicationJSON)
		c := echo.New().NewContext(req, httptest.NewRecorder())
		c.SetPathValues(echo.PathValues(pathValues))
		return c
	}

	policy := echo.DenyOverrides(echo.OverrideRule{
		Field: "DocumentID", From: echo.BindSourcePath, To: echo.BindSourceJSON,
	})

	// Scenario 1: the body only changes "display", which may override the query
	// value; the path documentID is not touched by the body.
	c1 := newContext("/documents/doc-42?display=full", `{"display":"compact"}`,
		echo.PathValue{Name: "documentID", Value: "doc-42"})
	req1 := &DocumentRequest{}
	trace1, err := c1.BindWithTrace(req1, echo.WithOverridePolicy(policy))
	if err != nil {
		logExampleErr(err)
		return
	}
	fmt.Printf("scenario1 values: documentID=%q display=%q\n", req1.DocumentID, req1.Display)
	for _, f := range trace1.Fields {
		hist := exampleHistory(f)
		fmt.Printf("scenario1 trace: %s history=[%s] final=%s\n", f.FieldPath, hist, f.Final.Source)
	}

	// Scenario 2: the body tries to rewrite the path-owned documentID. The whole
	// bind fails and the target keeps its pre-call (zero) content.
	c2 := newContext("/documents/doc-42?documentID=query-9&display=full",
		`{"documentID":"body-99","display":"compact"}`,
		echo.PathValue{Name: "documentID", Value: "doc-42"})
	req2 := &DocumentRequest{}
	_, err = c2.BindWithTrace(req2, echo.WithOverridePolicy(policy))
	var denied *echo.BindOverrideError
	if errors.As(err, &denied) {
		fmt.Printf("scenario2 denied: field=%s incoming=%s order=%d\n",
			denied.BindFieldPath(), denied.Source, denied.Order)
		fmt.Printf("scenario2 target after rollback: documentID=%q display=%q\n",
			req2.DocumentID, req2.Display)
	} else if err != nil {
		logExampleErr(err)
	}

	// Output:
	// scenario1 values: documentID="doc-42" display="compact"
	// scenario1 trace: DocumentID history=[path/value#1] final=path
	// scenario1 trace: Display history=[query/value#2 > json/value#3] final=json
	// scenario2 denied: field=DocumentID incoming=json order=4
	// scenario2 target after rollback: documentID="" display=""
}

// CommentAuthor is an anonymous embedded request part shared by path and query
// tags.
type CommentAuthor struct {
	AuthorID string `path:"authorID" param:"authorID" json:"authorID"`
	Name     string `query:"authorName" json:"authorName"`
}

// CommentKind is a custom string-source converter implementing
// echo.BindUnmarshaler (UnmarshalParam).
type CommentKind string

func (k *CommentKind) UnmarshalParam(param string) error {
	switch param {
	case "draft", "approved", "spam":
		*k = CommentKind(param)
		return nil
	default:
		return fmt.Errorf("unknown comment kind %q", param)
	}
}

// CommentRequest is the second example request object: anonymous embedding,
// slices, a custom UnmarshalParam type, a pointer and all presence classes
// (empty query string, explicit zero and JSON null). It also carries a secret
// field to demonstrate that traces never contain raw values.
type CommentRequest struct {
	CommentAuthor
	Content  string      `query:"content" json:"content"`
	Tags     []string    `query:"tag" json:"tags"`
	Kind     CommentKind `query:"kind" json:"kind"`
	Nickname *string     `query:"nickname" json:"nickname"`
	Score    int         `query:"score" json:"score"`
	Secret   string      `json:"secret"`
}

// ExampleContext_BindWithTrace_commentRequest demonstrates tracing across
// embedding, pointers, slices and custom unmarshalers with faithful presence.
func ExampleContext_BindWithTrace_commentRequest() {
	body := `{"content":"body-content","tags":["json-tag"],"nickname":null,"secret":"top-secret-value"}`
	req := httptest.NewRequest(http.MethodGet,
		"/authors/a-7/comments?authorName=Ada&content=query-content&tag=go&tag=echo&kind=approved&nickname=&score=0",
		strings.NewReader(body))
	req.Header.Set(echo.HeaderContentType, echo.MIMEApplicationJSON)
	c := echo.New().NewContext(req, httptest.NewRecorder())
	c.SetPathValues(echo.PathValues{{Name: "authorID", Value: "a-7"}})

	comment := &CommentRequest{}
	trace, err := c.BindWithTrace(comment)
	if err != nil {
		logExampleErr(err)
		return
	}

	fmt.Printf("values: authorID=%q authorName=%q content=%q tags=%v kind=%s nicknameNil=%v score=%d secretSet=%v\n",
		comment.AuthorID, comment.Name, comment.Content, comment.Tags, comment.Kind,
		comment.Nickname == nil, comment.Score, comment.Secret != "")

	for _, f := range trace.Fields {
		fmt.Printf("trace: %s (%s) history=[%s] final=%s\n",
			f.FieldPath, f.TypeName, exampleHistory(f), f.Final.Source)
	}

	traceBytes, _ := json.Marshal(trace)
	fmt.Printf("traceLeaksSecret=%v\n", strings.Contains(string(traceBytes), "top-secret-value"))

	// Output:
	// values: authorID="a-7" authorName="Ada" content="body-content" tags=[json-tag] kind=approved nicknameNil=true score=0 secretSet=true
	// trace: CommentAuthor.AuthorID (string) history=[path/value#1] final=path
	// trace: CommentAuthor.Name (string) history=[query/value#2] final=query
	// trace: Content (string) history=[query/value#3 > json/value#8] final=json
	// trace: Tags ([]string) history=[query/value#4 > json/value#9] final=json
	// trace: Kind (echo_test.CommentKind) history=[query/value#5] final=query
	// trace: Nickname (*string) history=[query/empty#6 > json/null#10] final=json
	// trace: Score (int) history=[query/zero#7] final=query
	// trace: Secret (string) history=[json/value#11] final=json
	// traceLeaksSecret=false
}

func exampleHistory(f echo.BindFieldTrace) string {
	parts := make([]string, 0, len(f.Occurrences))
	for _, o := range f.Occurrences {
		parts = append(parts, fmt.Sprintf("%s/%s#%d", o.Source, o.Presence, o.Order))
	}
	return strings.Join(parts, " > ")
}

func logExampleErr(err error) {
	var fieldErr *echo.BindFieldError
	var overrideErr *echo.BindOverrideError
	switch {
	case errors.As(err, &overrideErr):
		fmt.Printf("bind override error: %s\n", overrideErr.Error())
	case errors.As(err, &fieldErr):
		fmt.Printf("bind field error: %s\n", fieldErr.Error())
	default:
		fmt.Printf("bind error: %v\n", err)
	}
}
