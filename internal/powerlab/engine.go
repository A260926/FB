package powerlab

import (
	"fmt"
	"sort"
	"strings"
	"sync"

	"powerlab/internal/clock"
)

// Event 是时间图上的一个逐事件解释点。
type Event struct {
	Seq        int    `json:"seq"`
	AtMs       int64  `json:"atMs"`
	RailID     string `json:"railId"`
	Kind       string `json:"kind"`
	State      string `json:"state,omitempty"`
	Message    string `json:"message"`
	Reason     string `json:"reason"`
	Generation int    `json:"generation"`
}

// RailSnapshot 是某条电源轨在当前虚拟时刻的完整状态。
type RailSnapshot struct {
	ID             string   `json:"id"`
	Name           string   `json:"name"`
	State          string   `json:"state"`
	Voltage        float64  `json:"voltage"`
	StableForMs    int64    `json:"stableForMs"`
	StableWindowMs int64    `json:"stableWindowMs"`
	Progress       float64  `json:"progress"`
	Attempt        int      `json:"attempt"`
	Generation     int      `json:"generation"`
	DependsOn      []string `json:"dependsOn"`
	TargetVoltage  float64  `json:"targetVoltage"`
	GoodLow        float64  `json:"goodLow"`
	GoodHigh       float64  `json:"goodHigh"`
	Undervoltage   float64  `json:"undervoltage"`
	FaultAction    string   `json:"faultAction"`
	BlockReason    string   `json:"blockReason,omitempty"`
}

// Snapshot 是控制台一帧的完整数据，前端据此渲染时间图与事件流。
type Snapshot struct {
	AtMs       int64          `json:"atMs"`
	Generation int            `json:"generation"`
	Running    bool           `json:"running"`
	Cycle      CycleReport    `json:"cycle"`
	Rails      []RailSnapshot `json:"rails"`
	Events     []Event        `json:"events"`
}

type railState struct {
	cfg RailConfig

	state   string
	voltage float64
	gen     int
	attempt int

	rampStart   int64
	rampDone    bool
	stableSince int64 // 当前连续合格段的起点；<0 表示当前不合格

	cancelRamp   func()
	cancelStable func()
	glitchCancel []func() // 一个电源轨可能同时挂着多个预设扰动定时器

	glitchActive      bool
	glitchVoltage     float64
	faultedThisGlitch bool
	blockReason       string
}

// Engine 是纯内存的合成状态服务：不接触任何真实电源。
type Engine struct {
	mu  sync.Mutex
	cfg Config
	clk *clock.Clock

	rails map[string]*railState
	order []string // 拓扑顺序（上游在前）
	index map[string]int

	generation int
	running    bool
	events     []Event
	seq        int

	cycle   CycleReport
	blocked map[string]bool
}

// NewEngine 校验配置、检测依赖环并初始化所有电源轨。
// 环内及依赖环的电源轨标记为 blocked，其余电源轨可正常运行。
func NewEngine(cfg Config) (*Engine, error) {
	cfg.Normalize()
	if err := cfg.Validate(); err != nil {
		return nil, err
	}
	e := &Engine{
		cfg:     cfg,
		clk:     clock.New(0),
		rails:   map[string]*railState{},
		blocked: map[string]bool{},
	}
	e.cycle = cfg.DetectCycles()
	e.order = cfg.TopoOrder()
	e.index = map[string]int{}
	for i, id := range e.order {
		e.index[id] = i
	}

	// 先建立全部电源轨，阻塞分析需要遍历 e.rails。
	for _, rc := range cfg.Rails {
		e.rails[rc.ID] = &railState{
			cfg:         rc,
			state:       StateOff,
			stableSince: -1,
		}
	}

	// 环内节点 + 传递依赖到环的节点 → blocked；独立电源不在其中。
	inCycle := map[string]bool{}
	if e.cycle.HasCycle {
		for _, id := range e.cycle.Path[:len(e.cycle.Path)-1] {
			inCycle[id] = true
		}
		for _, id := range e.order {
			if inCycle[id] || e.dependsOnBlocked(id, inCycle) {
				e.blocked[id] = true
			}
		}
	}

	for _, rc := range cfg.Rails {
		rs := e.rails[rc.ID]
		if e.blocked[rc.ID] {
			rs.state = StateBlocked
			if inCycle[rc.ID] {
				rs.blockReason = "位于依赖环中，无法确定上电顺序"
			} else {
				rs.blockReason = "上游存在依赖环，启动条件永远无法满足"
			}
		}
	}
	e.logLocked("", "session_init", "", "虚拟电源控制台就绪，所有电压均为合成数值", "等待教师配置与学生启动")
	return e, nil
}

