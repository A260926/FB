package totalchecks

import (
	"context"
	"fmt"
	"io"
	"net/http"
	"time"

	resty "resty.dev/v3"
)

// ExampleClient_SetTotalTimeout shows a client-wide total time budget. The
// per-attempt timeout is shorter than the budget, so a stalled first attempt
// exhausts only that round and the retry policy gets a second chance within the
// overall budget.
func ExampleClient_SetTotalTimeout() {
	var attempts int
	client := resty.New().
		SetTransport(roundTripFunc(func(r *http.Request) (*http.Response, error) {
			attempts++
			if attempts == 1 {
				// Simulate a server that stalls until the per-attempt timeout.
				<-r.Context().Done()
				return nil, r.Context().Err()
			}
			return newResponse(r, http.StatusOK, nil, newStringBody("ok")), nil
		})).
		SetTimeout(20 * time.Millisecond).       // per-attempt limit
		SetTotalTimeout(150 * time.Millisecond). // overall budget
		SetRetryCount(1).
		SetRetryDelayStrategy(resty.RetryConstantDelayStrategy(time.Millisecond))
	defer client.Close()

	res, err := client.R().Get("http://example.test/preview")
	fmt.Printf("attempts=%d status=%d err=%v\n", attempts, res.StatusCode(), err)
	// Output: attempts=2 status=200 err=<nil>
}

// ExampleRequest_SetTotalTimeout shows a request-level override of the client
// budget and a caller-owned response body: Execute returning does not end the
// budget; consuming the body does.
func ExampleRequest_SetTotalTimeout() {
	client := resty.New().
		SetTotalTimeout(time.Second). // client default
		SetTransport(roundTripFunc(func(r *http.Request) (*http.Response, error) {
			return newResponse(r, http.StatusOK, nil, newStringBody("payload")), nil
		}))
	defer client.Close()

	res, err := client.R().
		SetTotalTimeout(2 * time.Second). // overrides the client default
		SetResponseDoNotParse(true).
		Get("http://example.test/stream")
	if err != nil {
		fmt.Println("error:", err)
		return
	}

	// The budget stays alive here, after Execute returned.
	data, err := io.ReadAll(res.Body)
	if err != nil {
		fmt.Println("read error:", err)
		return
	}
	_ = res.Body.Close() // releases the budget; EOF already did in this case
	fmt.Printf("body=%s\n", data)
	// Output: body=payload
}

// ExampleRequest_SetTotalTimeout_zero shows that a zero value disables the
// budget, leaving only the existing per-attempt behavior in effect.
func ExampleRequest_SetTotalTimeout_zero() {
	client := resty.New().
		SetTotalTimeout(50 * time.Millisecond).
		SetTransport(roundTripFunc(func(r *http.Request) (*http.Response, error) {
			<-r.Context().Done()
			return nil, r.Context().Err()
		}))
	defer client.Close()

	ctx, cancel := context.WithTimeout(context.Background(), 500*time.Millisecond)
	defer cancel()

	// The request-level zero wins over the client default: no total budget is
	// installed, so the caller's context governs the request.
	_, err := client.R().SetTotalTimeout(0).SetContext(ctx).Get("http://example.test/slow")
	fmt.Printf("deadline_exceeded=%t\n", err != nil && ctx.Err() != nil)
	// Output: deadline_exceeded=true
}
