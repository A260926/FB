// Package app implements the manual memory-layout review service.
//
// The layout model is fully driven by the synthetic scenario document:
// integer sizes are fixed 1/2/4/8, alignments come from the named ABI and
// nothing here consults the host machine's sizeof or a real C compiler.
package app

import (
	"encoding/json"
	"fmt"
)

// ABI is one explicitly given manual layout model (e.g. ILP32/LP64).
type ABI struct {
	PointerSize  int            `json:"pointerSize"`
	PointerAlign int            `json:"pointerAlign"`
	IntegerAlign map[string]int `json:"integerAlign"`
	ByteOrder    string         `json:"byteOrder"` // "little" | "big"
	BitOrder     string         `json:"bitOrder"`  // "lsb0" | "msb0"
}

// FieldDef is one declared struct/union member.
type FieldDef struct {
	ID       string `json:"id"`
	Name     string `json:"name"`
	Type     string `json:"type"`
	Bits     *int   `json:"bits"`     // present => bitfield; 0 => zero-width terminator
	Count    *int   `json:"count"`    // present => fixed-length array
	Flexible bool   `json:"flexible"` // flexible array member
}

// TypeDef is a named struct or union.
type TypeDef struct {
	Kind   string      `json:"kind"` // "struct" | "union"
	Pack   *int        `json:"pack"`
	Fields []*FieldDef `json:"fields"`
}

// Scenario is the full read-only input document.
type Scenario struct {
	Provenance string                         `json:"provenance"`
	ABIs       map[string]*ABI                `json:"abis"`
	Types      map[string]*TypeDef            `json:"types"`
	Versions   map[string]map[string]*TypeDef `json:"versions"`
}

var integerKinds = map[string]int64{
	"u8": 1, "u16": 2, "u32": 4, "u64": 8,
}

var validPacks = map[int]bool{1: true, 2: true, 4: true, 8: true, 16: true}

const maxLayoutBytes int64 = 16 * 1024 * 1024
const maxArrayCount = 64
const maxTailCount = 64

func parseScenario(raw []byte) (*Scenario, error) {
	var s Scenario
	if err := json.Unmarshal(raw, &s); err != nil {
		return nil, fmt.Errorf("input document is not valid JSON: %w", err)
	}
	if len(s.ABIs) == 0 {
		return nil, fmt.Errorf("input defines no ABI")
	}
	if len(s.Versions) == 0 {
		return nil, fmt.Errorf("input defines no versions")
	}
	if err := s.validate(); err != nil {
		return nil, err
	}
	return &s, nil
}

func (s *Scenario) validate() error {
	for name, abi := range s.ABIs {
		if err := validateABI(name, abi); err != nil {
			return err
		}
	}
	for name, td := range s.Types {
		if err := validateTypeDef("types."+name, td); err != nil {
			return err
		}
	}
	for ver, defs := range s.Versions {
		for name, td := range defs {
			if err := validateTypeDef(fmt.Sprintf("versions.%s.%s", ver, name), td); err != nil {
				return err
			}
		}
		// Reference closure: unknown types, by-value recursion, flexible placement.
		for name := range defs {
			seen := map[string]bool{}
			if err := s.checkRefs(ver, name, nil, false, true, seen); err != nil {
				return err
			}
		}
	}
	return nil
}

func validateABI(name string, abi *ABI) error {
	if abi == nil {
		return fmt.Errorf("abi %q: missing definition", name)
	}
	if abi.ByteOrder != "little" && abi.ByteOrder != "big" {
		return fmt.Errorf("abi %q: byteOrder must be little|big, got %q", name, abi.ByteOrder)
	}
	if abi.BitOrder != "lsb0" && abi.BitOrder != "msb0" {
		return fmt.Errorf("abi %q: bitOrder must be lsb0|msb0, got %q", name, abi.BitOrder)
	}
	if !powerOfTwo(int64(abi.PointerSize)) || abi.PointerSize <= 0 || abi.PointerSize > 8 {
		return fmt.Errorf("abi %q: pointerSize %d is not a supported power of two", name, abi.PointerSize)
	}
	if !powerOfTwo(int64(abi.PointerAlign)) || abi.PointerAlign <= 0 || int64(abi.PointerAlign) > int64(abi.PointerSize) {
		return fmt.Errorf("abi %q: pointerAlign %d is invalid", name, abi.PointerAlign)
	}
	for ik, size := range integerKinds {
		al, ok := abi.IntegerAlign[ik]
		if !ok {
			return fmt.Errorf("abi %q: integerAlign.%s is missing", name, ik)
		}
		if !powerOfTwo(int64(al)) || al <= 0 || int64(al) > size {
			return fmt.Errorf("abi %q: integerAlign.%s=%d is not 1..%d power of two", name, ik, al, size)
		}
	}
	return nil
}

