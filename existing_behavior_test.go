package stateless_test

import (
	"context"
	"errors"
	"reflect"
	"testing"

	"github.com/qmuntal/stateless"
)

// These witnesses exercise existing behavior, not the requested history feature.
func TestBaselineExistingWorkflow(t *testing.T) {
	sm := stateless.NewStateMachine("Suspended")
	sm.Configure("Suspended").Permit("resume", "Workspace")
	sm.Configure("Workspace").InitialTransition("Phase").Permit("pause", "Suspended")
	sm.Configure("Phase").SubstateOf("Workspace").InitialTransition("First")
	sm.Configure("First").SubstateOf("Phase").Permit("advance", "Second")
	sm.Configure("Second").SubstateOf("Phase")
	for _, event := range []string{"resume", "advance"} {
		if err := sm.Fire(event); err != nil {
			t.Fatal(err)
		}
	}
	if sm.MustState() != "Second" {
		t.Fatal(sm.MustState())
	}
	if inside, err := sm.IsInState("Workspace"); err != nil || !inside {
		t.Fatal(inside, err)
	}
	for _, event := range []string{"pause", "resume"} {
		if err := sm.Fire(event); err != nil {
			t.Fatal(err)
		}
	}
	if sm.MustState() != "First" {
		t.Fatal(sm.MustState())
	}
	t.Log("BASELINE default-return First (no history capability)")
}

func TestBaselineExistingStorageFailure(t *testing.T) {
	current := stateless.State("Second")
	boom := errors.New("store refused")
	fail := true
	var events []string
	sm := stateless.NewStateMachineWithExternalStorage(
		func(context.Context) (stateless.State, error) { return current, nil },
		func(_ context.Context, s stateless.State) error {
			events = append(events, "write:"+s.(string))
			if fail {
				return boom
			}
			current = s
			return nil
		}, stateless.FiringQueued)
	sm.Configure("Workspace").Permit("pause", "Suspended").OnExit(func(context.Context, ...any) error {
		events = append(events, "exit:Workspace")
		return nil
	})
	sm.Configure("Second").SubstateOf("Workspace").OnExit(func(context.Context, ...any) error {
		events = append(events, "exit:Second")
		return nil
	})
	sm.Configure("Suspended").OnEntry(func(context.Context, ...any) error {
		events = append(events, "entry:Suspended")
		return nil
	})
	if err := sm.Fire("pause"); !errors.Is(err, boom) {
		t.Fatal(err)
	}
	if current != "Second" {
		t.Fatal(current)
	}
	want := []string{"exit:Second", "exit:Workspace", "write:Suspended"}
	if !reflect.DeepEqual(events, want) {
		t.Fatalf("%v != %v", events, want)
	}
	fail = false
	if err := sm.Fire("pause"); err != nil {
		t.Fatal(err)
	}
	if current != "Suspended" || events[len(events)-1] != "entry:Suspended" {
		t.Fatal(current, events)
	}
	t.Log("BASELINE failed mutator preserves Second; exit side effects retained")
}

func TestBaselineExistingQueuedEntry(t *testing.T) {
	sm := stateless.NewStateMachine("Outside")
	var events []string
	sm.Configure("Outside").Permit("enter", "Workspace")
	sm.Configure("Workspace").InitialTransition("First")
	sm.Configure("First").SubstateOf("Workspace").Permit("advance", "Second").OnEntry(func(context.Context, ...any) error {
		events = append(events, "entry:First")
		return sm.Fire("advance")
	})
	sm.Configure("Second").SubstateOf("Workspace").OnEntry(func(context.Context, ...any) error {
		events = append(events, "entry:Second")
		return nil
	})
	sm.OnTransitioned(func(_ context.Context, tr stateless.Transition) {
		events = append(events, "done:"+tr.Destination.(string)+":"+sm.MustState().(string))
	})
	if err := sm.Fire("enter"); err != nil {
		t.Fatal(err)
	}
	want := []string{"entry:First", "done:First:First", "entry:Second", "done:Second:Second"}
	if sm.MustState() != "Second" || !reflect.DeepEqual(events, want) {
		t.Fatal(sm.MustState(), events)
	}
	t.Log("BASELINE queued entry Fire observes completed leaf")
}

func TestBaselineExistingDynamicError(t *testing.T) {
	sm := stateless.NewStateMachine("Idle")
	boom := errors.New("selection refused")
	exits := 0
	sm.Configure("Idle").OnExit(func(context.Context, ...any) error { exits++; return nil }).
		PermitDynamic("choose", func(context.Context, ...any) (stateless.State, error) { return nil, boom })
	if err := sm.Fire("choose"); !errors.Is(err, boom) {
		t.Fatal(err)
	}
	if exits != 0 || sm.MustState() != "Idle" {
		t.Fatal(exits, sm.MustState())
	}
	t.Log("BASELINE dynamic selector error leaves source intact")
}
