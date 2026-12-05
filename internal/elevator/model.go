// Package elevator 实现两台虚拟轿厢服务八层的群控教学演示核心。
//
// 设计要点（对应课程需求）：
//   - 每台轿厢维护一条“当前方向腿”的承诺停站序列 Committed，停站按运行方向有序排列；
//   - 新请求只能按方向规则插入当前腿，不能改变当前方向、不能让已承诺的前方停站掉头；
//   - 厅呼取消只作用于尚未登乘的等待者；已登乘乘客的轿内目的层独立保留；
//   - 同层反向厅呼只有在轿厢以对应方向开门服务时才消除；
//   - 轿厢故障后，未登乘厅呼撤派给健康轿厢；轿内乘客进入 rescue_pending 待救援状态，
//     救援是独立流程，不会把乘客直接挪到另一台轿厢；
//   - 所有推进都由显式 Action（含 step）驱动，日志与状态完全确定，可保存回放并重现同一布序。
package elevator

// Dir 表示运行/呼梯方向。
type Dir string

const (
	Up   Dir = "up"
	Down Dir = "down"
)

// Sign 返回方向对应的楼层增量符号。
func (d Dir) Sign() int {
	if d == Up {
		return 1
	}
	return -1
}

// Label 返回中文方向名。
func (d Dir) Label() string {
	if d == Up {
		return "上行"
	}
	return "下行"
}

// Opposite 返回反方向。
func (d Dir) Opposite() Dir {
	if d == Up {
		return Down
	}
	return Up
}

// RequestStatus 是厅呼请求的生命周期状态。
type RequestStatus string

const (
	// ReqWaiting 已呼梯、已分配归属但乘客尚未登乘。
	ReqWaiting RequestStatus = "waiting"
	// ReqBoarded 乘客已登乘（关联 Passenger）。
	ReqBoarded RequestStatus = "boarded"
	// ReqServed 乘客已在目的层下客，厅呼行程正常结束。
	ReqServed RequestStatus = "served"
	// ReqCancelled 学生撤销厅呼（仅允许 waiting 状态）。
	ReqCancelled RequestStatus = "cancelled"
	// ReqRescued 因轿厢故障、乘客走救援流程结束，未由群控正常送达。
	ReqRescued RequestStatus = "rescued"
)

// PassengerStatus 是轿内乘客的状态。
type PassengerStatus string

const (
	PaxOnboard       PassengerStatus = "onboard"        // 在轿内，可能尚未选择目的层
	PaxAlighted      PassengerStatus = "alighted"       // 已在目的层正常下客
	PaxRescuePending PassengerStatus = "rescue_pending" // 所在轿厢故障，等待救援
	PaxRescued       PassengerStatus = "rescued"        // 已通过救援疏散
)

// CarMode 是轿厢的显式逻辑阶段，每个 step 最多推进一个微动作。
type CarMode string

const (
	// ModeParked 门关、位于某层；下一步规划并出发或准备开门。
	ModeParked CarMode = "parked"
	// ModeMoving 门关、正在逐层移动；一个 step 移动一层。
	ModeMoving CarMode = "moving"
	// ModeStopped 已到达承诺停站、门仍关；下一步执行开门。
	ModeStopped CarMode = "stopped"
	// ModeOpen 门开；一个 step 执行上下客服务，之后等待选层或关门。
	ModeOpen CarMode = "open"
)

// DoorState 是门的状态（开门/关门本身是两个显式逻辑步）。
type DoorState string

const (
	DoorClosed DoorState = "closed"
	DoorOpen   DoorState = "open"
)

// StopSource 记录一个承诺停站由哪些请求/目的层汇聚而成。
type StopSource struct {
	Kind string `json:"kind"` // "hall"（厅呼）或 "inside"（轿内选层）
	Ref  string `json:"ref"`  // HallRequest.ID 或 Passenger.ID
}

// Stop 是轿厢当前方向腿上的一个承诺停站。
type Stop struct {
	Floor    int          `json:"floor"`
	Dir      Dir          `json:"dir"`      // 本腿运行方向（也是该停站的服务方向）
	Sources  []StopSource `json:"sources"`  // 汇聚到本层的工作项
	Locked   bool         `json:"locked"`   // 临近停站锁定：此时撤销厅呼也不移除承诺
	Retained bool         `json:"retained"` // 来源已撤销但因承诺锁定而保留的空停站
	Note     string       `json:"note,omitempty"`
}