func (e *Engine) dependsOnBlocked(id string, inCycle map[string]bool) bool {
	seen := map[string]bool{}
	var walk func(string) bool
	walk = func(u string) bool {
		for _, dep := range e.rails[u].cfg.DependsOn {
			if inCycle[dep] || seen[dep] {
				continue
			}
			seen[dep] = true
			if walk(dep) {
				return true
			}
		}
		return false
	}
	return walk(id)
}

// Start 开始新一轮启动。旧轮未结束时调用会作废旧轮全部定时事件，
// 代次号 +1，旧轮回调即使到期也会因代次不符而直接丢弃。
func (e *Engine) Start() Snapshot {
	e.mu.Lock()
	defer e.mu.Unlock()

	e.generation++
	gen := e.generation
	e.running = true
	base := e.clk.Now()

	for _, rs := range e.rails {
		e.cancelTimers(rs)
		rs.gen = gen
		rs.attempt = 0
		rs.rampDone = false
		rs.stableSince = -1
		rs.glitchActive = false
		rs.faultedThisGlitch = false
		rs.voltage = 0
		if e.blocked[rs.cfg.ID] {
			rs.state = StateBlocked // blockReason 在 NewEngine 中设定，跨轮保留
			continue
		}
		rs.blockReason = ""
		rs.state = StateOff
	}

	e.logLocked("", "run_start", "",
		fmt.Sprintf("第 %d 轮启动开始（虚拟时刻 %d ms），旧轮定时事件全部作废", gen, base),
		"每轮启动使用独立代次号，旧代次的定时器到期后会被丢弃，不能修改新一轮状态")

	// 预设扰动按轮内相对时刻排程，触发时再校验代次。
	for _, rc := range e.cfg.Rails {
		if e.blocked[rc.ID] {
			continue // 环阻塞电源轨不参与运行，也不排程扰动
		}
		rs := e.rails[rc.ID]
		for _, g := range rc.Scenario {
			g := g
			startAt := base + g.AtMs
			rs.glitchCancel = append(rs.glitchCancel, e.clk.After(startAt, func() {
				if rs.gen != gen || e.generation != gen {
					return
				}
				e.applyGlitch(rs, g, gen)
			}))
		}
	}

	// 只有无依赖的电源轨在启动瞬间开始爬升；其余保持关闭，
	// 等上游就绪后由 tickLocked 依次放行——保证各路“依次”上电。
	for _, id := range e.order {
		rs := e.rails[id]
		if e.blocked[id] {
			continue
		}
		if len(rs.cfg.DependsOn) == 0 {
			e.beginAttempt(rs, gen, "启动指令到达，作为无依赖电源轨最先爬升")
		} else {
			e.logLocked(id, "ramp_pending", StateOff,
				fmt.Sprintf("电源轨保持关闭，等待上游 %s 全部就绪后才开始爬升", e.joinNames(rs.cfg.DependsOn)),
				"上电必须按依赖顺序进行：上游未就绪时下游不能进入爬升")
		}
	}
	e.tickLocked()
	return e.snapshotLocked()
}

// Advance 推进虚拟时钟并重新评估所有电源轨。
func (e *Engine) Advance(ms int64) Snapshot {
	e.mu.Lock()
	defer e.mu.Unlock()
	if ms < 0 {
		ms = 0
	}
	e.clk.Advance(e.clk.Now() + ms)
	e.tickLocked()
	return e.snapshotLocked()
}

// Snapshot 返回当前状态而不推进时钟。
func (e *Engine) Snapshot() Snapshot {
	e.mu.Lock()
	defer e.mu.Unlock()
	return e.snapshotLocked()
}

// InjectGlitch 在课堂上临时注入一次合成扰动（同样只影响当前代次）。
func (e *Engine) InjectGlitch(railID string, g Glitch) Snapshot {
	e.mu.Lock()
	defer e.mu.Unlock()
	rs, ok := e.rails[railID]
	if !ok {
		return e.snapshotLocked()
	}
	gen := e.generation
	at := e.clk.Now()
	cancel := e.clk.After(at, func() {
		if rs.gen != gen || e.generation != gen {
			return
		}
		e.applyGlitch(rs, g, gen)
	})
	rs.glitchCancel = append(rs.glitchCancel, cancel)
	e.clk.Advance(at) // 立即派发起始边界
	e.tickLocked()
	return e.snapshotLocked()
}

