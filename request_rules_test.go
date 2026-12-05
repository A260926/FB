package flags

// Regression tests for the request-scoped handle (Store / Begin / Generation)
// and the complete rule-set hot swap, plus flag-to-flag dependency evaluation.
// They deliberately use channel barriers rather than sleeps so they are
// deterministic under -race.

import (
	"encoding/json"
	"strings"
	"sync"
	"testing"

	"github.com/hanzoai/flags/go/task_support/taskcheck"
)

func decodeDefsForTest(s string) ([]Def, error) {
	var defs []Def
	err := json.Unmarshal([]byte(s), &defs)
	return defs, err
}

func payloadMap(t *testing.T, res Result, key string) map[string]any {
	t.Helper()
	var m map[string]any
	raw, ok := res.FeatureFlagPayloads[key]
	if !ok {
		return nil
	}
	if err := json.Unmarshal(raw, &m); err != nil {
		return nil
	}
	return m
}

func rawFlag(res Result, key string) string {
	return string(res.FeatureFlags[key])
}

// ── graph ───────────────────────────────────────────────────────────────────

func TestRequestRulesGraph(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		defs, err := decodeDefsForTest(`[
			{"key":"root","active":true},
			{"key":"left","active":true,"filters":{"groups":[{"properties":[{"key":"root","type":"flag","value":true}]}]}},
			{"key":"right","active":true,"filters":{"groups":[{"properties":[{"key":"root","type":"flag","operator":"flag_evaluates_to","value":true}]}]}},
			{"key":"top","active":true,"filters":{"groups":[{"properties":[
				{"key":"left","type":"flag","value":true},
				{"key":"right","type":"flag","operator":"flag_evaluates_to","value":true}]}]}},
			{"key":"vdep","active":true,"filters":{
				"groups":[{"properties":[],"rollout_percentage":100}],
				"multivariate":{"variants":[{"key":"blue","rollout_percentage":100}]},
				"payloads":{"blue":{"grade":"A"}}}},
			{"key":"vchild","active":true,"filters":{"groups":[{"properties":[
				{"key":"vdep","type":"flag","operator":"flag_evaluates_to","value":"blue"}]}]}},
			{"key":"boolchild","active":true,"filters":{"groups":[{"properties":[
				{"key":"vdep","type":"flag","value":true}]}]}},
			{"key":"negbool","active":true,"filters":{"groups":[{"properties":[
				{"key":"vdep","type":"flag","value":true,"negation":true}]}]}},
			{"key":"cohortgate","active":true,"filters":{"groups":[{"properties":[
				{"key":"id","type":"cohort","value":7}]}]}},
			{"key":"negcohort","active":true,"filters":{"groups":[{"properties":[
				{"key":"cohortgate","type":"flag","value":true,"negation":true}]}]}},
			{"key":"fallback","active":true,"filters":{"groups":[
				{"properties":[{"key":"cohortgate","type":"flag","value":true,"negation":true}]},
				{"properties":[],"rollout_percentage":100}]}}
		]`)
		c.Check(err == nil, "decode graph defs: %v", err)
		if err != nil {
			return
		}

		store, err := NewStore(defs)
		c.Check(err == nil, "NewStore graph defs: %v", err)
		if err != nil {
			return
		}
		ctx := Context{DistinctID: "diamond-user"}
		req := store.Begin(ctx)
		c.Check(req.Generation() == 1, "initial generation should be 1, got %d", req.Generation())

		// Diamond: root feeds both children, which feed top. Each shared
		// dependency must resolve once and the diamond closes to true.
		top := req.Evaluate("top")
		c.Check(rawFlag(top, "top") == "true", "diamond top should be true, got %q", rawFlag(top, "top"))
		_, leakedRoot := top.FeatureFlags["root"]
		_, leakedLeft := top.FeatureFlags["left"]
		c.Check(!leakedRoot && !leakedLeft, "requested keys must not leak dependencies into the result: %v", top.FeatureFlags)
		c.Check(!top.ErrorsWhileComputingFlags, "a resolved diamond should be clean")

		both := req.Evaluate("left", "root")
		c.Check(rawFlag(both, "left") == "true" && rawFlag(both, "root") == "true",
			"left/root should both be true: %v", both.FeatureFlags)

		// Variant exact comparison: the referenced flag's actual value is the
		// variant string "blue".
		vc := req.Evaluate("vchild", "vdep")
		c.Check(rawFlag(vc, "vdep") == `"blue"`, "vdep should be variant blue, got %q", rawFlag(vc, "vdep"))
		c.Check(rawFlag(vc, "vchild") == "true", "exact variant reference should match, got %q", rawFlag(vc, "vchild"))
		c.Check(payloadMap(t, vc, "vdep")["grade"] == "A", "variant payload should follow the match")

		// Boolean true is NOT the same as any non-empty variant string.
		boolC := req.Evaluate("boolchild")
		c.Check(rawFlag(boolC, "boolchild") == "false",
			"boolean true must not equal variant blue")
		_, hasBoolC := boolC.FeatureFlags["boolchild"]
		c.Check(hasBoolC && !boolC.ErrorsWhileComputingFlags,
			"a definite mismatch is a clean false, not inconclusive")

		// A direct boolean reference (truth) is an exact boolean comparison.
		boolDirect, boolErr := decodeDefsForTest(`[
			{"key":"truth","active":true},
			{"key":"wantsTrue","active":true,"filters":{"groups":[{"properties":[
				{"key":"truth","type":"flag","value":true}]}]}},
			{"key":"wantsFalse","active":true,"filters":{"groups":[{"properties":[
				{"key":"truth","type":"flag","value":false}]}]}}
		]`)
		c.Check(boolErr == nil, "decode bool reference defs: %v", boolErr)
		if boolErr == nil {
			br := Evaluate(boolDirect, ctx)
			c.Check(rawFlag(br, "wantsTrue") == "true" && rawFlag(br, "wantsFalse") == "false",
				"boolean comparison should match the referenced flag's JSON boolean: %v", br.FeatureFlags)
		}
		// ... but that definite comparison can be negated.
		c.Check(rawFlag(req.Evaluate("negbool"), "negbool") == "true",
			"a definite false comparison should negate to true")

		// negating a definite match yields a definite false.
		negHit, negHitErr := decodeDefsForTest(`[
			{"key":"truth","active":true},
			{"key":"negHit","active":true,"filters":{"groups":[{"properties":[
				{"key":"truth","type":"flag","value":true,"negation":true}]}]}}
		]`)
		c.Check(negHitErr == nil, "decode negated-hit defs: %v", negHitErr)
		if negHitErr == nil {
			nh := Evaluate(negHit, ctx)
			c.Check(rawFlag(nh, "negHit") == "false" && !nh.ErrorsWhileComputingFlags,
				"negating a definite match must be a clean false: %v", nh.FeatureFlags)
		}

		// When the referenced flag is inconclusive (cohort filter), the
		// referencing condition is inconclusive too; negation must not turn it
		// into a pass.
		gate := req.Evaluate("cohortgate")
		_, hasGate := gate.FeatureFlags["cohortgate"]
		c.Check(!hasGate && gate.ErrorsWhileComputingFlags,
			"cohort-gated flag should be omitted with an error, got %v", gate)

		neg := req.Evaluate("negcohort")
		_, hasNeg := neg.FeatureFlags["negcohort"]
		c.Check(!hasNeg, "negated inconclusive reference must not be reported as true: %v", neg.FeatureFlags)
		c.Check(neg.ErrorsWhileComputingFlags, "negated inconclusive reference must set the error flag")

		// A later group that definitely matches still wins over an earlier
		// inconclusive group.
		fb := req.Evaluate("fallback")
		c.Check(rawFlag(fb, "fallback") == "true", "later definite group should match, got %q", rawFlag(fb, "fallback"))
		c.Check(!fb.ErrorsWhileComputingFlags, "the definite later group should leave a clean result")

		// The stateless entry point resolves legal references through the very
		// same interpreter.
		direct := Evaluate(defs, ctx)
		c.Check(rawFlag(direct, "vchild") == "true" && rawFlag(direct, "top") == "true",
			"stateless Evaluate should resolve references: %v", direct.FeatureFlags)

		// A cycle in the stateless path is inconclusive, not a hang or a guess.
		cyc, err := decodeDefsForTest(`[
			{"key":"a","active":true,"filters":{"groups":[{"properties":[{"key":"b","type":"flag","value":true}]}]}},
			{"key":"b","active":true,"filters":{"groups":[{"properties":[{"key":"a","type":"flag","value":true}]}]}}
		]`)
		c.Check(err == nil, "decode cycle defs: %v", err)
		if err != nil {
			return
		}
		cycRes := Evaluate(cyc, ctx)
		_, hasA := cycRes.FeatureFlags["a"]
		_, hasB := cycRes.FeatureFlags["b"]
		c.Check(!hasA && !hasB && cycRes.ErrorsWhileComputingFlags,
			"stateless cycle should be inconclusive: %v", cycRes.FeatureFlags)
	})
}

