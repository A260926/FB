package elevator

import (
	"fmt"
	"sort"
	"strings"
)

// Engine 是确定性的群控模拟引擎。所有状态变化只通过 Apply(Action) 发生。
type Engine struct {
	Floors     int            `json:"floors"`
	Seq        int            `json:"seq"`
	Cars       []*Car         `json:"cars"`
	Requests   []*HallRequest `json:"requests"`
	Passengers []*Passenger   `json:"passengers"`
	Log        []LogEntry     `json:"log"`
	Script     []Action       `json:"-"`

	carByID    map[string]*Car
	reqByID    map[string]*HallRequest
	paxByID    map[string]*Passenger
	reqCounter int
	paxCounter int
	logCounter int
}

// New 创建一个默认课堂状态：N 层，A 停 1 层、B 停 N 层，均门关待机。
func New(floors int) *Engine {
	if floors < 2 {
		floors = 8
	}
	e := &Engine{
		Floors:  floors,
		carByID: map[string]*Car{},
		reqByID: map[string]*HallRequest{},
		paxByID: map[string]*Passenger{},
	}
	e.Cars = []*Car{
		newCar("A", 1),
		newCar("B", floors),
	}
	for _, c := range e.Cars {
		e.carByID[c.ID] = c
	}
	e.addLog("system", "", "系统初始化：服务 %d 层；轿厢 A 停于 1 层、轿厢 B 停于 %d 层，门均关闭、处于待机。", floors, floors)
	e.addLog("system", "", "调度约定：按“逻辑步代价”在健康轿厢间分配（逐层移动 + 停站作业 + 换向惩罚，同向直达优先）；已承诺的前方停站与运行方向不会被新请求瞬时改变。")
	return e
}

func newCar(id string, floor int) *Car {
	return &Car{
		ID:    id,
		Floor: floor,
		Door:  DoorClosed,
		Mode:  ModeParked,
	}
}

// Reset 回到与 New 相同的初始状态（保留楼层数）。
func (e *Engine) Reset() {
	f := e.Floors
	*e = *New(f)
}

func (e *Engine) addLog(kind, car string, format string, args ...any) {
	e.logCounter++
	e.Log = append(e.Log, LogEntry{
		Idx:  e.logCounter,
		Seq:  e.Seq,
		Kind: kind,
		Car:  car,
		Text: fmt.Sprintf(format, args...),
	})
}

func (e *Engine) car(id string) *Car { return e.carByID[id] }

func (e *Engine) request(id string) *HallRequest { return e.reqByID[id] }

func (e *Engine) passenger(id string) *Passenger { return e.paxByID[id] }

// Apply 执行一个命令。成功后命令进入会话脚本（供保存回放）。
func (e *Engine) Apply(a Action) error {
	e.Seq++
	if err := e.apply(a); err != nil {
		return err
	}
	e.Script = append(e.Script, a)
	return nil
}

func (e *Engine) apply(a Action) error {
	switch a.Type {
	case "reset":
		e.Reset()
		return nil
	case "place_car":
		return e.handlePlaceCar(a)
	case "hall_call":
		return e.handleHallCall(a)
	case "cancel_hall":
		return e.handleCancelHall(a)
	case "select_destination":
		return e.handleSelectDestination(a)
	case "fault_car":
		return e.handleFaultCar(a)
	case "rescue_begin":
		return e.handleRescueBegin(a)
	case "step":
		e.Step()
		return nil
	default:
		return fmt.Errorf("未知动作类型 %q", a.Type)
	}
}

// Step 推进一个全局逻辑步：按 A、B 固定顺序让每台轿厢最多完成一个微动作。
func (e *Engine) Step() {
	for _, c := range e.Cars {
		e.advanceCar(c)
	}
	e.refreshAllLocks()
}

// ---------------- 命令处理 ----------------

