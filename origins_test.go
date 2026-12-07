package koanf_test

import (
	"errors"
	"fmt"
	"reflect"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"testing"

	koanf "github.com/knadh/koanf/v2"
	"github.com/knadh/koanf/v2/task_support/taskcheck"
)

// tracked returns a new Koanf instance with origin tracking enabled and the
// "." delimiter used by most of the origin tests.
func tracked() *koanf.Koanf {
	return koanf.NewWithConf(koanf.Conf{Delim: ".", TrackOrigins: true})
}

// explainOne asserts that Explain(path...) yields exactly one attribution and
// returns it. The returned pointer is only used for immediate assertions.
func explainOne(c *taskcheck.C, k *koanf.Koanf, path ...string) *koanf.Attribution {
	attrs := k.Explain(path...)
	c.Check(len(attrs) == 1, "Explain(%v) returned %d attributions, want 1 (full=%#v)", path, len(attrs), attrs)
	if len(attrs) != 1 {
		return nil
	}
	return &attrs[0]
}

// attrByPath finds an attribution by its exact fragment path.
func attrByPath(attrs []koanf.Attribution, path ...string) *koanf.Attribution {
	for i := range attrs {
		if reflect.DeepEqual(attrs[i].Path, path) {
			return &attrs[i]
		}
	}
	return nil
}

