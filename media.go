package bunrouter

import (
	"fmt"
	"math"
	"mime"
	"net/http"
	"strconv"
	"strings"
)

// Media routing allows a single method and path shape to serve several
// media-specific handlers. The path is still selected by the regular routing
// tree first; media negotiation only picks among the candidates registered
// for the matched node and method.

// mediaPattern is a normalized media range. It is either an exact type
// (specificity 2), a type/* range (specificity 1) or */* (specificity 0).
type mediaPattern struct {
	typ         string // lower-cased media type, "*" for a wildcard type
	sub         string // lower-cased media subtype, "*" for a wildcard subtype
	specificity int
}

func (m mediaPattern) canonical() string {
	return m.typ + "/" + m.sub
}

// matchesExact reports whether the pattern matches the given concrete media
// type. A pattern of */* matches everything; type/* matches every subtype of
// the same type; an exact pattern matches both components case-insensitively.
func (m mediaPattern) matchesExact(typ, sub string) bool {
	if m.typ == "*" {
		return m.sub == "*"
	}
	if !strings.EqualFold(m.typ, typ) {
		return false
	}
	if m.sub == "*" {
		return true
	}
	return strings.EqualFold(m.sub, sub)
}

// matchSpecificity returns the specificity of m when it matches the concrete
// content type, or -1 when it does not match.
func (m mediaPattern) matchSpecificity(ct mediaPattern) int {
	if m.matchesExact(ct.typ, ct.sub) {
		return m.specificity
	}
	return -1
}

// parseMediaPattern parses a media range without parameters. It accepts exact
// types, type/* and */* and rejects the unsupported */sub form.
func parseMediaPattern(s string) (mediaPattern, error) {
	s = strings.TrimSpace(s)
	if s == "" {
		return mediaPattern{}, fmt.Errorf("empty media type")
	}
	if strings.ContainsRune(s, ';') {
		return mediaPattern{}, fmt.Errorf("media type %q must not contain parameters", s)
	}

	// Let the standard library enforce the media token grammar.
	mt, _, err := mime.ParseMediaType(s)
	if err != nil {
		return mediaPattern{}, err
	}

	parts := strings.Split(mt, "/")
	if len(parts) != 2 || parts[0] == "" || parts[1] == "" {
		return mediaPattern{}, fmt.Errorf("invalid media type %q", s)
	}

	p := mediaPattern{
		typ: strings.ToLower(strings.TrimSpace(parts[0])),
		sub: strings.ToLower(strings.TrimSpace(parts[1])),
	}
	switch {
	case p.typ == "*" && p.sub == "*":
		p.specificity = 0
	case p.typ != "*" && p.sub == "*":
		p.specificity = 1
	case p.typ != "*" && p.sub != "*":
		p.specificity = 2
	default:
		// The */sub form is not part of the supported declaration set.
		return mediaPattern{}, fmt.Errorf("unsupported media range %q", s)
	}
	return p, nil
}

// parseConsumes validates a HandleMedia consumes declaration.
func parseConsumes(s string) (mediaPattern, error) {
	return parseMediaPattern(s)
}

// parseProduces validates a HandleMedia produces declaration: it must be an
// exact media type without wildcards or parameters.
func parseProduces(s string) (mediaPattern, error) {
	p, err := parseMediaPattern(s)
	if err != nil {
		return mediaPattern{}, err
	}
	if p.typ == "*" || p.sub == "*" {
		return mediaPattern{}, fmt.Errorf("produces %q must be an exact media type", s)
	}
	return p, nil
}

// parseRequestContentType parses the request Content-Type with the standard
// library. Parameters are ignored and the media type is compared
// case-insensitively. A missing Content-Type defaults to application/octet-stream.
// The boolean is false when the header value is malformed.
func parseRequestContentType(header http.Header) (mediaPattern, bool) {
	ct := strings.TrimSpace(header.Get("Content-Type"))
	if ct == "" {
		return mediaPattern{typ: "application", sub: "octet-stream", specificity: 2}, true
	}

	mt, _, err := mime.ParseMediaType(ct)
	if err != nil {
		return mediaPattern{}, false
	}
	p, err := parseProduces(mt)
	if err != nil {
		return mediaPattern{}, false
	}
	return p, true
}

