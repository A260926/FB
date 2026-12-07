package rest_test

import (
	"fmt"
	"net/http"
	"net/http/httptest"

	"github.com/ant0ine/go-json-rest/rest"
)

// ExampleJsonStreamWriter shows how a handler sends business progress as a
// stream of NDJSON records through the optional JsonStreamWriter interface,
// while falling back to a regular JSON document when the writer chain does
// not provide the capability.
//
// The channel is owned by the handler/caller: WriteJsonStream never closes
// it and never spawns a consumer goroutine. In a real handler the producer
// would typically run in its own goroutine and select on r.Context().Done()
// so that it stops when the client goes away; here a pre-filled, closed
// channel keeps the example deterministic.
func ExampleJsonStreamWriter() {
	api := rest.NewApi()
	api.Use(&rest.RecorderMiddleware{})
	api.SetApp(rest.AppSimple(func(w rest.ResponseWriter, r *rest.Request) {
		streamer, ok := w.(rest.JsonStreamWriter)
		if !ok {
			// Custom writers that only implement the original ResponseWriter
			// keep working with the single-document API.
			_ = w.WriteJson(map[string]int{"step": 0})
			return
		}

		values := make(chan interface{}, 2)
		values <- map[string]int{"step": 1}
		values <- map[string]int{"step": 2}
		close(values)

		// r.Context() is the request context (the embedded *http.Request);
		// cancellation stops the wait for the next progress value.
		if err := streamer.WriteJsonStream(r.Context(), values); err != nil {
			// The records already sent remain visible; no error JSON is
			// appended by the streaming protocol.
			_ = err
		}
	}))

	recorder := httptest.NewRecorder()
	req := httptest.NewRequest(http.MethodGet, "/progress", nil)
	api.MakeHandler().ServeHTTP(recorder, req)

	fmt.Print(recorder.Body.String())
	// Output:
	// {"step":1}
	// {"step":2}
}