// TestOriginsWrites covers write-time provenance: defaults, source naming,
// equal-value rewrites, sibling retention, terminal classification, fragment
// semantics, sorting, Set/Delete chains and shape replacement.
func TestOriginsWrites(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// TrackOrigins defaults to false and the API is part of Conf.
		var zeroConf koanf.Conf
		c.Check(!zeroConf.TrackOrigins, "TrackOrigins must default to false")
		_, hasField := reflect.TypeOf(koanf.Conf{}).FieldByName("TrackOrigins")
		c.Check(hasField, "Conf must expose TrackOrigins")
		_, hasExplain := reflect.TypeOf(koanf.New(".")).MethodByName("Explain")
		c.Check(hasExplain, "Koanf must expose Explain")

		// Untracked instances keep the old behavior and Explain stays empty.
		off := koanf.New(".")
		c.Check(len(off.Explain()) == 0, "untracked Explain() must be empty")
		c.Check(off.Load(memoryProvider{data: map[string]any{"a": 1}}, nil) == nil, "untracked load")
		c.Check(len(off.Explain("a")) == 0, "untracked Explain(path) must be empty")
		c.Check(off.Int("a") == 1, "untracked getter behavior preserved")

		// Basic layered load: default source name, current and origin paths.
		k := tracked()
		c.Check(k.Load(memoryProvider{data: map[string]any{
			"api":     map[string]any{"host": "local", "port": 8080},
			"enabled": true,
		}}, nil) == nil, "seed load")

		all := k.Explain()
		wantOrder := [][]string{{"api", "host"}, {"api", "port"}, {"enabled"}}
		c.Check(len(all) == len(wantOrder), "whole-tree terminal count=%d want %d", len(all), len(wantOrder))
		for i, wantPath := range wantOrder {
			if i < len(all) {
				c.Check(reflect.DeepEqual(all[i].Path, wantPath),
					"attribution %d path=%v want %v (ordering)", i, all[i].Path, wantPath)
			}
		}
		host := attrByPath(all, "api", "host")
		c.Check(host != nil, "api.host attribution exists")
		if host != nil {
			c.Check(host.Value == "local", "api.host value=%v", host.Value)
			c.Check(len(host.Writers) == 1, "api.host writer count=%d", len(host.Writers))
			c.Check(host.Writers[0].Source == "<load>", "default source=%q", host.Writers[0].Source)
			c.Check(reflect.DeepEqual(host.Writers[0].Path, []string{"api", "host"}),
				"default origin path=%v", host.Writers[0].Path)
		}
		port := attrByPath(all, "api", "port")
		c.Check(port != nil && port.Value == 8080, "api.port value=%v", port)

		// WithSource naming, empty source falls back to <load>, and an
		// equal-value overwrite still appends a writer.
		src := tracked()
		c.Check(src.Load(memoryProvider{data: map[string]any{"a": 1}}, nil, koanf.WithSource("defaults")) == nil, "defaults load")
		c.Check(src.Load(memoryProvider{data: map[string]any{"a": 1}}, nil, koanf.WithSource("")) == nil, "empty-name equal rewrite")
		c.Check(src.Load(memoryProvider{data: map[string]any{"a": 2}}, nil) == nil, "default-name overwrite")
		a := explainOne(c, src, "a")
		if a != nil {
			c.Check(a.Value == 2, "final value=%v want 2", a.Value)
			c.Check(len(a.Writers) == 3, "equal-value rewrite must append; writers=%d", len(a.Writers))
			c.Check(a.Writers[0].Source == "defaults", "first source=%q", a.Writers[0].Source)
			c.Check(a.Writers[1].Source == "<load>", "empty source name -> <load>, got %q", a.Writers[1].Source)
			c.Check(a.Writers[2].Source == "<load>", "missing source -> <load>, got %q", a.Writers[2].Source)
			c.Check(a.Writers[len(a.Writers)-1].Source == "<load>", "last writer explains current value")
			for _, w := range a.Writers {
				c.Check(reflect.DeepEqual(w.Path, []string{"a"}), "all writers keep source path [a], got %v", w.Path)
			}
		}

		// Layered merge: equal leaf rewrite chains; untouched siblings keep
		// their original chains.
		layer := tracked()
		c.Check(layer.Load(memoryProvider{data: map[string]any{
			"api": map[string]any{"host": "local", "port": 8080},
		}}, nil, koanf.WithSource("file")) == nil, "file layer")
		c.Check(layer.Load(memoryProvider{data: map[string]any{
			"api": map[string]any{"host": "local"},
		}}, nil, koanf.WithSource("env")) == nil, "env layer equal host")
		lh := explainOne(c, layer, "api", "host")
		if lh != nil {
			c.Check(len(lh.Writers) == 2, "host chain len=%d", len(lh.Writers))
			c.Check(lh.Writers[0].Source == "file" && lh.Writers[1].Source == "env",
				"host chain sources=%v", writerSources(lh.Writers))
			c.Check(lh.Value == "local", "host value preserved")
		}
		lp := explainOne(c, layer, "api", "port")
		if lp != nil {
			c.Check(len(lp.Writers) == 1 && lp.Writers[0].Source == "file",
				"untouched sibling port keeps file chain: %v", writerSources(lp.Writers))
			c.Check(lp.Value == 8080, "port value preserved")
		}
		scoped := layer.Explain("api")
		c.Check(len(scoped) == 2, "Explain(\"api\") scoped terminals=%d", len(scoped))
		c.Check(reflect.DeepEqual(scoped[0].Path, []string{"api", "host"}) &&
			reflect.DeepEqual(scoped[1].Path, []string{"api", "port"}),
			"scoped order=%v", pathsOf(scoped))

		// nil, slices and empty maps are terminals; a non-empty map is a
		// container and is not itself listed. Order is fragment lexicographic.
		terms := tracked()
		c.Check(terms.Load(memoryProvider{data: map[string]any{
			"n": nil,
			"s": []any{1, 2},
			"e": map[string]any{},
			"m": map[string]any{"x": 1},
		}}, nil, koanf.WithSource("types")) == nil, "terminal types load")
		tt := terms.Explain()
		wantTermPaths := [][]string{{"e"}, {"m", "x"}, {"n"}, {"s"}}
		c.Check(len(tt) == len(wantTermPaths), "terminal tree count=%d", len(tt))
		for i, wp := range wantTermPaths {
			if i < len(tt) {
				c.Check(reflect.DeepEqual(tt[i].Path, wp), "terminal order[%d]=%v want %v", i, tt[i].Path, wp)
			}
		}
		en := attrByPath(tt, "n")
		c.Check(en != nil && en.Value == nil, "nil terminal value=%v", en)
		es := attrByPath(tt, "s")
		c.Check(es != nil && reflect.DeepEqual(es.Value, []any{1, 2}), "slice terminal value=%#v", es)
		ee := attrByPath(tt, "e")
		c.Check(ee != nil, "empty map terminal listed")
		if ee != nil {
			em, ok := ee.Value.(map[string]any)
			c.Check(ok && len(em) == 0, "empty map terminal value=%#v", ee.Value)
			c.Check(len(ee.Writers) == 1 && ee.Writers[0].Source == "types", "empty map has its own chain")
			c.Check(reflect.DeepEqual(ee.Writers[0].Path, []string{"e"}), "empty map origin path")
		}

		// Explain arguments are literal fragments, never delimiter-split,
		// independent of the configured delimiter.
		lit := tracked()
		c.Check(lit.Load(memoryProvider{data: map[string]any{
			"a.b": "literal-dot-key",
			"a":   map[string]any{"b": "nested"},
		}}, nil, koanf.WithSource("lit")) == nil, "literal dot key load")
		oneFrag := explainOne(c, lit, "a.b")
		if oneFrag != nil {
			c.Check(oneFrag.Value == "literal-dot-key", "single fragment \"a.b\" resolves literally: %v", oneFrag.Value)
			c.Check(reflect.DeepEqual(oneFrag.Path, []string{"a.b"}), "literal path preserved")
		}
		nested := explainOne(c, lit, "a", "b")
		c.Check(nested != nil && nested.Value == "nested", "fragments a,b resolve nested: %v", nested)
		c.Check(len(lit.Explain("a", "b", "c")) == 0, "over-deep path is empty")
		c.Check(len(lit.Explain("missing")) == 0, "missing path is empty")

		slash := koanf.NewWithConf(koanf.Conf{Delim: "/", TrackOrigins: true})
		c.Check(slash.Load(memoryProvider{data: map[string]any{"a/b": "lit-slash"}}, nil) == nil, "slash delim load")
		c.Check(len(slash.Explain("a/b")) == 1, "Explain fragment with delim char is literal")
		c.Check(len(slash.Explain("a", "b")) == 0, "slash delimiter does not split Explain fragments")

		// Set records <set> with the split hierarchy path; Delete removes
		// chains and rebuilding must not resurrect them.
		setk := tracked()
		c.Check(setk.Set("db.host", "localhost") == nil, "set db.host")
		sh := explainOne(c, setk, "db", "host")
		if sh != nil {
			c.Check(sh.Value == "localhost", "set value=%v", sh.Value)
			c.Check(len(sh.Writers) == 1 && sh.Writers[0].Source == "<set>", "set writer=%v", writerSources(sh.Writers))
			c.Check(reflect.DeepEqual(sh.Writers[0].Path, []string{"db", "host"}), "set origin path=%v", sh.Writers[0].Path)
		}
		c.Check(setk.Set("db.host", "127.0.0.1") == nil, "set overwrite")
		sh2 := explainOne(c, setk, "db", "host")
		if sh2 != nil {
			c.Check(len(sh2.Writers) == 2, "set overwrite appends; len=%d", len(sh2.Writers))
		}

		setk.Delete("db.host")
		c.Check(len(setk.Explain("db", "host")) == 0, "deleted leaf unexplainable")
		c.Check(len(setk.Explain()) == 0, "pruned ancestor tree empty")
		setk.Delete("does.not.exist") // must not panic
		c.Check(setk.Set("db.host", "rebuilt") == nil, "rebuild after delete")
		rh := explainOne(c, setk, "db", "host")
		if rh != nil {
			c.Check(len(rh.Writers) == 1, "rebuild starts a fresh chain, got %d", len(rh.Writers))
			c.Check(rh.Writers[0].Source == "<set>", "rebuild writer source")
			c.Check(rh.Value == "rebuilt", "rebuilt value")
		}
		setk.Delete("")
		c.Check(len(setk.Explain()) == 0, "Delete(\"\") clears origins")
		c.Check(setk.Set("x", 1) == nil, "write after full delete")
		c.Check(explainOne(c, setk, "x") != nil, "new leaf after full delete")

		// Parent/child shape replacement swaps chains.
		shape := tracked()
		c.Check(shape.Load(memoryProvider{data: map[string]any{
			"a": map[string]any{"b": 1, "c": 2},
		}}, nil, koanf.WithSource("map-src")) == nil, "map shape load")
		c.Check(shape.Load(memoryProvider{data: map[string]any{"a": "scalar"}}, nil,
			koanf.WithSource("term-src")) == nil, "terminal replacement load")
		sa := explainOne(c, shape, "a")
		if sa != nil {
			c.Check(sa.Value == "scalar", "swapped value=%v", sa.Value)
			c.Check(len(sa.Writers) == 1 && sa.Writers[0].Source == "term-src",
				"map->terminal discards old chain; writers=%v", writerSources(sa.Writers))
		}
		c.Check(len(shape.Explain()) == 1, "only the terminal a remains")
		c.Check(shape.Load(memoryProvider{data: map[string]any{"a": map[string]any{"d": 3}}}, nil,
			koanf.WithSource("map2")) == nil, "map replacement load")
		c.Check(len(shape.Explain()) == 1, "only a.d remains after terminal->map swap")
		sd := explainOne(c, shape, "a", "d")
		if sd != nil {
			c.Check(len(sd.Writers) == 1 && sd.Writers[0].Source == "map2", "new map chain starts from this source")
			c.Check(reflect.DeepEqual(sd.Writers[0].Path, []string{"a", "d"}), "new leaf origin path")
		}

		// A non-empty map receiving an empty map writes nothing; an empty
		// terminal map expanded by a later map discards its old chain.
		emptyMerge := tracked()
		c.Check(emptyMerge.Load(memoryProvider{data: map[string]any{"a": map[string]any{"b": 1}}}, nil,
			koanf.WithSource("s1")) == nil, "non-empty map seed")
		c.Check(emptyMerge.Load(memoryProvider{data: map[string]any{"a": map[string]any{}}}, nil,
			koanf.WithSource("empty")) == nil, "empty map into non-empty map")
		eb := explainOne(c, emptyMerge, "a", "b")
		if eb != nil {
			c.Check(len(eb.Writers) == 1 && eb.Writers[0].Source == "s1",
				"empty map write leaves sibling chain intact: %v", writerSources(eb.Writers))
		}

		expand := tracked()
		c.Check(expand.Load(memoryProvider{data: map[string]any{"a": map[string]any{}}}, nil,
			koanf.WithSource("e1")) == nil, "empty map terminal seed")
		ea := explainOne(c, expand, "a")
		c.Check(ea != nil && len(ea.Writers) == 1 && ea.Writers[0].Source == "e1", "empty terminal chain")
		c.Check(expand.Load(memoryProvider{data: map[string]any{"a": map[string]any{"b": 2}}}, nil,
			koanf.WithSource("e2")) == nil, "expand empty map")
		c.Check(len(expand.Explain()) == 1, "expanded tree has only a.b")
		xb := explainOne(c, expand, "a", "b")
		if xb != nil {
			c.Check(len(xb.Writers) == 1 && xb.Writers[0].Source == "e2",
				"expansion discards empty-terminal chain and starts new leaves: %v", writerSources(xb.Writers))
		}

		// Returned values, paths and writer paths are independent copies.
		def := tracked()
		c.Check(def.Load(memoryProvider{data: map[string]any{
			"items": []any{1, 2},
			"obj":   map[string]any{"k": "v"},
		}}, nil, koanf.WithSource("s")) == nil, "defensive copy seed")
		dattrs := def.Explain()
		di := attrByPath(dattrs, "items")
		c.Check(di != nil, "items attr")
		if di != nil {
			di.Value.([]any)[0] = 999
			di.Path[0] = "HACK"
			di.Writers[0].Path[0] = "HACK"
		}
		do := attrByPath(dattrs, "obj")
		if do != nil {
			do.Value.(map[string]any)["k"] = "HACK"
		}
		again := def.Explain()
		ai := attrByPath(again, "items")
		c.Check(ai != nil && reflect.DeepEqual(ai.Value, []any{1, 2}), "returned slice mutation must not reach internal state")
		c.Check(ai != nil && reflect.DeepEqual(ai.Path, []string{"items"}), "returned Path mutation isolated")
		c.Check(ai != nil && reflect.DeepEqual(ai.Writers[0].Path, []string{"items"}), "returned Origin.Path mutation isolated")
		c.Check(def.String("obj.k") == "v", "returned map mutation must not reach Get")
	})
}