// acceptRange is one parsed Accept entry with its quality value.
type acceptRange struct {
	pattern mediaPattern
	q       float64
}

// parseAcceptHeader parses an Accept header. Empty headers are equivalent to
// */* with q=1. Malformed entries are ignored; the returned boolean reports
// whether at least one valid entry was found.
func parseAcceptHeader(header string) ([]acceptRange, bool) {
	header = strings.TrimSpace(header)
	if header == "" {
		return []acceptRange{{
			pattern: mediaPattern{typ: "*", sub: "*", specificity: 0},
			q:       1,
		}}, true
	}

	ranges := make([]acceptRange, 0)
	for _, entry := range strings.Split(header, ",") {
		entry = strings.TrimSpace(entry)
		if entry == "" {
			continue
		}

		mt, params, err := mime.ParseMediaType(entry)
		if err != nil {
			continue
		}

		q := 1.0
		if rawQ, ok := params["q"]; ok {
			qv, err := strconv.ParseFloat(strings.TrimSpace(rawQ), 64)
			if err != nil || math.IsNaN(qv) || math.IsInf(qv, 0) || qv < 0 || qv > 1 {
				continue
			}
			q = qv
		}

		pattern, err := parseMediaPattern(mt)
		if err != nil {
			continue
		}
		ranges = append(ranges, acceptRange{pattern: pattern, q: q})
	}

	return ranges, len(ranges) > 0
}

// mediaCandidate is one media-variant registration at a node+method slot.
type mediaCandidate struct {
	rh       *routeHandler // wrapped group chain plus this candidate's params/route
	consumes mediaPattern
	produces mediaPattern // always exact
	order    int          // registration order within the slot
}

// mediaScore is the negotiation result for one surviving candidate.
type mediaScore struct {
	candidate    *mediaCandidate
	q            float64
	responseSpec int
	consumeSpec  int
}

// bestAcceptMatch returns the quality and specificity of the most specific
// Accept range matching the candidate's produced media type. Among ranges at
// that specificity the maximum q wins; a maximum q of zero excludes the
// candidate (a more specific q=0 range is not rescued by a wildcard).
func bestAcceptMatch(ranges []acceptRange, produces mediaPattern) (q float64, specificity int, acceptable bool) {
	bestSpec := -1
	for _, ar := range ranges {
		if ar.pattern.matchesExact(produces.typ, produces.sub) && ar.pattern.specificity > bestSpec {
			bestSpec = ar.pattern.specificity
		}
	}
	if bestSpec < 0 {
		return 0, 0, false
	}

	maxQ := 0.0
	for _, ar := range ranges {
		if ar.pattern.specificity == bestSpec && ar.pattern.matchesExact(produces.typ, produces.sub) && ar.q > maxQ {
			maxQ = ar.q
		}
	}
	if maxQ == 0 {
		return 0, bestSpec, false
	}
	return maxQ, bestSpec, true
}

// scoreBetter reports whether a should be chosen over b. Candidates are ranked
// by q, then response match specificity, then consumes match specificity;
// equal scores fall back to registration order.
func scoreBetter(a, b *mediaScore) bool {
	if a.q != b.q {
		return a.q > b.q
	}
	if a.responseSpec != b.responseSpec {
		return a.responseSpec > b.responseSpec
	}
	if a.consumeSpec != b.consumeSpec {
		return a.consumeSpec > b.consumeSpec
	}
	return a.candidate.order < b.candidate.order
}

// writeEmptyStatus writes a status code with an empty body.
func writeEmptyStatus(w http.ResponseWriter, code int) {
	w.WriteHeader(code)
}

