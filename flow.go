package gotaskflow

import "sync"

// Condition Wrapper
type Condition struct {
	handle func() uint
	mapper map[uint]*innerNode
}

// Static Wrapper
type Static struct {
	handle func()
}

// Subflow Wrapper
//
// The instantiate callback expands the subflow definition lazily. It is
// guaranteed to run at most once per definition, even when several runs hit a
// cold subflow at the same time. Runs that arrive later either observe a fully
// expanded definition or the recorded panic from the single expansion attempt;
// they never execute against a partially built subgraph.
type Subflow struct {
	handle func(sf *Subflow)
	g      *eGraph

	mu           sync.Mutex
	expanded     bool
	expansionErr interface{}
}

// Push pushs all tasks into subflow. It is only meant to be called from the
// instantiate callback while the definition is being expanded.
func (sf *Subflow) push(tasks ...*Task) {
	for _, task := range tasks {
		sf.g.push(task.node)
	}
}

// isInstantiated reports whether the subflow definition has been expanded.
func (sf *Subflow) isInstantiated() bool {
	sf.mu.Lock()
	defer sf.mu.Unlock()
	return sf.expanded
}

// ensureInstantiated runs the instantiate callback exactly once. If the
// callback panics the panic value is remembered and replayed to every caller,
// so no run can ever use a half-expanded definition.
func (sf *Subflow) ensureInstantiated() {
	sf.mu.Lock()
	defer sf.mu.Unlock()

	if sf.expanded {
		if sf.expansionErr != nil {
			panic(sf.expansionErr)
		}
		return
	}

	sf.expanded = true
	func() {
		defer func() {
			if r := recover(); r != nil {
				sf.expansionErr = r
				panic(r)
			}
		}()
		sf.handle(sf)
	}()
}

var builder = flowBuilder{}

type flowBuilder struct{}

func (tf *flowBuilder) NewStatic(name string, f func()) *innerNode {
	node := newNode(name)
	node.ptr = &Static{
		handle: f,
	}
	node.Typ = nodeStatic
	return node
}

func (fb *flowBuilder) NewSubflow(name string, f func(sf *Subflow)) *innerNode {
	node := newNode(name)
	node.ptr = &Subflow{
		handle: f,
		g:      newGraph(name),
	}
	node.Typ = nodeSubflow
	return node
}

func (fb *flowBuilder) NewCondition(name string, f func() uint) *innerNode {
	node := newNode(name)
	node.ptr = &Condition{
		handle: f,
		mapper: make(map[uint]*innerNode),
	}
	node.Typ = nodeCondition
	return node
}

// NewStaticTask returns a static task
func (sf *Subflow) NewTask(name string, f func()) *Task {
	task := &Task{
		node: builder.NewStatic(name, f),
	}
	sf.push(task)
	return task
}

// NewSubflow returns a subflow task
func (sf *Subflow) NewSubflow(name string, f func(sf *Subflow)) *Task {
	task := &Task{
		node: builder.NewSubflow(name, f),
	}
	sf.push(task)
	return task
}

// NewCondition returns a condition task. The predict func return value determines its successor.
func (sf *Subflow) NewCondition(name string, predict func() uint) *Task {
	task := &Task{
		node: builder.NewCondition(name, predict),
	}
	sf.push(task)
	return task
}
