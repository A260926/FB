package sim

import (
	"errors"
	"fmt"
	"math"
	"strconv"
	"sync"
)

// maxFrames 是单次演练保留的回放帧上限（事件日志不截断）。
const maxFrames = 120000

// Engine 是纯软件演练内核。所有导出方法都通过互斥锁保护，
// 可同时被 HTTP handler 与时间推进 goroutine 调用。
type Engine struct {
	mu sync.Mutex

	cfg       Config
	scn       *Scenario
	scriptIdx int

	T          float64
	status     Status
	mode       Mode
	phase      Phase
	link       Link
	takeover   bool
	battery    float64
	pose       Pose
	heading    float64 // 世界坐标航向角（度，0=东，90=北）
	input      Vec3
	wait       *WaitInfo
	waitReason string
	timeScale  float64

	events   []Event
	frames   []Frame
	eventSeq int64
}

// NewEngine 用给定配置创建引擎（配置会被校验与补默认值）。
func NewEngine(cfg Config) *Engine {
	c, err := cfg.Validate()
	if err != nil {
		// 测试与主程序传入的都是受信构造值；非法配置应在 API 层被拦截。
		panic(fmt.Sprintf("sim: invalid config: %v", err))
	}
	e := &Engine{timeScale: 1}
	e.resetLocked(c)
	return e
}

// TimeScale 返回当前逻辑时间倍率。
func (e *Engine) TimeScale() float64 {
	e.mu.Lock()
	defer e.mu.Unlock()
	return e.timeScale
}

// Step 推进一个固定逻辑步长 dt 秒。这是测试与确定性回放使用的入口：
// 不读取墙上时钟，同样的 dt 序列必然得到同样的状态序列。
func (e *Engine) Step(dt float64) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if dt <= 0 {
		return
	}
	e.tickLocked(dt)
}

// TickWall 由服务器的 time.Ticker 调用：以 100ms 墙上节拍推进
// 0.1*timeScale 逻辑秒，体现“Go 标准库推进逻辑时间”。
func (e *Engine) TickWall() {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.status != StatusRunning {
		return
	}
	e.tickLocked(0.1 * e.timeScale)
}

// Command 受理一条操作指令并立即返回（状态变更与事件在内部完成）。
func (e *Engine) Command(cmd Command) error {
	e.mu.Lock()
	defer e.mu.Unlock()
	return e.applyLocked(cmd)
}

// LoadScenario 载入并立即开始播放一份剧本材料。
func (e *Engine) LoadScenario(sc *Scenario) {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.scn = sc
	e.resetLocked(sc.Config)
	e.scn = sc
	e.status = StatusRunning
	e.log("system", "载入课堂剧本《"+sc.Title+"》",
		sc.Description+" 剧本含 "+strconv.Itoa(len(sc.Script))+" 个定时事件，将按逻辑时间自动触发；回放中可逐条查看状态改变原因。")
}

// ReplayData 是回放所需的全部数据。
type ReplayData struct {
	Config        Config  `json:"config"`
	ScenarioID    string  `json:"scenarioId,omitempty"`
	ScenarioTitle string  `json:"scenarioTitle,omitempty"`
	Events        []Event `json:"events"`
	Frames        []Frame `json:"frames"`
}

// Replay 返回事件日志与逐帧快照的拷贝。
func (e *Engine) Replay() ReplayData {
	e.mu.Lock()
	defer e.mu.Unlock()
	var sid, stitle string
	if e.scn != nil {
		sid, stitle = e.scn.ID, e.scn.Title
	}
	return ReplayData{
		Config:        e.cfg,
		ScenarioID:    sid,
		ScenarioTitle: stitle,
		Events:        append([]Event(nil), e.events...),
		Frames:        append([]Frame(nil), e.frames...),
	}
}

