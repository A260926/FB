// Copyright 2016 Qiang Xue. All rights reserved.
// Use of this source code is governed by a MIT-style
// license that can be found in the LICENSE file.

package content

import (
	"net/http"
	"strings"

	routing "github.com/go-ozzo/ozzo-routing/v2"
)

// NegotiatedResponse returns a content negotiation handler for structured
// data endpoints.
//
// Like TypeNegotiator, the formats argument lists the response MIME types that
// are supported by the application and must be keys registered in DataWriters.
// When no format is given, JSON is used. The chosen format is used to set the
// Context DataWriter, so Context.Write and Context.WriteWithStatus render the
// response in the negotiated representation.
//
// Negotiation only understands exact media types ("application/json"), type
// wildcards ("application/*"), the full wildcard ("*/*") and q weights.
// Media parameters other than q and suffix wildcards are not part of the
// matching rules. An empty Accept header is treated as "*/*".
//
// For every candidate format the most specific matching Accept range is
// selected first (exact > type/* > */*); among ranges at that specificity the
// largest q wins. Candidates whose resulting q is 0 are excluded. The final
// choice is made by quality (q, descending), then specificity (descending),
// and finally the order of formats. For example, with formats JSON and XML and
// "Accept: application/json;q=0,*/*;q=1", JSON is excluded by its exact q=0
// match and XML is selected through the "*/*" range.
//
// If no candidate is acceptable, the handler stages an empty 406 response and
// aborts the chain; the business handlers are never executed. Every response
// produced while this middleware is active gets a merged "Vary: Accept"
// header (existing Vary tokens are preserved and a "Vary: *" is kept as-is).
//
// Unlike TypeNegotiator, this middleware makes the response a revocable
// transaction: status, headers and body are buffered until the whole chain
// completes. If a downstream handler returns an error after writing success
// fragments, or a data writer writes part of a document and then fails, the
// staged fragments are discarded and a negotiated status/message error
// document is produced instead. The transaction is committed by the Router
// after the chain and any fault/Router error handling have settled, which
// keeps the output identical whether fault.ErrorHandler is registered before
// or after this middleware, or whether the Router fallback handles the error.
//
// The transaction covers non-streaming responses only; it does not add
// Flush, Hijack or panic recovery support.
func NegotiatedResponse(formats ...string) routing.Handler {
	if len(formats) == 0 {
		formats = []string{JSON}
	}
	for _, format := range formats {
		if _, ok := DataWriters[format]; !ok {
			panic(format + " is not supported")
		}
	}

	return func(c *routing.Context) error {
		format, acceptable := NegotiateResponseFormat(c.Request, formats)

		// Stage the whole response so a later failure can discard it.
		c.BeginBufferedResponse()

		if !acceptable {
			// Empty 406: do not run any subsequent handler. The Vary header
			// is merged when the transaction is committed.
			c.Response.WriteHeader(http.StatusNotAcceptable)
			c.Abort()
			return nil
		}

		c.SetDataWriter(DataWriters[format])

		// Errors are propagated to the surrounding error handler (fault or
		// the Router fallback), which composes the negotiated error
		// representation into the same transaction.
		return c.Next()
	}
}

// NegotiateResponseFormat selects the best supported format for the request
// using the restricted Accept matching rules implemented by
// NegotiatedResponse. The boolean result is false when none of the formats is
// acceptable (for example because every matching range has q=0 or no range
// matches).
func NegotiateResponseFormat(r *http.Request, formats []string) (string, bool) {
	return selectNegotiatedFormat(negotiationAcceptRanges(r), formats)
}

// negotiationAcceptRanges returns the Accept ranges used by the negotiated
// response rules. A missing or blank Accept header is equivalent to "*/*"
// with q=1.
func negotiationAcceptRanges(r *http.Request) []AcceptRange {
	if strings.TrimSpace(r.Header.Get("Accept")) == "" {
		return []AcceptRange{{Type: "*", Subtype: "*", Weight: 1}}
	}
	return AcceptMediaTypes(r)
}

// formatChoice is the negotiated score of a single candidate format.
type formatChoice struct {
	format string
	order  int // position in the formats argument list
	q      float64
	spec   int // 2 = exact, 1 = type/*, 0 = */*
}

func selectNegotiatedFormat(accepts []AcceptRange, formats []string) (string, bool) {
	var best *formatChoice

	for order, format := range formats {
		offer := ParseAcceptRange(format)

		bestSpec := -1
		bestQ := 0.0
		matched := false

		for _, accept := range accepts {
			spec := acceptMatchSpecificity(accept, offer)
			if spec < 0 {
				continue
			}
			matched = true

			// The most specific matching tier wins; within that tier the
			// largest q is used. A less specific range must never raise the
			// q of a more specific tier (this is what makes an exact
			// "application/json;q=0" exclude JSON despite a "*/*;q=1").
			switch {
			case spec > bestSpec:
				bestSpec = spec
				bestQ = accept.Weight
			case spec == bestSpec && accept.Weight > bestQ:
				bestQ = accept.Weight
			}
		}

		if !matched || bestQ == 0 {
			continue // no matching range, or explicitly rejected with q=0
		}

		choice := formatChoice{format: format, order: order, q: bestQ, spec: bestSpec}
		if best == nil || choice.betterThan(*best) {
			c := choice
			best = &c
		}
	}

	if best == nil {
		return "", false
	}
	return best.format, true
}

// acceptMatchSpecificity reports how specifically an Accept range matches an
// offered media type: 2 for an exact type/subtype match, 1 for a "type/*"
// wildcard, 0 for "*/*", and -1 when there is no match.
func acceptMatchSpecificity(accept, offer AcceptRange) int {
	switch {
	case accept.Type == "*" && accept.Subtype == "*":
		return 0
	case accept.Subtype == "*" && accept.Type == offer.Type:
		return 1
	case accept.Type == offer.Type && accept.Subtype == offer.Subtype:
		return 2
	default:
		return -1
	}
}

// betterThan reports whether c should be selected before b: higher q first,
// then higher specificity, then the earlier position in formats.
func (c formatChoice) betterThan(b formatChoice) bool {
	if c.q != b.q {
		return c.q > b.q
	}
	if c.spec != b.spec {
		return c.spec > b.spec
	}
	return c.order < b.order
}
