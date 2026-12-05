// Package sim 实现无人机课程的纯软件状态演练内核。
//
// 所有时间都是可被测试与回放精确复现的“逻辑时间”：Engine.Step 推进固定
// 步长，不读取墙上时钟，不连接任何真实飞控，也不输出实飞参数。坐标系为
// 虚拟教学坐标（单位：米，仅用于课堂刻度）。
package sim

import (
	"fmt"
	"math"
)

// Mode 是操纵权/飞行模式的顶层分层。
type Mode string

const (
	// ModeManual 学生手动操纵（链路正常且学生持有操纵权）。
	ModeManual Mode = "manual"
	// ModeAltHold 定高：水平仍由学生操纵，高度保持。
	ModeAltHold Mode = "alt-hold"
	// ModeReturnHome 返航程序：失联自动触发或学生主动请求，执行三阶段。
	ModeReturnHome Mode = "return-home"
	// ModeLowDescent 低电量强制下降，课堂规则中优先级高于普通返航。
	ModeLowDescent Mode = "low-descent"
)

// Phase 是返航序列内部的阶段（含围栏冲突等待）。
type Phase string

const (
	PhaseNone      Phase = "none"       // 不在返航序列中
	PhaseClimb     Phase = "climb"      // 阶段一：爬升
	PhaseReturn    Phase = "return"     // 阶段二：回程
	PhaseWaitFence Phase = "wait-fence" // 围栏冲突：可解释的等待
	PhaseDescend   Phase = "descend"    // 阶段三：下降
	PhaseDone      Phase = "done"       // 返航/下降完成
)

// Link 是通信链路状态。链路恢复只影响通信，不直接改变操纵权。
type Link string

const (
	LinkOK   Link = "ok"
	LinkLost Link = "lost"
)

// Status 是演练台自身的运行状态（暂停一致性的唯一裁决点）。
type Status string

const (
	StatusReady   Status = "ready" // 已配置未开钟
	StatusRunning Status = "running"
	StatusPaused  Status = "paused" // 教员暂停：逻辑时间、电量、运动一并冻结
	StatusLanded  Status = "landed" // 已着陆，本次演练终止
)

// Point2 是二维地图上的虚拟坐标（米）：X 向东，Y 向北。
type Point2 struct {
	X float64 `json:"x"`
	Y float64 `json:"y"`
}

// Pose 是无人机三维虚拟位姿。
type Pose struct {
	X   float64 `json:"x"`
	Y   float64 `json:"y"`
	Alt float64 `json:"alt"` // 离地高度（虚拟米）
}

// Vec3 是学生手动输入的归一化向量，分量范围 [-1,1]。
type Vec3 struct {
	X float64 `json:"x"` // 东向
	Y float64 `json:"y"` // 北向
	Z float64 `json:"z"` // 上升为正
}

// Fence 是带顶部高度的矩形虚拟围栏（矩形禁飞体）。
// 课堂冲突规则：返航航线穿过围栏水平投影且返航高度 < Top 时禁止穿越。
type Fence struct {
	X0  float64 `json:"x0"`
	Y0  float64 `json:"y0"`
	X1  float64 `json:"x1"`
	Y1  float64 `json:"y1"`
	Top float64 `json:"top"` // 围栏顶部高度（虚拟米）
}

// Normalize 把对角点归一化为 min/max，并校验非退化。
func (f Fence) Normalize() Fence {
	f.X0, f.X1 = math.Min(f.X0, f.X1), math.Max(f.X0, f.X1)
	f.Y0, f.Y1 = math.Min(f.Y0, f.Y1), math.Max(f.Y0, f.Y1)
	if f.Top < 0 {
		f.Top = 0
	}
	return f
}

func (f Fence) contains(p Point2) bool {
	return p.X >= f.X0 && p.X <= f.X1 && p.Y >= f.Y0 && p.Y <= f.Y1
}