// Snapshot 返回当前状态的只读拷贝。
func (e *Engine) Snapshot() State {
	e.mu.Lock()
	defer e.mu.Unlock()
	var latest *Frame
	if n := len(e.frames); n > 0 {
		f := e.frames[n-1]
		latest = &f
	}
	sid, stitle := "", ""
	if e.scn != nil {
		sid, stitle = e.scn.ID, e.scn.Title
	}
	return State{
		T:           e.T,
		Status:      e.status,
		Mode:        e.mode,
		Phase:       e.phase,
		Link:        e.link,
		Takeover:    e.takeover,
		Battery:     e.battery,
		LowBattery:  e.cfg.LowBattery,
		Pose:        e.pose,
		Heading:     e.heading,
		Input:       e.input,
		WaitReason:  e.waitReason,
		Wait:        e.wait,
		TimeScale:   e.timeScale,
		Config:      e.cfg,
		ScriptID:    sid,
		ScriptTitle: stitle,
		Events:      append([]Event(nil), e.events...),
		FrameCount:  len(e.frames),
		LatestFrame: latest,
	}
}

// ---------- 初始化与事件 ----------

func (e *Engine) resetLocked(cfg Config) {
	e.cfg = cfg
	e.T = 0
	e.status = StatusReady
	e.mode = cfg.StartMode
	e.phase = PhaseNone
	if cfg.StartMode == ModeReturnHome {
		e.phase = PhaseClimb
	}
	e.link = LinkOK
	e.takeover = false
	e.battery = cfg.Battery
	e.pose = cfg.StartPose
	e.heading = 0
	e.input = Vec3{}
	e.wait = nil
	e.waitReason = ""
	e.timeScale = 1
	e.events = nil
	e.frames = nil
	e.eventSeq = 0
	e.scriptIdx = 0
	e.log("system", "演练台已就绪",
		fmt.Sprintf("教员设置：起降点 (%.0f, %.0f)；虚拟围栏 x[%.0f,%.0f] y[%.0f,%.0f] 顶部高 %.0fm；飞行高度 %.0fm；初始电量 %.0f%%；低电量阈值 %.0f%%。"+
			"本台为纯软件状态演练，仅使用虚拟教学刻度，不连接真实飞控、不输出实飞参数。",
			cfg.Home.X, cfg.Home.Y, cfg.Fence.X0, cfg.Fence.X1, cfg.Fence.Y0, cfg.Fence.Y1, cfg.Fence.Top,
			cfg.CruiseAlt, cfg.Battery, cfg.LowBattery))
	e.recordFrameLocked()
}

// log 追加一条带原因的事件。modify 可补充状态变化字段。
func (e *Engine) log(kind, title, reason string, modify ...func(*Event)) Event {
	e.eventSeq++
	ev := Event{Seq: e.eventSeq, T: e.T, Kind: kind, Title: title, Reason: reason}
	for _, m := range modify {
		m(&ev)
	}
	e.events = append(e.events, ev)
	return ev
}

func (e *Engine) recordFrameLocked() {
	if len(e.frames) >= maxFrames {
		return
	}
	e.frames = append(e.frames, Frame{
		T: e.T, X: e.pose.X, Y: e.pose.Y, Alt: e.pose.Alt,
		Battery: e.battery, Mode: e.mode, Phase: e.phase, Status: e.status,
		Heading: e.heading, Link: e.link,
	})
}

// ---------- 指令受理 ----------

