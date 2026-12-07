package app

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"sort"
)

// maxSuggestionBody bounds the request body; the documented payload is tiny.
const maxSuggestionBody = 1 << 20

// handleSuggestions implements POST /api/suggestions. The Catalog is immutable
// for the lifetime of the process, so the handler only reads it.
func handleSuggestions(c *Catalog) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		if r.Method != http.MethodPost {
			w.Header().Set("Allow", http.MethodPost)
			http.Error(w, "method not allowed; use POST", http.StatusMethodNotAllowed)
			return
		}
		body, err := io.ReadAll(http.MaxBytesReader(w, r.Body, maxSuggestionBody))
		if err != nil {
			http.Error(w, "request body too large or unreadable", http.StatusBadRequest)
			return
		}
		dec := json.NewDecoder(bytes.NewReader(body))
		dec.DisallowUnknownFields()
		var req SuggestionRequest
		if err := dec.Decode(&req); err != nil {
			http.Error(w, "invalid JSON request: "+err.Error(), http.StatusBadRequest)
			return
		}
		// Reject a second JSON value or any trailing data after the object.
		var trailing json.RawMessage
		if err := dec.Decode(&trailing); err != io.EOF {
			http.Error(w, "request must contain exactly one JSON object", http.StatusBadRequest)
			return
		}
		rows, err := c.Suggestions(req)
		if err != nil {
			http.Error(w, err.Error(), http.StatusBadRequest)
			return
		}
		writeSuggestions(w, rows)
	}
}

// commonOrganizerZones supplements the zones already used by Catalog people so
// the page's timezone picker offers the usual meeting zones; the server still
// validates every submitted zone with time.LoadLocation.
var commonOrganizerZones = []string{
	"UTC",
	"America/New_York",
	"America/Chicago",
	"America/Denver",
	"America/Los_Angeles",
	"Europe/London",
	"Europe/Paris",
	"Europe/Berlin",
	"Asia/Shanghai",
	"Asia/Tokyo",
	"Asia/Kolkata",
	"Australia/Sydney",
}

type personOption struct {
	ID   string `json:"id"`
	Zone string `json:"zone"`
}

type optionsResponse struct {
	People []personOption `json:"people"`
	Places []string       `json:"places"`
	Zones  []string       `json:"zones"`
}

// handleOptions exposes the Catalog's selectable people, venues and time zones
// to the native page; the page never computes candidates itself.
func handleOptions(c *Catalog) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		if r.Method != http.MethodGet {
			w.Header().Set("Allow", http.MethodGet)
			http.Error(w, "method not allowed; use GET", http.StatusMethodNotAllowed)
			return
		}
		resp := optionsResponse{People: []personOption{}, Places: []string{}, Zones: []string{}}
		places := map[string]bool{}
		zones := map[string]bool{}
		for _, p := range c.People {
			resp.People = append(resp.People, personOption{ID: p.ID, Zone: p.Zone})
			zones[p.Zone] = true
		}
		for _, m := range c.Meetings {
			places[m.Place] = true
		}
		for from, routes := range c.Transfers {
			places[from] = true
			for to := range routes {
				places[to] = true
			}
		}
		for _, z := range commonOrganizerZones {
			zones[z] = true
		}
		for p := range places {
			resp.Places = append(resp.Places, p)
		}
		for z := range zones {
			resp.Zones = append(resp.Zones, z)
		}
		sort.Strings(resp.Places)
		sort.Strings(resp.Zones)
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(resp)
	}
}
