package app

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"sync"
)

type diagOut struct {
	ID                string   `json:"id"`
	Status            string   `json:"status"`
	ValidSignatures   []string `json:"validSignatures"`
	InvalidSignatures []string `json:"invalidSignatures,omitempty"`
}

type projectOut struct {
	Version int          `json:"version"`
	Project *ProjectJSON `json:"project"`
}

type queryResponse struct {
	Version     int       `json:"version"`
	Allow       bool      `json:"allow"`
	Proof       *proofOut `json:"proof"`
	Diagnostics []diagOut `json:"diagnostics"`
	Reason      string    `json:"reason,omitempty"`
	// Per-record reason is populated for valid-looking grants that cannot
	// actually authorize this query. It is diagnostic only and never changes
	// the signed body or the query answer.
	Blocking []blockingOut `json:"blocking,omitempty"`
}

type blockingOut struct {
	ID     string `json:"id"`
	Status string `json:"status"`
	Reason string `json:"reason"`
}

type resolveRequest struct {
	Base     *string         `json:"base"`
	Names    *[]string       `json:"names"`
	Time     json.RawMessage `json:"time"`
	Disabled *[]string       `json:"disabled"`
}

type resolveResponse struct {
	Version     int       `json:"version"`
	Keys        []string  `json:"keys"`
	Diagnostics []diagOut `json:"diagnostics"`
}

type verifyRequest struct {
	Query json.RawMessage `json:"query"`
	Proof json.RawMessage `json:"proof"`
}

type verifyResponse struct {
	Version int    `json:"version"`
	Valid   bool   `json:"valid"`
	Reason  string `json:"reason,omitempty"`
}

type handler struct {
	mu      sync.RWMutex
	input   []byte
	version int
	project *compiledProject
}

func NewHandler(input []byte) http.Handler {
	proj, err := parseProjectJSON(input)
	if err != nil {
		// Input is the starting material; expose it for inspection but reject all
		// model operations until a valid project is imported.
		return &handler{input: input, version: 0}
	}
	cp, err := compileProject(proj)
	if err != nil {
		return &handler{input: input, version: 0}
	}
	return &handler{input: input, version: 1, project: cp}
}

func (h *handler) writeJSON(w http.ResponseWriter, code int, v interface{}) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(code)
	_ = json.NewEncoder(w).Encode(v)
}

func (h *handler) writeError(w http.ResponseWriter, code int, msg string) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(code)
	_ = json.NewEncoder(w).Encode(map[string]string{"error": msg})
}

func methodNotAllowed(w http.ResponseWriter) {
	w.Header().Set("Allow", "GET, POST")
	http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
}

func (h *handler) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	switch r.URL.Path {
	case "/input":
		if r.Method != http.MethodGet {
			methodNotAllowed(w)
			return
		}
		w.Header().Set("Content-Type", "application/json; charset=utf-8")
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write(h.input)
		return
	case "/project":
		if r.Method == http.MethodGet {
			h.mu.RLock()
			defer h.mu.RUnlock()
			if h.project == nil {
				h.writeError(w, http.StatusBadRequest, "no valid project loaded")
				return
			}
			h.writeJSON(w, http.StatusOK, projectOut{Version: h.version, Project: h.project.JSON})
			return
		}
		if r.Method != http.MethodPost {
			methodNotAllowed(w)
			return
		}
		h.handleProject(w, r)
		return
	case "/query":
		if r.Method != http.MethodPost {
			methodNotAllowed(w)
			return
		}
		h.handleQuery(w, r)
		return
	case "/resolve":
		if r.Method != http.MethodPost {
			methodNotAllowed(w)
			return
		}
		h.handleResolve(w, r)
		return
	case "/verify-proof":
		if r.Method != http.MethodPost {
			methodNotAllowed(w)
			return
		}
		h.handleVerify(w, r)
		return
	case "/":
		if r.Method == http.MethodGet {
			w.Header().Set("Content-Type", "text/html; charset=utf-8")
			_, _ = w.Write([]byte(indexHTML))
			return
		}
		methodNotAllowed(w)
		return
	}
	http.NotFound(w, r)
}

func (h *handler) handleProject(w http.ResponseWriter, r *http.Request) {
	raw, err := readLimitedBody(r, 4<<20)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	proj, err := parseProjectJSON(raw)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, "invalid project: "+err.Error())
		return
	}
	cp, err := compileProject(proj)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, "invalid project: "+err.Error())
		return
	}
	h.mu.Lock()
	defer h.mu.Unlock()
	h.project = cp
	h.version++
	h.writeJSON(w, http.StatusOK, map[string]int{"version": h.version})
}

