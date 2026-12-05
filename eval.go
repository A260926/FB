package flags

// The evaluator: (definitions, context) -> result. Pure, no IO, no state, no
// clock beyond what the date operators parse — trivially parallel and safe to
// call on every request.
//
// A Store can hand out request-scoped handles over the same machinery: the
// evaluator caches every flag's outcome (definite or inconclusive) for the life
// of one identity, so a diamond of flag references resolves each shared
// dependency exactly once and all steps of one request see it the same way.
//
//   - a flag matches on the FIRST condition group that passes; groups pinning a
//     variant are considered first, so an override can win
//   - a group passes when ALL its property filters match AND the rollout hash
//     clears its percentage (absent means 100)
//   - person flags hash the distinct id; group flags hash that group's key and
//     read that group's properties
//   - variants come from the matched group's override when it names a real one,
//     otherwise from a cumulative walk of the multivariate table
//   - a `flag` property resolves the referenced flag through this same
//     evaluator. A missing/deleted target or an outcome that is itself
//     inconclusive makes the reference inconclusive — never false, so a
//     negation cannot turn an unknown into a match.
//   - a cohort filter needs a store this engine deliberately does not have: the
//     flag is omitted and ErrorsWhileComputingFlags is set, so callers keep
//     their own fallback rather than being told a wrong answer

import (
	"bytes"
	"encoding/json"
	"fmt"
	"sort"
	"strconv"
)

// ruleSet is an immutable (after construction) flag table plus a key index.
type ruleSet struct {
	defs  []Def
	byKey map[string]int
}

func newRuleSet(defs []Def) *ruleSet {
	rs := &ruleSet{defs: defs, byKey: make(map[string]int, len(defs))}
	for i := range defs {
		// Definitions are validated for duplicates on the Store path; for the
		// stateless path first occurrence wins, which keeps lookups stable.
		if _, ok := rs.byKey[defs[i].Key]; !ok {
			rs.byKey[defs[i].Key] = i
		}
	}
	return rs
}

// evalIdentity is the request's frozen identity. props maps are normalized
// copies, never aliases of caller maps.
type evalIdentity struct {
	distinctID string
	person     map[string]value
	groups     map[string]groupIdentity
}

type groupIdentity struct {
	key   string
	props map[string]value
}

func newIdentity(ctx Context) *evalIdentity {
	id := &evalIdentity{
		distinctID: ctx.DistinctID,
		person:     propsOf(ctx.PersonProperties),
		groups:     make(map[string]groupIdentity, len(ctx.Groups)),
	}
	for k, g := range ctx.Groups {
		id.groups[k] = groupIdentity{key: g.Key, props: propsOf(g.Properties)}
	}
	return id
}

// flagOutcome is one flag's answer. value is the flag's actual JSON value:
// true/false for a boolean flag, or the variant key as a JSON string.
type flagOutcome struct {
	value        value
	hasPayload   bool
	payload      json.RawMessage
	inconclusive bool
}

func boolOutcome(on bool) flagOutcome {
	return flagOutcome{value: value{k: kBool, b: on}}
}

func inconclusiveOutcome() flagOutcome {
	return flagOutcome{inconclusive: true}
}

type evaluator struct {
	rules *ruleSet
	id    *evalIdentity
	cache map[string]flagOutcome // key -> completed outcome
	stack map[string]bool        // keys currently being evaluated (cycle guard)
}

func newEvaluator(rules *ruleSet, ctx Context) *evaluator {
	return newEvaluatorWithIdentity(rules, newIdentity(ctx))
}

func newEvaluatorWithIdentity(rules *ruleSet, id *evalIdentity) *evaluator {
	return &evaluator{
		rules: rules,
		id:    id,
		cache: make(map[string]flagOutcome),
		stack: make(map[string]bool),
	}
}

// Evaluate runs a set of flag definitions for one identity.
func Evaluate(defs []Def, ctx Context) Result {
	return newEvaluator(newRuleSet(defs), ctx).evaluate(nil)
}

func propsOf(m map[string]any) map[string]value {
	out := make(map[string]value, len(m))
	for k, v := range m {
		out[k] = fromAny(v)
	}
	return out
}

