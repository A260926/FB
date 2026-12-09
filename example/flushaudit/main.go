// Command flushaudit drives a small edge-proxy style workload through a tally
// root scope and compares what the application wrote with what the reporter
// received over the periodic flushes.
package main

import (
	"fmt"
	"os"
	"runtime"
	"sort"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	tally "github.com/uber-go/tally/v7"
)

type auditReporter struct {
	mu        sync.Mutex
	counters  map[string]int64
	samples   map[string]int64
	gauges    map[string]float64
	flushes   int
	mallocs   []uint64
	snapshots int
}

func newAuditReporter() *auditReporter {
	return &auditReporter{
		counters: map[string]int64{},
		samples:  map[string]int64{},
		gauges:   map[string]float64{},
	}
}

func series(name string, tags map[string]string) string {
	keys := make([]string, 0, len(tags))
	for k := range tags {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	s := name + "{"
	for i, k := range keys {
		if i > 0 {
			s += ","
		}
		s += k + "=" + tags[k]
	}
	return s + "}"
}

func (r *auditReporter) Capabilities() tally.Capabilities { return r }
func (r *auditReporter) Reporting() bool                  { return true }
func (r *auditReporter) Tagging() bool                    { return true }

func (r *auditReporter) Flush() {
	var ms runtime.MemStats
	runtime.ReadMemStats(&ms)
	r.mu.Lock()
	r.flushes++
	r.mallocs = append(r.mallocs, ms.Mallocs)
	r.mu.Unlock()
}

func (r *auditReporter) ReportCounter(name string, tags map[string]string, v int64) {
	k := series(name, tags)
	r.mu.Lock()
	r.counters[k] += v
	r.mu.Unlock()
}

func (r *auditReporter) ReportGauge(name string, tags map[string]string, v float64) {
	r.mu.Lock()
	r.gauges[name] = v
	r.mu.Unlock()
}

func (r *auditReporter) ReportTimer(string, map[string]string, time.Duration) {}

func (r *auditReporter) ReportHistogramValueSamples(name string, tags map[string]string, _ tally.Buckets, _, _ float64, n int64) {
	k := series(name, tags)
	r.mu.Lock()
	r.samples[k] += n
	r.mu.Unlock()
}

func (r *auditReporter) ReportHistogramDurationSamples(name string, tags map[string]string, _ tally.Buckets, _, _ time.Duration, n int64) {
	k := series(name, tags)
	r.mu.Lock()
	r.samples[k] += n
	r.mu.Unlock()
}

func (r *auditReporter) ReportNativeHistogram(string, map[string]string, []byte, uint64) {}

func main() {
	valid := tally.ValidCharacters{
		Ranges:     []tally.SanitizeRange{{'a', 'z'}, {'A', 'Z'}, {'0', '9'}},
		Characters: []rune{'_'},
	}
	rep := newAuditReporter()
	root, closer := tally.NewRootScope(tally.ScopeOptions{
		Prefix:   "edge",
		Reporter: rep,
		SanitizeOptions: &tally.SanitizeOptions{
			NameCharacters:       valid,
			KeyCharacters:        valid,
			ValueCharacters:      valid,
			ReplacementCharacter: '_',
		},
	}, 20*time.Millisecond)

	regions := []string{"us-east", "eu-west"}
	routes := []string{"items", "cart", "user-profile", "search"}
	buckets := tally.MustMakeLinearValueBuckets(0, 25, 8)

	var written, observed int64
	stop := make(chan struct{})
	var snapWG sync.WaitGroup
	snapWG.Add(1)
	go func() { // status page polling the in-process view
		defer snapWG.Done()
		t := time.NewTicker(35 * time.Millisecond)
		defer t.Stop()
		for {
			select {
			case <-stop:
				return
			case <-t.C:
				_ = root.(tally.TestScope).Snapshot()
				rep.mu.Lock()
				rep.snapshots++
				rep.mu.Unlock()
			}
		}
	}()

	var wg sync.WaitGroup
	for w := 0; w < 6; w++ {
		wg.Add(1)
		go func(w int) {
			defer wg.Done()
			for i := 0; i < 4000; i++ {
				region := map[string]string{"region": regions[(w+i)%len(regions)]}
				route := map[string]string{"route": routes[(i/len(regions)+w)%len(routes)]}
				var s tally.Scope
				if w%2 == 0 { // middleware tags region first
					s = root.Tagged(region).Tagged(route)
				} else { // handlers tag route first
					s = root.Tagged(route).Tagged(region)
				}
				s.Counter("requests").Inc(1)
				s.Histogram("latency_ms", buckets).RecordValue(float64((i*37 + w*11) % 190))
				atomic.AddInt64(&written, 1)
				atomic.AddInt64(&observed, 1)
				if i%200 == 0 {
					time.Sleep(10 * time.Millisecond)
				}
			}
		}(w)
	}
	wg.Wait()
	time.Sleep(60 * time.Millisecond)

	close(stop)
	snapWG.Wait()

	_ = closer.Close()

	rep.mu.Lock()
	defer rep.mu.Unlock()
	var gotReq, gotSamples int64
	for k, v := range rep.counters {
		if strings.HasPrefix(k, "edge_requests{") || strings.HasPrefix(k, "edge.requests{") {
			gotReq += v
		}
	}
	for _, v := range rep.samples {
		gotSamples += v
	}
	fmt.Printf("requests written=%d reported=%d\n", written, gotReq)
	fmt.Printf("latency samples written=%d reported=%d\n", observed, gotSamples)
	snapReq, snapSamples, lastReq, lastSamples := drainCheck(valid, buckets, regions, routes)
	fmt.Printf("drain: snapshot requests=%d samples=%d; delivered on close requests=%d samples=%d\n",
		snapReq, snapSamples, lastReq, lastSamples)
	nSeries := len(regions) * len(routes)
	fmt.Printf("live scopes=%d num_active_scopes=%v; live counters=%d counter_cardinality=%v; live histograms=%d histogram_cardinality=%v\n",
		1+len(regions)+len(routes)+nSeries, rep.gauges["tally_internal_num_active_scopes"],
		nSeries, rep.gauges["tally_internal_counter_cardinality"],
		nSeries, rep.gauges["tally_internal_histogram_cardinality"])

	var deltas []uint64
	for i := 1; i < len(rep.mallocs); i++ {
		deltas = append(deltas, rep.mallocs[i]-rep.mallocs[i-1])
	}
	sort.Slice(deltas, func(i, j int) bool { return deltas[i] < deltas[j] })
	if len(deltas) > 0 {
		fmt.Printf("flushes=%d heap allocations per flush (min/median)=%d/%d\n", rep.flushes, deltas[0], deltas[len(deltas)/2])
	}
	if gotReq != written || gotSamples != observed || snapReq != lastReq || snapSamples != lastSamples {
		os.Exit(1)
	}
}

// drainCheck mirrors a graceful shutdown: the status page is read one last
// time and then the scope is closed, which delivers the final flush.
func drainCheck(valid tally.ValidCharacters, buckets tally.Buckets, regions, routes []string) (int64, int64, int64, int64) {
	rep := newAuditReporter()
	root, closer := tally.NewRootScope(tally.ScopeOptions{
		Prefix:   "edge",
		Reporter: rep,
		SanitizeOptions: &tally.SanitizeOptions{
			NameCharacters:       valid,
			KeyCharacters:        valid,
			ValueCharacters:      valid,
			ReplacementCharacter: '_',
		},
	}, 0)
	for i := 0; i < 400; i++ {
		region := map[string]string{"region": regions[i%len(regions)]}
		route := map[string]string{"route": routes[(i/len(regions))%len(routes)]}
		s := root.Tagged(region).Tagged(route)
		if i%3 == 0 {
			s = root.Tagged(route).Tagged(region)
		}
		s.Counter("requests").Inc(1)
		s.Histogram("latency_ms", buckets).RecordValue(float64(i % 190))
	}
	snap := root.(tally.TestScope).Snapshot()
	var snapReq, snapSamples int64
	for _, c := range snap.Counters() {
		if strings.HasSuffix(c.Name(), "requests") {
			snapReq += c.Value()
		}
	}
	for _, h := range snap.Histograms() {
		for _, n := range h.Values() {
			snapSamples += n
		}
	}
	_ = closer.Close()
	var lastReq, lastSamples int64
	for k, v := range rep.counters {
		if strings.Contains(k, "requests{") {
			lastReq += v
		}
	}
	for _, v := range rep.samples {
		lastSamples += v
	}
	return snapReq, snapSamples, lastReq, lastSamples
}