func powerOfTwo(x int64) bool { return x > 0 && x&(x-1) == 0 }

func validateTypeDef(where string, td *TypeDef) error {
	if td == nil {
		return fmt.Errorf("%s: missing type definition", where)
	}
	if td.Kind != "struct" && td.Kind != "union" {
		return fmt.Errorf("%s: kind must be struct|union, got %q", where, td.Kind)
	}
	if td.Pack != nil && !validPacks[*td.Pack] {
		return fmt.Errorf("%s: pack must be one of 1/2/4/8/16, got %d", where, *td.Pack)
	}
	ids := map[string]bool{}
	for i, f := range td.Fields {
		if f == nil {
			return fmt.Errorf("%s.fields[%d]: missing field definition", where, i)
		}
		if f.ID == "" {
			return fmt.Errorf("%s.fields[%d]: field id is empty", where, i)
		}
		if ids[f.ID] {
			return fmt.Errorf("%s: duplicate field id %q", where, f.ID)
		}
		ids[f.ID] = true
		if f.Type == "" {
			return fmt.Errorf("%s.%s: type is empty", where, f.ID)
		}
		if f.Bits != nil {
			size, ok := integerKinds[f.Type]
			if !ok {
				return fmt.Errorf("%s.%s: bitfield storage type must be u8/u16/u32/u64, got %q", where, f.ID, f.Type)
			}
			if *f.Bits < 0 || int64(*f.Bits) > size*8 {
				return fmt.Errorf("%s.%s: bit width %d is outside 0..%d", where, f.ID, *f.Bits, size*8)
			}
		}
		if f.Count != nil && (*f.Count < 0 || *f.Count > maxArrayCount) {
			return fmt.Errorf("%s.%s: array count %d is outside 0..%d", where, f.ID, *f.Count, maxArrayCount)
		}
		if f.Flexible && td.Kind == "union" {
			return fmt.Errorf("%s.%s: flexible members are forbidden in unions", where, f.ID)
		}
		if f.Flexible && i != len(td.Fields)-1 {
			return fmt.Errorf("%s.%s: flexible member must be the last struct member", where, f.ID)
		}
		if f.Flexible && f.Count != nil {
			return fmt.Errorf("%s.%s: flexible member must not declare a fixed count", where, f.ID)
		}
	}
	return nil
}

// resolve finds a type definition visible to one version (version-local wins).
func (s *Scenario) resolve(version map[string]*TypeDef, name string) (*TypeDef, bool) {
	if td, ok := version[name]; ok {
		return td, true
	}
	td, ok := s.Types[name]
	return td, ok
}

// checkRefs walks every by-value reference reachable from a root type.
// Pointers are leaves: the pointed-to type is never expanded. isRoot marks the
// version's entry type, the only place a flexible tail is permitted.
func (s *Scenario) checkRefs(ver, name string, stack []string, inArray, isRoot bool, seen map[string]bool) error {
	if _, ok := integerKinds[name]; ok || name == "pointer" {
		return nil
	}
	defs := s.Versions[ver]
	td, ok := s.resolve(defs, name)
	if !ok {
		return fmt.Errorf("version %q: unknown type reference %q (path %v)", ver, name, stack)
	}
	for _, st := range stack {
		if st == name {
			return fmt.Errorf("type %q is recursive by value (path: %v -> %s)", name, stack, name)
		}
	}
	key := ver + "/" + name
	if seen[key] {
		return nil
	}
	seen[key] = true
	next := append(append([]string{}, stack...), name)
	for _, f := range td.Fields {
		if f.Flexible && inArray {
			return fmt.Errorf("type %s.%s: array elements must not contain a flexible tail", name, f.ID)
		}
		if f.Flexible && !isRoot {
			return fmt.Errorf("type %s.%s: a flexible tail is only allowed on the top-level struct", name, f.ID)
		}
		// The flexible element type itself must still resolve; only its
		// placement is governed by the top-level-only rule.
		childInArray := f.Count != nil || (inArray && !f.Flexible)
		if err := s.checkRefs(ver, f.Type, next, childInArray, false, seen); err != nil {
			return err
		}
	}
	return nil
}