func (e *Engine) applyLocked(cmd Command) error {
	switch cmd.Cmd {
	case "configure":
		if cmd.Config == nil {
			return errors.New("configure 缺少 config")
		}
		cfg, err := cmd.Config.Validate()
		if err != nil {
			return err
		}
		e.scn = nil
		e.resetLocked(cfg)
		if cmd.Start {
			e.startLocked()
		}
		return nil

	case "start":
		e.startLocked()
		return nil

	case "pause":
		e.pauseLocked()
		return nil

	case "resume":
		e.resumeLocked()
		return nil

	case "reset":
		// 保留当前配置与已装载剧本（剧本指针不动，索引归零），回到就绪点。
		e.resetLocked(e.cfg)
		return nil

	case "link_lost":
		return e.setLinkLocked(LinkLost)

	case "link_restored":
		return e.setLinkLocked(LinkOK)

	case "set_mode":
		return e.setModeLocked(cmd.Mode)

	case "takeover":
		return e.setModeLocked(ModeManual)

	case "manual_vector":
		e.input = Vec3{
			X: clamp(cmd.X, -1, 1),
			Y: clamp(cmd.Y, -1, 1),
			Z: clamp(cmd.Z, -1, 1),
		}
		return nil

	case "set_speed":
		if cmd.Speed < 0.25 || cmd.Speed > 8 {
			return fmt.Errorf("时间倍率需在 [0.25,8]，收到 %v", cmd.Speed)
		}
		e.timeScale = cmd.Speed
		e.log("system", "逻辑时间倍率调整", fmt.Sprintf("演练时钟倍率设为 %gx（仅影响虚拟时间流速，不改变课堂规则）。", cmd.Speed))
		return nil

	case "replan":
		return e.replanLocked(cmd.ReturnAlt)

	default:
		return fmt.Errorf("未知指令 %q", cmd.Cmd)
	}
}

func (e *Engine) startLocked() {
	if e.status == StatusRunning {
		return
	}
	if e.status == StatusLanded {
		e.log("system", "无法开始", "演练已着陆终止，请先复位再开始新演练。")
		return
	}
	e.status = StatusRunning
	e.log("system", "演练开始", "教员启动逻辑时钟：Go 标准库按固定节拍推进逻辑时间，电量、运动与剧本事件开始随逻辑时间变化。")
}

func (e *Engine) pauseLocked() {
	if e.status != StatusRunning {
		return
	}
	e.status = StatusPaused
	e.input = Vec3{} // 松开所有手动输入，避免恢复时残留
	e.log("pause", "教员暂停模拟", "逻辑时间停止推进：飞行器运动、电量消耗与剧本定时事件全部一起冻结；恢复后从同一逻辑时刻继续。")
	e.recordFrameLocked()
}

func (e *Engine) resumeLocked() {
	if e.status != StatusPaused {
		return
	}
	e.status = StatusRunning
	e.log("pause", "教员继续模拟", "暂停解除，逻辑时间、电量与运动从冻结点一致恢复。")
}

func (e *Engine) setLinkLocked(target Link) error {
	if e.status == StatusLanded {
		return errors.New("演练已着陆结束，不能再改变链路状态")
	}
	if e.link == target {
		return nil
	}
	from := e.link
	e.link = target

	if target == LinkLost {
		e.log("link", "链路失联",
			"教员注入/课堂事件：通信链路中断。按课堂规则无人机进入自动返航序列（爬升→回程→下降）；若低电量保护已先行触发，则低电量强制下降优先。",
			func(ev *Event) { ev.LinkFrom, ev.LinkTo = from, LinkLost })
		switch e.mode {
		case ModeLowDescent:
			e.log("mode", "失联发生，但低电量下降优先",
				fmt.Sprintf("当前已是低电量强制下降（电量 %.1f%% ≤ 阈值 %.0f%%），该保护优先级高于普通返航；失联不改变就地下降动作。", e.battery, e.cfg.LowBattery))
		case ModeReturnHome:
			e.log("mode", "失联确认，返航三阶段继续",
				"学生此前已请求返航；链路中断后返航程序继续执行既定爬升/回程/下降序列，不需要链路指令。",
				func(ev *Event) { ev.ModeFrom, ev.ModeTo = ModeReturnHome, ModeReturnHome })
		default:
			e.enterReturnHomeLocked("链路失联触发自动返航：按课堂规则进入爬升、回程、下降三阶段。")
		}
		return nil
	}

	// 恢复：只恢复通信，绝不自动交权。
	var restoreReason string
	switch e.mode {
	case ModeLowDescent:
		restoreReason = fmt.Sprintf("通信链路已恢复（t=%.1fs）。规则：链路恢复只恢复通信，不改变当前控制状态；低电量强制下降优先级最高，无人机继续就地下降着陆，学生模式指令在着陆前不受理。", e.T)
	case ModeReturnHome:
		restoreReason = fmt.Sprintf("通信链路已恢复（t=%.1fs）。规则：链路恢复只恢复通信，不自动把操纵权交回学生；当前由「%s/%s」持有控制，学生必须在操纵页明确接管后才退出返航。", e.T, modeLabel(e.mode), phaseLabel(e.phase))
	default:
		restoreReason = fmt.Sprintf("通信链路已恢复（t=%.1fs），当前模式为「%s」；链路恢复本身不触发任何模式或操纵权切换。", e.T, modeLabel(e.mode))
	}
	e.log("link", "链路恢复", restoreReason,
		func(ev *Event) { ev.LinkFrom, ev.LinkTo = from, LinkOK })
	return nil
}