func (e *Engine) handlePlaceCar(a Action) error {
	c := e.car(a.CarID)
	if c == nil {
		return fmt.Errorf("未知轿厢 %q", a.CarID)
	}
	if a.Floor < 1 || a.Floor > e.Floors {
		return fmt.Errorf("楼层 %d 超出 1..%d", a.Floor, e.Floors)
	}
	c.Floor = a.Floor
	c.Dir = ""
	c.Door = DoorClosed
	c.Mode = ModeParked
	c.StopFloor = 0
	c.ServeDir = ""
	c.ServiceDone = false
	c.Committed = nil
	c.FrozenCommitted = nil
	c.Faulted = false
	c.Rescue = nil
	c.idleAnnounced = false
	e.addLog("system", c.ID, "场景布置：轿厢 %s 被放置到 %d 层（门关、待机）。", c.ID, a.Floor)
	return nil
}

func (e *Engine) handleHallCall(a Action) error {
	if a.Floor < 1 || a.Floor > e.Floors {
		return fmt.Errorf("厅呼楼层 %d 超出 1..%d", a.Floor, e.Floors)
	}
	if a.Dir != Up && a.Dir != Down {
		return fmt.Errorf("厅呼方向必须是 up 或 down")
	}
	id := strings.TrimSpace(a.ID)
	if id == "" {
		id = e.nextRequestID()
	} else if e.request(id) != nil {
		return fmt.Errorf("厅呼 ID %q 已存在", id)
	}
	r := &HallRequest{
		ID:         id,
		Floor:      a.Floor,
		Dir:        a.Dir,
		Status:     ReqWaiting,
		CreatedSeq: e.Seq,
		History:    []OwnershipEvent{},
	}
	e.Requests = append(e.Requests, r)
	e.reqByID[id] = r
	e.addLog("dispatch", "", "收到厅呼 %s：%d 层%s。开始群控分配（承诺停站 + 方向集选）。", id, a.Floor, a.Dir.Label())
	e.dispatchAll()
	return nil
}

func (e *Engine) nextRequestID() string {
	for {
		e.reqCounter++
		id := fmt.Sprintf("H%d", e.reqCounter)
		if e.reqByID[id] == nil {
			return id
		}
	}
}

func (e *Engine) nextPassengerID() string {
	for {
		e.paxCounter++
		id := fmt.Sprintf("P%d", e.paxCounter)
		if e.paxByID[id] == nil {
			return id
		}
	}
}

// newPassenger 登记一名刚登乘的乘客（目的层尚未选择，Destination=0）。
func (e *Engine) newPassenger(carID, hallRequestID string, fromFloor int) *Passenger {
	p := &Passenger{
		ID:            e.nextPassengerID(),
		CarID:         carID,
		HallRequestID: hallRequestID,
		FromFloor:     fromFloor,
		Destination:   0,
		Status:        PaxOnboard,
		BoardSeq:      e.Seq,
	}
	e.Passengers = append(e.Passengers, p)
	e.paxByID[p.ID] = p
	return p
}

func (e *Engine) handleCancelHall(a Action) error {
	r := e.request(a.RequestID)
	if r == nil {
		return fmt.Errorf("未知厅呼 %q", a.RequestID)
	}
	if r.Status != ReqWaiting {
		return fmt.Errorf("厅呼 %s 当前状态为 %s：仅尚未登乘的等待者可以撤销；已登乘请求关联的轿内目的层不会被删除", r.ID, r.Status)
	}
	r.Status = ReqCancelled
	r.CancelSeq = e.Seq
	owner := r.OwnerCar
	if owner != "" {
		r.History = append(r.History, OwnershipEvent{Seq: e.Seq, CarID: owner, Action: "released", Reason: "学生撤销厅呼，乘客尚未登乘"})
		r.OwnerCar = ""
		if c := e.car(owner); c != nil && !c.Faulted {
			e.revokeHallStop(c, r)
		}
	}
	e.addLog("cancel", "", "撤销厅呼 %s（%d 层%s）：只撤掉尚未登乘的等待者；各轿内已选目的层原样保留。", r.ID, r.Floor, r.Dir.Label())
	return nil
}