// TestOriginsViews covers Cut/Copy origin independence and path movement,
// Merge/MergeAt imports from tracked and untracked instances, self-merge and
// channel-controlled concurrent copy/import consistency.
func TestOriginsViews(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Cut moves current paths with the root but keeps original origin
		// paths; Copy/Cut copy origins independently.
		k := tracked()
		c.Check(k.Load(memoryProvider{data: map[string]any{
			"api":   map[string]any{"host": "local", "ports": []int{80, 443}},
			"other": 1,
		}}, nil, koanf.WithSource("file")) == nil, "view seed file")
		c.Check(k.Load(memoryProvider{data: map[string]any{
			"api": map[string]any{"host": "edge"},
		}}, nil, koanf.WithSource("env")) == nil, "view env override")

		cut := k.Cut("api")
		c.Check(cut != nil, "Cut returns instance")
		cutAttrs := cut.Explain()
		c.Check(len(cutAttrs) == 2, "cut terminals=%d want host,ports", len(cutAttrs))
		c.Check(reflect.DeepEqual(cutAttrs[0].Path, []string{"host"}) &&
			reflect.DeepEqual(cutAttrs[1].Path, []string{"ports"}),
			"cut current paths moved with root: %v", pathsOf(cutAttrs))

		ch := explainOne(c, cut, "host")
		if ch != nil {
			c.Check(ch.Value == "edge", "cut host current value=%v", ch.Value)
			c.Check(reflect.DeepEqual(ch.Path, []string{"host"}), "Attribution.Path is root-relative after Cut")
			c.Check(len(ch.Writers) == 2, "cut host chain len=%d", len(ch.Writers))
			c.Check(ch.Writers[0].Source == "file" && ch.Writers[1].Source == "env", "cut chain sources=%v", writerSources(ch.Writers))
			c.Check(reflect.DeepEqual(ch.Writers[0].Path, []string{"api", "host"}),
				"original Origin.Path must not move after Cut: %v", ch.Writers[0].Path)
			c.Check(reflect.DeepEqual(ch.Writers[1].Path, []string{"api", "host"}),
				"later writer original path unchanged: %v", ch.Writers[1].Path)
		}
		cp := explainOne(c, cut, "ports")
		if cp != nil {
			c.Check(reflect.DeepEqual(cp.Path, []string{"ports"}), "ports current path")
			c.Check(len(cp.Writers) == 1 && cp.Writers[0].Source == "file", "ports chain retained")
			c.Check(reflect.DeepEqual(cp.Writers[0].Path, []string{"api", "ports"}), "ports original path")
			ports := cp.Value.([]int)
			c.Check(reflect.DeepEqual(ports, []int{80, 443}), "cut ports value=%#v", cp.Value)
		}

		// Mutating the cut instance must not touch the original's values or
		// chains (independent origin copies).
		c.Check(cut.Set("host", "cut-only") == nil, "write into cut")
		c.Check(k.String("api.host") == "edge", "original value unaffected by cut write")
		kh := explainOne(c, k, "api", "host")
		if kh != nil {
			c.Check(len(kh.Writers) == 2, "original chain unaffected by cut Set: %d", len(kh.Writers))
		}
		ch2 := explainOne(c, cut, "host")
		if ch2 != nil {
			c.Check(len(ch2.Writers) == 3 && ch2.Writers[2].Source == "<set>",
				"cut gained its own <set> writer: %v", writerSources(ch2.Writers))
		}

		// Copy is a full independent deep copy of values and origins.
		full := k.Copy()
		c.Check(reflect.DeepEqual(full.Explain(), k.Explain()), "Copy explains identically at rest")
		c.Check(full.Load(memoryProvider{data: map[string]any{"api": map[string]any{"host": "copy"}}}, nil,
			koanf.WithSource("copy-src")) == nil, "write into copy")
		c.Check(k.String("api.host") == "edge", "original unaffected by copy load")
		kh3 := explainOne(c, k, "api", "host")
		if kh3 != nil {
			c.Check(len(kh3.Writers) == 2, "original chain still 2, got %d", len(kh3.Writers))
		}
		fh := explainOne(c, full, "api", "host")
		if fh != nil {
			c.Check(len(fh.Writers) == 3 && fh.Writers[2].Source == "copy-src",
				"copy chain extended: %v", writerSources(fh.Writers))
		}
		cutMissing := k.Cut("nothing.here")
		c.Check(len(cutMissing.Explain()) == 0 && len(cutMissing.Raw()) == 0, "Cut of missing path is empty")

		// Merge from a tracked instance splices complete writer chains with
		// no deduplication, using the same terminal chain rules.
		src := tracked()
		c.Check(src.Load(memoryProvider{data: map[string]any{"host": "local", "port": 80}}, nil,
			koanf.WithSource("src-file")) == nil, "tracked src load")
		c.Check(src.Set("host", "set-host") == nil, "tracked src set")
		dst := tracked()
		c.Check(dst.Load(memoryProvider{data: map[string]any{
			"host": "dst",
			"db":   map[string]any{"x": 1},
		}}, nil, koanf.WithSource("dst-file")) == nil, "tracked dst seed")
		c.Check(dst.Merge(src) == nil, "tracked Merge")
		mh := explainOne(c, dst, "host")
		if mh != nil {
			c.Check(mh.Value == "set-host", "merged current value comes from latest source writer")
			c.Check(len(mh.Writers) == 3, "spliced full chains, no dedup: %d", len(mh.Writers))
			c.Check(reflect.DeepEqual(writerSources(mh.Writers), []string{"dst-file", "src-file", "<set>"}),
				"merge chain order=%v", writerSources(mh.Writers))
			c.Check(reflect.DeepEqual(mh.Writers[1].Path, []string{"host"}), "spliced writer keeps source-relative path")
			c.Check(reflect.DeepEqual(mh.Writers[2].Path, []string{"host"}), "spliced <set> path")
		}
		mdx := explainOne(c, dst, "db", "x")
		c.Check(mdx != nil && len(mdx.Writers) == 1 && mdx.Writers[0].Source == "dst-file", "untouched dst sibling retained")
		c.Check(len(src.Explain("host")[0].Writers) == 2, "merge does not mutate source chains")

		// MergeAt adds the target prefix to current paths while spliced
		// Origin.Path values keep the source's original structure paths.
		// The destination already has a leaf at the prefixed target so the
		// import also concatenates chains under the prefix.
		dstAt := tracked()
		c.Check(dstAt.Load(memoryProvider{data: map[string]any{
			"existing": true,
			"services": map[string]any{"front": map[string]any{"host": "pre"}},
		}}, nil, koanf.WithSource("d")) == nil, "mergeat dst seed")
		c.Check(dstAt.MergeAt(src, "services.front") == nil, "tracked MergeAt")
		ah := explainOne(c, dstAt, "services", "front", "host")
		if ah != nil {
			c.Check(reflect.DeepEqual(ah.Path, []string{"services", "front", "host"}), "prefixed current path=%v", ah.Path)
			c.Check(ah.Value == "set-host", "prefixed current value comes from spliced latest writer")
			c.Check(len(ah.Writers) == 3, "prefix terminal merge chains dst writer + full src chain: %d", len(ah.Writers))
			c.Check(reflect.DeepEqual(writerSources(ah.Writers), []string{"d", "src-file", "<set>"}),
				"prefixed chain order=%v", writerSources(ah.Writers))
			c.Check(reflect.DeepEqual(ah.Writers[0].Path, []string{"services", "front", "host"}),
				"destination writer keeps its prefixed load path: %v", ah.Writers[0].Path)
			c.Check(reflect.DeepEqual(ah.Writers[1].Path, []string{"host"}),
				"imported Origin.Path is the source's original path, not prefixed: %v", ah.Writers[1].Path)
			c.Check(reflect.DeepEqual(ah.Writers[2].Path, []string{"host"}),
				"imported <set> Origin.Path stays source-relative: %v", ah.Writers[2].Path)
		}
		ap := explainOne(c, dstAt, "services", "front", "port")
		c.Check(ap != nil && len(ap.Writers) == 1 && ap.Writers[0].Source == "src-file", "prefixed port chain")
		c.Check(ap != nil && reflect.DeepEqual(ap.Writers[0].Path, []string{"port"}), "prefixed port original path")
		sub := dstAt.Explain("services")
		c.Check(len(sub) == 2, "Explain(\"services\") scopes the imported subtree: %v", pathsOf(sub))
		ex := explainOne(c, dstAt, "existing")
		c.Check(ex != nil && len(ex.Writers) == 1, "pre-existing sibling under root untouched")

		// Merge/MergeAt from an untracked instance synthesize <merge>
		// writers with the source instance's original structure paths.
		u := koanf.New(".")
		c.Check(u.Load(memoryProvider{data: map[string]any{"region": "us", "n": nil}}, nil) == nil, "untracked src load")
		c.Check(u.Set("region", "eu") == nil, "untracked src set")
		ut := tracked()
		c.Check(ut.Load(memoryProvider{data: map[string]any{"region": "old"}}, nil,
			koanf.WithSource("td")) == nil, "untracked-import dst seed")
		c.Check(ut.Merge(u) == nil, "import untracked via Merge")
		ur := explainOne(c, ut, "region")
		if ur != nil {
			c.Check(ur.Value == "eu", "untracked import value=%v", ur.Value)
			c.Check(len(ur.Writers) == 2, "dst chain + synthetic merge writer: %d", len(ur.Writers))
			c.Check(ur.Writers[1].Source == "<merge>", "synthetic source=%q", ur.Writers[1].Source)
			c.Check(reflect.DeepEqual(ur.Writers[1].Path, []string{"region"}), "merge origin path is source structure path")
		}
		un := explainOne(c, ut, "n")
		c.Check(un != nil && un.Value == nil && un.Writers[0].Source == "<merge>", "nil leaf imported with <merge>")

		utAt := tracked()
		c.Check(utAt.MergeAt(u, "cloud") == nil, "import untracked via MergeAt")
		ur2 := explainOne(c, utAt, "cloud", "region")
		if ur2 != nil {
			c.Check(reflect.DeepEqual(ur2.Path, []string{"cloud", "region"}), "mergeat current path prefixed")
			c.Check(ur2.Writers[0].Source == "<merge>", "mergeat synthetic source")
			c.Check(reflect.DeepEqual(ur2.Writers[0].Path, []string{"region"}),
				"mergeat Origin.Path keeps original structure path: %v", ur2.Writers[0].Path)
		}

		// Self-merge must terminate and concatenate the full chain without
		// deduplication (doubling it each time).
		self := tracked()
		c.Check(self.Load(memoryProvider{data: map[string]any{"v": 1}}, nil,
			koanf.WithSource("once")) == nil, "self seed")
		c.Check(self.Merge(self) == nil, "self Merge terminates")
		sv := explainOne(c, self, "v")
		if sv != nil {
			c.Check(sv.Value == 1 && len(sv.Writers) == 2, "self merge doubles chain: value=%v len=%d", sv.Value, len(sv.Writers))
		}
		c.Check(self.Merge(self) == nil, "second self Merge terminates")
		sv2 := explainOne(c, self, "v")
		if sv2 != nil {
			c.Check(len(sv2.Writers) == 4, "repeated self merge keeps concatenating: %d", len(sv2.Writers))
		}

		concurrentOriginsConsistency(c)

		// Channel-ordered rendezvous: the copy waits for the signal while a
		// write happens first, proving ordering control.
		orderK := tracked()
		ready := make(chan struct{})
		release := make(chan struct{})
		copied := make(chan *koanf.Koanf, 1)
		go func() {
			close(ready)
			<-release
			copied <- orderK.Copy()
		}()
		<-ready
		c.Check(orderK.Set("ord", 1) == nil, "ordered write before release")
		close(release)
		oc := <-copied
		ov := explainOne(c, oc, "ord")
		c.Check(ov != nil && ov.Value == 1 && len(ov.Writers) == 1 && ov.Writers[0].Source == "<set>",
			"channel-ordered copy observed the preceding write")
	})
}

