package radio

import (
	"testing"
	"time"
)

func newTestEngine() (*ManualClock, *Engine) {
	c := NewManualClock(0)
	e := NewEngine(c, 200)
	e.AddStation(1, "一席")
	e.AddStation(2, "二席")
	e.AddStation(3, "三席")
	return c, e
}

func outcomeOf(out []Outcome, seat int) Outcome {
	for _, o := range out {
		if o.Station == seat {
			return o
		}
	}
	return Outcome{}
}

// fixtures/sample.json: a 按下 0、松开 100；b 在 250 按下，必须忙到 300。
func TestSampleFixtureTailSemantics(t *testing.T) {
	c, e := newTestEngine()
	e.Apply(Request{At: 0, Kind: ReqPress, Station: 1, Session: 1})
	c.Set(100)
	e.Apply(Request{At: 100, Kind: ReqRelease, Station: 1, Session: 1})
	c.Set(250)
	o := e.Apply(Request{At: 250, Kind: ReqPress, Station: 2, Session: 1})
	if o.Kind != OutBusyTail {
		t.Fatalf("b 在尾音窗口内按下, 期望 %s, 得到 %s (%s)", OutBusyTail, o.Kind, o.Detail)
	}
	snap := e.Snapshot()
	if snap.Channel.TailUntil != 300 || snap.Channel.State != "tail" {
		t.Fatalf("期望尾音至 300ms 且频道为 tail, 得到 %+v", snap.Channel)
	}
	// 300ms 尾音结束，频道恢复空闲，再次按下获准。
	c.Set(300)
	if e.Snapshot().Channel.State != "free" {
		t.Fatal("尾音到期后频道应空闲")
	}
	o = e.Apply(Request{At: 300, Kind: ReqPress, Station: 2, Session: 1})
	if o.Kind != OutGranted {
		t.Fatalf("尾音后按下应获准, 得到 %s", o.Kind)
	}
}

// 同一逻辑时刻两个普通请求，按席位编号裁决，低编号获胜。
func TestSameInstantArbitration(t *testing.T) {
	c, e := newTestEngine()
	c.Set(50)
	out := e.ApplyBatch([]Request{
		{At: 50, Kind: ReqPress, Station: 3, Session: 1},
		{At: 50, Kind: ReqPress, Station: 1, Session: 1},
		{At: 50, Kind: ReqPress, Station: 2, Session: 1},
	})
	want := map[int]string{1: OutGranted, 2: OutBusyTx, 3: OutBusyTx}
	for _, o := range out {
		if o.Kind != want[o.Station] {
			t.Errorf("席位 %d 期望 %s, 得到 %s", o.Station, want[o.Station], o.Kind)
		}
	}
	snap := e.Snapshot()
	if snap.Channel.Holder != 1 {
		t.Fatalf("频道持有者应为席位1, 得到 %d", snap.Channel.Holder)
	}
	// 乱序输入也必须得到同样裁决。
	e.Reset()
	c.Set(50)
	out = e.ApplyBatch([]Request{
		{At: 50, Kind: ReqPress, Station: 2, Session: 2},
		{At: 50, Kind: ReqPress, Station: 1, Session: 2},
	})
	if outcomeOf(out, 1).Kind != OutGranted || outcomeOf(out, 2).Kind != OutBusyTx {
		t.Fatalf("乱序同刻裁决错误: %+v", out)
	}
}

func TestNormalTransmissionRejectedWhileBusy(t *testing.T) {
	c, e := newTestEngine()
	c.Set(10)
	e.Apply(Request{At: 10, Kind: ReqPress, Station: 1, Session: 1})
	o := e.Apply(Request{At: 20, Kind: ReqPress, Station: 2, Session: 1})
	if o.Kind != OutBusyTx {
		t.Fatalf("占用期间普通呼叫应被拒, 得到 %s", o.Kind)
	}
}