// revokeHallStop 处理取消对承诺序列的影响：
// 距停站 >1 层（尚未临近）时移除该厅呼来源；已临近/已到达则承诺锁定，停站保留。
func (e *Engine) revokeHallStop(c *Car, r *HallRequest) {
	for i := range c.Committed {
		s := &c.Committed[i]
		has := false
		kept := s.Sources[:0]
		for _, src := range s.Sources {
			if src.Kind == "hall" && src.Ref == r.ID {
				has = true
				continue
			}
			kept = append(kept, src)
		}
		if !has {
			continue
		}
		s.Sources = kept
		locked := e.stopLocked(c, *s)
		if locked {
			s.Locked = true
			s.Retained = len(s.Sources) == 0
			s.Note = "临近停站取消：承诺已锁定，仍执行本停站"
			e.addLog("commit", c.ID, "厅呼 %s 对应的 %d 层承诺停站已临近（当前 %d 层、运行方向 %s），承诺锁定：请求撤销但停站不撤回，轿厢仍将开门服务。", r.ID, s.Floor, c.Floor, c.Dir.Label())
		} else {
			e.addLog("commit", c.ID, "厅呼 %s 撤销：%d 层承诺停站距当前 %d 层尚远，从 %s 的承诺序列移除（其余承诺不变）。", r.ID, s.Floor, c.Floor, c.ID)
			if len(s.Sources) == 0 {
				c.Committed = append(c.Committed[:i], c.Committed[i+1:]...)
			}
		}
		return
	}
}

func (e *Engine) handleSelectDestination(a Action) error {
	c := e.car(a.CarID)
	if c == nil {
		return fmt.Errorf("未知轿厢 %q", a.CarID)
	}
	if c.Faulted {
		return fmt.Errorf("轿厢 %s 已故障并处于待救援状态，不能再选层；乘客走救援流程", c.ID)
	}
	if a.Floor < 1 || a.Floor > e.Floors {
		return fmt.Errorf("目的层 %d 超出 1..%d", a.Floor, e.Floors)
	}
	var pax *Passenger
	if a.PassengerID != "" {
		pax = e.passenger(a.PassengerID)
		if pax == nil || pax.CarID != c.ID {
			return fmt.Errorf("轿厢 %s 上没有乘客 %q", c.ID, a.PassengerID)
		}
	} else {
		for _, p := range e.Passengers {
			if p.CarID == c.ID && p.Status == PaxOnboard && p.Destination == 0 {
				pax = p
				break
			}
		}
	}
	if pax == nil {
		return fmt.Errorf("轿厢 %s 上没有待选择目的层的乘客", c.ID)
	}
	if pax.Status != PaxOnboard {
		return fmt.Errorf("乘客 %s 状态为 %s，不能选层", pax.ID, pax.Status)
	}
	if a.Floor == pax.FromFloor {
		return fmt.Errorf("目的层不能与登乘层 %d 相同", a.Floor)
	}
	pax.Destination = a.Floor
	e.addLog("serve", c.ID, "乘客 %s（自 %d 层登乘）在轿内选层盘选择目的层 %d：轿内目的层呼叫已登记。", pax.ID, pax.FromFloor, a.Floor)
	e.reconcileCar(c)
	e.refreshAllLocks()
	return nil
}

func (e *Engine) handleFaultCar(a Action) error {
	c := e.car(a.CarID)
	if c == nil {
		return fmt.Errorf("未知轿厢 %q", a.CarID)
	}
	if c.Faulted {
		return fmt.Errorf("轿厢 %s 已经处于故障状态", c.ID)
	}
	c.Faulted = true
	c.FrozenCommitted = cloneStops(c.Committed)
	c.Committed = nil
	c.Rescue = &RescueState{Active: true, Stage: "pending"}

	rescueCount := 0
	for _, p := range e.Passengers {
		if p.CarID == c.ID && p.Status == PaxOnboard {
			p.Status = PaxRescuePending
			p.RescueSeq = e.Seq
			rescueCount++
		}
	}
	e.addLog("fault", c.ID, "⚠ 轿厢 %s 故障停机！其承诺停站序列冻结为事故记录（%s），不再驱动运行。", c.ID, formatStopFloors(c.FrozenCommitted))
	if rescueCount > 0 {
		e.addLog("fault", c.ID, "轿厢 %s 内 %d 名乘客进入明确的“待救援（rescue_pending）”状态；他们的目的层选择保留，不会被直接挪到另一台轿厢。", c.ID, rescueCount)
	} else {
		e.addLog("fault", c.ID, "轿厢 %s 内无乘客。", c.ID)
	}

	released := 0
	for _, r := range e.Requests {
		if r.OwnerCar == c.ID && r.Status == ReqWaiting {
			r.OwnerCar = ""
			r.History = append(r.History, OwnershipEvent{Seq: e.Seq, CarID: c.ID, Action: "released", Reason: "轿厢故障，未登乘请求撤派"})
			released++
		}
	}
	if released > 0 {
		e.addLog("dispatch", "", "故障撤派：%d 个尚未登乘的厅呼从 %s 释放，重新进入群控分配。", released, c.ID)
	}
	e.dispatchAll()
	e.refreshAllLocks()
	return nil
}