func (e *Engine) cancelTimers(rs *railState) {
	if rs.cancelRamp != nil {
		rs.cancelRamp()
		rs.cancelRamp = nil
	}
	if rs.cancelStable != nil {
		rs.cancelStable()
		rs.cancelStable = nil
	}
	for _, cancel := range rs.glitchCancel {
		cancel()
	}
	rs.glitchCancel = nil
}

func (e *Engine) beginAttempt(rs *railState, gen int, reason string) {
	if rs.cancelRamp != nil {
		rs.cancelRamp() // 重试场景：作废旧一次爬升的到期事件
		rs.cancelRamp = nil
	}
	if rs.cancelStable != nil {
		rs.cancelStable() // 故障重试时作废旧观察窗定时器
		rs.cancelStable = nil
	}
	rs.attempt++
	rs.gen = gen
	rs.state = StateRamping
	rs.rampStart = e.clk.Now()
	rs.rampDone = false
	rs.stableSince = -1
	rs.voltage = 0
	// 注意：不重置 faultedThisGlitch——同一扰动持续期间只允许触发一次失败动作，
	// 该标志由 glitch_begin / glitch_end 与新一轮 Start 负责复位。
	e.logLocked(rs.cfg.ID, "ramp_begin", rs.state,
		fmt.Sprintf("第 %d 次爬升开始，目标 %.3f V，爬升时长 %d ms", rs.attempt, rs.cfg.TargetVoltage, rs.cfg.RampMs),
		reason)

	due := rs.rampStart + rs.cfg.RampMs
	rs.cancelRamp = e.clk.After(due, func() {
		// 代次校验：旧轮残留的爬升结束事件不能影响新一轮。
		if rs.gen != gen || e.generation != gen {
			return
		}
		rs.rampDone = true
		if e.depsReady(rs) {
			e.enterObserving(rs, gen, "爬升结束且所有上游已就绪")
			// 同刻重估，让稳定计时从爬升结束的精确虚拟时刻开始。
			e.tickLocked()
		} else {
			e.logLocked(rs.cfg.ID, "ramp_done_wait", rs.state,
				"本路爬升已完成，停在爬升态等待上游就绪",
				"电源轨必须在所有依赖电源就绪后才能进入稳定观察")
		}
	})
}

func (e *Engine) enterObserving(rs *railState, gen int, reason string) {
	rs.state = StateObserving
	rs.stableSince = -1
	e.logLocked(rs.cfg.ID, "observe_begin", rs.state,
		fmt.Sprintf("进入稳定观察窗，需要电压连续合格 ≥ %d ms", e.cfg.StableWindowMs),
		reason)
}

func (e *Engine) applyGlitch(rs *railState, g Glitch, gen int) {
	rs.glitchActive = true
	rs.glitchVoltage = g.Voltage
	rs.faultedThisGlitch = false
	e.logLocked(rs.cfg.ID, "glitch_begin", rs.state,
		fmt.Sprintf("注入合成扰动：电压变为 %.3f V，持续 %d ms", g.Voltage, g.DurationMs),
		"教师预设/课堂注入的合成数值，不控制真实电源")
	endAt := e.clk.Now() + g.DurationMs
	cancel := e.clk.After(endAt, func() {
		if rs.gen != gen || e.generation != gen {
			return
		}
		rs.glitchActive = false
		rs.faultedThisGlitch = false
		e.logLocked(rs.cfg.ID, "glitch_end", rs.state,
			"扰动结束，电压恢复合成标称值",
			"恢复后若仍在观察窗内，连续合格计时重新从 0 开始")
		// 立刻重估：恢复事件的时间戳与重新计时都精确落在扰动结束时刻。
		e.tickLocked()
	})
	rs.glitchCancel = append(rs.glitchCancel, cancel)
	// 立刻重估：跌落/欠压在扰动开始的同一虚拟时刻就被识别。
	e.tickLocked()
}