// evaluate produces the PostHog-shaped result. No keys means every non-deleted
// flag; explicit keys restrict the output to those flags (dependencies are
// resolved internally but never leak into the maps).
func (e *evaluator) evaluate(keys []string) Result {
	out := Result{
		FeatureFlags:        map[string]json.RawMessage{},
		FeatureFlagPayloads: map[string]json.RawMessage{},
	}

	if len(keys) == 0 {
		for i := range e.rules.defs {
			d := &e.rules.defs[i]
			if d.Deleted {
				continue
			}
			o, ok := e.evalFlag(d.Key)
			if !ok || o.inconclusive {
				out.ErrorsWhileComputingFlags = true
				continue
			}
			putOutcome(&out, d.Key, o)
		}
		return out
	}

	for _, key := range keys {
		idx, ok := e.rules.byKey[key]
		if !ok || e.rules.defs[idx].Deleted {
			// An unknown or deleted request key is omitted, but the caller is
			// told the request did not fully resolve.
			out.ErrorsWhileComputingFlags = true
			continue
		}
		o, ok := e.evalFlag(key)
		if !ok || o.inconclusive {
			out.ErrorsWhileComputingFlags = true
			continue
		}
		putOutcome(&out, key, o)
	}
	return out
}

// putOutcome copies the outcome into freshly allocated result maps and raw
// messages: callers own everything returned and may mutate it freely.
func putOutcome(out *Result, key string, o flagOutcome) {
	out.FeatureFlags[key] = rawCopy([]byte(o.value.json()))
	if o.hasPayload {
		out.FeatureFlagPayloads[key] = rawCopy(o.payload)
	}
}

func rawCopy(b []byte) json.RawMessage {
	if b == nil {
		return nil
	}
	out := make(json.RawMessage, len(b))
	copy(out, b)
	return out
}

// canonicalPayload re-renders a payload the way every other value is rendered
// (numbers and key order normalized), falling back to an owned copy of the
// original bytes.
func canonicalPayload(p json.RawMessage) json.RawMessage {
	if pv, err := parseValue(p); err == nil {
		return json.RawMessage(pv.json())
	}
	return rawCopy(p)
}

// evalFlag resolves one flag by key. ok=false means the flag is absent or
// deleted and therefore has no answer at all (as opposed to a definite false).
func (e *evaluator) evalFlag(key string) (flagOutcome, bool) {
	if o, ok := e.cache[key]; ok {
		return o, true
	}
	if e.stack[key] {
		// A reference cycle is not answerable. Store validation rejects these,
		// but the stateless entry point needs a guard too.
		return inconclusiveOutcome(), true
	}
	idx, ok := e.rules.byKey[key]
	if !ok {
		return flagOutcome{}, false
	}
	d := &e.rules.defs[idx]
	if d.Deleted {
		return flagOutcome{}, false
	}
	if !d.Active {
		o := boolOutcome(false)
		e.cache[key] = o
		return o, true
	}

	e.stack[key] = true
	o := e.evalActive(*d)
	delete(e.stack, key)
	e.cache[key] = o
	return o, true
}

func (e *evaluator) evalActive(d Def) flagOutcome {
	// The identity the rollout hashes, and the bag the conditions read.
	identifier, props := e.id.distinctID, e.id.person
	if d.AggregationGroupTypeIndex != nil {
		g, ok := e.id.groups[strconv.Itoa(*d.AggregationGroupTypeIndex)]
		if !ok || g.key == "" {
			return boolOutcome(false) // aggregates by a group the caller did not supply
		}
		identifier, props = g.key, g.props
	}

	// No conditions at all: gated only by `active`, boolean true, and the
	// boolean payload if one exists. A multivariate table is not walked.
	if len(d.Filters.Groups) == 0 {
		return e.trueOutcome(d)
	}

	// Variant-override groups first; the sort is stable so ties keep wire order.
	order := make([]ConditionGroup, len(d.Filters.Groups))
	copy(order, d.Filters.Groups)
	sort.SliceStable(order, func(i, j int) bool {
		return order[i].Variant != nil && order[j].Variant == nil
	})

	saw := false
	for _, g := range order {
		matched, bad := e.groupMatches(d.Key, g, identifier, props)
		switch {
		case bad:
			saw = true
		case matched:
			return e.matchOutcome(d, g, identifier)
		}
	}
	if saw {
		return inconclusiveOutcome()
	}
	return boolOutcome(false)
}

func (e *evaluator) trueOutcome(d Def) flagOutcome {
	o := boolOutcome(true)
	if p, ok := d.Filters.Payloads["true"]; ok {
		o.hasPayload = true
		o.payload = canonicalPayload(p)
	}
	return o
}

func (e *evaluator) matchOutcome(d Def, matched ConditionGroup, identifier string) flagOutcome {
	variant := resolveVariant(d, matched, identifier)
	if variant == nil {
		return e.trueOutcome(d)
	}
	o := flagOutcome{value: value{k: kStr, s: *variant}}
	if p, ok := d.Filters.Payloads[*variant]; ok {
		o.hasPayload = true
		o.payload = canonicalPayload(p)
	}
	return o
}