// ── publishing ──────────────────────────────────────────────────────────────

func expectError(c *taskcheck.C, err error, substrs ...string) {
	c.Check(err != nil, "expected an error, got nil")
	if err == nil {
		return
	}
	for _, s := range substrs {
		c.Check(strings.Contains(err.Error(), s), "error %q should mention %q", err, s)
	}
}

func TestRequestRulesPublish(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		v1, err := decodeDefsForTest(`[
			{"key":"base","active":true},
			{"key":"child","active":true,"filters":{"groups":[{"properties":[{"key":"base","type":"flag","value":true}]}]}}
		]`)
		c.Check(err == nil, "decode v1: %v", err)
		if err != nil {
			return
		}
		store, err := NewStore(v1)
		c.Check(err == nil, "NewStore v1: %v", err)
		if err != nil {
			return
		}
		c.Check(store.Begin(Context{DistinctID: "u"}).Generation() == 1, "initial generation is 1")

		// Invalid creations all fail without leaving a store behind.
		for _, tc := range []struct {
			name  string
			json  string
			parts []string
		}{
			{"empty key", `[{"key":"","active":true}]`, []string{"empty"}},
			{"duplicate key", `[{"key":"same","active":true},{"key":"same","active":false}]`, []string{"duplicate", "same"}},
			{"missing target", `[{"key":"a","active":true,"filters":{"groups":[{"properties":[{"key":"ghost","type":"flag","value":true}]}]}}]`, []string{"a", "ghost"}},
			{"deleted target", `[{"key":"gone","active":true,"deleted":true},{"key":"a","active":true,"filters":{"groups":[{"properties":[{"key":"gone","type":"flag","value":true}]}]}}]`, []string{"a", "gone", "deleted"}},
			{"bad operator", `[{"key":"base","active":true},{"key":"a","active":true,"filters":{"groups":[{"properties":[{"key":"base","type":"flag","operator":"exact","value":true}]}]}}]`, []string{"a", "operator"}},
			{"boolean-less value", `[{"key":"base","active":true},{"key":"a","active":true,"filters":{"groups":[{"properties":[{"key":"base","type":"flag","value":5}]}]}}]`, []string{"a", "value"}},
			{"empty variant value", `[{"key":"base","active":true},{"key":"a","active":true,"filters":{"groups":[{"properties":[{"key":"base","type":"flag","value":""}]}]}}]`, []string{"a", "value"}},
			{"inactive flag still validated", `[{"key":"a","active":false,"filters":{"groups":[{"properties":[{"key":"ghost","type":"flag","value":true}]}]}}]`, []string{"a", "ghost"}},
		} {
			d, derr := decodeDefsForTest(tc.json)
			c.Check(derr == nil, "%s: decode: %v", tc.name, derr)
			if derr != nil {
				continue
			}
			_, nerr := NewStore(d)
			expectError(c, nerr, tc.parts...)
		}

		// A cycle is rejected and its closed chain is reported.
		cycDefs, derr := decodeDefsForTest(`[
			{"key":"a","active":true,"filters":{"groups":[{"properties":[{"key":"b","type":"flag","value":true}]}]}},
			{"key":"b","active":true,"filters":{"groups":[{"properties":[{"key":"a","type":"flag","value":true}]}]}}
		]`)
		c.Check(derr == nil, "decode cycle: %v", derr)
		if derr == nil {
			_, cerr := NewStore(cycDefs)
			expectError(c, cerr, "cycle", "a -> b -> a")

			// A rejected publish leaves the existing rules and generation alone.
			r := store.Begin(Context{DistinctID: "u"})
			c.Check(r.Generation() == 1, "generation unchanged after failed create")
			c.Check(rawFlag(r.Evaluate("base"), "base") == "true", "existing rules unchanged after failed create")
		}

		// Successful publishes increment monotonically; failures do not.
		v2, err := decodeDefsForTest(`[
			{"key":"base","active":true},
			{"key":"child","active":true,"filters":{"groups":[{"properties":[{"key":"base","type":"flag","value":true}]}]}},
			{"key":"fresh","active":true}
		]`)
		c.Check(err == nil, "decode v2: %v", err)
		if err != nil {
			return
		}
		gen, err := store.Replace(v2)
		c.Check(err == nil, "Replace v2: %v", err)
		if err != nil {
			return
		}
		c.Check(gen == 2, "first Replace should publish generation 2, got %d", gen)
		c.Check(store.Begin(Context{DistinctID: "u"}).Generation() == 2, "new handles see generation 2")
		c.Check(rawFlag(store.Begin(Context{DistinctID: "u"}).Evaluate("fresh"), "fresh") == "true", "new rules are live")

		// The rejected cycle must not move the generation.
		_, cerr := store.Replace(cycDefs)
		expectError(c, cerr, "cycle", "a -> b -> a")
		c.Check(store.Begin(Context{DistinctID: "u"}).Generation() == 2, "generation unchanged after failed Replace")

		// Publishing can resume normally after a rejected cycle.
		v3, err := decodeDefsForTest(`[{"key":"only","active":true}]`)
		c.Check(err == nil, "decode v3: %v", err)
		if err != nil {
			return
		}
		gen3, err := store.Replace(v3)
		c.Check(err == nil, "Replace resume: %v", err)
		if err != nil {
			return
		}
		c.Check(gen3 == 3, "resumed Replace should publish generation 3, got %d", gen3)
		res := store.Begin(Context{DistinctID: "u"}).Evaluate()
		c.Check(rawFlag(res, "only") == "true", "resumed rules should be live: %v", res.FeatureFlags)
		_, stale := res.FeatureFlags["fresh"]
		c.Check(!stale, "replaced-away flags must be gone: %v", res.FeatureFlags)

		// Concurrent publishes form a monotonic, duplicate-free generation
		// sequence.
		concStore, err := NewStore([]Def{{Key: "seed", Active: true}})
		c.Check(err == nil, "concurrent NewStore: %v", err)
		if err != nil {
			return
		}
		const publishers = 8
		gens := make(chan uint64, publishers)
		start := make(chan struct{})
		var ready, wg sync.WaitGroup
		ready.Add(publishers)
		wg.Add(publishers)
		for i := 0; i < publishers; i++ {
			go func() {
				defer wg.Done()
				ready.Done()
				<-start
				g, perr := concStore.Replace([]Def{{Key: "seed", Active: true}})
				if perr != nil {
					c.Check(false, "concurrent Replace failed: %v", perr)
					return
				}
				gens <- g
			}()
		}
		ready.Wait() // all goroutines are parked on the barrier
		close(start)
		wg.Wait()
		close(gens)

		seen := map[uint64]bool{}
		for g := range gens {
			seen[g] = true
			c.Check(g >= 2 && g <= publishers+1, "generation %d out of range", g)
		}
		c.Check(len(seen) == publishers, "concurrent publishes should each get a distinct generation: %v", seen)
		c.Check(concStore.Begin(Context{DistinctID: "u"}).Generation() == publishers+1,
			"final generation should be %d", publishers+1)

		// Concurrent Begin during a hot swap always pins one complete rule
		// set: the variant and its payload must agree.
		variantDefs := func(v, kind string) []Def {
			return []Def{{
				Key:    "shape",
				Active: true,
				Filters: Filters{
					Groups:       []ConditionGroup{{Properties: []PropertyFilter{}, RolloutPercentage: floatPtr(100)}},
					Multivariate: &Multivariate{Variants: []Variant{{Key: v, RolloutPercentage: 100}}},
					Payloads:     map[string]json.RawMessage{v: json.RawMessage(`{"kind":"` + kind + `"}`)},
				},
			}}
		}
		swapStore, err := NewStore(variantDefs("alpha", "alpha"))
		c.Check(err == nil, "swap NewStore: %v", err)
		if err != nil {
			return
		}
		swapStart := make(chan struct{})
		var swapReady, rwg sync.WaitGroup
		const readers = 4
		swapReady.Add(1 + readers)
		// One publisher flips the rule set back and forth.
		rwg.Add(1)
		go func() {
			defer rwg.Done()
			swapReady.Done()
			<-swapStart
			for i := 0; i < 40; i++ {
				if i%2 == 0 {
					_, _ = swapStore.Replace(variantDefs("beta", "beta"))
				} else {
					_, _ = swapStore.Replace(variantDefs("alpha", "alpha"))
				}
			}
		}()
		// Several readers Begin and Evaluate. Each result must correspond to
		// exactly one published rule set.
		for i := 0; i < readers; i++ {
			rwg.Add(1)
			go func() {
				defer rwg.Done()
				swapReady.Done()
				<-swapStart
				for j := 0; j < 40; j++ {
					r := swapStore.Begin(Context{DistinctID: "u"})
					res := r.Evaluate()
					if !res.IsEnabled("shape") {
						c.Check(false, "shape should be enabled for every generation: %v", res.FeatureFlags)
						continue
					}
					variant := res.Variant("shape")
					// The payload must match the variant of the same rule set.
					c.Check(variant == "alpha" || variant == "beta",
						"unexpected variant %q", variant)
					if variant != "alpha" && variant != "beta" {
						continue
					}
					pm := payloadMap(t, res, "shape")
					c.Check(pm != nil && pm["kind"] == variant,
						"variant %q and payload %v should come from one complete rule set", variant, pm)
				}
			}()
		}
		swapReady.Wait() // parked on the barrier
		close(swapStart)
		rwg.Wait()
	})
}

