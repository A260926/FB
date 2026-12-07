package builtin

import (
	"reflect"
)

type Function struct {
	Name string
	Fast func(arg any) any
	Func func(args ...any) (any, error)
	Safe func(budget uint, args ...any) (any, uint, error) // budget is the remaining memory budget; must be checked before allocating
	// Suspend, when non-nil, marks this function as suspendable. It is
	// registered through expr.SuspendFunction and compiled to suspend-aware
	// call opcodes. Func may be nil in that case; the checker still uses
	// Types (or the Suspend signature) to infer the business return type.
	Suspend   SuspendFunc
	Types     []reflect.Type
	Validate  func(args []reflect.Type) (reflect.Type, error)
	Deref     func(i int, arg reflect.Type) bool
	Predicate bool
}

func (f *Function) Type() reflect.Type {
	if len(f.Types) > 0 {
		return f.Types[0]
	}
	// Note: reflect.TypeOf on a nil Func field still yields the field's
	// static function type (func(...any) (any, error)); the checker relies
	// on this for builtins registered with only Fast/Validate (e.g. len).
	return reflect.TypeOf(f.Func)
}