// Config 是教员设置的演练参数。所有速度/速率都是教学虚拟刻度，
// 不是真实飞行器参数。
type Config struct {
	Home           Point2  `json:"home"`        // 起降点（返航目标）
	Fence          Fence   `json:"fence"`       // 虚拟围栏
	CruiseAlt      float64 `json:"cruiseAlt"`   // 飞行高度 / 返航目标高度（虚拟米）
	Battery        float64 `json:"battery"`     // 初始电量（%）
	LowBattery     float64 `json:"lowBattery"`  // 低电量强制下降阈值（%）
	DrainPerSec    float64 `json:"drainPerSec"` // 虚拟耗电速率（%/逻辑秒）
	StartPose      Pose    `json:"startPose"`   // 剧本可选的起始位姿
	StartMode      Mode    `json:"startMode"`   // 起始模式
	ManualSpeed    float64 `json:"manualSpeed"` // 手动水平速度（虚拟米/秒）
	ManualVertSpd  float64 `json:"manualVertSpeed"`
	ReturnSpeed    float64 `json:"returnSpeed"`    // 返航回程速度
	ClimbRate      float64 `json:"climbRate"`      // 爬升速率
	DescendRate    float64 `json:"descendRate"`    // 下降速率
	FenceClearance float64 `json:"fenceClearance"` // 围栏前安全停距（虚拟米）
	MaxAlt         float64 `json:"maxAlt"`         // 手动高度上限
	Bounds         Rect    `json:"bounds"`         // 地图活动边界
}

// Rect 是二维活动范围。
type Rect struct {
	XMin float64 `json:"xMin"`
	YMin float64 `json:"yMin"`
	XMax float64 `json:"xMax"`
	YMax float64 `json:"yMax"`
}

// DefaultConfig 返回课堂约定的默认参数（示例值为公开开发约定的延伸）。
func DefaultConfig() Config {
	return Config{
		Home:           Point2{X: 0, Y: 0},
		Fence:          Fence{X0: -55, Y0: -40, X1: -35, Y1: 40, Top: 60},
		CruiseAlt:      30,
		Battery:        80,
		LowBattery:     20,
		DrainPerSec:    0.05,
		StartPose:      Pose{X: 0, Y: 0, Alt: 0},
		StartMode:      ModeManual,
		ManualSpeed:    6,
		ManualVertSpd:  2.5,
		ReturnSpeed:    8,
		ClimbRate:      3,
		DescendRate:    2.5,
		FenceClearance: 1,
		MaxAlt:         120,
		Bounds:         Rect{XMin: -200, YMin: -120, XMax: 200, YMax: 120},
	}
}

// Validate 校验并补齐默认值，返回可直接用于引擎的配置。
func (c Config) Validate() (Config, error) {
	d := DefaultConfig()
	if c.CruiseAlt == 0 {
		c.CruiseAlt = d.CruiseAlt
	}
	if c.LowBattery == 0 {
		c.LowBattery = d.LowBattery
	}
	if c.DrainPerSec < 0 {
		return c, fmt.Errorf("耗电速率不能为负")
	}
	if c.DrainPerSec == 0 {
		c.DrainPerSec = d.DrainPerSec
	}
	c.Fence = c.Fence.Normalize()
	if c.CruiseAlt <= 0 || c.CruiseAlt > 500 {
		return c, fmt.Errorf("飞行高度需在 (0,500] 虚拟米之间，收到 %v", c.CruiseAlt)
	}
	if c.Battery < 0 || c.Battery > 100 {
		return c, fmt.Errorf("初始电量需在 [0,100] 之间，收到 %v", c.Battery)
	}
	if c.LowBattery < 0 || c.LowBattery > 100 {
		return c, fmt.Errorf("低电量阈值需在 [0,100] 之间，收到 %v", c.LowBattery)
	}
	if c.LowBattery >= c.Battery && c.Battery > 0 {
		// 允许“开局即低电量”的剧本，但给出明确约束不做拦截。
	}
	if c.ManualSpeed <= 0 {
		c.ManualSpeed = d.ManualSpeed
	}
	if c.ManualVertSpd <= 0 {
		c.ManualVertSpd = d.ManualVertSpd
	}
	if c.ReturnSpeed <= 0 {
		c.ReturnSpeed = d.ReturnSpeed
	}
	if c.ClimbRate <= 0 {
		c.ClimbRate = d.ClimbRate
	}
	if c.DescendRate <= 0 {
		c.DescendRate = d.DescendRate
	}
	if c.FenceClearance < 0 {
		c.FenceClearance = 0
	}
	if c.MaxAlt <= 0 {
		c.MaxAlt = d.MaxAlt
	}
	if c.Bounds == (Rect{}) {
		c.Bounds = d.Bounds
	}
	if c.StartMode == "" {
		c.StartMode = d.StartMode
	}
	switch c.StartMode {
	case ModeManual, ModeAltHold, ModeReturnHome, ModeLowDescent:
	default:
		return c, fmt.Errorf("未知起始模式 %q", c.StartMode)
	}
	if math.IsNaN(c.Home.X) || math.IsNaN(c.Home.Y) ||
		math.IsNaN(c.StartPose.X) || math.IsNaN(c.StartPose.Y) || math.IsNaN(c.StartPose.Alt) {
		return c, fmt.Errorf("坐标不能为 NaN")
	}
	if c.StartPose.Alt < 0 || c.StartPose.Alt > c.MaxAlt {
		return c, fmt.Errorf("起始高度需在 [0,%v] 之间", c.MaxAlt)
	}
	return c, nil
}