// enterReturnHomeLocked 进入返航顶层模式并把阶段置为爬升。
func (e *Engine) enterReturnHomeLocked(reason string) {
	fromMode, fromPhase := e.mode, e.phase
	e.mode = ModeReturnHome
	e.takeover = false
	e.wait = nil
	e.waitReason = ""
	e.phase = PhaseClimb
	e.log("mode", "进入返航 · 阶段一：爬升",
		reason+fmt.Sprintf(" 返航目标高度取教员设定飞行高度 %.1fm，起降点 (%.0f, %.0f)；序列为爬升→回程→下降，围栏冲突时进入等待。",
			e.cfg.CruiseAlt, e.cfg.Home.X, e.cfg.Home.Y),
		func(ev *Event) {
			ev.ModeFrom, ev.ModeTo = fromMode, ModeReturnHome
			ev.PhaseFrom, ev.PhaseTo = fromPhase, PhaseClimb
		})
}

func (e *Engine) setModeLocked(target Mode) error {
	if e.status == StatusLanded {
		return errors.New("演练已着陆结束，不能切换模式，请复位")
	}
	if e.status == StatusPaused {
		return errors.New("模拟处于教员暂停状态，所有操纵指令暂不受理；请教员先继续模拟")
	}
	switch target {
	case ModeManual, ModeAltHold, ModeReturnHome:
	default:
		return fmt.Errorf("未知模式 %q", target)
	}

	if target == ModeReturnHome {
		if e.link == LinkLost {
			return errors.New("链路失联中，学生指令无法送达；返航程序正按课堂规则自动执行")
		}
		if e.mode == ModeLowDescent {
			return errors.New("低电量强制下降优先级最高，不能切换到返航")
		}
		if e.mode == ModeReturnHome {
			return nil
		}
		e.enterReturnHomeLocked("学生在操纵页主动切换到「返航」：启动爬升→回程→下降三阶段。")
		return nil
	}

	// 手动 / 定高
	if e.link == LinkLost {
		return errors.New("链路失联：操纵指令无法送达；返航程序持有控制权，链路恢复后仍需学生明确接管")
	}
	if e.mode == ModeLowDescent {
		return errors.New("低电量强制下降优先于普通模式切换，请等待无人机就地着陆")
	}
	if e.mode == target {
		return nil
	}

	fromMode, fromPhase := e.mode, e.phase
	if e.mode == ModeReturnHome {
		// 关键交权规则：链路恢复 + 学生明确指令，才退出返航。
		e.takeover = true
		e.mode = target
		e.phase = PhaseNone
		e.wait = nil
		e.waitReason = ""
		e.log("mode", "学生明确接管 · 退出返航 → "+modeLabel(target),
			"学生在操纵页明确发出接管/模式切换指令，返航序列终止，操纵权交回学生（目标模式："+modeLabel(target)+"）。"+
				"链路恢复本身只恢复通信，不会自动产生本次交权。",
			func(ev *Event) {
				ev.ModeFrom, ev.ModeTo = fromMode, target
				ev.PhaseFrom, ev.PhaseTo = fromPhase, PhaseNone
			})
		return nil
	}

	e.mode = target
	e.phase = PhaseNone
	e.log("mode", fmt.Sprintf("学生切换模式：%s → %s", modeLabel(fromMode), modeLabel(target)),
		"学生在操纵页切换飞行模式，状态机按课堂规则受理；高度尺与地图同步显示当前模式。",
		func(ev *Event) { ev.ModeFrom, ev.ModeTo = fromMode, target })
	return nil
}

