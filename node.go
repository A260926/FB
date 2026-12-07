package gotaskflow

import (
	"strconv"
	"time"
)

const (
	kNodeStateIdle = int32(iota + 1)
	kNodeStateWaiting
	kNodeStateRunning
	kNodeStateFinished
)

type nodeType string

const (
	nodeSubflow   nodeType = "subflow"   // subflow
	nodeStatic    nodeType = "static"    // static
	nodeCondition nodeType = "condition" // static
)

// innerNode is the immutable definition of a task. All mutable execution
// state lives in execNode (one per run), so the same definition can be
// executed concurrently by any number of runs.
type innerNode struct {
	name       string
	successors []*innerNode
	dependents []*innerNode
	Typ        nodeType
	ptr        interface{}
	priority   TaskPriority
}

// precede sets a dependency: V depends on N, N must complete before V.
func (n *innerNode) precede(v *innerNode) {
	n.successors = append(n.successors, v)
	v.dependents = append(v.dependents, n)
}

// hasCondPredecessor reports whether any predecessor of this node is a condition node.
func (n *innerNode) hasCondPredecessor() bool {
	for _, dep := range n.dependents {
		if dep.Typ == nodeCondition {
			return true
		}
	}
	return false
}

func newNode(name string) *innerNode {
	if len(name) == 0 {
		name = "N_" + strconv.Itoa(time.Now().Nanosecond())
	}
	return &innerNode{
		name:       name,
		successors: make([]*innerNode, 0),
		dependents: make([]*innerNode, 0),
		priority:   NORMAL,
	}
}
