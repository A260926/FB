package core

import (
	"encoding/json"
	"sync"
)

// Engine 把纯状态机包装成并发安全的消息入口。
// 所有消息在同一把锁内串行 Reduce：即使 HTTP 请求同时到达
// （例如停演与开始口令同一瞬间），状态转移也有确定的线性顺序，
// 不会出现数据竞争或“锁与口令交错写坏状态”。
type Engine struct {
	mu sync.Mutex
	s  State
}

// NewEngine 以三段初始卡片创建引擎。
func NewEngine() *Engine {
	e := &Engine{}
	e.s = *SeedState()
	return e
}

// Submit 应用一条消息并返回结果。
func (e *Engine) Submit(m Msg) Outcome {
	e.mu.Lock()
	defer e.mu.Unlock()
	return Reduce(&e.s, m)
}

// Reset 恢复初始排练状态。
func (e *Engine) Reset() State {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.s = *SeedState()
	return e.s
}

// Snapshot 返回当前状态的深拷贝（JSON 往返）。
func (e *Engine) Snapshot() State {
	e.mu.Lock()
	defer e.mu.Unlock()
	return *CloneState(&e.s)
}

// StateJSON 在锁内序列化当前状态，供 HTTP 直接写出。
func (e *Engine) StateJSON() ([]byte, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	return json.Marshal(&e.s)
}