// OwnershipEvent 记录请求归属变化，用于“每个请求的归属”追踪。
type OwnershipEvent struct {
	Seq    int    `json:"seq"`
	CarID  string `json:"car_id"`
	Action string `json:"action"` // assigned | released | reassigned
	Reason string `json:"reason"`
}

// HallRequest 是一次厅呼（一个等待者）。
type HallRequest struct {
	ID          string           `json:"id"`
	Floor       int              `json:"floor"`
	Dir         Dir              `json:"dir"`
	OwnerCar    string           `json:"owner_car"` // 当前归属轿厢；空串表示未分配
	Status      RequestStatus    `json:"status"`
	PassengerID string           `json:"passenger_id,omitempty"`
	CreatedSeq  int              `json:"created_seq"`
	CancelSeq   int              `json:"cancel_seq,omitempty"`
	History     []OwnershipEvent `json:"history"`
}

// Passenger 是登乘后的乘客；Destination==0 表示学生尚未在轿内选层。
type Passenger struct {
	ID            string          `json:"id"`
	CarID         string          `json:"car_id"`
	HallRequestID string          `json:"hall_request_id"`
	FromFloor     int             `json:"from_floor"`
	Destination   int             `json:"destination"`
	Status        PassengerStatus `json:"status"`
	BoardSeq      int             `json:"board_seq"`
	AlightSeq     int             `json:"alight_seq,omitempty"`
	RescueSeq     int             `json:"rescue_seq,omitempty"`
}

// RescueState 是故障轿厢的显式救援流程状态机。
type RescueState struct {
	Active   bool   `json:"active"`
	Stage    string `json:"stage"` // pending | responding | opening | evacuating | done
	BeginSeq int    `json:"begin_seq,omitempty"`
	DoneSeq  int    `json:"done_seq,omitempty"`
	Note     string `json:"note,omitempty"`
}

// Car 是一台虚拟轿厢。
type Car struct {
	ID              string       `json:"id"`
	Floor           int          `json:"floor"`
	Dir             Dir          `json:"dir"` // 当前方向腿方向；空串表示无活跃腿
	Door            DoorState    `json:"door"`
	Mode            CarMode      `json:"mode"`
	StopFloor       int          `json:"stop_floor,omitempty"`
	ServeDir        Dir          `json:"serve_dir,omitempty"`
	ServiceDone     bool         `json:"service_done"`
	Committed       []Stop       `json:"committed"`                  // 当前方向腿的承诺停站（有序）
	FrozenCommitted []Stop       `json:"frozen_committed,omitempty"` // 故障时冻结的旧承诺序列
	Faulted         bool         `json:"faulted"`
	Rescue          *RescueState `json:"rescue,omitempty"`
	Moves           int          `json:"moves"`
	StopsServed     int          `json:"stops_served"`

	idleAnnounced bool // 非导出：本次待机周期是否已播报过待机，避免每步刷日志
}

// LogEntry 是一条逐步解释。
type LogEntry struct {
	Idx  int    `json:"idx"`
	Seq  int    `json:"seq"`
	Kind string `json:"kind"` // system|dispatch|commit|move|door|serve|cancel|fault|rescue|warn|idle|wait
	Car  string `json:"car,omitempty"`
	Text string `json:"text"`
}

// Action 是所有改变系统的命令；step 表示推进一个显式逻辑步。
//
// 回放文件就是一串 Action（外加可选的内联检查帧），因此同一脚本在任何时候
// 都能重现完全相同的步序与解释。
type Action struct {
	Type        string `json:"type"`                   // reset|place_car|hall_call|cancel_hall|select_destination|fault_car|rescue_begin|step
	Floor       int    `json:"floor,omitempty"`        // hall_call / select_destination / place_car
	Dir         Dir    `json:"dir,omitempty"`          // hall_call
	ID          string `json:"id,omitempty"`           // 自定义厅呼 ID（脚本用）
	RequestID   string `json:"request_id,omitempty"`   // cancel_hall
	CarID       string `json:"car_id,omitempty"`       // select_destination / fault_car / rescue_begin / place_car
	PassengerID string `json:"passenger_id,omitempty"` // select_destination；为空时选该轿内最早未选层乘客
}