func floatPtr(f float64) *float64 { return &f }

// ── isolation ───────────────────────────────────────────────────────────────

func TestRequestRulesIsolation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// ── Begin deep-copies the identity ──────────────────────────────────
		defs, err := decodeDefsForTest(`[
			{"key":"plan","active":true,"filters":{"groups":[{"properties":[
				{"key":"tier","type":"person","operator":"exact","value":"gold"},
				{"key":"tags","type":"person","operator":"exact","value":"vip"},
				{"key":"nested","type":"person","operator":"exact","value":{"k":"v","inner":{"x":1}}}]}]}},
			{"key":"org","active":true,"aggregation_group_type_index":0,"filters":{"groups":[{"properties":[
				{"key":"tier","type":"group","operator":"exact","value":"enterprise"}]}]}}
		]`)
		c.Check(err == nil, "decode isolation defs: %v", err)
		if err != nil {
			return
		}
		store, err := NewStore(defs)
		c.Check(err == nil, "NewStore isolation defs: %v", err)
		if err != nil {
			return
		}

		nested := map[string]any{"k": "v", "inner": map[string]any{"x": 1}}
		flagList := []any{"vip", "beta"}
		ctx := Context{
			DistinctID:       "iso-user",
			PersonProperties: map[string]any{"tier": "gold", "nested": nested, "tags": "vip", "flagList": flagList, "objs": []any{map[string]any{"a": true}}},
			Groups: map[string]GroupCtx{
				"0": {Key: "acme", Properties: map[string]any{"tier": "enterprise"}},
			},
		}
		req := store.Begin(ctx)

		c.Check(req.Evaluate("plan").IsEnabled("plan"), "precondition: pinned identity should match plan")

		// Mutate every nested input the caller handed over.
		ctx.PersonProperties["tier"] = "bronze"
		ctx.PersonProperties["tags"] = "plain"
		nested["k"] = "changed"
		nested["inner"].(map[string]any)["x"] = 99
		flagList[0] = "plain"
		ctx.PersonProperties["objs"].([]any)[0].(map[string]any)["a"] = false
		g := ctx.Groups["0"]
		g.Properties["tier"] = "free"
		ctx.Groups["0"] = g
		ctx.Groups["1"] = GroupCtx{Key: "later", Properties: map[string]any{"tier": "enterprise"}}
		ctx.DistinctID = "another-user"

		res := req.Evaluate("plan", "org")
		c.Check(rawFlag(res, "plan") == "true", "pinned person properties should survive caller mutation: %v", res.FeatureFlags)
		c.Check(rawFlag(res, "org") == "true", "pinned group properties should survive caller mutation: %v", res.FeatureFlags)

		// ── publish owns all nested rule data ───────────────────────────────
		mutableDefs, err := decodeDefsForTest(`[{"key":"owned","active":true,"filters":{
			"groups":[{"properties":[{"key":"tier","type":"person","operator":"exact","value":"gold"},{"key":"n","type":"person","operator":"gte","value":2}],"rollout_percentage":100}],
			"payloads":{"true":{"cta":"buy","nested":{"k":"keep"}}}}}]`)
		c.Check(err == nil, "decode owned defs: %v", err)
		if err != nil {
			return
		}
		ownedStore, err := NewStore(mutableDefs)
		c.Check(err == nil, "NewStore owned defs: %v", err)
		if err != nil {
			return
		}
		// Scribble over every owned piece the caller retained.
		for i := range mutableDefs[0].Filters.Groups[0].Properties[0].Value {
			mutableDefs[0].Filters.Groups[0].Properties[0].Value[i] = 'x'
		}
		*mutableDefs[0].Filters.Groups[0].Properties[0].Operator = OpIsNotSet
		*mutableDefs[0].Filters.Groups[0].RolloutPercentage = 0
		for i := range mutableDefs[0].Filters.Payloads["true"] {
			mutableDefs[0].Filters.Payloads["true"][i] = 'x'
		}
		mutableDefs[0].Filters.Multivariate = &Multivariate{Variants: []Variant{{Key: "evil", RolloutPercentage: 100}}}
		mutableDefs[0].Key = "renamed"

		ownedRes := ownedStore.Begin(Context{DistinctID: "u", PersonProperties: map[string]any{"tier": "gold", "n": 3}}).Evaluate()
		c.Check(rawFlag(ownedRes, "owned") == "true", "published rules must not alias caller memory: %v", ownedRes.FeatureFlags)
		pm := payloadMap(t, ownedRes, "owned")
		nestedPayload, _ := pm["nested"].(map[string]any)
		c.Check(pm != nil && pm["cta"] == "buy" && nestedPayload["k"] == "keep",
			"published payload must be an independent copy: %v", pm)
		_, renamed := ownedRes.FeatureFlags["renamed"]
		c.Check(!renamed, "caller-mutated key must not reach the store")

		// ── returned maps and raw messages are caller-owned ──────────────────
		ret := req.Evaluate("plan")
		planRaw, hasPlan := ret.FeatureFlags["plan"]
		c.Check(hasPlan, "plan flag should be present")
		if hasPlan {
			planRaw[0] = 'x'
		}
		delete(ret.FeatureFlags, "plan")
		ret.FeatureFlags["junk"] = json.RawMessage("true")

		again := req.Evaluate("plan")
		c.Check(rawFlag(again, "plan") == "true", "mutating a returned map must not pollute later reads: %v", again.FeatureFlags)
		other := store.Begin(Context{DistinctID: "iso-user", PersonProperties: map[string]any{"tier": "gold", "tags": "vip", "nested": map[string]any{"k": "v", "inner": map[string]any{"x": 1}}}})
		c.Check(rawFlag(other.Evaluate("plan"), "plan") == "true", "another handle must be unaffected")

		// Mutate a returned payload from the owned store as well.
		owned2 := ownedStore.Begin(Context{DistinctID: "u", PersonProperties: map[string]any{"tier": "gold", "n": 3}}).Evaluate("owned")
		payloadRaw, hasPayload := owned2.FeatureFlagPayloads["owned"]
		c.Check(hasPayload, "owned flag should carry a payload")
		if hasPayload {
			payloadRaw[0] = 'x'
		}
		owned3 := ownedStore.Begin(Context{DistinctID: "u", PersonProperties: map[string]any{"tier": "gold", "n": 3}}).Evaluate("owned")
		c.Check(payloadMap(t, owned3, "owned")["cta"] == "buy",
			"mutating a returned payload must not pollute later reads")

		// ── two interleaved requests across generations ─────────────────────
		v1, err := decodeDefsForTest(`[{"key":"exp","active":true,"filters":{
			"groups":[{"properties":[],"rollout_percentage":100}],
			"multivariate":{"variants":[{"key":"legacy","rollout_percentage":100}]},
			"payloads":{"legacy":{"tier":"legacy"}}}}]`)
		c.Check(err == nil, "decode v1 exp: %v", err)
		if err != nil {
			return
		}
		v2, err := decodeDefsForTest(`[{"key":"exp","active":true,"filters":{
			"groups":[{"properties":[],"rollout_percentage":100}],
			"multivariate":{"variants":[{"key":"modern","rollout_percentage":100}]},
			"payloads":{"modern":{"tier":"modern"}}}}]`)
		c.Check(err == nil, "decode v2 exp: %v", err)
		if err != nil {
			return
		}
		expStore, err := NewStore(v1)
		c.Check(err == nil, "NewStore exp v1: %v", err)
		if err != nil {
			return
		}
		oldReq := expStore.Begin(Context{DistinctID: "same-user"})
		gen, err := expStore.Replace(v2)
		c.Check(err == nil, "Replace exp v2: %v", err)
		if err != nil {
			return
		}
		c.Check(gen == 2, "interleaved Replace should publish generation 2")
		newReq := expStore.Begin(Context{DistinctID: "same-user"})
		c.Check(oldReq.Generation() == 1 && newReq.Generation() == 2,
			"handles should pin generations 1 and 2, got %d and %d", oldReq.Generation(), newReq.Generation())

		start := make(chan struct{})
		oldCh := make(chan Result, 1)
		newCh := make(chan Result, 1)
		var pairReady, wg sync.WaitGroup
		pairReady.Add(2)
		wg.Add(2)
		go func() {
			defer wg.Done()
			pairReady.Done()
			<-start
			oldCh <- oldReq.Evaluate("exp")
		}()
		go func() {
			defer wg.Done()
			pairReady.Done()
			<-start
			newCh <- newReq.Evaluate("exp")
		}()
		pairReady.Wait() // both are parked on the barrier
		close(start)
		wg.Wait()
		oldRes := <-oldCh
		newRes := <-newCh

		c.Check(oldRes.Variant("exp") == "legacy", "old request should keep its variant, got %q", oldRes.Variant("exp"))
		c.Check(payloadMap(t, oldRes, "exp")["tier"] == "legacy", "old request should keep its payload")
		c.Check(newRes.Variant("exp") == "modern", "new request should see the new variant, got %q", newRes.Variant("exp"))
		c.Check(payloadMap(t, newRes, "exp")["tier"] == "modern", "new request should see the new payload")

		// The old handle stays readable after further publishes, too.
		_, err = expStore.Replace(v1)
		c.Check(err == nil, "third publish: %v", err)
		if err != nil {
			return
		}
		after := oldReq.Evaluate("exp")
		c.Check(after.Variant("exp") == "legacy", "old handle must stay readable after later generations, got %q", after.Variant("exp"))
		c.Check(payloadMap(t, after, "exp")["tier"] == "legacy", "old handle payload must stay stable")
	})
}