func (e *Engine) handleRescueBegin(a Action) error {
	c := e.car(a.CarID)
	if c == nil {
		return fmt.Errorf("未知轿厢 %q", a.CarID)
	}
	if !c.Faulted || c.Rescue == nil {
		return fmt.Errorf("轿厢 %s 没有进行中的救援", c.ID)
	}
	if c.Rescue.Stage != "pending" {
		return fmt.Errorf("轿厢 %s 救援阶段为 %s，不能重复启动", c.ID, c.Rescue.Stage)
	}
	c.Rescue.Stage = "responding"
	c.Rescue.BeginSeq = e.Seq
	e.addLog("rescue", c.ID, "救援流程启动：维保人员响应 %s 的待救援事件（独立救援作业，与另一台轿厢的群控服务分开）。", c.ID)
	return nil
}

// ---------------- 单步状态机 ----------------

func (e *Engine) advanceCar(c *Car) {
	if c.Faulted {
		e.advanceRescue(c)
		return
	}
	switch c.Mode {
	case ModeMoving:
		e.moveOneFloor(c)
	case ModeStopped:
		c.Door = DoorOpen
		c.Mode = ModeOpen
		c.ServiceDone = false
		e.addLog("door", c.ID, "轿厢 %s 在 %d 层开门（本停站服务方向：%s）。", c.ID, c.StopFloor, c.ServeDir.Label())
	case ModeOpen:
		if !c.ServiceDone {
			e.serveStop(c)
		} else if e.hasPendingDestination(c) {
			e.addLog("wait", c.ID, "门保持开启：仍有乘客未选择目的层，请在轿厢 %s 的选层盘上点击目标楼层。", c.ID)
		} else {
			e.closeDoor(c)
		}
	case ModeParked:
		e.advanceParked(c)
	}
}

func (e *Engine) advanceParked(c *Car) {
	if len(c.Committed) == 0 {
		e.startNextLeg(c)
		if len(c.Committed) == 0 {
			c.Dir = ""
			if !c.idleAnnounced {
				c.idleAnnounced = true
				e.addLog("idle", c.ID, "轿厢 %s 无待服务请求，在 %d 层门关待机。", c.ID, c.Floor)
			}
			return
		}
	}
	c.idleAnnounced = false
	s := c.Committed[0]
	if s.Floor == c.Floor {
		c.Mode = ModeStopped
		c.StopFloor = c.Floor
		c.ServeDir = s.Dir
		e.addLog("commit", c.ID, "轿厢 %s 已在承诺停站 %d 层（%s），下一步开门。", c.ID, c.Floor, s.Dir.Label())
		return
	}
	if c.Dir != s.Dir {
		c.Dir = s.Dir
	}
	c.Mode = ModeMoving
	e.moveOneFloor(c)
}

