// Copyright (c) 2024 Uber Technologies, Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

package tally

import (
	"hash/maphash"
	"runtime"
	"sync"
	"unsafe"
)

var (
	scopeRegistryKey = keyForPrefixedStringMaps

	// Metrics related.
	counterCardinalityName   = "tally.internal.counter_cardinality"
	gaugeCardinalityName     = "tally.internal.gauge_cardinality"
	histogramCardinalityName = "tally.internal.histogram_cardinality"
	scopeCardinalityName     = "tally.internal.num_active_scopes"
)

const (
	// DefaultTagRedactValue is the default tag value to use when redacting
	DefaultTagRedactValue = "global"
)

type scopeRegistry struct {
	seed maphash.Seed
	root *scope
	// We need a subscope per GOPROC so that we can take advantage of all the cpu available to the application.
	subscopes []*scopeBucket
	// Internal metrics related.
	omitCardinalityMetrics            bool
	cardinalityMetricsTags            map[string]string
	sanitizedCounterCardinalityName   string
	sanitizedGaugeCardinalityName     string
	sanitizedHistogramCardinalityName string
	sanitizedScopeCardinalityName     string
	cachedCounterCardinalityGauge     CachedGauge
	cachedGaugeCardinalityGauge       CachedGauge
	cachedHistogramCardinalityGauge   CachedGauge
	cachedScopeCardinalityGauge       CachedGauge

	// Sanitized tag strings are memoized so a repeated subscope lookup never
	// re-runs the sanitizer: the replacements would allocate a fresh string on
	// every call even though the result never changes. Map reads allocate
	// nothing, so after the first occurrence of a tag key/value a cache hit is
	// allocation-free.
	sanitizeMu    sync.RWMutex
	sanitizedKeys map[string]string
	sanitizedVals map[string]string
}

type scopeBucket struct {
	mu sync.RWMutex
	s  map[string]*scope
}

// keyBuffer holds the reusable scratch space for canonical scope-key building.
// A subscope lookup on the hot path borrows one from keyBufferPool, so a cache
// hit performs no heap allocation.
type keyBuffer struct {
	buf     []byte
	entries []canonicalTag
}

// canonicalTag is one sanitized tag considered while building a scope key.
// Entries from the parent scope are appended before incoming ones, so after a
// stable sort by key, the last entry among equal keys is the incoming one --
// which is exactly the right-map-wins precedence mergeRightTags applies.
type canonicalTag struct {
	key      string
	value    string
	incoming bool
}

var keyBufferPool = sync.Pool{
	New: func() interface{} {
		return &keyBuffer{
			buf:     make([]byte, 0, 256),
			entries: make([]canonicalTag, 0, 16),
		}
	},
}

func newScopeRegistryWithShardCount(
	root *scope,
	shardCount uint,
	omitCardinalityMetrics bool,
	cardinalityMetricsTags map[string]string,
) *scopeRegistry {
	if shardCount == 0 {
		shardCount = uint(runtime.GOMAXPROCS(-1))
	}

	r := &scopeRegistry{
		root:                              root,
		subscopes:                         make([]*scopeBucket, shardCount),
		seed:                              maphash.MakeSeed(),
		omitCardinalityMetrics:            omitCardinalityMetrics,
		sanitizedCounterCardinalityName:   root.sanitizer.Name(counterCardinalityName),
		sanitizedGaugeCardinalityName:     root.sanitizer.Name(gaugeCardinalityName),
		sanitizedHistogramCardinalityName: root.sanitizer.Name(histogramCardinalityName),
		sanitizedScopeCardinalityName:     root.sanitizer.Name(scopeCardinalityName),
		sanitizedKeys:                     make(map[string]string),
		sanitizedVals:                     make(map[string]string),
		cardinalityMetricsTags: map[string]string{
			"version":  Version,
			"host":     DefaultTagRedactValue,
			"instance": DefaultTagRedactValue,
		},
	}

	for k, v := range cardinalityMetricsTags {
		r.cardinalityMetricsTags[root.sanitizer.Key(k)] = root.sanitizer.Value(v)
	}

	for i := uint(0); i < shardCount; i++ {
		r.subscopes[i] = &scopeBucket{
			s: make(map[string]*scope),
		}
	}
	// The root scope is a single logical scope, so it is registered in a single
	// bucket under its canonical key. Registering it in every bucket made the
	// cardinality metrics count it once per shard.
	rootKey := scopeRegistryKey(root.prefix, root.tags)
	r.bucketForKey(rootKey).s[rootKey] = root

	if r.root.cachedReporter != nil && !omitCardinalityMetrics {
		r.cachedCounterCardinalityGauge = r.root.cachedReporter.AllocateGauge(r.sanitizedCounterCardinalityName, r.cardinalityMetricsTags)
		r.cachedGaugeCardinalityGauge = r.root.cachedReporter.AllocateGauge(r.sanitizedGaugeCardinalityName, r.cardinalityMetricsTags)
		r.cachedHistogramCardinalityGauge = r.root.cachedReporter.AllocateGauge(r.sanitizedHistogramCardinalityName, r.cardinalityMetricsTags)
		r.cachedScopeCardinalityGauge = r.root.cachedReporter.AllocateGauge(r.sanitizedScopeCardinalityName, r.cardinalityMetricsTags)
	}
	return r
}

