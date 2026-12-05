package clock

import "testing"

func TestAdvanceFiresTimersInOrder(t *testing.T) {
	c := New(0)
	var log []int
	c.After(30, func() { log = append(log, 30) })
	c.After(10, func() { log = append(log, 10) })
	c.After(20, func() { log = append(log, 20) })
	c.Advance(25)
	if got, want := c.Now(), int64(25); got != want {
		t.Fatalf("Now = %d, want %d", got, want)
	}
	if got := len(log); got != 2 {
		t.Fatalf("到期回调数量 = %d, want 2", got)
	}
	if log[0] != 10 || log[1] != 20 {
		t.Fatalf("回调顺序 = %v, want [10 20]", log)
	}
	c.Advance(40)
	if len(log) != 3 || log[2] != 30 {
		t.Fatalf("推进后回调 = %v, want 末尾 30", log)
	}
}

func TestCancelPreventsFiring(t *testing.T) {
	c := New(0)
	fired := false
	cancel := c.After(15, func() { fired = true })
	c.After(10, func() { cancel() })
	c.Advance(50)
	if fired {
		t.Fatal("已取消的定时器不应触发")
	}
}

func TestSameTimeFiresByRegistrationOrder(t *testing.T) {
	c := New(0)
	var seq []int
	for i := 1; i <= 3; i++ {
		i := i
		c.After(10, func() { seq = append(seq, i) })
	}
	c.Advance(10)
	if len(seq) != 3 || seq[0] != 1 || seq[1] != 2 || seq[2] != 3 {
		t.Fatalf("同一时刻应按注册顺序触发，得到 %v", seq)
	}
}

func TestTimerRegisteredDuringAdvanceFiresSameRound(t *testing.T) {
	c := New(0)
	got := 0
	c.After(10, func() {
		c.After(20, func() { got = 2 }) // 推进过程中注册，且在目标时刻之内
	})
	c.Advance(20)
	if got != 2 {
		t.Fatalf("推进中注册的到期定时器应在同轮触发，got=%d", got)
	}
}

func TestAdvanceNeverMovesBackward(t *testing.T) {
	c := New(100)
	c.Advance(50)
	if c.Now() != 100 {
		t.Fatalf("时钟不能回退，Now=%d", c.Now())
	}
}