func (e *Engine) moveOneFloor(c *Car) {
	old := c.Floor
	nf := c.Floor + c.Dir.Sign()
	if nf < 1 || nf > e.Floors {
		// 安全兜底：理论上承诺序列不会把车带出楼层范围。
		c.Mode = ModeParked
		e.addLog("warn", c.ID, "轿厢 %s 试图移出楼层范围，已停机等待重新规划。", c.ID)
		return
	}
	c.Floor = nf
	c.Moves++
	e.addLog("move", c.ID, "轿厢 %s 逐层移动：%d 层 → %d 层（%s，一个逻辑步一格）。", c.ID, old, nf, c.Dir.Label())
	if s := e.findStop(c, nf); s != nil {
		c.Mode = ModeStopped
		c.StopFloor = nf
		c.ServeDir = s.Dir
		e.addLog("commit", c.ID, "轿厢 %s 到达承诺停站 %d 层（%s，来源 %s），下一步开门。", c.ID, nf, s.Dir.Label(), formatSources(s.Sources))
	} else {
		c.Mode = ModeMoving
	}
}

func (e *Engine) findStop(c *Car, floor int) *Stop {
	for i := range c.Committed {
		if c.Committed[i].Floor == floor {
			return &c.Committed[i]
		}
	}
	return nil
}

func (e *Engine) serveStop(c *Car) {
	c.ServiceDone = true
	f := c.StopFloor
	d := c.ServeDir
	c.StopsServed++

	var alighted []string
	for _, p := range e.Passengers {
		if p.CarID == c.ID && p.Status == PaxOnboard && p.Destination == f {
			p.Status = PaxAlighted
			p.AlightSeq = e.Seq
			alighted = append(alighted, fmt.Sprintf("%s（目的 %d 层）", p.ID, f))
			if r := e.request(p.HallRequestID); r != nil && r.Status == ReqBoarded {
				r.Status = ReqServed
			}
		}
	}
	if len(alighted) > 0 {
		e.addLog("serve", c.ID, "%d 层下客：%s。", f, strings.Join(alighted, "、"))
	}

	var boarded []string
	for _, r := range e.Requests {
		if r.Status == ReqWaiting && r.OwnerCar == c.ID && r.Floor == f && r.Dir == d {
			pax := e.newPassenger(c.ID, r.ID, f)
			r.Status = ReqBoarded
			r.PassengerID = pax.ID
			boarded = append(boarded, fmt.Sprintf("%s（%d 层%s呼）", r.ID, f, d.Label()))
			e.addLog("serve", c.ID, "乘客 %s 由厅呼 %s 登乘轿厢 %s（登乘层 %d），等待选择目的层。", pax.ID, r.ID, c.ID, f)
		}
	}
	if len(boarded) > 0 {
		e.addLog("serve", c.ID, "%d 层登乘完成：%s。请在轿厢 %s 选层盘选择目的层（选择后才会关门）。", f, strings.Join(boarded, "、"), c.ID)
	}

	var opposite []string
	for _, r := range e.Requests {
		if r.Status == ReqWaiting && r.OwnerCar == c.ID && r.Floor == f && r.Dir != d {
			opposite = append(opposite, fmt.Sprintf("%s（%s）", r.ID, r.Dir.Label()))
		}
	}
	if len(opposite) > 0 {
		e.addLog("serve", c.ID, "同层反向厅呼 %s 与本次 %s 服务方向不符，继续保留等待，直到有对应方向的停站服务才消除。", strings.Join(opposite, "、"), d.Label())
	}
	if len(alighted) == 0 && len(boarded) == 0 && len(opposite) == 0 {
		e.addLog("serve", c.ID, "轿厢 %s 在 %d 层完成停站作业：无匹配方向的登/下客（承诺停站仍被执行）。", c.ID, f)
	}
}

func (e *Engine) closeDoor(c *Car) {
	e.addLog("door", c.ID, "轿厢 %s 关门：%d 层停站服务结束，门关闭后按承诺序列继续运行。", c.ID, c.StopFloor)
	c.Door = DoorClosed
	c.Committed = removeStopsAtFloor(c.Committed, c.StopFloor)
	c.Mode = ModeParked
	c.StopFloor = 0
	c.ServeDir = ""
	c.ServiceDone = false
	e.refreshLocks(c)
}

