package app

import (
	_ "embed"
	"encoding/json"
	"fmt"
	"net/http"
	"sync"
)

//go:embed index.html
var page []byte

// NewHandler creates an independent receipt inbox.
func NewHandler(mode string) (http.Handler, error) {
	if mode != "receipts" {
		return nil, fmt.Errorf("unsupported inbox mode %q", mode)
	}
	mux := http.NewServeMux()
	var mu sync.Mutex
	receipts := []Receipt{}
	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/" {
			http.NotFound(w, r)
			return
		}
		w.Header().Set("Content-Type", "text/html; charset=utf-8")
		w.Write(page)
	})
	mux.HandleFunc("/receive", func(w http.ResponseWriter, r *http.Request) {
		if r.Method != "POST" {
			w.WriteHeader(405)
			return
		}
		receipt, err := DecodeReceipt(r.Body)
		if err != nil {
			http.Error(w, "invalid_calendar", 400)
			return
		}
		mu.Lock()
		receipts = append(receipts, receipt)
		mu.Unlock()
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]bool{"ok": true})
	})
	mux.HandleFunc("/receipts", func(w http.ResponseWriter, r *http.Request) {
		if r.Method != "GET" {
			w.WriteHeader(405)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		mu.Lock()
		body, err := json.Marshal(receipts)
		mu.Unlock()
		if err != nil {
			http.Error(w, "encode_failed", 500)
			return
		}
		w.Write(body)
	})
	return mux, nil
}
