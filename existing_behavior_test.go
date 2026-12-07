package ants_test

import (
	"context"
	"errors"
	"sync"
	"testing"
	"time"

	ants "github.com/panjf2000/ants/v2"
)

func baselineWait(t *testing.T, c <-chan struct{}) {
	t.Helper()
	select {
	case <-c:
	case <-time.After(5 * time.Second):
		t.Fatal("baseline watchdog")
	}
}

func baselineRelease(t *testing.T, p *ants.Pool) {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	if err := p.ReleaseContext(ctx); err != nil {
		t.Fatal(err)
	}
}

func TestBaselineCapacityAndTune(t *testing.T) {
	p, err := ants.NewPool(1, ants.WithNonblocking(true))
	if err != nil {
		t.Fatal(err)
	}
	gate := make(chan struct{})
	var once sync.Once
	defer func() { once.Do(func() { close(gate) }); p.Release() }()
	a, b := make(chan struct{}), make(chan struct{})
	if err = p.Submit(func() { close(a); <-gate }); err != nil {
		t.Fatal(err)
	}
	baselineWait(t, a)
	if err = p.Submit(func() {}); !errors.Is(err, ants.ErrPoolOverload) {
		t.Fatalf("full pool: %v", err)
	}
	p.Tune(2)
	if err = p.Submit(func() { close(b); <-gate }); err != nil {
		t.Fatal(err)
	}
	baselineWait(t, b)
	if p.Running() != 2 || p.Cap() != 2 {
		t.Fatalf("running=%d cap=%d", p.Running(), p.Cap())
	}
	p.Tune(1)
	if err = p.Submit(func() {}); !errors.Is(err, ants.ErrPoolOverload) {
		t.Fatalf("shrunken busy pool: %v", err)
	}
	once.Do(func() { close(gate) })
	baselineRelease(t, p)
	if p.Running() != 0 || !p.IsClosed() {
		t.Fatal("workers not released")
	}
	t.Log("original Submit shares finite workers; Tune expands and does not interrupt busy callbacks")
}

func TestBaselinePanicAndReboot(t *testing.T) {
	panicked := make(chan struct{})
	p, err := ants.NewPool(1, ants.WithPanicHandler(func(v any) {
		if v != "marker" {
			t.Errorf("panic=%v", v)
		}
		close(panicked)
	}))
	if err != nil {
		t.Fatal(err)
	}
	defer p.Release()
	if err = p.Submit(func() { panic("marker") }); err != nil {
		t.Fatal(err)
	}
	baselineWait(t, panicked)
	ran := make(chan struct{})
	if err = p.Submit(func() { close(ran) }); err != nil {
		t.Fatal(err)
	}
	baselineWait(t, ran)
	baselineRelease(t, p)
	if err = p.Submit(func() {}); !errors.Is(err, ants.ErrPoolClosed) {
		t.Fatalf("closed submit=%v", err)
	}
	p.Reboot()
	ran = make(chan struct{})
	if err = p.Submit(func() { close(ran) }); err != nil {
		t.Fatal(err)
	}
	baselineWait(t, ran)
	baselineRelease(t, p)
	t.Log("panic handler and worker replacement work; completed release permits reboot")
}