func (e *Engine) hasPendingDestination(c *Car) bool {
	for _, p := range e.Passengers {
		if p.CarID == c.ID && p.Status == PaxOnboard && p.Destination == 0 {
			return true
		}
	}
	return false
}

// ---------------- 救援流程 ----------------

func (e *Engine) advanceRescue(c *Car) {
	if c.Rescue == nil {
		return
	}
	switch c.Rescue.Stage {
	case "pending":
		// 等待显式 rescue_begin：救援是独立流程，不会自动并入另一台轿厢。
	case "responding":
		c.Rescue.Stage = "opening"
		e.addLog("rescue", c.ID, "救援推进①：维保人员响应，将故障轿厢 %s 就近平层到 %d 层并准备应急开门。", c.ID, c.Floor)
	case "opening":
		c.Rescue.Stage = "evacuating"
		c.Door = DoorOpen
		e.addLog("rescue", c.ID, "救援推进②：轿厢 %s 在 %d 层应急开门，开始疏散轿内待救援乘客。", c.ID, c.Floor)
	case "evacuating":
		c.Rescue.Stage = "done"
		c.Rescue.DoneSeq = e.Seq
		var names []string
		for _, p := range e.Passengers {
			if p.CarID == c.ID && p.Status == PaxRescuePending {
				p.Status = PaxRescued
				names = append(names, fmt.Sprintf("%s（原选目的层 %d）", p.ID, p.Destination))
				if r := e.request(p.HallRequestID); r != nil && r.Status == ReqBoarded {
					r.Status = ReqRescued
				}
			}
		}
		e.addLog("rescue", c.ID, "救援推进③：%d 名乘客已从轿厢 %s 疏散至 %d 层（状态 rescued）：%s。其目的层仅作救援记录，未转移到另一台轿厢。", len(names), c.ID, c.Floor, strings.Join(names, "、"))
	case "done":
		// 救援结束，故障轿厢保持停用。
	}
}

// ---------------- 承诺序列维护 ----------------

// reconcileCar 在请求/选层变化后让轿厢规划或向当前腿插入新工作项。
func (e *Engine) reconcileCar(c *Car) {
	if c.Faulted {
		return
	}
	activeLeg := len(c.Committed) > 0 || c.Mode != ModeParked
	if activeLeg {
		e.insertIntoCurrentLeg(c)
		return
	}
	e.startNextLeg(c)
}

// insertIntoCurrentLeg 只把与当前腿同方向且位于前方射线的工作项插入承诺序列；
// 其余请求留待后续腿，绝不改变 c.Dir 或重排已有承诺。
func (e *Engine) insertIntoCurrentLeg(c *Car) {
	if c.Dir == "" {
		// 有承诺停站但方向未设置的兜底。
		if len(c.Committed) > 0 {
			c.Dir = c.Committed[0].Dir
		}
	}
	if c.Dir == "" {
		e.startNextLeg(c)
		return
	}
	changed := false
	for _, r := range e.Requests {
		if r.Status != ReqWaiting || r.OwnerCar != c.ID || r.Dir != c.Dir {
			continue
		}
		if !rayContains(c.Dir, c.Floor, r.Floor) {
			continue
		}
		if c.Mode == ModeOpen && c.StopFloor == r.Floor && c.ServeDir == r.Dir && c.ServiceDone {
			// 服务刚结束又来了同层同方向乘客：重新打开服务窗口。
			c.ServiceDone = false
		}
		if e.addSource(c, r.Floor, c.Dir, StopSource{Kind: "hall", Ref: r.ID}) {
			changed = true
			e.addLog("commit", c.ID, "新厅呼 %s（%d 层%s）插入轿厢 %s 当前%s承诺序列（不改变方向、不移动既有承诺）。", r.ID, r.Floor, r.Dir.Label(), c.ID, c.Dir.Label())
		}
	}
	for _, p := range e.Passengers {
		if p.CarID != c.ID || p.Status != PaxOnboard || p.Destination == 0 {
			continue
		}
		if !rayContains(c.Dir, c.Floor, p.Destination) {
			continue
		}
		if e.addSource(c, p.Destination, c.Dir, StopSource{Kind: "inside", Ref: p.ID}) {
			changed = true
			e.addLog("commit", c.ID, "轿内乘客 %s 的目的层 %d 插入轿厢 %s 当前%s承诺序列。", p.ID, p.Destination, c.ID, c.Dir.Label())
		}
	}
	if changed {
		sortStops(c.Committed, c.Dir)
		e.refreshLocks(c)
	}
}

