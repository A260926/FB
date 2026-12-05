package flags

// A Store publishes whole rule sets and hands out request-scoped handles.
//
// Publishing swaps a fully validated, independently owned rule set atomically
// and bumps a generation. A handle pins the rule set and the identity it saw
// when Begin was called, so every later step of that request — even after a
// newer generation has been published — reads the same definitions and the same
// dependency answers.

import (
	"encoding/json"
	"fmt"
	"strings"
	"sync"
)

// Store holds the currently published rule set. Its zero value is not usable;
// create one with NewStore.
type Store struct {
	mu    sync.RWMutex
	rules *ruleSet
	gen   uint64
}

// NewStore validates and publishes an initial rule set. The initial generation
// is 1.
func NewStore(defs []Def) (*Store, error) {
	rules, err := prepareRules(defs)
	if err != nil {
		return nil, err
	}
	return &Store{rules: rules, gen: 1}, nil
}

// Replace validates and publishes a new rule set. On success it returns the new
// generation (one more than the previous generation); on any error the
// published rules and generation are untouched.
//
// The write lock is held only for the pointer swap, so a Replace never waits
// for in-flight requests to finish; those keep reading the rule set they
// pinned.
func (s *Store) Replace(defs []Def) (uint64, error) {
	rules, err := prepareRules(defs)
	if err != nil {
		return 0, err
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	s.rules = rules
	s.gen++
	return s.gen, nil
}

// Begin pins the current generation's rule set and a private copy of the
// caller's identity. The returned handle is independent of later Replace calls
// and may be evaluated repeatedly and concurrently.
func (s *Store) Begin(ctx Context) *Request {
	s.mu.RLock()
	rules, gen := s.rules, s.gen
	s.mu.RUnlock()
	return &Request{
		rules: rules,
		gen:   gen,
		id:    newIdentity(ctx),
	}
}

// Request is one request-scoped evaluation handle.
type Request struct {
	rules *ruleSet
	gen   uint64
	id    *evalIdentity

	mu sync.Mutex // guards the shared evaluator's dependency cache
	ev *evaluator
}

// Generation reports the rule generation this handle pinned at Begin.
func (r *Request) Generation() uint64 { return r.gen }

// Evaluate answers flags for the handle's identity. Called with no keys it
// reads every non-deleted flag; called with keys it restricts the output to
// exactly those flags. Dependencies are resolved through the same evaluator
// but never appear in the returned maps unless requested. The returned maps
// and RawMessages are owned by the caller.
func (r *Request) Evaluate(keys ...string) Result {
	r.mu.Lock()
	defer r.mu.Unlock()
	if r.ev == nil {
		r.ev = newEvaluatorWithIdentity(r.rules, r.id)
	}
	return r.ev.evaluate(keys)
}

// ── validation and ownership ────────────────────────────────────────────────

// prepareRules validates a definition set and returns a rule set that shares
// no mutable memory with the caller's defs.
func prepareRules(defs []Def) (*ruleSet, error) {
	cp := deepCopyDefs(defs)
	if err := validateDefs(cp); err != nil {
		return nil, err
	}
	return newRuleSet(cp), nil
}

func validateDefs(defs []Def) error {
	idx := make(map[string]int, len(defs))
	for i := range defs {
		key := defs[i].Key
		if key == "" {
			return fmt.Errorf("flag at index %d has an empty key", i)
		}
		if _, dup := idx[key]; dup {
			return fmt.Errorf("duplicate flag key %q", key)
		}
		idx[key] = i
	}

	// Every reference must resolve, and the reference condition itself must be
	// well formed — checked even when the owning flag is inactive. Deleted
	// flags are part of the published definition set too, so their references
	// are validated on the same terms.
	for i := range defs {
		d := &defs[i]
		for gi := range d.Filters.Groups {
			g := &d.Filters.Groups[gi]
			for pi := range g.Properties {
				f := &g.Properties[pi]
				if f.Type != TypeFlag {
					continue
				}
				if f.Operator != nil && *f.Operator != OpFlagEvaluatesTo {
					return fmt.Errorf("flag %q has a flag reference %q with operator %q, want %q",
						d.Key, f.Key, *f.Operator, OpFlagEvaluatesTo)
				}
				if !validFlagReferenceValue(f.Value) {
					return fmt.Errorf("flag %q has a flag reference to %q whose value is not a boolean or a non-empty variant string",
						d.Key, f.Key)
				}
				ti, ok := idx[f.Key]
				if !ok {
					return fmt.Errorf("flag %q references unknown flag %q", d.Key, f.Key)
				}
				if defs[ti].Deleted {
					return fmt.Errorf("flag %q references deleted flag %q", d.Key, f.Key)
				}
			}
		}
	}

	if err := detectCycles(defs, idx); err != nil {
		return err
	}
	return nil
}

// validFlagReferenceValue reports whether a flag comparison value is a boolean
// or a non-empty string (the variant spelling).
func validFlagReferenceValue(raw []byte) bool {
	if raw == nil {
		return false
	}
	v, err := parseValue(raw)
	if err != nil {
		return false
	}
	switch v.k {
	case kBool:
		return true
	case kStr:
		return v.s != ""
	}
	return false
}

// flagRefs returns the keys a flag's active-referencing filters point at.
func flagRefs(d *Def) []string {
	var refs []string
	for gi := range d.Filters.Groups {
		for pi := range d.Filters.Groups[gi].Properties {
			f := &d.Filters.Groups[gi].Properties[pi]
			if f.Type == TypeFlag {
				refs = append(refs, f.Key)
			}
		}
	}
	return refs
}

// detectCycles walks the reference graph and reports the first cycle as a
// closed chain, e.g. "a -> b -> a".
func detectCycles(defs []Def, idx map[string]int) error {
	const (
		visiting = iota + 1
		done
	)
	state := make(map[string]int, len(defs))
	var stack []string

	var visit func(key string) error
	visit = func(key string) error {
		switch state[key] {
		case done:
			return nil
		case visiting:
			start := 0
			for i, k := range stack {
				if k == key {
					start = i
					break
				}
			}
			chain := append(append([]string{}, stack[start:]...), key)
			return fmt.Errorf("flag reference cycle: %s", strings.Join(chain, " -> "))
		}
		state[key] = visiting
		stack = append(stack, key)
		for _, ref := range flagRefs(&defs[idx[key]]) {
			if err := visit(ref); err != nil {
				return err
			}
		}
		stack = stack[:len(stack)-1]
		state[key] = done
		return nil
	}

	for i := range defs {
		if err := visit(defs[i].Key); err != nil {
			return err
		}
	}
	return nil
}

// deepCopyDefs copies every slice, map, pointer and raw message so the store
// owns its rules outright: later caller mutation cannot reach published data,
// and a published rule set cannot be reached from a caller's retained defs.
func deepCopyDefs(defs []Def) []Def {
	if defs == nil {
		return nil
	}
	out := make([]Def, len(defs))
	for i := range defs {
		out[i] = deepCopyDef(defs[i])
	}
	return out
}

func deepCopyDef(d Def) Def {
	c := Def{
		Key:     d.Key,
		Active:  d.Active,
		Deleted: d.Deleted,
		Filters: deepCopyFilters(d.Filters),
	}
	if d.AggregationGroupTypeIndex != nil {
		n := *d.AggregationGroupTypeIndex
		c.AggregationGroupTypeIndex = &n
	}
	return c
}

func deepCopyFilters(f Filters) Filters {
	c := Filters{Payloads: deepCopyPayloads(f.Payloads)}
	if f.Groups != nil {
		c.Groups = make([]ConditionGroup, len(f.Groups))
		for i := range f.Groups {
			g := f.Groups[i]
			cg := ConditionGroup{
				Properties:        make([]PropertyFilter, len(g.Properties)),
				RolloutPercentage: copyFloatPtr(g.RolloutPercentage),
				Variant:           copyStringPtr(g.Variant),
			}
			for j := range g.Properties {
				cg.Properties[j] = deepCopyProperty(g.Properties[j])
			}
			c.Groups[i] = cg
		}
	}
	if f.Multivariate != nil {
		vs := make([]Variant, len(f.Multivariate.Variants))
		copy(vs, f.Multivariate.Variants)
		c.Multivariate = &Multivariate{Variants: vs}
	}
	return c
}

func deepCopyProperty(p PropertyFilter) PropertyFilter {
	c := PropertyFilter{
		Key:   p.Key,
		Type:  p.Type,
		Value: rawCopy(p.Value),
	}
	if p.Operator != nil {
		o := *p.Operator
		c.Operator = &o
	}
	if p.Negation != nil {
		n := *p.Negation
		c.Negation = &n
	}
	if p.GroupTypeIndex != nil {
		n := *p.GroupTypeIndex
		c.GroupTypeIndex = &n
	}
	return c
}

func deepCopyPayloads(m map[string]json.RawMessage) map[string]json.RawMessage {
	if m == nil {
		return nil
	}
	out := make(map[string]json.RawMessage, len(m))
	for k, v := range m {
		out[k] = rawCopy(v)
	}
	return out
}

func copyFloatPtr(p *float64) *float64 {
	if p == nil {
		return nil
	}
	v := *p
	return &v
}

func copyStringPtr(p *string) *string {
	if p == nil {
		return nil
	}
	v := *p
	return &v
}