func (h *handler) validQuery(w http.ResponseWriter, raw []byte) (Query, map[string]bool, bool) {
	qs, err := parseQueryRaw(raw)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, "invalid query: "+err.Error())
		return Query{}, nil, false
	}
	q, disabled, err := h.validateQuery(qs)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, err.Error())
		return Query{}, nil, false
	}
	return q, disabled, true
}

func (h *handler) validateQuery(qs *QueryJSON) (Query, map[string]bool, error) {
	h.mu.RLock()
	defer h.mu.RUnlock()
	if h.project == nil {
		return Query{}, nil, errString("no valid project loaded")
	}
	cp := h.project
	if cp.Keys[qs.Key] == nil {
		return Query{}, nil, errString("unknown key")
	}
	if !cp.Actions[qs.Action] {
		return Query{}, nil, errString("unknown action")
	}
	if cp.Resources[qs.Resource] == nil {
		return Query{}, nil, errString("unknown resource")
	}
	disabled := map[string]bool{}
	for _, id := range qs.Disabled {
		if cp.CertByID[id] == nil {
			return Query{}, nil, errString("disabled references unknown certificate")
		}
		if disabled[id] {
			return Query{}, nil, errString("disabled contains a duplicate certificate id")
		}
		disabled[id] = true
	}
	return Query{
		Key: qs.Key, Action: qs.Action, Resource: qs.Resource,
		Time: qs.Time, RequireDelegate: qs.RequireDelegate, Disabled: qs.Disabled,
	}, disabled, nil
}

func (h *handler) diagnostics(cp *compiledProject, t int64, disabled map[string]bool) []diagOut {
	out := make([]diagOut, 0, len(cp.Certs))
	for _, c := range cp.Certs {
		d := diagOut{ID: c.ID, ValidSignatures: append([]string{}, c.ValidSigs...)}
		if len(d.ValidSignatures) == 0 {
			d.ValidSignatures = []string{}
		}
		if len(c.BadSigs) > 0 {
			d.InvalidSignatures = append([]string{}, c.BadSigs...)
		}
		switch {
		case c.BodyErr != nil:
			d.Status = "bad_body"
		case len(c.ValidSigs) == 0:
			d.Status = "bad_signature"
		case c.RefErr != nil:
			d.Status = "unknown_reference"
		case disabled[c.ID]:
			d.Status = "disabled"
		case !cp.isActive(c.Body, t):
			d.Status = "inactive"
		default:
			d.Status = "valid"
		}
		out = append(out, d)
	}
	return out
}

func (h *handler) handleQuery(w http.ResponseWriter, r *http.Request) {
	raw, err := readLimitedBody(r, 1<<20)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	q, disabled, ok := h.validQuery(w, raw)
	if !ok {
		return
	}
	h.mu.RLock()
	defer h.mu.RUnlock()
	cp := h.project
	allow, proof, reason := cp.solveQuery(q, disabled)
	resp := queryResponse{Version: h.version, Allow: allow, Proof: proof, Diagnostics: h.diagnostics(cp, q.Time, disabled)}
	if !allow {
		resp.Reason = reason
		cs := cp.relevantCandidates(q.Time, disabled, q.Action, q.Resource)
		resp.Blocking = cp.blockingFor(q, cs)
	}
	h.writeJSON(w, http.StatusOK, resp)
}

