/*
Copyright 2014 Google Inc. All rights reserved.

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

package fuzz

import (
	"fmt"
	"reflect"
	"sort"
	"strconv"
	"strings"
)

// FieldPermission declares which fields a registered custom fuzz function is
// allowed to modify. The key is the reflect.Type of the function's first
// argument, i.e. the generator type registered with Funcs (typically a pointer
// to a struct). The values are field paths relative to that type, written with
// Go field names, for example "Display.Font". An empty string permits every
// field of the generator's type.
//
// Permissions only constrain custom fuzz functions. Built-in default
// generation and SkipFieldsWithPattern keep their existing behavior.
type FieldPermission map[reflect.Type][]string

// PermissionError reports a field change made by a custom fuzz function outside
// of its FieldPermission. The message carries the responsible generator type
// and the field path, but never any field value.
type PermissionError struct {
	// Generator is the registered generator type held responsible for the
	// unauthorized change.
	Generator reflect.Type
	// FieldPath is the root-relative Go field path of the changed field.
	FieldPath string
	// RelativePath is the same path expressed relative to Generator.
	RelativePath string
	// Allowed lists the paths that were permitted for Generator.
	Allowed []string
}

func (e *PermissionError) Error() string {
	return fmt.Sprintf(
		"fuzz: permission check failed: generator %s modified field %s, which is not among its permitted fields %s",
		e.Generator, strconv.Quote(e.FieldPath), formatPaths(e.Allowed))
}

func formatPaths(paths []string) string {
	quoted := make([]string, len(paths))
	for i, p := range paths {
		quoted[i] = strconv.Quote(p)
	}
	return "[" + strings.Join(quoted, ", ") + "]"
}

// FuzzWithPermissions is an opt-in, checked variant of Fuzz. It fuzzes a
// private copy of obj and only writes the result back into obj when every
// custom fuzz function stays within the field paths permitted for its
// registered generator type. On a validation error or permission violation obj
// is left completely untouched and the error is returned.
//
// obj must be a pointer to a local configuration struct built only from
// exported scalar, array and struct fields. Other field kinds (pointers,
// slices, maps, interfaces, channels, ...) and unexported fields are rejected
// before any fuzzing takes place. Invalid permission keys or paths are likewise
// rejected up front.
//
// When a custom function uses Continue.Fuzz to hand a sub-struct to another
// registered generator, only that sub-struct is covered by the receiving
// generator's permissions; every other change stays attributed to the calling
// function, including changes made after the delegation returns.
// Continue.FuzzNoCustom attributes the sub-struct to default generation, again
// limited to the sub-struct actually passed in.
//
// A field whose final value equals its original value is treated as unchanged,
// even if a callback wrote to it in between. Error messages identify the field
// path and the responsible generator type and never contain field values.
func (f *Fuzzer) FuzzWithPermissions(obj interface{}, permissions FieldPermission) error {
	f.fuzzLock.Lock()
	defer f.fuzzLock.Unlock()

	rootPtr := reflect.ValueOf(obj)
	if rootPtr.Kind() != reflect.Ptr {
		return fmt.Errorf("fuzz: FuzzWithPermissions needs a pointer to a struct, got %T", obj)
	}
	if rootPtr.IsNil() {
		return fmt.Errorf("fuzz: FuzzWithPermissions does not accept a nil %s", rootPtr.Type())
	}
	target := rootPtr.Elem()
	if target.Kind() != reflect.Struct {
		return fmt.Errorf("fuzz: FuzzWithPermissions needs a pointer to a struct, got pointer to %s", target.Type())
	}

	// All validation happens before generation, so bad input never consumes
	// randomness and never touches the caller's object.
	if err := validateToyType(target.Type(), ""); err != nil {
		return err
	}
	if err := validatePermissions(f, permissions); err != nil {
		return err
	}

	// Fuzz a private copy; the caller's object is only swapped in after the
	// whole run has been verified.
	working := reflect.New(target.Type()).Elem()
	working.Set(target)

	audit := newAuditState(f, working, permissions)
	fc := &fuzzerContext{fuzzer: f, audit: audit}
	fc.doFuzz(working, 0)

	if err := audit.verify(); err != nil {
		return err
	}

	target.Set(working)
	return nil
}

// validateToyType rejects every type outside the supported toy configuration
// universe: exported fields whose types are scalars, arrays or structs. path is
// the root-relative field path of t, used in error locations.
func validateToyType(t reflect.Type, path string) error {
	switch t.Kind() {
	case reflect.Struct:
		for i := 0; i < t.NumField(); i++ {
			field := t.Field(i)
			fieldPath := joinPath(path, field.Name)
			if !field.IsExported() {
				return fmt.Errorf("fuzz: field %s of %s is unexported; only exported fields are supported",
					fieldPath, t)
			}
			if err := validateToyType(field.Type, fieldPath); err != nil {
				return err
			}
		}
	case reflect.Array:
		// Arrays are leaf units for permission purposes, but their element
		// type still has to stay inside the supported universe.
		if err := validateToyType(t.Elem(), path); err != nil {
			return err
		}
	default:
		if !isScalarKind(t.Kind()) {
			return fmt.Errorf("fuzz: field %s has unsupported kind %s; only exported scalar, array and struct fields are supported",
				path, t.Kind())
		}
	}
	return nil
}

func isScalarKind(k reflect.Kind) bool {
	switch k {
	case reflect.Bool,
		reflect.Int, reflect.Int8, reflect.Int16, reflect.Int32, reflect.Int64,
		reflect.Uint, reflect.Uint8, reflect.Uint16, reflect.Uint32, reflect.Uint64, reflect.Uintptr,
		reflect.Float32, reflect.Float64,
		reflect.Complex64, reflect.Complex128,
		reflect.String:
		return true
	}
	return false
}

// validatePermissions checks every permission key and every relative field path
// before any fuzzing takes place.
func validatePermissions(f *Fuzzer, permissions FieldPermission) error {
	generatorTypes := make([]reflect.Type, 0, len(permissions))
	for genType := range permissions {
		generatorTypes = append(generatorTypes, genType)
	}
	sort.Slice(generatorTypes, func(i, j int) bool {
		return generatorTypes[i].String() < generatorTypes[j].String()
	})

	for _, genType := range generatorTypes {
		if _, ok := f.fuzzFuncs[genType]; !ok {
			return fmt.Errorf("fuzz: permission key %s does not match any custom fuzz function registered with Funcs",
				genType)
		}
		base := genType
		if base.Kind() == reflect.Ptr {
			base = base.Elem()
		}
		for _, relPath := range permissions[genType] {
			if relPath == "" {
				continue // wildcard: every field is permitted
			}
			if err := validateRelativePath(base, relPath, genType); err != nil {
				return err
			}
		}
	}
	return nil
}

func validateRelativePath(base reflect.Type, relPath string, genType reflect.Type) error {
	current := base
	for _, segment := range strings.Split(relPath, ".") {
		if segment == "" {
			return fmt.Errorf("fuzz: invalid permission path %s for generator %s: empty field name",
				strconv.Quote(relPath), genType)
		}
		if current.Kind() != reflect.Struct {
			return fmt.Errorf("fuzz: invalid permission path %s for generator %s: %s is not a struct and has no field %s",
				strconv.Quote(relPath), genType, current, segment)
		}
		field, ok := current.FieldByName(segment)
		if !ok {
			return fmt.Errorf("fuzz: invalid permission path %s for generator %s: field %s not found in %s",
				strconv.Quote(relPath), genType, segment, current)
		}
		if !field.IsExported() {
			return fmt.Errorf("fuzz: invalid permission path %s for generator %s: field %s is unexported",
				strconv.Quote(relPath), genType, segment)
		}
		current = field.Type
	}
	return nil
}

// auditFrame marks the dynamic extent of one doFuzz call. Leaf changes observed
// when the frame closes, and not already claimed by a nested frame, are charged
// to the frame's owner.
type auditFrame struct {
	// subtree is the root-relative field path this doFuzz call covers.
	subtree string
	// owner is the registered generator type whose custom function is running,
	// or nil for default generation, self-fuzzing objects and NoCustom frames.
	owner reflect.Type
	// value is the reflect.Value being fuzzed, used to locate the frame inside
	// its parent struct.
	value reflect.Value
	// insideArray marks frames that descend from an array field. Such frames
	// keep the array's path and never own their changes, since arrays are leaf
	// units and permission paths have no index syntax.
	insideArray bool
	// mapped is false for frames whose storage is not reachable from the root
	// (for example a local variable handed to Continue.Fuzz). Such frames never
	// audit root fields.
	mapped bool
}

// auditState lives for exactly one FuzzWithPermissions call and is never stored
// on the Fuzzer, so responsibility context cannot leak into another call.
type auditState struct {
	fuzzer      *Fuzzer
	root        reflect.Value
	permissions FieldPermission

	stack []*auditFrame

	// original is the immutable snapshot taken before fuzzing started.
	original map[string]interface{}
	// checkpoint holds the last observed value of each leaf path, so that
	// changes made after a nested delegation are charged to the caller.
	checkpoint map[string]interface{}
	// changes records the generator type responsible for each changed leaf.
	changes map[string]changeRecord
}

type changeRecord struct {
	owner        reflect.Type
	relativePath string
}

func newAuditState(f *Fuzzer, root reflect.Value, permissions FieldPermission) *auditState {
	a := &auditState{
		fuzzer:      f,
		root:        root,
		permissions: permissions,
		original:    map[string]interface{}{},
		checkpoint:  map[string]interface{}{},
		changes:     map[string]changeRecord{},
	}
	walkValueLeaves(root, "", func(path string, leaf reflect.Value) {
		value := leaf.Interface()
		a.original[path] = value
		a.checkpoint[path] = value
	})
	return a
}

// beginFrame opens an audit frame around a doFuzz call. The returned function
// closes the frame and accounts for leaf changes made while it was open.
func (a *auditState) beginFrame(v reflect.Value, flags uint64) func() {
	subtree := ""
	insideArray := false
	mapped := true
	if len(a.stack) > 0 {
		parent := a.stack[len(a.stack)-1]
		subtree = parent.subtree
		if !parent.mapped {
			mapped = false
		} else if parent.insideArray || parent.value.Kind() == reflect.Array {
			// Arrays are opaque leaf units and permission paths have no index
			// syntax, so array elements and their descendants keep the array's
			// path and never claim generator ownership; the frame fuzzing the
			// array stays responsible.
			insideArray = true
		} else if parent.value.Kind() == reflect.Struct {
			name, ok := containingFieldName(parent.value, v)
			if !ok {
				// v is not storage reachable from the root (e.g. a local
				// variable); nothing it changes can be audited against root.
				mapped = false
			} else {
				subtree = joinPath(subtree, name)
			}
		}
	}

	var owner reflect.Type
	if !insideArray && flags&flagNoCustomFuzz == 0 {
		owner = a.lookupRegisteredGenerator(v)
	}

	frame := &auditFrame{
		subtree:     subtree,
		owner:       owner,
		value:       v,
		insideArray: insideArray,
		mapped:      mapped,
	}
	a.stack = append(a.stack, frame)
	return func() {
		a.stack = a.stack[:len(a.stack)-1]
		a.endFrame(frame)
	}
}

// lookupRegisteredGenerator returns the registered generator type that will
// handle v, mirroring the pointer/value lookup in tryCustom. Functions built
// into this package and self-fuzzing Interface implementations do not count as
// responsible generators.
func (a *auditState) lookupRegisteredGenerator(v reflect.Value) reflect.Type {
	if v.CanAddr() {
		if ptrType := v.Addr().Type(); a.isRegistered(ptrType) {
			return ptrType
		}
	}
	if a.isRegistered(v.Type()) {
		return v.Type()
	}
	return nil
}

func (a *auditState) isRegistered(t reflect.Type) bool {
	_, ok := a.fuzzer.fuzzFuncs[t]
	return ok
}

func (a *auditState) endFrame(frame *auditFrame) {
	if !frame.mapped {
		return
	}
	subRoot := resolvePath(a.root, frame.subtree)
	if !subRoot.IsValid() {
		return
	}
	// A frame without a registered owner (default generation or NoCustom) is
	// still the responsibility of the custom callback that invoked it.
	ownerFrame := frame
	if frame.owner == nil {
		if ancestor := a.nearestOwnedAncestor(); ancestor != nil {
			ownerFrame = ancestor
		}
	}
	walkValueLeaves(subRoot, frame.subtree, func(absPath string, leaf reflect.Value) {
		current := leaf.Interface()
		if previous, seen := a.checkpoint[absPath]; seen && reflect.DeepEqual(previous, current) {
			return
		}
		if ownerFrame.owner != nil {
			rel := absPath
			if ownerFrame.subtree != "" {
				rel = strings.TrimPrefix(absPath, ownerFrame.subtree+".")
			}
			a.changes[absPath] = changeRecord{owner: ownerFrame.owner, relativePath: rel}
		}
		a.checkpoint[absPath] = current
	})
}

// nearestOwnedAncestor returns the closest still-open frame belonging to a
// registered generator. The current frame has already been popped.
func (a *auditState) nearestOwnedAncestor() *auditFrame {
	for i := len(a.stack) - 1; i >= 0; i-- {
		if a.stack[i].owner != nil {
			return a.stack[i]
		}
	}
	return nil
}

// verify returns the first permission violation in deterministic path order.
// Fields whose final value equals their original value are considered
// unchanged regardless of intermediate writes.
func (a *auditState) verify() error {
	paths := make([]string, 0, len(a.changes))
	for path := range a.changes {
		paths = append(paths, path)
	}
	sort.Strings(paths)

	for _, path := range paths {
		final := resolvePath(a.root, path)
		if !final.IsValid() {
			continue
		}
		if reflect.DeepEqual(a.original[path], final.Interface()) {
			continue
		}
		change := a.changes[path]
		allowed := a.permissions[change.owner]
		if pathPermitted(change.relativePath, allowed) {
			continue
		}
		return &PermissionError{
			Generator:    change.owner,
			FieldPath:    path,
			RelativePath: change.relativePath,
			Allowed:      append([]string(nil), allowed...),
		}
	}
	return nil
}

func pathPermitted(relativePath string, allowed []string) bool {
	for _, permitted := range allowed {
		if permitted == "" || permitted == relativePath {
			return true
		}
		// A permitted struct field covers its whole subtree.
		if strings.HasPrefix(relativePath, permitted+".") {
			return true
		}
	}
	return false
}

// resolvePath navigates root along a Go field path. Array paths stop at the
// array itself since arrays are leaf units.
func resolvePath(root reflect.Value, path string) reflect.Value {
	if path == "" {
		return root
	}
	current := root
	for _, segment := range strings.Split(path, ".") {
		if current.Kind() != reflect.Struct {
			return reflect.Value{}
		}
		current = current.FieldByName(segment)
		if !current.IsValid() {
			return reflect.Value{}
		}
	}
	return current
}

// containingFieldName reports the name of the parent struct field whose storage
// v occupies.
func containingFieldName(parent, v reflect.Value) (string, bool) {
	if !v.CanAddr() {
		return "", false
	}
	addr := v.UnsafeAddr()
	for i := 0; i < parent.NumField(); i++ {
		field := parent.Field(i)
		if field.CanAddr() && field.UnsafeAddr() == addr {
			return parent.Type().Field(i).Name, true
		}
	}
	return "", false
}

func joinPath(prefix, name string) string {
	if prefix == "" {
		return name
	}
	return prefix + "." + name
}

// walkValueLeaves invokes fn for every scalar or array field below v. Arrays
// are reported as a single leaf at their field path rather than per element.
func walkValueLeaves(v reflect.Value, path string, fn func(string, reflect.Value)) {
	switch v.Kind() {
	case reflect.Struct:
		for i := 0; i < v.NumField(); i++ {
			walkValueLeaves(v.Field(i), joinPath(path, v.Type().Field(i).Name), fn)
		}
	case reflect.Array:
		fn(path, v)
	default:
		fn(path, v)
	}
}