// 紧急呼叫中止普通发射；被中止者必须重新按下才能再次发射。
func TestEmergencyAbortsNormal(t *testing.T) {
	c, e := newTestEngine()
	c.Set(0)
	e.Apply(Request{At: 0, Kind: ReqPress, Station: 1, Session: 1})
	c.Set(100)
	o := e.Apply(Request{At: 100, Kind: ReqEmergency, Station: 2, Session: 1})
	if o.Kind != OutEmergencyGranted {
		t.Fatalf("紧急呼叫应获准, 得到 %s", o.Kind)
	}
	snap := e.Snapshot()
	s1 := snap.Stations[0]
	if s1.Transmitting || s1.Pressed || !s1.Aborted {
		t.Fatalf("被中止者应停止发射且标记 aborted: %+v", s1)
	}
	if snap.Channel.Holder != 2 || snap.Channel.Kind != CallEmergency {
		t.Fatalf("紧急呼叫者应持有频道: %+v", snap.Channel)
	}
	// 被中止者的通话区间在 100 处结束，且没有尾音（被紧急呼叫接管）。
	call := e.calls[0]
	if call.End != 100 || call.EndReason != "abort" || call.AbortedBy != 2 || call.TailEnd != 100 {
		t.Fatalf("中止区间记录错误: %+v", call)
	}
	// 不重新按下，直接松开：不会获得发射权。
	c.Set(120)
	rel := e.Apply(Request{At: 120, Kind: ReqRelease, Station: 1, Session: 1})
	if rel.Kind != OutReleased {
		t.Fatalf("中止后松开应复位, 得到 %s", rel.Kind)
	}
	// 紧急呼叫结束前，重新按下仍被判忙（证明不会自动恢复发射）。
	c.Set(130)
	repress := e.Apply(Request{At: 130, Kind: ReqPress, Station: 1, Session: 1})
	if repress.Kind != OutBusyTx {
		t.Fatalf("紧急占用期间重新按下应判忙, 得到 %s", repress.Kind)
	}
	c.Set(200)
	e.Apply(Request{At: 200, Kind: ReqRelease, Station: 2, Session: 1})
	// 紧急方尾音内也是忙。
	c.Set(250)
	if o := e.Apply(Request{At: 250, Kind: ReqPress, Station: 1, Session: 1}); o.Kind != OutBusyTail {
		t.Fatalf("紧急方尾音内普通呼叫应判忙, 得到 %s", o.Kind)
	}
	c.Set(401)
	if o := e.Apply(Request{At: 401, Kind: ReqPress, Station: 1, Session: 1}); o.Kind != OutGranted {
		t.Fatalf("频道空闲后重新按下应获准, 得到 %s", o.Kind)
	}
}

func TestEmergencyDoesNotPreemptEmergency(t *testing.T) {
	c, e := newTestEngine()
	c.Set(0)
	e.Apply(Request{At: 0, Kind: ReqEmergency, Station: 2, Session: 1})
	c.Set(10)
	o := e.Apply(Request{At: 10, Kind: ReqEmergency, Station: 3, Session: 1})
	if o.Kind != OutEmergencyBusy {
		t.Fatalf("紧急呼叫之间不可互相中止, 得到 %s", o.Kind)
	}
	// 同刻两路紧急，仍按席位裁决。
	e.Reset()
	c.Set(10)
	out := e.ApplyBatch([]Request{
		{At: 10, Kind: ReqEmergency, Station: 3, Session: 2},
		{At: 10, Kind: ReqEmergency, Station: 1, Session: 2},
	})
	if outcomeOf(out, 1).Kind != OutEmergencyGranted ||
		outcomeOf(out, 3).Kind != OutEmergencyBusy {
		t.Fatalf("同刻紧急裁决错误: %+v", out)
	}
}

func TestTailWindowBlocksNormalButEmergencyOverrides(t *testing.T) {
	c, e := newTestEngine()
	c.Set(0)
	e.Apply(Request{At: 0, Kind: ReqPress, Station: 1, Session: 1})
	c.Set(100)
	e.Apply(Request{At: 100, Kind: ReqRelease, Station: 1, Session: 1})
	// 尾音 [100,300)：普通呼叫全程忙。
	for _, t0 := range []int64{100, 150, 250, 299} {
		c.Set(t0)
		if o := e.Apply(Request{At: t0, Kind: ReqPress, Station: 2, Session: 1}); o.Kind != OutBusyTail {
			t.Fatalf("t=%d 期望 busy-tail, 得到 %s", t0, o.Kind)
		}
	}
	// 紧急呼叫可以压过尾音。
	c.Set(150)
	o := e.Apply(Request{At: 150, Kind: ReqEmergency, Station: 3, Session: 1})
	if o.Kind != OutEmergencyGranted {
		t.Fatalf("紧急呼叫应越过尾音获准, 得到 %s", o.Kind)
	}
	if e.Snapshot().Channel.State != "tx" {
		t.Fatal("紧急呼叫后频道应为发射态")
	}
}

