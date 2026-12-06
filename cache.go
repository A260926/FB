package validator

import (
	"fmt"
	"reflect"
	"strings"
	"sync"
	"sync/atomic"
)

type tagType uint8

const (
	typeDefault tagType = iota
	typeOmitEmpty
	typeIsDefault
	typeNoStructLevel
	typeStructOnly
	typeDive
	typeOr
	typeKeys
	typeEndKeys
	typeOmitNil
	typeOmitZero
)

const (
	invalidValidation   = "Invalid validation tag on field '%s'"
	undefinedValidation = "Undefined validation function '%s' on field '%s'"
	keysTagNotDefined   = "'" + endKeysTag + "' tag encountered without a corresponding '" + keysTag + "' tag"
)

type structCache struct {
	lock sync.Mutex
	m    atomic.Value // map[reflect.Type]*cStruct
}

func (sc *structCache) Get(key reflect.Type) (c *cStruct, found bool) {
	c, found = sc.m.Load().(map[reflect.Type]*cStruct)[key]
	return
}

func (sc *structCache) Set(key reflect.Type, value *cStruct) {
	m := sc.m.Load().(map[reflect.Type]*cStruct)
	nm := make(map[reflect.Type]*cStruct, len(m)+1)
	for k, v := range m {
		nm[k] = v
	}
	nm[key] = value
	sc.m.Store(nm)
}

// Delete removes a cached struct compilation, forcing it to be rebuilt the
// next time it is requested. It is used when dependency information registered
// after the first validation invalidates an already compiled cStruct.
func (sc *structCache) Delete(key reflect.Type) {
	sc.lock.Lock()
	defer sc.lock.Unlock()

	m := sc.m.Load().(map[reflect.Type]*cStruct)
	if _, ok := m[key]; !ok {
		return
	}

	nm := make(map[reflect.Type]*cStruct, len(m)-1)
	for k, v := range m {
		if k != key {
			nm[k] = v
		}
	}
	sc.m.Store(nm)
}

type tagCache struct {
	lock sync.Mutex
	m    atomic.Value // map[string]*cTag
}

func (tc *tagCache) Get(key string) (c *cTag, found bool) {
	c, found = tc.m.Load().(map[string]*cTag)[key]
	return
}

func (tc *tagCache) Set(key string, value *cTag) {
	m := tc.m.Load().(map[string]*cTag)
	nm := make(map[string]*cTag, len(m)+1)
	for k, v := range m {
		nm[k] = v
	}
	nm[key] = value
	tc.m.Store(nm)
}

type cStruct struct {
	name   string
	fields []*cField
	fn     StructLevelFuncCtx
	// explicitDeps holds the struct-level dependency paths registered via
	// RegisterStructValidationDependencies. A nil entry means none were
	// declared, in which case the struct-level callback is conservatively
	// re-run for any change within the struct.
	explicitDeps    []string
	hasExplicitDeps bool
	// dependents maps a struct namespace (relative to this struct, without a
	// type-name prefix) to the indexes of fields whose tag chains reference
	// it. It is compiled once from the cached cTag chains and powers
	// incremental validation's affected-field resolution.
	dependents map[string][]int
}

type cField struct {
	idx        int
	name       string
	altName    string
	namesEqual bool
	cTags      *cTag
	// deps holds the struct namespaces that tags positioned before the first
	// dive read, relative to the struct lexically containing this field.
	// These are field level dependencies: a change to one of them re-runs this
	// field's own tags.
	deps []string
	// elemDeps holds dependencies of tags applied after the first dive, which
	// execute once per slice/map element. A change to one of them re-runs
	// every element, since the reference is resolved on the containing
	// struct, not on an individual element.
	elemDeps []string
}

type cTag struct {
	tag                  string
	aliasTag             string
	actualAliasTag       string
	param                string
	keys                 *cTag // only populated when using tag's 'keys' and 'endkeys' for map key validation
	next                 *cTag
	fn                   FuncCtx
	typeof               tagType
	hasTag               bool
	hasAlias             bool
	hasParam             bool // true if parameter used eg. eq= where the equal sign has been set
	isBlockEnd           bool // indicates the current tag represents the last validation in the block
	runValidationWhenNil bool
}

