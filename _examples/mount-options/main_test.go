package main

import (
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

// TestExampleMountOptions drives the runnable server example's exact wiring
// with httptest.NewRecorder (no listening port needed). It complements the
// comprehensive coverage in the chi package's mount_options_test.go.
func TestExampleMountOptions(t *testing.T) {
	app := newApp()

	cases := []struct {
		name       string
		method     string
		path       string
		wantStatus int
		wantHeader string
		wantBody   []string
	}{
		{
			name:       "console home hit",
			method:     http.MethodGet,
			path:       "/console/acme/home",
			wantStatus: http.StatusOK,
			wantBody:   []string{"portal home: tenant=acme", "/console/{tenant}/home"},
		},
		{
			name:       "embed home hit",
			method:     http.MethodGet,
			path:       "/embed/zenith/home",
			wantStatus: http.StatusOK,
			wantBody:   []string{"portal home: tenant=zenith", "/embed/{tenant}/home"},
		},
		{
			name:       "console nested widget hit",
			method:     http.MethodGet,
			path:       "/console/acme/widget/item/42",
			wantStatus: http.StatusOK,
			wantBody:   []string{"widget item: id=42 tenant=acme", "/console/{tenant}/widget/item/{id}"},
		},
		{
			name:       "embed nested widget hit",
			method:     http.MethodGet,
			path:       "/embed/zenith/widget/item/7",
			wantStatus: http.StatusOK,
			wantBody:   []string{"widget item: id=7 tenant=zenith", "/embed/{tenant}/widget/item/{id}"},
		},
		{
			name:       "console 404 uses console page and tenant",
			method:     http.MethodGet,
			path:       "/console/acme/unknown",
			wantStatus: http.StatusNotFound,
			wantHeader: "console",
			wantBody:   []string{"[console] console route not found", "tenant: acme", "/console/{tenant}/*"},
		},
		{
			name:       "embed 404 uses embed page and tenant",
			method:     http.MethodGet,
			path:       "/embed/zenith/widget/unknown",
			wantStatus: http.StatusNotFound,
			wantHeader: "embed",
			wantBody:   []string{"[embed] embed route not found", "tenant: zenith", "/embed/{tenant}/widget/*"},
		},
		{
			name:       "console 405 uses console page",
			method:     http.MethodPost,
			path:       "/console/acme/home",
			wantStatus: http.StatusMethodNotAllowed,
			wantHeader: "console",
			wantBody:   []string{"[console] console method not allowed", "tenant: acme"},
		},
		{
			name:       "embed nested 405 uses embed page",
			method:     http.MethodPost,
			path:       "/embed/zenith/widget/only-get",
			wantStatus: http.StatusMethodNotAllowed,
			wantHeader: "embed",
			wantBody:   []string{"[embed] embed method not allowed", "tenant: zenith", "/embed/{tenant}/widget/*"},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			req := httptest.NewRequest(tc.method, tc.path, nil)
			rec := httptest.NewRecorder()
			app.ServeHTTP(rec, req)

			if rec.Code != tc.wantStatus {
				t.Fatalf("status = %d, want %d; body=%q", rec.Code, tc.wantStatus, rec.Body.String())
			}
			if tc.wantHeader != "" && rec.Header().Get("X-Entry") != tc.wantHeader {
				t.Fatalf("X-Entry = %q, want %q", rec.Header().Get("X-Entry"), tc.wantHeader)
			}
			body := rec.Body.String()
			for _, want := range tc.wantBody {
				if !strings.Contains(body, want) {
					t.Fatalf("body %q does not contain %q", body, want)
				}
			}
		})
	}
}