func (e *Engine) replanLocked(alt float64) error {
	if alt <= 0 || alt > 500 {
		return fmt.Errorf("返航高度需在 (0,500] 虚拟米之间，收到 %v", alt)
	}
	if e.status == StatusLanded {
		return errors.New("演练已着陆结束，不能重新规划")
	}
	old := e.cfg.CruiseAlt
	e.cfg.CruiseAlt = alt
	e.log("command", "教员重新规划返航高度",
		fmt.Sprintf("返航/飞行高度 %.1fm → %.1fm。", old, alt))
	if e.phase == PhaseWaitFence {
		if alt >= e.cfg.Fence.Top-eps {
			from := e.phase
			e.phase = PhaseClimb
			e.wait = nil
			e.waitReason = ""
			e.log("phase", "围栏等待解除 · 转入爬升越障",
				fmt.Sprintf("新返航高度 %.1fm 已不低于围栏顶部 %.1fm（满足越障高度），从 WAIT-FENCE 等待转入爬升，到达高度后回程越过围栏；高度不足时绝不穿越。",
					alt, e.cfg.Fence.Top),
				func(ev *Event) { ev.PhaseFrom, ev.PhaseTo = from, PhaseClimb })
		} else if e.wait != nil {
			e.wait.ReturnAlt = alt
			e.waitReason = fmt.Sprintf("教员将返航高度改为 %.1fm，但仍低于围栏顶部 %.1fm，继续在围栏前等待，禁止穿越。", alt, e.cfg.Fence.Top)
			e.log("phase", "围栏等待继续 · 高度仍冲突", e.waitReason)
		}
	} else if e.phase == PhaseClimb {
		e.log("phase", "爬升目标更新", fmt.Sprintf("爬升阶段目标高度更新为 %.1fm。", alt))
	}
	return nil
}

// ---------- 逻辑步进管线 ----------

func (e *Engine) tickLocked(dt float64) {
	if e.status != StatusRunning {
		// ready / paused / landed：逻辑时间不前进，任何量都不变。
		return
	}
	e.T += dt

	// 先触发剧本定时事件：其中可能包含暂停，暂停后本步不再产生运动/耗电。
	e.fireScriptLocked()
	if e.status != StatusRunning {
		e.recordFrameLocked()
		return
	}

	// 电量按同一逻辑步长消耗（暂停时整条 tick 不执行，天然冻结）。
	if e.battery > 0 {
		e.battery = math.Max(0, e.battery-e.cfg.DrainPerSec*dt)
	}

	// 课堂优先级：低电量强制下降 > 普通返航。
	if e.battery <= e.cfg.LowBattery && e.mode != ModeLowDescent {
		e.enterLowDescentLocked()
	}

	switch e.mode {
	case ModeManual:
		e.updateManualLocked(dt)
	case ModeAltHold:
		e.updateAltHoldLocked(dt)
	case ModeReturnHome:
		e.updateReturnLocked(dt)
	case ModeLowDescent:
		e.updateLowDescentLocked(dt)
	}
	e.recordFrameLocked()
}

func (e *Engine) fireScriptLocked() {
	for e.scn != nil && e.scriptIdx < len(e.scn.Script) &&
		e.scn.Script[e.scriptIdx].At <= e.T+1e-9 {
		step := e.scn.Script[e.scriptIdx]
		e.scriptIdx++
		if err := e.applyLocked(step.Command); err != nil {
			e.log("script", "剧本指令执行失败",
				fmt.Sprintf("t=%.2fs 指令 %s 被拒绝：%v", step.At, step.Cmd, err))
		}
	}
}

