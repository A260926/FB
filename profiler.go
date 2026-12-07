package gotaskflow

import (
	"fmt"
	"io"
	"sort"
	"sync"
	"time"

	"github.com/noneback/go-taskflow/utils"
)

type profiler struct {
	spans map[attr]*span

	mu *sync.Mutex
}

func newProfiler() *profiler {
	return &profiler{
		spans: make(map[attr]*span),
		mu:    &sync.Mutex{},
	}
}

func (t *profiler) AddSpan(s *span) {
	t.mu.Lock()
	defer t.mu.Unlock()

	if span, ok := t.spans[s.extra]; ok {
		s.cost += span.cost
	}
	t.spans[s.extra] = s
}

// merge folds another profiler's spans into this one. It is used by the legacy
// Executor.Profile view only, which aggregates every run started by Run.
func (t *profiler) merge(other *profiler) {
	if other == nil {
		return
	}
	other.mu.Lock()
	defer other.mu.Unlock()

	t.mu.Lock()
	defer t.mu.Unlock()
	for attr, s := range other.spans {
		if cur, ok := t.spans[attr]; ok {
			t.spans[attr] = &span{extra: cur.extra, begin: cur.begin, cost: cur.cost + s.cost, parent: cur.parent, dependents: cur.dependents}
			continue
		}
		t.spans[attr] = s
	}
}

type attr struct {
	typ  nodeType
	name string
}

type span struct {
	extra      attr
	begin      time.Time
	cost       time.Duration
	parent     *span
	dependents []string // names of predecessor tasks
}

func (s *span) String() string {
	return fmt.Sprintf("%s,%s,cost %v", s.extra.typ, s.extra.name, utils.NormalizeDuration(s.cost))
}

func (t *profiler) draw(w io.Writer) error {
	// compact spans base on name; sort for deterministic, repeatable output
	t.mu.Lock()
	defer t.mu.Unlock()

	type line struct {
		path string
		cost time.Duration
	}
	lines := make([]line, 0, len(t.spans))
	for _, s := range t.spans {
		if s.extra.typ == nodeSubflow {
			continue
		}
		path := s.String()
		cur := s
		for cur.parent != nil {
			path = cur.parent.String() + ";" + path
			cur = cur.parent
		}
		lines = append(lines, line{path: path, cost: s.cost})
	}
	sort.Slice(lines, func(i, j int) bool { return lines[i].path < lines[j].path })

	for _, l := range lines {
		msg := fmt.Sprintf("%s %v\n", l.path, l.cost.Microseconds())
		if _, err := w.Write([]byte(msg)); err != nil {
			return fmt.Errorf("write profile -> %w", err)
		}
	}
	return nil
}

// observer 观察任务执行并记录 span
type observer struct {
	profiler *profiler
	tracer   *tracer
}

func newObserver() *observer {
	return &observer{}
}

// openSpan 创建 span（如果需要观察）
func (o *observer) openSpan(node *runNode, parent *span) *span {
	if o.profiler == nil && o.tracer == nil {
		return nil
	}
	return &span{
		extra:      attr{typ: node.def.Typ, name: node.def.name},
		begin:      time.Now(),
		parent:     parent,
		dependents: getDependentNames(node.def),
	}
}

// closeSpan 结束 span 并记录
func (o *observer) closeSpan(s *span, ok bool) {
	if s == nil {
		return
	}
	s.cost = time.Since(s.begin)
	if ok && o.profiler != nil {
		o.profiler.AddSpan(s)
	}
	if o.tracer != nil {
		o.tracer.AddEvent(s)
	}
}

func (o *observer) withProfiler(p *profiler) {
	o.profiler = p
}

func (o *observer) withTracer(t *tracer) {
	o.tracer = t
}