func (v *Validate) extractStructCache(current reflect.Value, sName string) *cStruct {
	v.structCache.lock.Lock()
	defer v.structCache.lock.Unlock() // leave as defer! because if inner panics, it will never get unlocked otherwise!

	typ := current.Type()

	// could have been multiple trying to access, but once first is done this ensures struct
	// isn't parsed again.
	cs, ok := v.structCache.Get(typ)
	if ok {
		return cs
	}

	cs = &cStruct{name: sName, fields: make([]*cField, 0), fn: v.structLevelFuncs[typ]}

	if deps, ok := v.structLevelDeps[typ]; ok {
		cs.explicitDeps = deps
		cs.hasExplicitDeps = true
	}

	numFields := current.NumField()
	rules := v.rules[typ]

	var ctag *cTag
	var fld reflect.StructField
	var tag string
	var customName string

	for i := 0; i < numFields; i++ {
		fld = typ.Field(i)

		if !v.privateFieldValidation && !fld.Anonymous && len(fld.PkgPath) > 0 {
			continue
		}

		if rtag, ok := rules[fld.Name]; ok {
			tag = rtag
		} else {
			tag = fld.Tag.Get(v.tagName)
		}

		if tag == skipValidationTag {
			continue
		}

		customName = fld.Name

		if v.hasTagNameFunc {
			name := v.tagNameFunc(fld)
			if len(name) > 0 || v.omitBlankFieldNames {
				customName = name
			}
		}

		// NOTE: cannot use shared tag cache, because tags may be equal, but things like alias may be different
		// and so only struct level caching can be used instead of combined with Field tag caching

		if len(tag) > 0 {
			ctag, _ = v.parseFieldTagsRecursive(tag, fld.Name, "", false)
		} else {
			// even if field doesn't have validations need cTag for traversing to potential inner/nested
			// elements of the field.
			ctag = new(cTag)
		}

		cf := &cField{
			idx:        i,
			name:       fld.Name,
			altName:    customName,
			cTags:      ctag,
			namesEqual: fld.Name == customName,
		}
		cf.deps, cf.elemDeps = extractFieldDependencies(ctag)

		for _, dep := range cf.deps {
			if cs.dependents == nil {
				cs.dependents = make(map[string][]int)
			}
			cs.dependents[dep] = append(cs.dependents[dep], len(cs.fields))
		}

		cs.fields = append(cs.fields, cf)
	}
	v.structCache.Set(typ, cs)
	return cs
}