func (e *Engine) enterLowDescentLocked() {
	fromMode, fromPhase := e.mode, e.phase
	e.mode = ModeLowDescent
	e.takeover = false
	e.phase = PhaseDescend
	e.wait = nil
	e.waitReason = ""
	e.log("mode", "低电量强制下降 · 优先级接管",
		fmt.Sprintf("电量 %.1f%% 已达到/低于低电量阈值 %.0f%%。课堂规则：低电量强制下降优先于普通返航（原模式：%s/%s）；无人机保持当前水平位置垂直下降并就地着陆，不继续回程、不穿越围栏。",
			e.battery, e.cfg.LowBattery, modeLabel(fromMode), phaseLabel(fromPhase)),
		func(ev *Event) {
			ev.ModeFrom, ev.ModeTo = fromMode, ModeLowDescent
			ev.PhaseFrom, ev.PhaseTo = fromPhase, PhaseDescend
		})
}

func (e *Engine) landLocked(reason string) {
	e.status = StatusLanded
	e.phase = PhaseDone
	e.input = Vec3{}
	e.log("landing", "无人机已着陆 · 演练终止", reason,
		func(ev *Event) { ev.PhaseFrom, ev.PhaseTo = PhaseDescend, PhaseDone })
}

func (e *Engine) updateManualLocked(dt float64) {
	c := e.cfg
	dx := e.input.X * c.ManualSpeed * dt
	dy := e.input.Y * c.ManualSpeed * dt
	e.pose.X = clamp(e.pose.X+dx, c.Bounds.XMin, c.Bounds.XMax)
	e.pose.Y = clamp(e.pose.Y+dy, c.Bounds.YMin, c.Bounds.YMax)
	vz := e.input.Z * c.ManualVertSpd
	if vz != 0 {
		e.pose.Alt = clamp(e.pose.Alt+vz*dt, 0, c.MaxAlt)
	}
	if e.input.X != 0 || e.input.Y != 0 {
		e.heading = math.Atan2(e.input.Y, e.input.X) * 180 / math.Pi
	}
}

func (e *Engine) updateAltHoldLocked(dt float64) {
	c := e.cfg
	dx := e.input.X * c.ManualSpeed * dt
	dy := e.input.Y * c.ManualSpeed * dt
	e.pose.X = clamp(e.pose.X+dx, c.Bounds.XMin, c.Bounds.XMax)
	e.pose.Y = clamp(e.pose.Y+dy, c.Bounds.YMin, c.Bounds.YMax)
	// 定高：垂直通道锁定，高度保持。
	if e.input.X != 0 || e.input.Y != 0 {
		e.heading = math.Atan2(e.input.Y, e.input.X) * 180 / math.Pi
	}
}

func (e *Engine) updateLowDescentLocked(dt float64) {
	if e.pose.Alt <= 0 {
		e.pose.Alt = 0
		e.landLocked("低电量强制下降完成：无人机已在当前位置就地着陆。")
		return
	}
	e.pose.Alt = math.Max(0, e.pose.Alt-e.cfg.DescendRate*dt)
	if e.pose.Alt <= eps {
		e.pose.Alt = 0
		e.landLocked("低电量强制下降完成：无人机已在当前位置就地着陆（下降优先于普通返航）。")
	}
}