// bucketFor returns the shard a canonical key belongs to.
func (r *scopeRegistry) bucketForKey(key string) *scopeBucket {
	var h maphash.Hash
	h.SetSeed(r.seed)
	_, _ = h.WriteString(key)
	return r.subscopes[h.Sum64()%uint64(len(r.subscopes))]
}

// memoKey/memoValue cache sanitizer output per registry. The sanitizer is
// pure, so a given input always maps to the same output; caching it keeps a
// repeated subscope lookup off the allocating replacement path.
func (r *scopeRegistry) memoKey(sanitizer Sanitizer, k string) string {
	r.sanitizeMu.RLock()
	if v, ok := r.sanitizedKeys[k]; ok {
		r.sanitizeMu.RUnlock()
		return v
	}
	r.sanitizeMu.RUnlock()

	s := sanitizer.Key(k)

	r.sanitizeMu.Lock()
	r.sanitizedKeys[k] = s
	r.sanitizeMu.Unlock()
	return s
}

func (r *scopeRegistry) memoValue(sanitizer Sanitizer, v string) string {
	r.sanitizeMu.RLock()
	if got, ok := r.sanitizedVals[v]; ok {
		r.sanitizeMu.RUnlock()
		return got
	}
	r.sanitizeMu.RUnlock()

	s := sanitizer.Value(v)

	r.sanitizeMu.Lock()
	r.sanitizedVals[v] = s
	r.sanitizeMu.Unlock()
	return s
}

func (r *scopeRegistry) Report(reporter StatsReporter) {
	defer r.purgeIfRootClosed()
	r.reportInternalMetrics()

	for _, subscopeBucket := range r.subscopes {
		subscopeBucket.mu.RLock()

		for name, s := range subscopeBucket.s {
			s.report(reporter)

			if s.closed.Load() {
				r.removeWithRLock(subscopeBucket, name)
				s.clearMetrics()
			}
		}

		subscopeBucket.mu.RUnlock()
	}
}

func (r *scopeRegistry) CachedReport() {
	defer r.purgeIfRootClosed()
	r.reportInternalMetrics()

	for _, subscopeBucket := range r.subscopes {
		subscopeBucket.mu.RLock()

		for name, s := range subscopeBucket.s {
			s.cachedReport()

			if s.closed.Load() {
				r.removeWithRLock(subscopeBucket, name)
				s.clearMetrics()
			}
		}

		subscopeBucket.mu.RUnlock()
	}
}

func (r *scopeRegistry) ForEachScope(f func(*scope)) {
	for _, subscopeBucket := range r.subscopes {
		subscopeBucket.mu.RLock()
		for _, s := range subscopeBucket.s {
			f(s)
		}
		subscopeBucket.mu.RUnlock()
	}
}