// startNextLeg 在当前腿结束（无承诺停站）时，按“最近可服务方向扫描”规划下一腿。
// 扫描会包含射线内所有待服务楼层；停站方向统一取本腿方向，
// 因此方向不符的同层厅呼会在本次开门时被过滤，留到反向腿服务。
func (e *Engine) startNextLeg(c *Car) {
	type item struct {
		floor int
		src   StopSource
	}
	var halls []*HallRequest
	var paxs []*Passenger
	for _, r := range e.Requests {
		if r.Status == ReqWaiting && r.OwnerCar == c.ID {
			halls = append(halls, r)
		}
	}
	for _, p := range e.Passengers {
		if p.CarID == c.ID && p.Status == PaxOnboard && p.Destination > 0 {
			paxs = append(paxs, p)
		}
	}
	if len(halls) == 0 && len(paxs) == 0 {
		c.Dir = ""
		c.Committed = nil
		return
	}

	type candidate struct {
		dir     Dir
		stops   []Stop
		nearest int
	}
	var cands []candidate
	for _, d := range []Dir{Up, Down} {
		byFloor := map[int][]StopSource{}
		for _, r := range halls {
			if rayContains(d, c.Floor, r.Floor) {
				byFloor[r.Floor] = append(byFloor[r.Floor], StopSource{Kind: "hall", Ref: r.ID})
			}
		}
		for _, p := range paxs {
			if rayContains(d, c.Floor, p.Destination) {
				byFloor[p.Destination] = append(byFloor[p.Destination], StopSource{Kind: "inside", Ref: p.ID})
			}
		}
		if len(byFloor) == 0 {
			continue
		}
		floors := make([]int, 0, len(byFloor))
		for f := range byFloor {
			floors = append(floors, f)
		}
		sort.Ints(floors)
		if d == Down {
			sort.Sort(sort.Reverse(sort.IntSlice(floors)))
		}
		stops := make([]Stop, 0, len(floors))
		for _, f := range floors {
			stops = append(stops, Stop{Floor: f, Dir: d, Sources: byFloor[f]})
		}
		cands = append(cands, candidate{dir: d, stops: stops, nearest: absInt(floors[0] - c.Floor)})
	}
	if len(cands) == 0 {
		// 理论兜底：所有工作项都不在任一射线（不应发生），按最近楼层转场。
		c.Dir = Up
		c.Committed = []Stop{{Floor: c.Floor + 1, Dir: Up}}
		return
	}
	sort.SliceStable(cands, func(i, j int) bool {
		if cands[i].nearest != cands[j].nearest {
			return cands[i].nearest < cands[j].nearest
		}
		return cands[i].dir == Up // 同距离时上行优先（确定性 tie-break）
	})
	best := cands[0]
	c.Dir = best.dir
	c.Committed = best.stops
	e.addLog("commit", c.ID, "轿厢 %s 规划新运行腿：方向 %s，承诺停站 %s（按运行顺序）。", c.ID, best.dir.Label(), formatStops(c.Committed))
}

func (e *Engine) addSource(c *Car, floor int, d Dir, src StopSource) bool {
	for i := range c.Committed {
		s := &c.Committed[i]
		if s.Floor == floor {
			for _, ex := range s.Sources {
				if ex.Kind == src.Kind && ex.Ref == src.Ref {
					return false
				}
			}
			s.Sources = append(s.Sources, src)
			return true
		}
	}
	c.Committed = append(c.Committed, Stop{Floor: floor, Dir: d, Sources: []StopSource{src}})
	return true
}

func (e *Engine) refreshAllLocks() {
	for _, c := range e.Cars {
		e.refreshLocks(c)
	}
}