// 断线结束发射但仍走尾音；旧会话事件不能复活；重连后需重新按下。
func TestDisconnectTailAndStaleSession(t *testing.T) {
	c, e := newTestEngine()
	c.Set(0)
	e.Apply(Request{At: 0, Kind: ReqPress, Station: 1, Session: 1})
	c.Set(100)
	d := e.Apply(Request{At: 100, Kind: ReqDisconnect, Station: 1})
	if d.Kind != OutDisconnected {
		t.Fatalf("断线结果错误: %s", d.Kind)
	}
	snap := e.Snapshot()
	if snap.Channel.Holder != 0 || snap.Channel.State != "tail" || snap.Channel.TailUntil != 300 {
		t.Fatalf("断线后应释放频道并进入尾音: %+v", snap.Channel)
	}
	if len(e.calls) != 1 || e.calls[0].End != 100 || e.calls[0].EndReason != "disconnect" {
		t.Fatalf("断线区间记录错误: %+v", e.calls)
	}
	// 旧会话（session=1）的按下事件不能复活。
	c.Set(120)
	stale := e.Apply(Request{At: 120, Kind: ReqPress, Station: 1, Session: 1})
	if stale.Kind != OutStale {
		t.Fatalf("旧会话按下应判 stale, 得到 %s", stale.Kind)
	}
	// 尾音内别人也忙，300 后空闲，证明频道不会被永久占用。
	c.Set(250)
	if o := e.Apply(Request{At: 250, Kind: ReqPress, Station: 2, Session: 1}); o.Kind != OutBusyTail {
		t.Fatalf("断线尾音内他人应忙, 得到 %s", o.Kind)
	}
	c.Set(300)
	if e.Snapshot().Channel.State != "free" {
		t.Fatal("断线尾音到期后频道必须空闲")
	}
	// 重连得到新会话，旧松起事件同样作废，新会话按下才能发射。
	rc := e.Apply(Request{At: 300, Kind: ReqReconnect, Station: 1})
	if rc.Kind != OutReconnected || rc.Session != 3 {
		t.Fatalf("重连结果错误: %+v", rc)
	}
	staleRel := e.Apply(Request{At: 310, Kind: ReqRelease, Station: 1, Session: 1})
	if staleRel.Kind != OutStale {
		t.Fatalf("旧会话松起应判 stale, 得到 %s", staleRel.Kind)
	}
	o := e.Apply(Request{At: 320, Kind: ReqPress, Station: 1, Session: rc.Session})
	if o.Kind != OutGranted {
		t.Fatalf("新会话按下应获准, 得到 %s", o.Kind)
	}
}

func TestOfflineRequestsRejected(t *testing.T) {
	c, e := newTestEngine()
	c.Set(0)
	e.Apply(Request{At: 0, Kind: ReqDisconnect, Station: 1})
	c.Set(10)
	for _, kind := range []string{ReqPress, ReqEmergency} {
		o := e.Apply(Request{At: 10, Kind: kind, Station: 1, Session: 2})
		if o.Kind != OutOffline {
			t.Errorf("断线席位 %s 应判 offline, 得到 %s", kind, o.Kind)
		}
	}
}

// 交叠区间：两段普通发射被尾音隔开，区间端点与频道状态一致。
func TestCallIntervalsDoNotOverlap(t *testing.T) {
	c, e := newTestEngine()
	c.Set(0)
	e.Apply(Request{At: 0, Kind: ReqPress, Station: 1, Session: 1})
	c.Set(100)
	e.Apply(Request{At: 100, Kind: ReqRelease, Station: 1, Session: 1})
	c.Set(300)
	e.Apply(Request{At: 300, Kind: ReqPress, Station: 2, Session: 1})
	c.Set(400)
	e.Apply(Request{At: 400, Kind: ReqRelease, Station: 2, Session: 1})
	if len(e.calls) != 2 {
		t.Fatalf("应有两段通话, 得到 %d", len(e.calls))
	}
	c1, c2 := e.calls[0], e.calls[1]
	if c1.Start != 0 || c1.End != 100 || c1.TailEnd != 300 {
		t.Fatalf("第一段区间错误: %+v", c1)
	}
	if c2.Start != 300 || c2.End != 400 || c2.TailEnd != 600 {
		t.Fatalf("第二段区间错误: %+v", c2)
	}
	// 发射区间互不交叠，第二段起点恰为第一段尾音终点。
	if c2.Start < c1.TailEnd {
		t.Fatal("通话区间发生交叠")
	}
}

func TestResetClearsChannel(t *testing.T) {
	c, e := newTestEngine()
	c.Set(0)
	e.Apply(Request{At: 0, Kind: ReqPress, Station: 1, Session: 1})
	e.Reset()
	snap := e.Snapshot()
	if snap.Channel.State != "free" || len(snap.Calls) != 0 {
		t.Fatalf("重置后频道应空闲且无通话: %+v", snap.Channel)
	}
	if !snap.Stations[0].Connected || snap.Stations[0].Session != 2 {
		t.Fatalf("重置后席位应在线且会话号递增: %+v", snap.Stations[0])
	}
}

func TestSimulatedClockSpeed(t *testing.T) {
	clk := NewClock()
	if clk.Speed() != 1 {
		t.Fatal("初始倍率应为 1")
	}
	before := clk.NowMs()
	time.Sleep(10 * time.Millisecond)
	clk.SetSpeed(10)
	time.Sleep(20 * time.Millisecond)
	after := clk.NowMs()
	// 1x 段约 10ms + 10x 段约 200ms，放宽容差，只验证倍率确实加速且时钟不倒退。
	if after <= before {
		t.Fatalf("模拟时钟不应倒退: before=%d after=%d", before, after)
	}
	if after-before < 100 {
		t.Fatalf("10 倍速下应明显快于墙钟, 增量=%dms", after-before)
	}
	clk.SetSpeed(0) // 非正值回退到 1
	if clk.Speed() != 1 {
		t.Fatal("非法倍率应回退为 1")
	}
}