func (v *Validate) parseFieldTagsRecursive(tag string, fieldName string, alias string, hasAlias bool) (firstCtag *cTag, current *cTag) {
	var t string
	noAlias := len(alias) == 0
	tags := strings.Split(tag, tagSeparator)

	for i := 0; i < len(tags); i++ {
		t = tags[i]
		if noAlias {
			alias = t
		}

		// check map for alias and process new tags, otherwise process as usual
		if tagsVal, found := v.aliases[t]; found {
			if i == 0 {
				firstCtag, current = v.parseFieldTagsRecursive(tagsVal, fieldName, t, true)
			} else {
				next, curr := v.parseFieldTagsRecursive(tagsVal, fieldName, t, true)
				current.next, current = next, curr
			}
			continue
		}

		var prevTag tagType

		if i == 0 {
			current = &cTag{aliasTag: alias, hasAlias: hasAlias, hasTag: true, typeof: typeDefault}
			firstCtag = current
		} else {
			prevTag = current.typeof
			current.next = &cTag{aliasTag: alias, hasAlias: hasAlias, hasTag: true}
			current = current.next
		}

		switch t {
		case diveTag:
			current.typeof = typeDive

		case keysTag:
			current.typeof = typeKeys

			if i == 0 || prevTag != typeDive {
				panic(fmt.Sprintf("'%s' tag must be immediately preceded by the '%s' tag", keysTag, diveTag))
			}

			// need to pass along only keys tag
			// need to increment i to skip over the keys tags
			b := make([]byte, 0, 64)

			i++

			for ; i < len(tags); i++ {
				b = append(b, tags[i]...)
				b = append(b, ',')

				if tags[i] == endKeysTag {
					break
				}
			}

			current.keys, _ = v.parseFieldTagsRecursive(string(b[:len(b)-1]), fieldName, "", false)

		case endKeysTag:
			current.typeof = typeEndKeys

			// if there are more in tags then there was no keysTag defined
			// and an error should be thrown
			if i != len(tags)-1 {
				panic(keysTagNotDefined)
			}
			return

		case omitzero:
			current.typeof = typeOmitZero
			continue

		case omitempty:
			current.typeof = typeOmitEmpty

		case omitnil:
			current.typeof = typeOmitNil

		case structOnlyTag:
			current.typeof = typeStructOnly

		case noStructLevelTag:
			current.typeof = typeNoStructLevel

		default:
			if t == isdefault {
				current.typeof = typeIsDefault
			}
			// if a pipe character is needed within the param you must use the utf8Pipe representation "0x7C"
			orVals := strings.Split(t, orSeparator)

			for j := 0; j < len(orVals); j++ {
				vals := strings.SplitN(orVals[j], tagKeySeparator, 2)
				if noAlias {
					alias = vals[0]
					current.aliasTag = alias
				} else {
					current.actualAliasTag = t
				}

				if j > 0 {
					current.next = &cTag{aliasTag: alias, actualAliasTag: current.actualAliasTag, hasAlias: hasAlias, hasTag: true}
					current = current.next
				}
				current.hasParam = len(vals) > 1

				current.tag = vals[0]
				if len(current.tag) == 0 {
					panic(strings.TrimSpace(fmt.Sprintf(invalidValidation, fieldName)))
				}

				if wrapper, ok := v.validations[current.tag]; ok {
					current.fn = wrapper.fn
					current.runValidationWhenNil = wrapper.runValidationOnNil
				} else if aliasTag, isAlias := v.aliases[current.tag]; isAlias {
					aliasFirst, aliasLast := v.parseFieldTagsRecursive(aliasTag, fieldName, current.tag, true)

					current.tag = aliasFirst.tag
					current.fn = aliasFirst.fn
					current.runValidationWhenNil = aliasFirst.runValidationWhenNil
					current.hasParam = aliasFirst.hasParam
					current.param = aliasFirst.param
					current.typeof = aliasFirst.typeof
					current.hasAlias = true

					if aliasFirst.next != nil {
						nextInChain := current.next
						current.next = aliasFirst.next
						aliasLast.next = nextInChain
						aliasLast.isBlockEnd = false
						current = aliasLast
					}
				} else {
					panic(strings.TrimSpace(fmt.Sprintf(undefinedValidation, current.tag, fieldName)))
				}

				if len(orVals) > 1 {
					current.typeof = typeOr
				}

				if len(vals) > 1 {
					current.param = strings.ReplaceAll(strings.ReplaceAll(vals[1], utf8HexComma, ","), utf8Pipe, "|")
				}
			}
			current.isBlockEnd = true
		}
	}
	return
}

func (v *Validate) fetchCacheTag(tag string) *cTag {
	// find cached tag
	ctag, found := v.tagCache.Get(tag)
	if !found {
		v.tagCache.lock.Lock()
		defer v.tagCache.lock.Unlock()

		// could have been multiple trying to access, but once first is done this ensures tag
		// isn't parsed again.
		ctag, found = v.tagCache.Get(tag)
		if !found {
			ctag, _ = v.parseFieldTagsRecursive(tag, "", "", false)
			v.tagCache.Set(tag, ctag)
		}
	}
	return ctag
}

// diveWildcard marks "any element of the slice/array/map currently being
// dived into" within a compiled dependency path.
const (
	wildcardIndexName = "*"
	diveWildcard      = leftBracket + wildcardIndexName + rightBracket
)

// sameStructFieldDepsTags enumerates built-in tags whose parameter references
// a field on the same struct as the field being validated.
var sameStructFieldDepsTags = map[string]struct{}{
	"eqfield":                       {},
	"nefield":                       {},
	"gtfield":                       {},
	"gtefield":                      {},
	"ltfield":                       {},
	"ltefield":                      {},
	"fieldcontains":                 {},
	"fieldexcludes":                 {},
	"postcode_iso3166_alpha2_field": {},
}

// crossStructFieldDepsTags enumerates the "*csfield" tags, whose parameter
// namespaces other structs (typically reached through an embedded or nested
// field). At execution time the param is resolved from the current parent
// struct, so the compiled dependency is kept relative to the containing
// struct just like the same-struct tags.
var crossStructFieldDepsTags = map[string]struct{}{
	"eqcsfield":  {},
	"necsfield":  {},
	"gtcsfield":  {},
	"gtecsfield": {},
	"ltcsfield":  {},
	"ltecsfield": {},
}