func (e *Engine) refreshLocks(c *Car) {
	for i := range c.Committed {
		s := &c.Committed[i]
		s.Locked = e.stopLocked(c, *s)
	}
}

// stopLocked 判定停站是否已“临近”：沿本腿方向距当前层不超过 1 层，或已到达该层。
func (e *Engine) stopLocked(c *Car, s Stop) bool {
	if c.Faulted {
		return false
	}
	if c.Dir == Up || s.Dir == Up {
		return s.Floor-c.Floor <= 1 && s.Floor >= c.Floor
	}
	return c.Floor-s.Floor <= 1 && s.Floor <= c.Floor
}

// ---------------- 调度分配 ----------------

func (e *Engine) dispatchAll() {
	for _, r := range e.Requests {
		if r.Status != ReqWaiting || r.OwnerCar != "" {
			continue
		}
		cid, cost := e.chooseCar(r)
		if cid == "" {
			e.addLog("warn", "", "厅呼 %s（%d 层%s）暂无可用轿厢（两台均故障），请求保持等待。", r.ID, r.Floor, r.Dir.Label())
			continue
		}
		r.OwnerCar = cid
		r.History = append(r.History, OwnershipEvent{Seq: e.Seq, CarID: cid, Action: "assigned", Reason: fmt.Sprintf("估算逻辑步代价 %d", cost)})
		e.addLog("dispatch", cid, "调度归属：厅呼 %s（%d 层%s）分配给轿厢 %s（估算代价 %d 个逻辑步：逐层移动 + 停站作业 + 换向惩罚，同向直达优先）。", r.ID, r.Floor, r.Dir.Label(), cid, cost)
		e.reconcileCar(e.car(cid))
	}
}

// chooseCar 在健康轿厢中选择估算代价最小者；同代价按 A、B 固定顺序。
func (e *Engine) chooseCar(r *HallRequest) (string, int) {
	bestID, bestCost := "", 1<<30
	for _, c := range e.Cars {
		if c.Faulted {
			continue
		}
		cost := e.estimateCost(c, r)
		if cost < bestCost {
			bestCost, bestID = cost, c.ID
		}
	}
	return bestID, bestCost
}

// ---------------- 小工具 ----------------

func rayContains(d Dir, p, f int) bool {
	if d == Up {
		return f >= p
	}
	return f <= p
}

func absInt(x int) int {
	if x < 0 {
		return -x
	}
	return x
}

func sortStops(stops []Stop, d Dir) {
	sort.SliceStable(stops, func(i, j int) bool {
		if d == Down {
			return stops[i].Floor > stops[j].Floor
		}
		return stops[i].Floor < stops[j].Floor
	})
}

func removeStopsAtFloor(stops []Stop, floor int) []Stop {
	out := stops[:0]
	for _, s := range stops {
		if s.Floor != floor {
			out = append(out, s)
		}
	}
	return out
}

func cloneStops(in []Stop) []Stop {
	if in == nil {
		return nil
	}
	out := make([]Stop, len(in))
	copy(out, in)
	for i := range out {
		out[i].Sources = append([]StopSource(nil), in[i].Sources...)
	}
	return out
}

func formatStops(stops []Stop) string {
	if len(stops) == 0 {
		return "[]"
	}
	parts := make([]string, 0, len(stops))
	for _, s := range stops {
		parts = append(parts, fmt.Sprintf("%d%s", s.Floor, s.Dir.Label()))
	}
	return "[" + strings.Join(parts, " → ") + "]"
}

func formatStopFloors(stops []Stop) string {
	if len(stops) == 0 {
		return "[]"
	}
	parts := make([]string, 0, len(stops))
	for _, s := range stops {
		parts = append(parts, fmt.Sprintf("%d", s.Floor))
	}
	return "[" + strings.Join(parts, ",") + "]"
}

func formatSources(srcs []StopSource) string {
	if len(srcs) == 0 {
		return "无"
	}
	parts := make([]string, 0, len(srcs))
	for _, s := range srcs {
		parts = append(parts, s.Kind+":"+s.Ref)
	}
	return strings.Join(parts, ",")
}