// appendCanonicalKey writes the canonical identity of the requested subscope
// into the pooled buffer: the sanitized prefix followed by the sanitized union
// of the parent's tags and the incoming tags, ordered by sanitized key with
// incoming values taking precedence. Every scope carrying the same sanitized
// identity produces the same bytes regardless of the order the tag maps were
// supplied in or the punctuation the middleware used. With the no-op
// sanitizer (or already-valid characters) the sanitizer returns its inputs
// untouched and the whole lookup stays on the pooled scratch, so no allocation.
func (r *scopeRegistry) appendCanonicalKey(
	kb *keyBuffer,
	parent *scope,
	prefix string,
	tags map[string]string,
) []byte {
	kb.buf = kb.buf[:0]
	kb.entries = kb.entries[:0]
	entries := kb.entries

	sanitizer := parent.sanitizer
	for k, v := range parent.tags {
		entries = append(entries, canonicalTag{key: r.memoKey(sanitizer, k), value: v})
	}
	for k, v := range tags {
		entries = append(entries, canonicalTag{
			key:      r.memoKey(sanitizer, k),
			value:    r.memoValue(sanitizer, v),
			incoming: true,
		})
	}
	insertionSortCanonical(entries)

	buf := kb.buf
	if prefix != nilString {
		buf = append(buf, prefix...)
		buf = append(buf, prefixSplitter)
	}

	var lastKey string
	for _, e := range entries {
		if e.key == lastKey {
			// Same sanitized key as the previous (stable-sorted) entry. Parent
			// entries come first, so the last one seen is the incoming value;
			// overwrite the value already written for this key.
			buf = overwriteLastValue(buf, e.value)
			continue
		}
		lastKey = e.key
		if len(buf) > 0 && buf[len(buf)-1] != prefixSplitter {
			buf = append(buf, keyPairSplitter)
		}
		buf = append(buf, e.key...)
		buf = append(buf, keyNameSplitter)
		buf = append(buf, e.value...)
	}

	kb.buf = buf
	kb.entries = entries
	return buf
}

// overwriteLastValue replaces the value after the final '=' in buf with v. It
// is only used when a sanitized key repeats, which requires the sanitizer to
// collapse distinct spellings; in that (already-allocating) case it simply
// rebuilds that entry's tail rather than growing indefinitely.
func overwriteLastValue(buf []byte, v string) []byte {
	eq := -1
	for i := len(buf) - 1; i >= 0; i-- {
		if buf[i] == keyNameSplitter {
			eq = i
			break
		}
	}
	if eq < 0 {
		return append(buf, v...)
	}
	return append(buf[:eq+1], v...)
}

// insertionSortCanonical is sort.Slice's allocation-free equivalent for the
// small tag-entry slices: stable, ordered by sanitized key, keeping parent
// entries ahead of incoming entries on a tie.
func insertionSortCanonical(e []canonicalTag) {
	for i := 1; i < len(e); i++ {
		for j := i; j > 0; j-- {
			if e[j].key < e[j-1].key ||
				(e[j].key == e[j-1].key && !e[j].incoming && e[j-1].incoming) {
				e[j], e[j-1] = e[j-1], e[j]
				continue
			}
			break
		}
	}
}

func (r *scopeRegistry) Subscope(parent *scope, prefix string, tags map[string]string) *scope {
	if r.root.closed.Load() || parent.closed.Load() {
		return NoopScope.(*scope)
	}

	kb := keyBufferPool.Get().(*keyBuffer)
	buf := r.appendCanonicalKey(kb, parent, prefix, tags)

	var h maphash.Hash
	h.SetSeed(r.seed)
	_, _ = h.Write(buf)
	subscopeBucket := r.subscopes[h.Sum64()%uint64(len(r.subscopes))]

	// buf is pooled scratch and only lives for this call. Casting it to a
	// string for the map lookup is allocation-free and safe because the map
	// never retains the key; a persistent copy is made only on a miss.
	lookupKey := *(*string)(unsafe.Pointer(&buf))

	subscopeBucket.mu.RLock()
	existing, ok := subscopeBucket.s[lookupKey]
	if ok && (!existing.closed.Load() || existing.testScope) {
		subscopeBucket.mu.RUnlock()
		keyBufferPool.Put(kb)
		return existing
	}
	subscopeBucket.mu.RUnlock()

	// A closed scope under this key has to be drained and removed before a
	// functional replacement is registered.
	if existing != nil {
		subscopeBucket.mu.Lock()
		if current, ok := subscopeBucket.s[lookupKey]; ok && current == existing {
			delete(subscopeBucket.s, lookupKey)
		}
		subscopeBucket.mu.Unlock()

		switch {
		case parent.reporter != nil:
			existing.report(parent.reporter)
		case parent.cachedReporter != nil:
			existing.cachedReport()
		}
		existing.clearMetrics()
	}

	// Persist the canonical key for map storage. string(buf) copies the bytes,
	// so it remains valid after the pooled buffer is returned.
	canonicalKey := string(buf)
	keyBufferPool.Put(kb)

	subscopeBucket.mu.Lock()
	defer subscopeBucket.mu.Unlock()

	// Another goroutine may have created the same scope while we built ours.
	if s, ok := subscopeBucket.s[canonicalKey]; ok {
		return s
	}

	sanitizedTags := parent.copyAndSanitizeMap(tags)
	allTags := mergeRightTags(parent.tags, sanitizedTags)
	subscope := &scope{
		separator:   parent.separator,
		prefix:      prefix,
		prefixCache: prefixCacheFor(prefix, parent.separator),
		// NB(prateek): don't need to copy the tags here,
		// we assume the map provided is immutable.
		tags:           allTags,
		reporter:       parent.reporter,
		cachedReporter: parent.cachedReporter,
		baseReporter:   parent.baseReporter,
		defaultBuckets: parent.defaultBuckets,
		sanitizer:      parent.sanitizer,
		registry:       parent.registry,

		nativeHistogramFactory:          parent.nativeHistogramFactory,
		defaultNativeHistogramMaxBucket: parent.defaultNativeHistogramMaxBucket,

		counters:                 make(map[string]*counter),
		countersSlice:            make([]*counter, 0, _defaultInitialSliceSize),
		gauges:                   make(map[string]*gauge),
		gaugesSlice:              make([]*gauge, 0, _defaultInitialSliceSize),
		histograms:               make(map[string]*histogram),
		histogramsSlice:          make([]*histogram, 0, _defaultInitialSliceSize),
		nativeValueHistograms:    make(map[string]*nativeHistogram),
		nativeDurationHistograms: make(map[string]*nativeHistogram),
		nativeHistogramsSlice:    make([]*nativeHistogram, 0, _defaultInitialSliceSize),
		timers:                   make(map[string]*timer),
		bucketCache:              parent.bucketCache,
		done:                     make(chan struct{}),
		testScope:                parent.testScope,
	}
	subscopeBucket.s[canonicalKey] = subscope
	return subscope
}