func (e *Engine) updateReturnLocked(dt float64) {
	switch e.phase {
	case PhaseClimb:
		target := e.cfg.CruiseAlt
		if e.pose.Alt+eps < target {
			e.pose.Alt = approach(e.pose.Alt, target, e.cfg.ClimbRate*dt)
			if e.pose.Alt >= target-eps {
				e.pose.Alt = target
				e.setPhase(PhaseReturn, "爬升完成 · 进入回程",
					fmt.Sprintf("已爬升到返航高度 %.1fm（教员设定飞行高度），开始沿直线返回起降点 (%.0f, %.0f)。", target, e.cfg.Home.X, e.cfg.Home.Y))
			}
		} else {
			e.pose.Alt = target
			e.setPhase(PhaseReturn, "高度已满足 · 直接回程",
				fmt.Sprintf("当前高度 %.1fm 已不低于返航高度 %.1fm，爬升阶段无需继续，直接进入回程。", e.pose.Alt, target))
		}

	case PhaseReturn:
		e.returnCruiseLocked(dt)

	case PhaseWaitFence:
		// 悬停等待：位置与高度不变，等待教员 replan 或学生明确接管。

	case PhaseDescend:
		if e.pose.Alt <= 0 {
			e.pose.Alt = 0
			e.landLocked("返航下降完成：已在起降点着陆，失联/主动返航的爬升→回程→下降三阶段全部结束。")
			return
		}
		e.pose.Alt = math.Max(0, e.pose.Alt-e.cfg.DescendRate*dt)
		if e.pose.Alt <= eps {
			e.pose.Alt = 0
			e.landLocked("返航下降完成：已在起降点着陆，返航三阶段全部结束。")
		}

	default:
		// 防护：返航模式下阶段缺失时回到爬升。
		if e.phase == PhaseNone {
			e.phase = PhaseClimb
		}
	}
}

func (e *Engine) setPhase(to Phase, title, reason string) {
	from := e.phase
	e.phase = to
	e.log("phase", title, reason, func(ev *Event) {
		ev.PhaseFrom, ev.PhaseTo = from, to
	})
}

// returnCruiseLocked 执行回程水平移动，并在此实施围栏冲突裁决。
func (e *Engine) returnCruiseLocked(dt float64) {
	c := e.cfg
	home := c.Home
	dx := home.X - e.pose.X
	dy := home.Y - e.pose.Y
	dist := math.Hypot(dx, dy)
	stepLen := c.ReturnSpeed * dt

	if dist <= math.Max(stepLen, 0.5) {
		e.pose.X, e.pose.Y = home.X, home.Y
		if dist > eps {
			e.heading = math.Atan2(dy, dx) * 180 / math.Pi
		}
		e.setPhase(PhaseDescend, "回程完成 · 进入下降",
			fmt.Sprintf("已抵达起降点上空（剩余水平距离 %.1fm），进入阶段三：下降。", dist))
		return
	}

	dirx, diry := dx/dist, dy/dist
	e.heading = math.Atan2(diry, dirx) * 180 / math.Pi

	entryT, entryDist, blocked := pathBlockedByFence(e.pose, home, c.Fence)
	_ = entryT
	if blocked {
		stopDist := math.Max(0, entryDist-c.FenceClearance)
		move := math.Min(stepLen, stopDist)
		e.pose.X += dirx * move
		e.pose.Y += diry * move
		if stopDist <= stepLen+eps {
			// 已到达围栏前的可解释等待点。
			e.phase = PhaseWaitFence
			e.wait = &WaitInfo{
				ReturnAlt: c.CruiseAlt,
				FenceTop:  c.Fence.Top,
				Fence:     c.Fence,
				At:        Point2{X: e.pose.X, Y: e.pose.Y},
				Home:      home,
			}
			e.waitReason = fmt.Sprintf(
				"返航高度 %.1fm < 围栏顶部 %.1fm，且回程航线穿过围栏矩形 x[%.0f,%.0f] y[%.0f,%.0f]；禁止穿越，已在围栏前 %.1fm 悬停等待。",
				c.CruiseAlt, c.Fence.Top, c.Fence.X0, c.Fence.X1, c.Fence.Y0, c.Fence.Y1, c.FenceClearance)
			e.log("phase", "围栏冲突 · 停在 WAIT-FENCE 等待状态",
				e.waitReason+" 处置选项：教员提高返航高度至围栏顶部以上并重新规划（转入爬升越障），或链路恢复后学生明确接管；等待期间无人机悬停，不会直接穿越。",
				func(ev *Event) { ev.PhaseFrom, ev.PhaseTo = PhaseReturn, PhaseWaitFence; ev.Wait = e.wait })
		}
		return
	}

	e.pose.X += dirx * stepLen
	e.pose.Y += diry * stepLen
}