// Event 是一条状态改变记录。Replay 依赖它还原“每次状态改变的原因”。
type Event struct {
	Seq       int64     `json:"seq"`
	T         float64   `json:"t"` // 发生时的逻辑时间（秒）
	Kind      string    `json:"kind"`
	Title     string    `json:"title"`
	Reason    string    `json:"reason"`
	ModeFrom  Mode      `json:"modeFrom,omitempty"`
	ModeTo    Mode      `json:"modeTo,omitempty"`
	PhaseFrom Phase     `json:"phaseFrom,omitempty"`
	PhaseTo   Phase     `json:"phaseTo,omitempty"`
	LinkFrom  Link      `json:"linkFrom,omitempty"`
	LinkTo    Link      `json:"linkTo,omitempty"`
	Wait      *WaitInfo `json:"wait,omitempty"`
}

// WaitInfo 记录围栏等待的可解释数据。
type WaitInfo struct {
	ReturnAlt float64 `json:"returnAlt"`
	FenceTop  float64 `json:"fenceTop"`
	Fence     Fence   `json:"fence"`
	At        Point2  `json:"at"`
	Home      Point2  `json:"home"`
}

// Frame 是一个逻辑步结束后的紧凑快照，供回放逐帧重建地图与高度尺。
type Frame struct {
	T       float64 `json:"t"`
	X       float64 `json:"x"`
	Y       float64 `json:"y"`
	Alt     float64 `json:"alt"`
	Battery float64 `json:"battery"`
	Mode    Mode    `json:"mode"`
	Phase   Phase   `json:"phase"`
	Status  Status  `json:"status"`
	Heading float64 `json:"heading"`
	Link    Link    `json:"link"`
}

// State 是对外的只读快照。
type State struct {
	T           float64   `json:"t"`
	Status      Status    `json:"status"`
	Mode        Mode      `json:"mode"`
	Phase       Phase     `json:"phase"`
	Link        Link      `json:"link"`
	Takeover    bool      `json:"takeover"`
	Battery     float64   `json:"battery"`
	LowBattery  float64   `json:"lowBattery"`
	Pose        Pose      `json:"pose"`
	Heading     float64   `json:"heading"`
	Input       Vec3      `json:"input"`
	WaitReason  string    `json:"waitReason"`
	Wait        *WaitInfo `json:"wait,omitempty"`
	TimeScale   float64   `json:"timeScale"`
	Config      Config    `json:"config"`
	ScriptID    string    `json:"scriptId,omitempty"`
	ScriptTitle string    `json:"scriptTitle,omitempty"`
	Events      []Event   `json:"events"`
	FrameCount  int       `json:"frameCount"`
	LatestFrame *Frame    `json:"latestFrame,omitempty"`
}

func modeLabel(m Mode) string {
	switch m {
	case ModeManual:
		return "手动"
	case ModeAltHold:
		return "定高"
	case ModeReturnHome:
		return "返航"
	case ModeLowDescent:
		return "低电量下降"
	default:
		return string(m)
	}
}

func phaseLabel(p Phase) string {
	switch p {
	case PhaseNone:
		return "无"
	case PhaseClimb:
		return "爬升"
	case PhaseReturn:
		return "回程"
	case PhaseWaitFence:
		return "围栏等待"
	case PhaseDescend:
		return "下降"
	case PhaseDone:
		return "完成"
	default:
		return string(p)
	}
}
