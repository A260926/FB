// Package clock 实现一个可手动推进的虚拟时钟。
//
// 状态机里所有“定时事件”（爬升结束、稳定观察窗到期、跌落边界）都注册在这个时钟上，
// 测试只需调用 Advance 即可确定性地触发它们，不依赖任何真实时间与 goroutine 时序。
package clock

import "sync"

// Clock 是单线程语义下也安全的虚拟时钟：Now 返回当前虚拟时刻，
// After 注册一次性定时回调，Advance 按虚拟时间顺序派发到期回调。
type Clock struct {
	mu     sync.Mutex
	now    int64
	timers []*timer
	nextID int64
}

type timer struct {
	id        int64
	at        int64
	fn        func()
	cancelled bool
}

// New 创建一个从 start（毫秒）起走的虚拟时钟。
func New(start int64) *Clock {
	return &Clock{now: start}
}

// Now 返回当前虚拟时刻（毫秒）。
func (c *Clock) Now() int64 {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.now
}

// After 注册在虚拟时刻 at 执行的一次性回调，返回取消函数。
// 取消后该回调永不执行；Advance 过程中新注册的定时器同轮即可被派发。
func (c *Clock) After(at int64, fn func()) (cancel func()) {
	c.mu.Lock()
	c.nextID++
	t := &timer{id: c.nextID, at: at, fn: fn}
	c.timers = append(c.timers, t)
	c.mu.Unlock()
	return func() {
		c.mu.Lock()
		t.cancelled = true
		c.mu.Unlock()
	}
}

// Advance 把时钟推进到 t，期间按 (时刻, 注册顺序) 依次执行所有到期且未取消的回调。
// 回调内部可以继续注册定时器，它们会在同一次推进中被处理。
func (c *Clock) Advance(t int64) {
	for {
		c.mu.Lock()
		if t < c.now {
			t = c.now
		}
		// 清理早已触发或取消的定时器，避免列表无限增长。
		kept := c.timers[:0]
		for _, tm := range c.timers {
			if !(tm.cancelled && tm.at <= c.now) {
				kept = append(kept, tm)
			}
		}
		c.timers = kept

		var next *timer
		for _, tm := range c.timers {
			if tm.cancelled || tm.at > t {
				continue
			}
			if next == nil || tm.at < next.at || (tm.at == next.at && tm.id < next.id) {
				next = tm
			}
		}
		if next == nil {
			c.now = t
			c.mu.Unlock()
			return
		}
		c.now = next.at
		next.cancelled = true // 一次性定时器：先标记，防止回调重入重复执行
		fn := next.fn
		c.mu.Unlock()

		fn()
	}
}