func (r *scopeRegistry) purgeIfRootClosed() {
	if !r.root.closed.Load() {
		return
	}

	for _, subscopeBucket := range r.subscopes {
		subscopeBucket.mu.Lock()
		for k, s := range subscopeBucket.s {
			_ = s.Close()
			s.clearMetrics()
			delete(subscopeBucket.s, k)
		}
		subscopeBucket.mu.Unlock()
	}
}

func (r *scopeRegistry) removeWithRLock(subscopeBucket *scopeBucket, key string) {
	// n.b. This function must lock the registry for writing and return it to an
	//      RLocked state prior to exiting. Defer order is important (LIFO).
	subscopeBucket.mu.RUnlock()
	defer subscopeBucket.mu.RLock()
	subscopeBucket.mu.Lock()
	defer subscopeBucket.mu.Unlock()
	delete(subscopeBucket.s, key)
}

// Records internal Metrics' cardinalities.
func (r *scopeRegistry) reportInternalMetrics() {
	if r.omitCardinalityMetrics {
		return
	}

	var counters, gauges, histograms int64
	var rootCounters, rootGauges, rootHistograms int64
	scopes := 1 // Account for root scope.
	r.ForEachScope(
		func(ss *scope) {
			ss.cm.RLock()
			counterSliceLen := int64(len(ss.countersSlice))
			ss.cm.RUnlock()

			ss.gm.RLock()
			gaugeSliceLen := int64(len(ss.gaugesSlice))
			ss.gm.RUnlock()

			ss.hm.RLock()
			histogramSliceLen := int64(len(ss.histogramsSlice))
			ss.hm.RUnlock()

			if ss.root { // Root scope is registered exactly once.
				rootCounters = counterSliceLen
				rootGauges = gaugeSliceLen
				rootHistograms = histogramSliceLen
				return
			}
			counters += counterSliceLen
			gauges += gaugeSliceLen
			histograms += histogramSliceLen
			scopes++
		},
	)

	counters += rootCounters
	gauges += rootGauges
	histograms += rootHistograms
	if r.root.reporter != nil {
		r.root.reporter.ReportGauge(r.sanitizedCounterCardinalityName, r.cardinalityMetricsTags, float64(counters))
		r.root.reporter.ReportGauge(r.sanitizedGaugeCardinalityName, r.cardinalityMetricsTags, float64(gauges))
		r.root.reporter.ReportGauge(r.sanitizedHistogramCardinalityName, r.cardinalityMetricsTags, float64(histograms))
		r.root.reporter.ReportGauge(r.sanitizedScopeCardinalityName, r.cardinalityMetricsTags, float64(scopes))
	}

	if r.root.cachedReporter != nil {
		r.cachedCounterCardinalityGauge.ReportGauge(float64(counters))
		r.cachedGaugeCardinalityGauge.ReportGauge(float64(gauges))
		r.cachedHistogramCardinalityGauge.ReportGauge(float64(histograms))
		r.cachedScopeCardinalityGauge.ReportGauge(float64(scopes))
	}
}
