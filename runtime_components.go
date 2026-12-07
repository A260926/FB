package amber

import (
	"fmt"
	"html/template"
	"strings"
)

// DefaultMixinDepthLimit is used when Compiler.MixinDepthLimit is zero.
// It bounds the number of simultaneously active runtime component (mixin)
// layers for a single template execution. Loop iterations are not counted.
const DefaultMixinDepthLimit = 64

// componentRuntime is the per-Execute component state. A fresh instance is
// created by the generated root template through __amber_rt_new on every
// Execute call, so concurrent executions of the same compiled *template.Template
// never share depth counters or call chains. The template execution itself is
// single-goroutine, so the slice bookkeeping needs no synchronization.
type componentRuntime struct {
	limit int
	depth int
	chain []string
}

// newComponentRuntime is the FuncMap entry backing the generated root prologue.
func newComponentRuntime(limit int) *componentRuntime {
	if limit <= 0 {
		limit = DefaultMixinDepthLimit
	}
	return &componentRuntime{limit: limit}
}

// enter records a new active component layer. It returns an execution error
// (carrying the full component call chain) only when entering the layer that
// would exceed the configured limit; exactly limit active layers are allowed.
func (rt *componentRuntime) enter(name string) error {
	if rt == nil {
		return fmt.Errorf("amber component runtime is unavailable")
	}

	if rt.depth >= rt.limit {
		chain := make([]string, 0, len(rt.chain)+1)
		chain = append(chain, rt.chain...)
		chain = append(chain, name)
		return fmt.Errorf(
			"amber component depth limit of %d active mixin layer(s) exceeded while entering %q; component call chain: %s",
			rt.limit, name, strings.Join(chain, " -> "),
		)
	}

	rt.chain = append(rt.chain, name)
	rt.depth++
	return nil
}

// leave removes the topmost active component layer after a component template
// has finished rendering.
func (rt *componentRuntime) leave() {
	if rt == nil {
		return
	}
	if rt.depth > 0 {
		rt.depth--
	}
	if len(rt.chain) > 0 {
		rt.chain = rt.chain[:len(rt.chain)-1]
	}
}

// componentActivation is the data value passed to a generated component
// template (amber_cc_* define). It carries the per-call mixin arguments, the
// original Execute data and the caller-captured slot environments.
type componentActivation struct {
	RT   *componentRuntime
	Name string
	Root any
	Args []any
	Caps map[string]map[string]any
}

// slotData is the data value passed to a generated slot template
// (amber_slot_* define). Cap holds the caller lexical variables captured at
// the fill site; Args holds the values of the current yield's arguments.
type slotData struct {
	RT   *componentRuntime
	Root any
	Cap  map[string]any
	Args []any
}

// amberComponentEnter is the FuncMap entry emitted at every runtime component
// call site. It performs the depth check and builds the activation descriptor.
// The error return is propagated by html/template and aborts Execute.
func amberComponentEnter(rt *componentRuntime, name string, root any, caps map[string]map[string]any, args ...any) (*componentActivation, error) {
	if err := rt.enter(name); err != nil {
		return nil, err
	}

	return &componentActivation{
		RT:   rt,
		Name: name,
		Root: root,
		Args: args,
		Caps: caps,
	}, nil
}

// amberComponentLeave is emitted as a discarded declaration after the
// component template action so the active layer is released.
func amberComponentLeave(rt *componentRuntime, act *componentActivation) *componentActivation {
	rt.leave()
	return act
}

// amberSlotCaps builds the slot-name -> capture-map table for one component
// call. Entries are alternating slot names and capture maps.
func amberSlotCaps(entries ...any) map[string]map[string]any {
	caps := make(map[string]map[string]any)
	for i := 0; i+1 < len(entries); i += 2 {
		name, _ := entries[i].(string)
		capMap, _ := entries[i+1].(map[string]any)
		if name != "" {
			caps[name] = capMap
		}
	}
	return caps
}

// amberSlotCap builds the captured caller environment for one fill block.
// Pairs are alternating Amber variable names (without the leading "$") and
// their runtime values.
func amberSlotCap(pairs ...any) map[string]any {
	capMap := make(map[string]any)
	for i := 0; i+1 < len(pairs); i += 2 {
		name, _ := pairs[i].(string)
		if name != "" {
			capMap[name] = pairs[i+1]
		}
	}
	return capMap
}

// amberSlotData builds the data for one yield execution. Every yield action
// calls this anew with freshly evaluated argument expressions, so slot
// parameters are bound per yield call and no output is cached or reused.
func amberSlotData(act *componentActivation, slotName string, args ...any) *slotData {
	sd := &slotData{Args: args}
	if act != nil {
		sd.RT = act.RT
		sd.Root = act.Root
		if act.Caps != nil {
			sd.Cap = act.Caps[slotName]
		}
	}
	return sd
}

// componentFuncMap are the runtime helpers referenced by the generated
// component/slot template source. They are stateless apart from the
// per-Execute componentRuntime values passed explicitly by the generated
// actions.
var componentFuncMap = template.FuncMap{
	"__amber_rt_new":          newComponentRuntime,
	"__amber_component_enter": amberComponentEnter,
	"__amber_component_leave": amberComponentLeave,
	"__amber_slot_caps":       amberSlotCaps,
	"__amber_slot_cap":        amberSlotCap,
	"__amber_slot_data":       amberSlotData,
}

func init() {
	for name, fn := range componentFuncMap {
		FuncMap[name] = fn
	}
}