// fieldListDepsTags take one or more field references as their whole param.
var fieldListDepsTags = map[string]struct{}{
	requiredWithTag:       {},
	requiredWithAllTag:    {},
	requiredWithoutTag:    {},
	requiredWithoutAllTag: {},
	excludedWithTag:       {},
	excludedWithAllTag:    {},
	excludedWithoutTag:    {},
	excludedWithoutAllTag: {},
}

// fieldValueDepsTags take alternating field/value pairs; only the entries at
// even positions name fields.
var fieldValueDepsTags = map[string]struct{}{
	requiredIfTag:     {},
	requiredUnlessTag: {},
	excludedIfTag:     {},
	excludedUnlessTag: {},
	skipUnlessTag:     {},
}

// extractFieldDependencies compiles the statically known field dependencies of
// a field's cached tag chain into struct namespaces relative to the struct
// lexically containing the field, splitting them by scope:
//
//   - fieldDeps collects tags positioned before the first dive. A change to
//     one of them re-runs the field's own tags.
//   - elementDeps collects tags at or after the first dive. They execute once
//     per element but still resolve their params on the containing struct, so
//     a change re-runs every element of the dive'd collection.
//
// Concrete indexes are wildcarded, e.g. "Lines[0].Amount" becomes
// "Lines[*].Amount". Custom validators whose dependencies cannot be inferred
// from tags contribute nothing here; callers declare them explicitly instead.
func extractFieldDependencies(ct *cTag) (fieldDeps []string, elementDeps []string) {
	fieldSeen := make(map[string]struct{})
	elementSeen := make(map[string]struct{})
	inDive := false

	add := func(param string) {
		if len(param) == 0 {
			return
		}

		dep := wildcardIndexes(param)

		if inDive {
			if _, ok := elementSeen[dep]; ok {
				return
			}
			elementSeen[dep] = struct{}{}
			elementDeps = append(elementDeps, dep)
			return
		}

		if _, ok := fieldSeen[dep]; ok {
			return
		}
		fieldSeen[dep] = struct{}{}
		fieldDeps = append(fieldDeps, dep)
	}

	var walk func(cur *cTag)
	walk = func(cur *cTag) {
		for ; cur != nil; cur = cur.next {
			switch cur.typeof {
			case typeDive:
				inDive = true
				continue
			case typeKeys:
				if cur.keys != nil {
					walk(cur.keys)
				}
				continue
			case typeEndKeys:
				continue
			}

			if !cur.hasTag || len(cur.tag) == 0 {
				continue
			}

			if _, ok := sameStructFieldDepsTags[cur.tag]; ok {
				add(cur.param)
				continue
			}

			if _, ok := crossStructFieldDepsTags[cur.tag]; ok {
				add(cur.param)
				continue
			}

			if _, ok := fieldListDepsTags[cur.tag]; ok {
				for _, param := range parseOneOfParam2(cur.param) {
					add(param)
				}
				continue
			}

			if _, ok := fieldValueDepsTags[cur.tag]; ok {
				params := parseOneOfParam2(cur.param)
				for i := 0; i+1 < len(params); i += 2 {
					add(params[i])
				}
			}
		}
	}

	walk(ct)
	return fieldDeps, elementDeps
}

// wildcardIndexes replaces concrete slice indexes such as [2] with the [*]
// wildcard so that a compiled dependency matches every element of a slice.
func wildcardIndexes(ns string) string {
	if !strings.ContainsRune(ns, '[') {
		return ns
	}

	var b strings.Builder
	b.Grow(len(ns))

	for i := 0; i < len(ns); i++ {
		if ns[i] != leftBracket[0] {
			b.WriteByte(ns[i])
			continue
		}

		end := strings.IndexByte(ns[i:], rightBracket[0])
		if end < 0 {
			b.WriteString(ns[i:])
			break
		}

		inside := ns[i+1 : i+end]
		if len(inside) > 0 {
			numeric := true
			for j := 0; j < len(inside); j++ {
				if inside[j] < '0' || inside[j] > '9' {
					numeric = false
					break
				}
			}
			if numeric {
				b.WriteString(diveWildcard)
				i += end
				continue
			}
		}

		b.WriteString(ns[i : i+end+1])
		i += end
	}

	return b.String()
}
