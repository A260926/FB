package baselinechecks

import (
	"context"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	resty "resty.dev/v3"
)

type transportFunc func(*http.Request) (*http.Response, error)

func (f transportFunc) RoundTrip(r *http.Request) (*http.Response, error) { return f(r) }

type countedBody struct {
	io.ReadCloser
	closed *atomic.Int32
}

func (b *countedBody) Close() error { b.closed.Add(1); return b.ReadCloser.Close() }

func TestExistingJSONAndRetry(t *testing.T) {
	var calls, closes atomic.Int32
	client := resty.New().SetTransport(transportFunc(func(r *http.Request) (*http.Response, error) {
		recorder := httptest.NewRecorder()
		http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			w.Header().Set("Content-Type", "application/json")
			if calls.Add(1) == 1 {
				w.WriteHeader(503)
				io.WriteString(w, `{"error":"busy"}`)
				return
			}
			json.NewEncoder(w).Encode(map[string]string{"sku": r.URL.Query().Get("sku"), "name": "preview"})
		}).ServeHTTP(recorder, r)
		response := recorder.Result()
		response.Request = r
		response.Body = &countedBody{response.Body, &closes}
		return response, nil
	})).SetRetryCount(1).SetRetryDelayStrategy(resty.RetryConstantDelayStrategy(time.Millisecond)).AddRetryConditions(resty.RetryConditionStatus5XX)
	defer client.Close()
	var item struct {
		SKU  string `json:"sku"`
		Name string `json:"name"`
	}
	response, err := client.R().SetResult(&item).Get("http://fixture.invalid/catalog?sku=alpha")
	if err != nil || response.StatusCode() != 200 || item.SKU != "alpha" || item.Name != "preview" {
		t.Fatalf("response=%v item=%+v err=%v", response, item, err)
	}
	if calls.Load() != 2 || response.Request.Attempt != 2 || closes.Load() != 2 {
		t.Fatalf("calls=%d attempts=%d closes=%d", calls.Load(), response.Request.Attempt, closes.Load())
	}
	t.Log("PASS JSON request decoding and 503 retry attempts=2 bodies-closed=2")
}

func TestExistingPerAttemptTimeout(t *testing.T) {
	var calls atomic.Int32
	client := resty.New().SetTransport(transportFunc(func(r *http.Request) (*http.Response, error) {
		calls.Add(1)
		<-r.Context().Done()
		return nil, r.Context().Err()
	})).SetTimeout(20 * time.Millisecond)
	defer client.Close()
	_, err := client.R().Get("http://fixture.invalid/blocked")
	if !errors.Is(err, context.DeadlineExceeded) || calls.Load() != 1 {
		t.Fatalf("err=%v calls=%d", err, calls.Load())
	}
	t.Log("PASS existing per-attempt timeout reaches real transport context")
}

type contextBody struct {
	ctx    context.Context
	reader *strings.Reader
	closed atomic.Int32
}

func (b *contextBody) Read(p []byte) (int, error) {
	if err := b.ctx.Err(); err != nil {
		return 0, err
	}
	return b.reader.Read(p)
}
func (b *contextBody) Close() error { b.closed.Add(1); return nil }
func TestExistingRawBodyCancelOnClose(t *testing.T) {
	var input *contextBody
	client := resty.New().SetTransport(transportFunc(func(r *http.Request) (*http.Response, error) {
		input = &contextBody{ctx: r.Context(), reader: strings.NewReader("preview-body")}
		return &http.Response{StatusCode: 200, Status: "200 OK", Header: make(http.Header), Body: input, Request: r}, nil
	})).SetTimeout(time.Second)
	defer client.Close()
	response, err := client.R().SetResponseDoNotParse(true).Get("http://fixture.invalid/preview")
	if err != nil {
		t.Fatal(err)
	}
	if input.ctx.Err() != nil {
		t.Fatal("context canceled before handing raw stream to caller")
	}
	data, err := io.ReadAll(response.Body)
	if err != nil || string(data) != "preview-body" {
		t.Fatalf("data=%q err=%v", data, err)
	}
	if err = response.Body.Close(); err != nil {
		t.Fatal(err)
	}
	if !errors.Is(input.ctx.Err(), context.Canceled) || input.closed.Load() != 1 {
		t.Fatalf("context=%v closes=%d", input.ctx.Err(), input.closed.Load())
	}
	t.Log("PASS raw response remains readable after Execute and Close releases attempt context")
}