func (e *evaluator) groupMatches(dKey string, g ConditionGroup, identifier string, props map[string]value) (matched, inconclusive bool) {
	for _, f := range g.Properties {
		switch f.Type {
		case TypeCohort:
			// The cohort store is outside this engine; the whole group is
			// undecidable, regardless of what follows it.
			return false, true
		case TypeFlag:
			m, bad := e.matchFlagReference(f)
			if bad {
				return false, true
			}
			if !m {
				return false, false
			}
		default:
			if !matchProperty(f, props) {
				return false, false
			}
		}
	}
	pct := 100.0
	if g.RolloutPercentage != nil {
		pct = *g.RolloutPercentage
	}
	if pct < 100 && hashOf(dKey+".", identifier, "") > pct/100 {
		return false, false
	}
	return true, false
}

// matchFlagReference evaluates a `type:"flag"` condition. A missing/deleted
// target or an inconclusive target makes the comparison inconclusive; only a
// definite target outcome can be negated.
func (e *evaluator) matchFlagReference(f PropertyFilter) (matched, inconclusive bool) {
	if f.Operator != nil && *f.Operator != OpFlagEvaluatesTo {
		return false, true // not a flag comparison; the Store rejects this up front
	}
	if f.Value == nil {
		return false, true
	}
	expected, err := parseValue(f.Value)
	if err != nil {
		return false, true
	}
	var cmpBool bool
	var wantBool bool
	var cmpStr bool
	var wantStr string
	switch expected.k {
	case kBool:
		cmpBool, wantBool = true, expected.b
	case kStr:
		if expected.s == "" {
			return false, true
		}
		cmpStr, wantStr = true, expected.s
	default:
		return false, true
	}

	got, ok := e.evalFlag(f.Key)
	if !ok || got.inconclusive {
		return false, true
	}

	var m bool
	switch {
	case cmpBool:
		// Boolean true never equals a non-empty variant string: the actual
		// JSON value must itself be a boolean.
		m = got.value.k == kBool && got.value.b == wantBool
	case cmpStr:
		m = got.value.k == kStr && got.value.s == wantStr
	}

	if f.Negation != nil && *f.Negation {
		m = !m
	}
	return m, false
}

func resolveVariant(d Def, matched ConditionGroup, identifier string) *string {
	mv := d.Filters.Multivariate
	if mv == nil {
		return nil
	}
	if matched.Variant != nil {
		for _, v := range mv.Variants {
			if v.Key == *matched.Variant {
				return matched.Variant
			}
		}
	}
	h := hashOf(d.Key+".", identifier, "variant")
	cumulative := 0.0
	for i := range mv.Variants {
		cumulative += mv.Variants[i].RolloutPercentage / 100
		if h < cumulative {
			return &mv.Variants[i].Key
		}
	}
	return nil
}

// EvaluateJSON is the wire-shaped entry point: a definitions array and an
// evaluation context, both JSON, in — the PostHog-shaped response out. Numbers
// keep their literal form through the decode so property comparisons see
// exactly what the caller sent.
func EvaluateJSON(defsJSON, ctxJSON []byte) ([]byte, error) {
	var defs []Def
	if err := decode(defsJSON, &defs); err != nil {
		return nil, fmt.Errorf("bad definitions: %w", err)
	}
	// distinct_id is required to be PRESENT, though it may be empty.
	var wire struct {
		DistinctID       *string             `json:"distinct_id"`
		PersonProperties map[string]any      `json:"person_properties"`
		Groups           map[string]GroupCtx `json:"groups"`
	}
	if err := decode(ctxJSON, &wire); err != nil {
		return nil, fmt.Errorf("bad context: %w", err)
	}
	if wire.DistinctID == nil {
		return nil, fmt.Errorf("bad context: missing field `distinct_id`")
	}
	ctx := Context{DistinctID: *wire.DistinctID, PersonProperties: wire.PersonProperties, Groups: wire.Groups}
	// Encoded with HTML escaping off: the reference emits < > & literally, and
	// encoding/json would not.
	var buf bytes.Buffer
	enc := json.NewEncoder(&buf)
	enc.SetEscapeHTML(false)
	if err := enc.Encode(Evaluate(defs, ctx)); err != nil {
		return nil, err
	}
	return bytes.TrimRight(buf.Bytes(), "\n"), nil
}

func decode(b []byte, v any) error {
	dec := json.NewDecoder(bytes.NewReader(b))
	dec.UseNumber()
	return dec.Decode(v)
}
