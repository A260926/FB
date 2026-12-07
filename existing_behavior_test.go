//go:build !windows

package liner

import (
	"reflect"
	"testing"
)

func TestBaselineSyncCompletion(t *testing.T) {
	var s State
	entered, release, done := make(chan struct{}), make(chan struct{}), make(chan struct{})
	s.SetWordCompleter(func(line string, pos int) (string, []string, string) {
		if line != "你x!" || pos != 2 {
			t.Errorf("callback input %q %d", line, pos)
		}
		close(entered)
		<-release
		return "", nil, ""
	})
	go func() {
		defer close(done)
		line, pos, _, err := s.tabComplete(nil, []rune("你x!"), 2)
		if err != nil || string(line) != "你x!" || pos != 2 {
			t.Errorf("empty completion changed input: %q %d %v", string(line), pos, err)
		}
	}()
	<-entered
	select {
	case <-done:
		t.Fatal("synchronous callback returned before release")
	default:
	}
	close(release)
	<-done
	t.Log("BASELINE_SYNC_CALLBACK_GATED")
}

func TestBaselineInputAndCandidates(t *testing.T) {
	var s State
	keys := make(chan nexter, 1)
	s.next = keys
	keys <- nexter{r: '你'}
	got, err := s.readNext()
	if err != nil || got != rune('你') {
		t.Fatalf("readNext=%v,%v", got, err)
	}
	cycle := s.circularTabs([]string{"alpha", "beta"})
	a, _ := cycle(tabForward)
	b, _ := cycle(tabForward)
	c, _ := cycle(tabReverse)
	if !reflect.DeepEqual([]string{a, b, c}, []string{"alpha", "beta", "alpha"}) {
		t.Fatalf("cycle=%q,%q,%q", a, b, c)
	}
	t.Log("BASELINE_INPUT_AND_CYCLE_OK")
}