// tickLocked 在每个虚拟时刻重新评估全部电源轨。
func (e *Engine) tickLocked() {
	now := e.clk.Now()

	// 1. 计算每路原始电压与合格性。
	for _, id := range e.order {
		rs := e.rails[id]
		if e.blocked[id] || rs.state == StateOff || rs.state == StateFailed {
			rs.voltage = 0
			continue
		}
		rs.voltage = e.nominalVoltage(rs, now)
	}

	// 2. 爬升结束但曾等待上游的电源轨，在上游就绪后转入观察。
	for _, id := range e.order {
		rs := e.rails[id]
		if rs.state == StateRamping && rs.rampDone && e.depsReady(rs) {
			e.enterObserving(rs, rs.gen, "上游现已就绪，放行进入稳定观察")
		}
	}

	// 2b. 爬升期间注入欠压扰动也要按失败动作处理（不能等到观察窗）。
	for _, id := range e.order {
		rs := e.rails[id]
		if rs.state != StateRamping {
			continue
		}
		if rs.glitchActive && !rs.faultedThisGlitch && rs.voltage < rs.cfg.Undervoltage {
			rs.faultedThisGlitch = true
			e.handleFault(rs)
		}
	}

	// 3. 观察/就绪态：连续合格计时、跌落清零、故障判定。
	for _, id := range e.order {
		rs := e.rails[id]
		if rs.state != StateObserving && rs.state != StateReady {
			continue
		}
		good := e.isGood(rs)

		// 欠压故障（只在扰动生效且跌破欠压门限时触发一次）。
		if rs.glitchActive && !rs.faultedThisGlitch && rs.voltage < rs.cfg.Undervoltage {
			rs.faultedThisGlitch = true
			e.handleFault(rs)
			continue
		}

		if good {
			if rs.stableSince < 0 {
				rs.stableSince = now
				e.scheduleStableTimer(rs)
				if rs.state == StateReady {
					// 就绪后恢复合格：无需重新就绪，仅记录重新计时。
					e.logLocked(rs.cfg.ID, "stable_restart", rs.state,
						fmt.Sprintf("电压重新合格，连续计时从 %d ms 起重新累计", now),
						"就绪曾被撤回，需要重新走完整稳定窗")
				} else {
					e.logLocked(rs.cfg.ID, "stable_begin", rs.state,
						fmt.Sprintf("电压进入合格区间 [%.3f, %.3f] V，稳定计时开始", rs.cfg.GoodLow, rs.cfg.GoodHigh),
						fmt.Sprintf("必须连续保持 %d ms，单帧达标不算通过", e.cfg.StableWindowMs))
				}
			}
			if rs.state == StateObserving && now-rs.stableSince >= e.cfg.StableWindowMs {
				e.markReady(rs)
			}
		} else if rs.stableSince >= 0 || rs.state == StateReady {
			// 跌落：计时清零；若已就绪则撤回并级联关闭下游。
			wasReady := rs.state == StateReady
			if rs.cancelStable != nil {
				rs.cancelStable()
				rs.cancelStable = nil
			}
			reason := e.dropReason(rs)
			e.logLocked(rs.cfg.ID, "stable_reset", StateObserving,
				fmt.Sprintf("合格条件被破坏（%s），已累计 %d ms 作废，稳定计时清零重新开始", reason, now-rs.stableSince),
				"观察窗要求持续稳定，短暂跌落也会重置计时，不能只看某一帧达标")
			rs.stableSince = -1
			rs.state = StateObserving
			if wasReady {
				e.revokeAndCascade(rs, reason)
			}
		}
	}

	// 4. 关闭中的电源轨：上游就绪后放行（首次上电）或自动重启（级联掉电后恢复）。
	for _, id := range e.order {
		rs := e.rails[id]
		if e.blocked[id] || rs.state != StateOff || rs.gen != e.generation {
			continue
		}
		if e.depsReady(rs) {
			if rs.attempt == 0 {
				e.beginAttempt(rs, rs.gen, "上游已全部就绪，按依赖顺序放行本路爬升")
			} else {
				e.beginAttempt(rs, rs.gen, "上游重新就绪，本路按依赖顺序自动重新上电")
			}
		}
	}
}

func (e *Engine) scheduleStableTimer(rs *railState) {
	gen := rs.gen
	due := rs.stableSince + e.cfg.StableWindowMs
	if rs.cancelStable != nil {
		rs.cancelStable()
	}
	rs.cancelStable = e.clk.After(due, func() {
		// 旧代次的稳定窗到期事件绝不能把新轮标记为就绪。
		if rs.gen != gen || e.generation != gen {
			return
		}
		if rs.state == StateObserving && rs.stableSince >= 0 && e.isGood(rs) {
			e.markReady(rs)
			// 同刻重估：让等待该电源的下游在同一虚拟时刻放行，
			// 不依赖下一次外部 Advance。
			e.tickLocked()
		}
	})
}