func (h *handler) handleResolve(w http.ResponseWriter, r *http.Request) {
	raw, err := readLimitedBody(r, 1<<20)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	var in resolveRequest
	if err := decodeStrict(raw, &in); err != nil {
		h.writeError(w, http.StatusBadRequest, "invalid resolve request: "+err.Error())
		return
	}
	if in.Base == nil || in.Names == nil || len(in.Time) == 0 {
		h.writeError(w, http.StatusBadRequest, "resolve requires base, names, and time")
		return
	}
	if !validID(*in.Base) {
		h.writeError(w, http.StatusBadRequest, "invalid base")
		return
	}
	if len(*in.Names) < 1 || len(*in.Names) > maxPath {
		h.writeError(w, http.StatusBadRequest, "names must have 1..4 entries")
		return
	}
	for _, n := range *in.Names {
		if !validID(n) {
			h.writeError(w, http.StatusBadRequest, "invalid name")
			return
		}
	}
	tm, err := decodeInt(in.Time, "time")
	if err != nil {
		h.writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	h.mu.RLock()
	defer h.mu.RUnlock()
	cp := h.project
	if cp == nil {
		h.writeError(w, http.StatusBadRequest, "no valid project loaded")
		return
	}
	if cp.Keys[*in.Base] == nil {
		h.writeError(w, http.StatusBadRequest, "unknown base key")
		return
	}
	disabled := map[string]bool{}
	if in.Disabled != nil {
		for _, id := range *in.Disabled {
			if cp.CertByID[id] == nil {
				h.writeError(w, http.StatusBadRequest, "disabled references unknown certificate")
				return
			}
			if disabled[id] {
				h.writeError(w, http.StatusBadRequest, "disabled contains a duplicate certificate id")
				return
			}
			disabled[id] = true
		}
	}
	var certs []*compCert
	for _, c := range cp.Certs {
		if cp.nameEligible(c, tm, disabled) {
			certs = append(certs, c)
		}
	}
	s := buildSnapshot(cp, certs, tm)
	res := s.resolveAtom(atom{Base: *in.Base, Names: *in.Names}, cp)
	ids := map[string]bool{}
	for hx := range res {
		ids[cp.canonicalID(hx)] = true
	}
	keys := make([]string, 0, len(ids))
	for id := range ids {
		keys = append(keys, id)
	}
	sortStrings(keys)
	if keys == nil {
		keys = []string{}
	}
	h.writeJSON(w, http.StatusOK, resolveResponse{Version: h.version, Keys: keys, Diagnostics: h.diagnostics(cp, tm, disabled)})
}

func (h *handler) handleVerify(w http.ResponseWriter, r *http.Request) {
	raw, err := readLimitedBody(r, 1<<20)
	if err != nil {
		h.writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	var in verifyRequest
	if err := decodeStrict(raw, &in); err != nil {
		h.writeError(w, http.StatusBadRequest, "invalid verify request: "+err.Error())
		return
	}
	if in.Query == nil || len(in.Proof) == 0 || string(in.Proof) == "null" {
		h.writeError(w, http.StatusBadRequest, "verify-proof requires query and proof")
		return
	}
	qi, qerr := parseQueryStrict(in.Query)
	if qerr != nil {
		h.writeError(w, http.StatusBadRequest, "invalid query: "+qerr.Error())
		return
	}
	proof, perr := parseProofJSON(in.Proof)
	if perr != nil {
		h.writeError(w, http.StatusBadRequest, "invalid proof structure: "+perr.Error())
		return
	}
	h.mu.RLock()
	defer h.mu.RUnlock()
	cp := h.project
	if cp == nil {
		h.writeError(w, http.StatusBadRequest, "no valid project loaded")
		return
	}
	q := Query{Key: qi.Key, Action: qi.Action, Resource: qi.Resource, Time: qi.Time, RequireDelegate: qi.RequireDelegate, Disabled: qi.Disabled}
	if !validID(q.Key) || !validID(q.Action) || !validID(q.Resource) {
		h.writeError(w, http.StatusBadRequest, "invalid query identifier")
		return
	}
	if cp.Keys[q.Key] == nil || !cp.Actions[q.Action] || cp.Resources[q.Resource] == nil {
		h.writeError(w, http.StatusBadRequest, "query references an unknown key, action, or resource")
		return
	}
	disabled := map[string]bool{}
	for _, id := range q.Disabled {
		if cp.CertByID[id] == nil || disabled[id] {
			h.writeError(w, http.StatusBadRequest, "invalid disabled list")
			return
		}
		disabled[id] = true
	}
	valid, reason := verifyProof(cp, q, disabled, proof)
	h.writeJSON(w, http.StatusOK, verifyResponse{Version: h.version, Valid: valid, Reason: reason})
}

func sortStrings(s []string) {
	for i := 1; i < len(s); i++ {
		for j := i; j > 0 && s[j] < s[j-1]; j-- {
			s[j], s[j-1] = s[j-1], s[j]
		}
	}
}

// readLimitedBody reads the request body with a hard size cap. A body that is
// empty or over the cap is a bad request.
func readLimitedBody(r *http.Request, max int64) ([]byte, error) {
	if r.Body == nil {
		return nil, errString("missing request body")
	}
	defer r.Body.Close()
	body := http.MaxBytesReader(nil, r.Body, max)
	raw, err := io.ReadAll(body)
	if err != nil {
		return nil, errString("request body could not be read")
	}
	if len(bytes.TrimSpace(raw)) == 0 {
		return nil, errString("empty request body")
	}
	return raw, nil
}

type errStr string

func (e errStr) Error() string { return string(e) }

func errString(s string) error { return errStr(s) }