// TestOriginsFailure covers atomicity on provider read errors, parser errors
// and strict-merge type failures, the ErrUntraceableMerge guard (with the
// callback never running) and continued untracked custom-merge support.
func TestOriginsFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Provider Read failure: values and origins stay together.
		k := tracked()
		c.Check(k.Load(memoryProvider{data: map[string]any{
			"port": 80,
			"svc":  map[string]any{"host": "a"},
		}}, nil, koanf.WithSource("base")) == nil, "failure-test seed")
		before := k.Explain()

		readErr := errors.New("read failed")
		err := k.Load(memoryProvider{err: readErr}, nil)
		c.Check(err != nil && errors.Is(err, readErr), "read error propagated: %v", err)
		c.Check(reflect.DeepEqual(k.Explain(), before), "origins unchanged after provider read failure")
		c.Check(k.Int("port") == 80 && k.String("svc.host") == "a", "values unchanged after read failure")

		// Parser failure.
		err = k.Load(memoryProvider{bytes: []byte("{not valid json")}, jsonParser{})
		c.Check(err != nil, "parse error returned")
		c.Check(reflect.DeepEqual(k.Explain(), before), "origins unchanged after parser failure")
		c.Check(k.Int("port") == 80, "values unchanged after parser failure")

		// StrictMerge type failure on a tracked instance: copies are
		// discarded, so both values and chains are preserved.
		sk := koanf.NewWithConf(koanf.Conf{Delim: ".", StrictMerge: true, TrackOrigins: true})
		c.Check(sk.Load(memoryProvider{data: map[string]any{"port": 80}}, nil,
			koanf.WithSource("base")) == nil, "strict seed")
		sBefore := sk.Explain()
		strictErr := sk.Load(memoryProvider{data: map[string]any{
			"new":  true,
			"port": "bad-type",
		}}, nil, koanf.WithSource("intruder"))
		c.Check(strictErr != nil, "strict type mismatch rejected: %v", strictErr)
		c.Check(reflect.DeepEqual(sk.Explain(), sBefore), "origins unchanged after strict failure")
		c.Check(sk.Int("port") == 80, "strict value preserved")
		c.Check(len(sk.Explain("new")) == 0, "failed strict load added no new origin")
		sp := explainOne(c, sk, "port")
		if sp != nil {
			c.Check(len(sp.Writers) == 1 && sp.Writers[0].Source == "base",
				"strict failure did not append a writer: %v", writerSources(sp.Writers))
		}

		// Strict tracked success with an equal-type equal value still appends.
		sok := koanf.NewWithConf(koanf.Conf{Delim: ".", StrictMerge: true, TrackOrigins: true})
		c.Check(sok.Load(memoryProvider{data: map[string]any{"port": 80}}, nil,
			koanf.WithSource("a")) == nil, "strict ok seed")
		c.Check(sok.Load(memoryProvider{data: map[string]any{"port": 80}}, nil,
			koanf.WithSource("b")) == nil, "strict equal rewrite")
		sop := explainOne(c, sok, "port")
		c.Check(sop != nil && len(sop.Writers) == 2, "strict equal-value append works")

		// Tracked instance + custom merge callback: ErrUntraceableMerge via
		// errors.Is, callback never called, no state change.
		uk := tracked()
		c.Check(uk.Set("port", 80) == nil, "untraceable test seed")
		callbackRan := false
		err = uk.Load(memoryProvider{data: map[string]any{"port": 81}}, nil,
			koanf.WithSource("custom"),
			koanf.WithMergeFunc(func(src, dst map[string]any) error {
				callbackRan = true
				dst["port"] = src["port"]
				return nil
			}))
		c.Check(err != nil, "tracked custom merge must error")
		c.Check(errors.Is(err, koanf.ErrUntraceableMerge), "error must satisfy errors.Is(ErrUntraceableMerge): %v", err)
		c.Check(err == koanf.ErrUntraceableMerge, "sentinel returned directly, got %T", err)
		c.Check(!callbackRan, "custom merge callback must be invoked before? no — must NOT run")
		c.Check(uk.Int("port") == 80, "value unchanged after ErrUntraceableMerge")
		up := explainOne(c, uk, "port")
		if up != nil {
			c.Check(len(up.Writers) == 1 && up.Writers[0].Source == "<set>",
				"no origin appended for rejected custom merge: %v", writerSources(up.Writers))
		}

		// A callback that itself fails on a tracked... no: tracked callbacks
		// are rejected up front. Untracked instances keep the original
		// WithMergeFunc behavior, including reading the live instance.
		ok := koanf.New(".")
		c.Check(ok.Set("port", 80) == nil, "untracked custom seed")
		cbRan := false
		err = ok.Load(memoryProvider{data: map[string]any{"port": 81}}, nil,
			koanf.WithMergeFunc(func(src, dst map[string]any) error {
				cbRan = true
				if ok.Int("port") != 80 {
					return errors.New("callback observed wrong value")
				}
				dst["port"] = src["port"]
				return nil
			}))
		c.Check(err == nil, "untracked custom merge succeeds: %v", err)
		c.Check(cbRan, "untracked callback ran")
		c.Check(ok.Int("port") == 81, "untracked custom merge applied")
		c.Check(len(ok.Explain()) == 0, "untracked Explain remains empty")
	})
}

