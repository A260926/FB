package scenario

// The three mandatory drill scripts. All times are logical milliseconds on
// the manual clock; each step pins the exact button feedback the seat must
// receive, and Calls asserts the resulting overlap windows.

// 脚本一：同时抢话 —— 同一逻辑时刻的普通请求按席位编号裁决，
// 尾音窗口内的后续普通呼叫判忙。
func contention() Script {
	return Script{
		Name:   "contention",
		Title:  "同时抢话（同刻按席位裁决 + 尾音忙）",
		TailMs: 200,
		Steps: []Step{
			{At: 0, Kind: "press", Station: 2, WantOutcome: "granted", Note: "二席先占频道"},
			{At: 50, Kind: "press", Station: 3, WantOutcome: "busy-tx", Note: "占用期间普通呼叫判忙"},
			{At: 80, Kind: "release", Station: 2, WantOutcome: "released", Note: "松开，尾音 [80,280)"},
			// 同一逻辑时刻三席、四席同时抢：低编号三席先裁决，但仍处尾音。
			{At: 100, Kind: "press", Station: 4, WantOutcome: "busy-tail", Note: "同刻抢话，尾音忙"},
			{At: 100, Kind: "press", Station: 3, WantOutcome: "busy-tail", Note: "同刻抢话，低编号先裁决，仍忙"},
			{At: 279, Kind: "press", Station: 3, WantOutcome: "busy-tail", Note: "尾音最后一毫秒仍忙"},
			{At: 280, Kind: "press", Station: 3, WantOutcome: "granted", Note: "尾音结束，获准发射"},
			{At: 350, Kind: "release", Station: 3, WantOutcome: "released", Note: "松开，尾音 [350,550)"},
			// 同刻两个空闲请求：频道已空闲，按席位编号，三席获胜。
			{At: 550, Kind: "press", Station: 4, WantOutcome: "busy-tx", Note: "同刻抢话输给低编号"},
			{At: 550, Kind: "press", Station: 3, WantOutcome: "granted", Note: "同刻低编号三席获胜"},
			{At: 600, Kind: "release", Station: 3, WantOutcome: "released"},
		},
		Calls: []IntervalExpectation{
			{Station: 2, Kind: "normal", Start: 0, End: 80, TailEnd: 280, Reason: "release"},
			{Station: 3, Kind: "normal", Start: 280, End: 350, TailEnd: 550, Reason: "release"},
			{Station: 3, Kind: "normal", Start: 550, End: 600, TailEnd: 800, Reason: "release"},
		},
	}
}

// 脚本二：紧急插入 —— 紧急呼叫中止普通发射，被中止者必须重新按下；
// 紧急之间不可互相中止；紧急方同样走尾音。
func emergency() Script {
	return Script{
		Name:   "emergency",
		Title:  "紧急插入（中止普通发射 + 重新按下恢复）",
		TailMs: 200,
		Steps: []Step{
			{At: 0, Kind: "press", Station: 1, WantOutcome: "granted", Note: "一席普通发射"},
			{At: 100, Kind: "press", Station: 2, WantOutcome: "busy-tx", Note: "普通抢话失败"},
			{At: 150, Kind: "emergency", Station: 2, WantOutcome: "emergency", Note: "紧急中止一席"},
			{At: 160, Kind: "emergency", Station: 3, WantOutcome: "emergency-busy", Note: "紧急不可互相中止"},
			// 被中止的一席没有重新按下，直接松开只做复位，不会恢复发射。
			{At: 180, Kind: "release", Station: 1, WantOutcome: "released", Note: "中止后松开复位"},
			{At: 200, Kind: "press", Station: 1, WantOutcome: "busy-tx", Note: "未在空闲时重按，紧急占用中仍忙"},
			{At: 300, Kind: "release", Station: 2, WantOutcome: "released", Note: "紧急方松开，进入尾音"},
			{At: 350, Kind: "press", Station: 1, WantOutcome: "busy-tail", Note: "紧急方尾音内普通呼叫忙"},
			{At: 500, Kind: "press", Station: 1, WantOutcome: "granted", Note: "重新按下，恢复普通发射"},
			{At: 600, Kind: "release", Station: 1, WantOutcome: "released"},
		},
		Calls: []IntervalExpectation{
			{Station: 1, Kind: "normal", Start: 0, End: 150, TailEnd: 150,
				Reason: "abort", AbortedBy: 2},
			{Station: 2, Kind: "emergency", Start: 150, End: 300, TailEnd: 500, Reason: "release"},
			{Station: 1, Kind: "normal", Start: 500, End: 600, TailEnd: 800, Reason: "release"},
		},
	}
}

// 脚本三：断线 —— 断线结束发射但尾音照常，频道不被永久占用；
// 旧会话事件全部作废，重连后必须重新按下。
func disconnect() Script {
	return Script{
		Name:   "disconnect",
		Title:  "断线（尾音照常 + 旧会话事件不可复活）",
		TailMs: 200,
		Steps: []Step{
			{At: 0, Kind: "press", Station: 1, WantOutcome: "granted", Note: "一席发射中"},
			{At: 100, Kind: "disconnect", Station: 1, WantOutcome: "disconnected", Note: "断线，发射结束但走尾音"},
			{At: 120, Kind: "press", Station: 1, Session: 1, WantOutcome: "stale", Note: "旧会话按下不能复活"},
			{At: 150, Kind: "emergency", Station: 1, Session: 1, WantOutcome: "stale", Note: "旧会话紧急事件同样作废"},
			{At: 200, Kind: "press", Station: 2, WantOutcome: "busy-tail", Note: "断线尾音内他人判忙"},
			{At: 300, Kind: "press", Station: 2, WantOutcome: "granted", Note: "尾音到期，频道未被永久占用"},
			{At: 320, Kind: "reconnect", Station: 1, WantOutcome: "reconnected", Note: "重连获得新会话"},
			{At: 330, Kind: "release", Station: 1, Session: 1, WantOutcome: "stale", Note: "旧会话松起仍作废"},
			{At: 340, Kind: "press", Station: 1, WantOutcome: "busy-tx", Note: "新会话有效，但频道被二席占用"},
			{At: 400, Kind: "release", Station: 2, WantOutcome: "released"},
			{At: 600, Kind: "press", Station: 1, WantOutcome: "granted", Note: "重新按下才发射"},
			{At: 650, Kind: "release", Station: 1, WantOutcome: "released"},
		},
		Calls: []IntervalExpectation{
			{Station: 1, Kind: "normal", Start: 0, End: 100, TailEnd: 300, Reason: "disconnect"},
			{Station: 2, Kind: "normal", Start: 300, End: 400, TailEnd: 600, Reason: "release"},
			{Station: 1, Kind: "normal", Start: 600, End: 650, TailEnd: 850, Reason: "release"},
		},
	}
}