func (e *Engine) markReady(rs *railState) {
	rs.state = StateReady
	e.logLocked(rs.cfg.ID, "stable_ready", rs.state,
		fmt.Sprintf("连续合格达到 %d ms，电源轨就绪", e.cfg.StableWindowMs),
		"稳定观察窗完整通过，下游电源轨现在可以放行")
}

func (e *Engine) handleFault(rs *railState) {
	switch rs.cfg.FaultAction {
	case ActionShutdown:
		if rs.cancelStable != nil {
			rs.cancelStable()
			rs.cancelStable = nil
		}
		rs.state = StateFailed
		rs.stableSince = -1
		rs.voltage = 0
		e.logLocked(rs.cfg.ID, "fault_shutdown", rs.state,
			fmt.Sprintf("电压 %.3f V 跌破欠压门限 %.3f V，执行失败动作：关断保持", rs.glitchVoltage, rs.cfg.Undervoltage),
			"教师配置的 faultAction=shutdown，需人工排查后重新启动整轮")
		e.blockDependentsOf(rs)
	default:
		e.logLocked(rs.cfg.ID, "fault_retry", StateRamping,
			fmt.Sprintf("电压 %.3f V 跌破欠压门限 %.3f V，执行失败动作：重新爬升", rs.glitchVoltage, rs.cfg.Undervoltage),
			"教师配置的 faultAction=retry，本路回到爬升起点重新走完整流程")
		e.beginAttempt(rs, rs.gen, "故障重试：重新爬升")
	}
}

// blockDependentsOf 在某路永久关断后，阻塞其全部下游。
func (e *Engine) blockDependentsOf(root *railState) {
	for _, id := range e.dependentClosure(root.cfg.ID) {
		ds := e.rails[id]
		if ds.state == StateFailed || e.blocked[id] {
			continue
		}
		e.cancelTimers(ds)
		ds.state = StateBlocked
		ds.stableSince = -1
		ds.voltage = 0
		ds.blockReason = fmt.Sprintf("上游 %s 已关断保持，启动条件不再满足", root.cfg.Name)
		e.logLocked(id, "dependent_blocked", ds.state,
			fmt.Sprintf("因上游 %s 关断而阻塞", root.cfg.ID),
			"下游电源不能在缺失上游的情况下上电")
	}
}

// revokeAndCascade 撤回本路就绪，并按依赖逆序关闭其所有下游。
func (e *Engine) revokeAndCascade(root *railState, reason string) {
	e.logLocked(root.cfg.ID, "ready_revoked", StateObserving,
		fmt.Sprintf("就绪状态被撤回，回到稳定观察（原因：%s）", reason),
		"上游失稳期间下游的就绪前提不再成立")
	closure := e.dependentClosure(root.cfg.ID)
	// 拓扑序号越大越靠下游，逆序即从最下游开始关断。
	sort.Slice(closure, func(i, j int) bool { return e.index[closure[i]] > e.index[closure[j]] })
	for _, id := range closure {
		ds := e.rails[id]
		if ds.state == StateOff || ds.state == StateBlocked || ds.state == StateFailed {
			continue
		}
		if ds.cancelRamp != nil {
			ds.cancelRamp() // 下游可能正在爬升：作废旧爬升事件，避免关断后产生幽灵回调
			ds.cancelRamp = nil
		}
		if ds.cancelStable != nil {
			ds.cancelStable()
			ds.cancelStable = nil
		}
		ds.state = StateOff
		ds.stableSince = -1
		ds.rampDone = false
		ds.voltage = 0
		e.logLocked(id, "downstream_off", ds.state,
			fmt.Sprintf("上游 %s 失稳，撤回就绪并关断本路", root.cfg.Name),
			"按依赖逆序掉电：越靠近末端的电源轨越早关断，避免后端器件承受异常电压")
	}
}

// dependentClosure 返回直接/间接依赖 rootID 的全部电源轨。
func (e *Engine) dependentClosure(rootID string) []string {
	dependents := map[string][]string{}
	for _, rs := range e.rails {
		for _, dep := range rs.cfg.DependsOn {
			dependents[dep] = append(dependents[dep], rs.cfg.ID)
		}
	}
	var out []string
	seen := map[string]bool{}
	queue := append([]string{}, dependents[rootID]...)
	for len(queue) > 0 {
		u := queue[0]
		queue = queue[1:]
		if seen[u] {
			continue
		}
		seen[u] = true
		out = append(out, u)
		queue = append(queue, dependents[u]...)
	}
	return out
}