// concurrentOriginsConsistency fans out copiers and importers against a
// writer that publishes generation-tagged values. Every snapshot is checked
// for the invariant that the tagged value and the last writer's generation
// describe the same write; channels release all goroutines together and the
// WaitGroup joins them.
func concurrentOriginsConsistency(c *taskcheck.C) {
	const (
		iterations = 80
		copiers    = 4
		importers  = 2
	)

	k := tracked()
	c.Check(k.Load(memoryProvider{data: map[string]any{
		"sec": map[string]any{"tag": 0, "keep": "sibling"},
	}}, nil, koanf.WithSource("seed")) == nil, "concurrent k seed")

	src := tracked()
	c.Check(src.Load(memoryProvider{data: map[string]any{"tag": 0}}, nil,
		koanf.WithSource("seed")) == nil, "concurrent src seed")
	dst := tracked()

	start := make(chan struct{})
	stop := make(chan struct{})
	var wg sync.WaitGroup
	var mu sync.Mutex
	var problems []string
	var snapshots atomic.Int64

	addProblem := func(format string, args ...any) {
		mu.Lock()
		problems = append(problems, fmt.Sprintf(format, args...))
		mu.Unlock()
	}

	parseGeneration := func(source string) (int, bool) {
		if source == "seed" {
			return 0, true
		}
		if strings.HasPrefix(source, "w") {
			n, err := strconv.Atoi(source[1:])
			if err == nil {
				return n, true
			}
		}
		return 0, false
	}

	verifyTagged := func(inst *koanf.Koanf, path []string, getterPath, label string) {
		attrs := inst.Explain(path...)
		if len(attrs) != 1 {
			addProblem("%s: expected 1 attribution at %v, got %d", label, path, len(attrs))
			return
		}
		a := attrs[0]
		value, ok := a.Value.(int)
		if !ok {
			addProblem("%s: tagged value type %T", label, a.Value)
			return
		}
		if len(a.Writers) == 0 {
			addProblem("%s: empty writer chain", label)
			return
		}
		last := a.Writers[len(a.Writers)-1]
		gen, ok := parseGeneration(last.Source)
		if !ok {
			addProblem("%s: unparseable last source %q", label, last.Source)
			return
		}
		if gen != value {
			addProblem("%s: value/origin mismatch: value=%d lastSource=%q gen=%d path=%v",
				label, value, last.Source, gen, a.Path)
		}
		if got := inst.Get(getterPath); !reflect.DeepEqual(got, a.Value) {
			addProblem("%s: Explain value %#v != Get(%q) %#v", label, a.Value, getterPath, got)
		}
	}

	// Single writer advances the tagged leaves one generation per load.
	wg.Add(1)
	go func() {
		defer wg.Done()
		<-start
		for i := 1; i <= iterations; i++ {
			name := fmt.Sprintf("w%d", i)
			tagged := map[string]any{"tag": i}
			if err := k.Load(memoryProvider{data: map[string]any{"sec": tagged}}, nil,
				koanf.WithSource(name)); err != nil {
				addProblem("writer k load %d: %v", i, err)
				return
			}
			if err := src.Load(memoryProvider{data: tagged}, nil,
				koanf.WithSource(name)); err != nil {
				addProblem("writer src load %d: %v", i, err)
				return
			}
		}
		close(stop)
	}()

	// Copiers take paired Copy and Cut snapshots concurrently.
	for g := 0; g < copiers; g++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			<-start
			for n := 0; n < 2000; n++ {
				select {
				case <-stop:
					return
				default:
				}
				snapshots.Add(1)

				cp := k.Copy()
				verifyTagged(cp, []string{"sec", "tag"}, "sec.tag", "copy")

				ct := k.Cut("sec")
				verifyTagged(ct, []string{"tag"}, "tag", "cut")
				if attrs := ct.Explain("tag"); len(attrs) == 1 {
					last := attrs[0].Writers[len(attrs[0].Writers)-1]
					if !reflect.DeepEqual(last.Path, []string{"sec", "tag"}) {
						addProblem("cut: original writer path moved: %v", last.Path)
					}
				}
				if keep := ct.Explain("keep"); len(keep) != 1 || keep[0].Value != "sibling" {
					addProblem("cut: untouched sibling keep inconsistent: %#v", keep)
				}
			}
		}()
	}

	// Importers merge the tracked source at a prefix and copy the result,
	// exercising atomic value+origin import under concurrent writes.
	for g := 0; g < importers; g++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			<-start
			for n := 0; n < 300; n++ {
				select {
				case <-stop:
					return
				default:
				}
				if err := dst.MergeAt(src, "mod"); err != nil {
					addProblem("concurrent MergeAt: %v", err)
					return
				}
				snapshots.Add(1)
				snap := dst.Copy()
				verifyTagged(snap, []string{"mod", "tag"}, "mod.tag", "import")
				if attrs := snap.Explain("mod", "tag"); len(attrs) == 1 {
					last := attrs[0].Writers[len(attrs[0].Writers)-1]
					if !reflect.DeepEqual(last.Path, []string{"tag"}) {
						addProblem("import: spliced writer path should stay source-relative [tag], got %v", last.Path)
					}
				}
			}
		}()
	}

	close(start)
	wg.Wait()

	mu.Lock()
	collected := append([]string(nil), problems...)
	mu.Unlock()

	c.Check(len(collected) == 0, "concurrent value/origin consistency problems: %v", collected)
	c.Check(snapshots.Load() > 0, "concurrent snapshots were exercised, count=%d", snapshots.Load())

	// At quiescence a fresh Copy must explain exactly what the live instance
	// explains.
	finalCopy := k.Copy()
	c.Check(reflect.DeepEqual(finalCopy.Explain(), k.Explain()),
		"quiescent concurrent-copy fidelity mismatch")
}

// writerSources returns the Source names of a writer chain.
func writerSources(writers []koanf.Origin) []string {
	out := make([]string, 0, len(writers))
	for _, w := range writers {
		out = append(out, w.Source)
	}
	return out
}

// pathsOf returns the Path slices of attributions.
func pathsOf(attrs []koanf.Attribution) [][]string {
	out := make([][]string, 0, len(attrs))
	for _, a := range attrs {
		out = append(out, append([]string(nil), a.Path...))
	}
	return out
}