// negotiateMedia performs the consumes filter and Accept selection for the
// candidates of one matched path+method. On failure it writes the empty 400,
// 415 or 406 response and returns nil; on success it returns the candidate to
// execute.
func negotiateMedia(w http.ResponseWriter, req *http.Request, candidates []*mediaCandidate) *mediaCandidate {
	contentType, ok := parseRequestContentType(req.Header)
	if !ok {
		writeEmptyStatus(w, http.StatusBadRequest)
		return nil
	}

	// First filter by the request Content-Type: every candidate that cannot
	// consume it is removed.
	pool := make([]*mediaCandidate, 0, len(candidates))
	for _, c := range candidates {
		if c.consumes.matchSpecificity(contentType) >= 0 {
			pool = append(pool, c)
		}
	}
	if len(pool) == 0 {
		writeEmptyStatus(w, http.StatusUnsupportedMediaType)
		return nil
	}

	// Only the remaining candidates take part in Accept negotiation.
	accepts, validAccept := parseAcceptHeader(req.Header.Get("Accept"))
	if !validAccept {
		writeEmptyStatus(w, http.StatusNotAcceptable)
		return nil
	}

	var best *mediaScore
	for _, c := range pool {
		q, responseSpec, acceptable := bestAcceptMatch(accepts, c.produces)
		if !acceptable {
			continue
		}
		score := &mediaScore{
			candidate:    c,
			q:            q,
			responseSpec: responseSpec,
			consumeSpec:  c.consumes.matchSpecificity(contentType),
		}
		if best == nil || scoreBetter(score, best) {
			best = score
		}
	}

	if best == nil {
		writeEmptyStatus(w, http.StatusNotAcceptable)
		return nil
	}
	return best.candidate
}

// mergeVaryToken adds token to the Vary header while preserving every existing
// token (including "*" and tokens spread across multiple Vary header lines).
// The comparison is case-insensitive and the result is a single comma-separated
// header value.
func mergeVaryToken(header http.Header, token string) {
	tokens := make([]string, 0, 4)
	seen := make(map[string]bool)

	add := func(value string) {
		for _, part := range strings.Split(value, ",") {
			part = strings.TrimSpace(part)
			if part == "" {
				continue
			}
			key := strings.ToLower(part)
			if seen[key] {
				continue
			}
			seen[key] = true
			tokens = append(tokens, part)
		}
	}

	for _, value := range header.Values("Vary") {
		add(value)
	}
	if !seen[strings.ToLower(token)] {
		tokens = append(tokens, token)
	}
	header.Set("Vary", strings.Join(tokens, ", "))
}

// mediaResponseWriter applies the selected candidate's Content-Type and the
// merged Vary header at WriteHeader time, so headers set by the candidate's
// middleware or handler are preserved and merged before the response is
// flushed.
type mediaResponseWriter struct {
	http.ResponseWriter
	produces      string
	headerWritten bool
}

func (w *mediaResponseWriter) WriteHeader(code int) {
	if !w.headerWritten {
		w.headerWritten = true
		h := w.Header()
		h.Set("Content-Type", w.produces)
		mergeVaryToken(h, "Accept")
	}
	w.ResponseWriter.WriteHeader(code)
}

func (w *mediaResponseWriter) Write(b []byte) (int, error) {
	if !w.headerWritten {
		w.WriteHeader(http.StatusOK)
	}
	return w.ResponseWriter.Write(b)
}

// dispatchMedia runs media negotiation for the slot marker returned by the
// route tree. A nil candidate means an empty error status was already
// written; the returned no-op handler lets the regular ServeHTTPError flow
// finish without running any candidate middleware.
func dispatchMedia(w http.ResponseWriter, req *http.Request, node *node, marker *routeHandler, path string, wildcardLen int) (HandlerFunc, Params) {
	chosen := negotiateMedia(w, req, marker.media)
	if chosen == nil {
		return func(http.ResponseWriter, Request) error { return nil }, Params{}
	}

	params := Params{
		node:        node,
		handler:     chosen.rh,
		path:        path,
		wildcardLen: uint16(wildcardLen),
	}
	chain := chosen.rh.fn
	produces := chosen.produces.canonical()

	return func(w http.ResponseWriter, req Request) error {
		// Apply the declared representation up front so the headers are
		// present even if the chain never writes. The writer wrapper merges
		// any Vary tokens added by middleware/handler again at flush time.
		h := w.Header()
		h.Set("Content-Type", produces)
		mergeVaryToken(h, "Accept")

		mw := &mediaResponseWriter{ResponseWriter: w, produces: produces}
		return chain(mw, req)
	}, params
}