func (e *Engine) depsReady(rs *railState) bool {
	for _, dep := range rs.cfg.DependsOn {
		if e.rails[dep].state != StateReady {
			return false
		}
	}
	return true
}

// joinNames 把电源轨 id 翻译成教师可读名称后用顿号连接。
func (e *Engine) joinNames(ids []string) string {
	parts := make([]string, len(ids))
	for i, id := range ids {
		if rs, ok := e.rails[id]; ok && rs.cfg.Name != "" {
			parts[i] = rs.cfg.Name
		} else {
			parts[i] = id
		}
	}
	return strings.Join(parts, "、")
}

func (e *Engine) isGood(rs *railState) bool {
	if !e.depsReady(rs) {
		return false
	}
	return rs.voltage >= rs.cfg.GoodLow && rs.voltage <= rs.cfg.GoodHigh
}

func (e *Engine) dropReason(rs *railState) string {
	if !e.depsReady(rs) {
		return "上游未就绪"
	}
	if rs.voltage < rs.cfg.GoodLow {
		return fmt.Sprintf("电压 %.3f V 低于合格下限 %.3f V", rs.voltage, rs.cfg.GoodLow)
	}
	if rs.voltage > rs.cfg.GoodHigh {
		return fmt.Sprintf("电压 %.3f V 高于合格上限 %.3f V", rs.voltage, rs.cfg.GoodHigh)
	}
	return "合格条件不满足"
}

func (e *Engine) nominalVoltage(rs *railState, now int64) float64 {
	if rs.glitchActive {
		return rs.glitchVoltage
	}
	switch rs.state {
	case StateRamping:
		if rs.cfg.RampMs <= 0 {
			return rs.cfg.TargetVoltage
		}
		p := float64(now-rs.rampStart) / float64(rs.cfg.RampMs)
		if p < 0 {
			p = 0
		}
		if p > 1 {
			p = 1
		}
		return round3(rs.cfg.TargetVoltage * p)
	case StateObserving, StateReady:
		return rs.cfg.TargetVoltage
	default:
		return 0
	}
}

func (e *Engine) logLocked(railID, kind, state, message, reason string) {
	e.seq++
	e.events = append(e.events, Event{
		Seq:        e.seq,
		AtMs:       e.clk.Now(),
		RailID:     railID,
		Kind:       kind,
		State:      state,
		Message:    message,
		Reason:     reason,
		Generation: e.generation,
	})
	const maxEvents = 500
	if len(e.events) > maxEvents {
		e.events = e.events[len(e.events)-maxEvents:]
	}
}

func (e *Engine) snapshotLocked() Snapshot {
	now := e.clk.Now()
	snap := Snapshot{
		AtMs:       now,
		Generation: e.generation,
		Running:    e.running,
		Cycle:      e.cycle,
		Events:     append([]Event{}, e.events...),
	}
	for _, rc := range e.cfg.Rails {
		rs := e.rails[rc.ID]
		progress := 0.0
		if rs.state == StateRamping {
			if rs.cfg.RampMs <= 0 {
				progress = 1
			} else {
				progress = float64(now-rs.rampStart) / float64(rs.cfg.RampMs)
				if progress > 1 {
					progress = 1
				}
			}
		}
		stableFor := int64(0)
		if rs.stableSince >= 0 && (rs.state == StateObserving || rs.state == StateReady) {
			stableFor = now - rs.stableSince
			if stableFor > e.cfg.StableWindowMs {
				stableFor = e.cfg.StableWindowMs
			}
		}
		snap.Rails = append(snap.Rails, RailSnapshot{
			ID:             rc.ID,
			Name:           rc.Name,
			State:          rs.state,
			Voltage:        rs.voltage,
			StableForMs:    stableFor,
			StableWindowMs: e.cfg.StableWindowMs,
			Progress:       round3(progress),
			Attempt:        rs.attempt,
			Generation:     rs.gen,
			DependsOn:      append([]string{}, rc.DependsOn...),
			TargetVoltage:  rc.TargetVoltage,
			GoodLow:        rc.GoodLow,
			GoodHigh:       rc.GoodHigh,
			Undervoltage:   rc.Undervoltage,
			FaultAction:    rc.FaultAction,
			BlockReason:    rs.blockReason,
		})
	}
	return snap
}
