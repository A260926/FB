package graphql

import (
	"fmt"
	"reflect"

	"github.com/graphql-go/graphql/gqlerrors"
	"github.com/graphql-go/graphql/language/ast"
)

// planUsesBatch reports whether this plan can reach any BatchResolve
// field. Ordinary schemas — those with no BatchResolve anywhere in the
// schema — always use the original executor, preserving prior behavior.
func planUsesBatch(p *Plan) bool {
	if !p.schemaHasBatch {
		return false
	}
	var walk func(sp *selectionPlan) bool
	walk = func(sp *selectionPlan) bool {
		if sp == nil {
			return false
		}
		for _, fp := range sp.fields {
			if fp.fieldDef != nil && fp.fieldDef.BatchResolve != nil {
				return true
			}
			// Abstract returns are planned lazily, per concrete type, at
			// execute time, so nested batch fields there can't be seen
			// without the exponential expansion the planner avoids. The
			// layered executor understands abstract values and will use
			// BatchResolve wherever the concrete definition provides it.
			if fp.fieldDef != nil {
				switch unwrapNamedType(fp.returnType).(type) {
				case *Interface, *Union:
					return true
				}
			}
			if fp.sub != nil && walk(fp.sub) {
				return true
			}
		}
		return false
	}
	return walk(p.root)
}

// schemaHasBatchResolve scans the schema's object and interface fields
// once, at plan time, for any BatchResolve function. This keeps the
// layered executor strictly opt-in: a schema that never configures
// BatchResolve executes exactly as before.
func schemaHasBatchResolve(schema Schema) bool {
	has := func(fields FieldDefinitionMap) bool {
		for _, f := range fields {
			if f != nil && f.BatchResolve != nil {
				return true
			}
		}
		return false
	}
	for _, ttype := range schema.typeMap {
		switch tt := ttype.(type) {
		case *Object:
			if has(tt.Fields()) {
				return true
			}
		case *Interface:
			if has(tt.Fields()) {
				return true
			}
		}
	}
	return false
}

// batchPosition models one value position in the response tree. Positions
// form the null-propagation chain: a failure at a non-null position climbs
// to the nearest nullable ancestor, nulls it, and cancels its descendants.
// List indices are represented as positions too, but they never introduce
// a new execution layer.
type batchPosition struct {
	write    func(interface{})
	nullable bool
	parent   *batchPosition
	alive    bool
}

func (p *batchPosition) isAlive() bool {
	for p != nil {
		if !p.alive {
			return false
		}
		p = p.parent
	}
	return true
}

// batchFrame is an object value whose selection set contributes field
// occurrences to the next layer.
type batchFrame struct {
	sp         *selectionPlan
	source     interface{}
	parentType *Object
	path       *ResponsePath
	result     map[string]interface{}
	pos        *batchPosition
}

// batchOccurrence is one field appearance in one layer.
type batchOccurrence struct {
	fp         *fieldPlan
	parentType *Object
	source     interface{}
	path       *ResponsePath
	args       map[string]interface{}
	info       ResolveInfo
	pos        *batchPosition
	extFinish  resolveFieldFinishFuncHandler

	// frames collects the object values this occurrence produced for
	// the next layer, in list-index order. They are appended to the
	// next layer only after every group in the current layer settles.
	frames []*batchFrame
}

type batchGroup struct {
	fieldDef *FieldDefinition
	occs     []*batchOccurrence
}

// batchExecution holds all per-request state for the layered executor.
// Nothing here is stored on the reusable Plan.
type batchExecution struct {
	eCtx     *executionContext
	dataNull bool

	// frameSink is the occurrence currently being completed; object
	// values produced during that completion append their frames here.
	// Execution is serial, so a single transient pointer is enough.
	frameSink *[]*batchFrame
}

func executeBatchOperation(eCtx *executionContext, plan *Plan, root interface{}) map[string]interface{} {
	if plan.root == nil {
		return map[string]interface{}{}
	}
	if root == nil {
		root = map[string]interface{}{}
	}
	b := &batchExecution{eCtx: eCtx}
	rootMap := map[string]interface{}{}
	rootFrame := &batchFrame{
		sp:         plan.root,
		source:     root,
		parentType: plan.rootType,
		path:       nil,
		result:     rootMap,
	}

	if plan.isMutation {
		// Root fields are barriers: complete the previous root field
		// and its whole subtree (including thunks and batches) before
		// invoking the next root resolver.
		for _, fp := range plan.root.fields {
			if fp.skipPredicate != nil && !fp.skipPredicate(eCtx.VariableValues) {
				continue
			}
			if fp.fieldDef == nil {
				continue
			}
			// A fresh sink per root field: nulling one root subtree
			// never cancels a sibling root field.
			parentPos := b.rootSink()
			occ := b.makeOccurrence(fp, plan.rootType, root, nil, parentPos, rootMap)
			b.runOccurrences([]*batchOccurrence{occ})
		}
	} else {
		rootFrame.pos = b.rootSink()
		b.runOccurrences(b.frameOccurrences([]*batchFrame{rootFrame}))
	}

	if b.dataNull {
		return nil
	}
	return rootMap
}

// runOccurrences processes one layer (and all subsequent layers). All
// occurrences are collected before any batch group runs; groups run in
// order of first appearance, and no next-layer work starts until every
// group in this layer has settled.
func (b *batchExecution) runOccurrences(occs []*batchOccurrence) {
	for len(occs) > 0 {
		var groups []*batchGroup
		groupIndex := map[*FieldDefinition]int{}
		for _, occ := range occs {
			if !occ.pos.isAlive() {
				continue
			}
			def := occ.fp.fieldDef
			if def.BatchResolve != nil {
				idx, ok := groupIndex[def]
				if !ok {
					idx = len(groups)
					groupIndex[def] = idx
					groups = append(groups, &batchGroup{fieldDef: def})
				}
				groups[idx].occs = append(groups[idx].occs, occ)
				continue
			}
			b.resolveNormal(occ)
		}

		for _, g := range groups {
			b.runBatchGroup(g)
		}

		// Assemble the next layer in response-tree order: each
		// occurrence contributes the object frames it produced (in
		// list-index order) at the point where that occurrence appears
		// in the current layer.
		var frames []*batchFrame
		for _, occ := range occs {
			frames = append(frames, occ.frames...)
		}
		occs = b.frameOccurrences(frames)
	}
}

// rootSink returns a distinct nullable position that backs one root
// field. Reaching it means a non-null root field failed, so the whole
// data payload becomes null. Each root field gets its own sink so
// nulling one root subtree never cancels its siblings.
func (b *batchExecution) rootSink() *batchPosition {
	return &batchPosition{
		nullable: true,
		alive:    true,
		write: func(interface{}) {
			b.dataNull = true
		},
	}
}

// frameOccurrences expands object frames into source-ordered field
// occurrences for the next layer. Parents are visited in response-tree
// order; list indices were appended to frame order when the list was
// completed, so index order is preserved too.
func (b *batchExecution) frameOccurrences(frames []*batchFrame) []*batchOccurrence {
	var out []*batchOccurrence
	for _, fr := range frames {
		if fr == nil || fr.sp == nil || !fr.pos.isAlive() {
			continue
		}
		source := fr.source
		if source == nil {
			source = map[string]interface{}{}
		}
		for _, fp := range fr.sp.fields {
			if fp.skipPredicate != nil && !fp.skipPredicate(b.eCtx.VariableValues) {
				continue
			}
			if fp.fieldDef == nil {
				continue
			}
			out = append(out, b.makeOccurrence(fp, fr.parentType, source, fr.path, fr.pos, fr.result))
		}
	}
	return out
}

func (b *batchExecution) makeOccurrence(fp *fieldPlan, parentType *Object, source interface{}, path *ResponsePath, parentPos *batchPosition, resultMap map[string]interface{}) *batchOccurrence {
	fieldPath := path.WithKey(fp.responseKey)
	fieldPos := &batchPosition{
		nullable: !isNonNullType(fp.returnType),
		parent:   parentPos,
		alive:    true,
		write: func(v interface{}) {
			resultMap[fp.responseKey] = v
		},
	}
	args := b.fieldArgs(fp)
	info := ResolveInfo{
		FieldName:      fp.fieldName,
		FieldASTs:      fp.fieldASTs,
		Path:           fieldPath,
		ReturnType:     fp.returnType,
		ParentType:     parentType,
		Schema:         b.eCtx.Schema,
		Fragments:      b.eCtx.Fragments,
		RootValue:      b.eCtx.Root,
		Operation:      b.eCtx.Operation,
		VariableValues: b.eCtx.VariableValues,
	}
	return &batchOccurrence{
		fp:         fp,
		parentType: parentType,
		source:     source,
		path:       fieldPath,
		args:       args,
		info:       info,
		pos:        fieldPos,
	}
}

func (b *batchExecution) fieldArgs(fp *fieldPlan) map[string]interface{} {
	switch {
	case fp.args.hasVariables:
		args := getArgumentValues(fp.args.fieldDefArgs, fp.args.argASTs, b.eCtx.VariableValues)
		if args == nil {
			return map[string]interface{}{}
		}
		return args
	case fp.args.static != nil:
		args := make(map[string]interface{}, len(fp.args.static))
		for k, v := range fp.args.static {
			args[k] = v
		}
		return args
	default:
		return map[string]interface{}{}
	}
}

func (b *batchExecution) resolveNormal(occ *batchOccurrence) {
	resolveFn := occ.fp.fieldDef.Resolve
	if resolveFn == nil {
		resolveFn = DefaultResolveFn
	}

	var finish resolveFieldFinishFuncHandler
	if len(b.eCtx.Schema.extensions) > 0 {
		var extErrs []gqlerrors.FormattedError
		extErrs, finish = handleExtensionsResolveFieldDidStart(b.eCtx.Schema.extensions, b.eCtx, &occ.info)
		if len(extErrs) != 0 {
			b.eCtx.Errors = append(b.eCtx.Errors, extErrs...)
		}
	}

	result, err := invokeResolve(resolveFn, ResolveParams{
		Source:  occ.source,
		Args:    occ.args,
		Info:    occ.info,
		Context: b.eCtx.Context,
	})
	if finish != nil {
		if extErrs := finish(result, err); len(extErrs) != 0 {
			b.eCtx.Errors = append(b.eCtx.Errors, extErrs...)
		}
	}
	if err != nil {
		b.recordError(err, occ.path, occ.fp.fieldASTs)
		b.failAt(occ.pos)
		return
	}
	b.completeAndWrite(occ, result)
}

func (b *batchExecution) completeAndWrite(occ *batchOccurrence, value interface{}) {
	frameStart := len(occ.frames)
	b.frameSink = &occ.frames
	// Completion may invoke user code (thunks, IsTypeOf, ResolveType,
	// scalar Serialize). Convert any escape into a normal field error.
	deferred := true
	defer func() {
		b.frameSink = nil
		if deferred {
			occ.frames = occ.frames[:frameStart]
			if r := recover(); r != nil {
				b.recordError(toError(r), occ.path, occ.fp.fieldASTs)
				b.failAt(occ.pos)
			}
		}
	}()
	v, ok := b.completeValue(occ.fp, occ.pos, occ.path, occ.fp.fieldASTs, occ.info, occ.fp.returnType, value)
	if ok {
		if occ.pos.isAlive() {
			occ.pos.write(v)
		}
	} else {
		// A failed value contributes no child work; drop any frames
		// collected before the failure surfaced.
		occ.frames = occ.frames[:frameStart]
	}
	deferred = false
}

func (b *batchExecution) runBatchGroup(g *batchGroup) {
	var live []*batchOccurrence
	for _, occ := range g.occs {
		if occ.pos.isAlive() {
			live = append(live, occ)
		}
	}
	if len(live) == 0 {
		return
	}
	params := make([]ResolveParams, len(live))
	for i, occ := range live {
		if len(b.eCtx.Schema.extensions) > 0 {
			var extErrs []gqlerrors.FormattedError
			extErrs, occ.extFinish = handleExtensionsResolveFieldDidStart(b.eCtx.Schema.extensions, b.eCtx, &occ.info)
			if len(extErrs) != 0 {
				b.eCtx.Errors = append(b.eCtx.Errors, extErrs...)
			}
		}
		params[i] = ResolveParams{
			Source:  occ.source,
			Args:    occ.args,
			Info:    occ.info,
			Context: b.eCtx.Context,
		}
	}

	results, batchErr := invokeBatch(g.fieldDef.BatchResolve, params)
	if batchErr != nil {
		b.failBatchGroup(live, batchErr)
		return
	}
	if len(results) != len(live) {
		b.failBatchGroup(live, fmt.Errorf(
			"batch result count mismatch: got %d results for %d inputs",
			len(results), len(live)))
		return
	}

	for i, occ := range live {
		res := results[i]
		if occ.extFinish != nil {
			if extErrs := occ.extFinish(res.Value, res.Error); len(extErrs) != 0 {
				b.eCtx.Errors = append(b.eCtx.Errors, extErrs...)
			}
		}
		if res.Error != nil {
			if !occ.pos.isAlive() {
				continue
			}
			b.recordError(res.Error, occ.path, occ.fp.fieldASTs)
			b.failAt(occ.pos)
			continue
		}
		if !occ.pos.isAlive() {
			continue
		}
		b.completeAndWrite(occ, res.Value)
	}
}

// failBatchGroup fails every occurrence that was supplied to the batch.
// A whole-batch error or count mismatch is a failure of each input, so an
// error is recorded for every input even if an earlier propagation has
// already nulled a shared ancestor.
func (b *batchExecution) failBatchGroup(live []*batchOccurrence, err error) {
	for _, occ := range live {
		if occ.extFinish != nil {
			if extErrs := occ.extFinish(nil, err); len(extErrs) != 0 {
				b.eCtx.Errors = append(b.eCtx.Errors, extErrs...)
			}
		}
		b.recordError(err, occ.path, occ.fp.fieldASTs)
		b.failAt(occ.pos)
	}
}

// completeValue produces the completed value for one position without
// writing it; the caller writes on success. On failure the error has
// already been recorded and null propagation performed.
func (b *batchExecution) completeValue(fp *fieldPlan, pos *batchPosition, path *ResponsePath, asts []*ast.Field, info ResolveInfo, t Type, value interface{}) (interface{}, bool) {
	// Materialize thunks in this layer. Ordinary resolvers may return
	// the classic func() (interface{}, error) form; batch values may
	// use it too. Resolve any transitive thunks before deciding
	// nullability so later items in this layer are never missed.
	for {
		rv := reflect.ValueOf(value)
		if !rv.IsValid() || rv.Kind() != reflect.Func {
			break
		}
		thunk, ok := value.(func() (interface{}, error))
		if !ok {
			b.recordError(gqlerrors.NewFormattedError("Error resolving func. Expected `func() (interface{}, error)` signature"), path, asts)
			b.failAt(pos)
			return nil, false
		}
		v, err := invokeThunk(thunk)
		if err != nil {
			b.recordError(err, path, asts)
			b.failAt(pos)
			return nil, false
		}
		value = v
	}

	if rt, ok := t.(*NonNull); ok {
		inner, ok := b.completeValue(fp, pos, path, asts, info, rt.OfType, value)
		if !ok {
			return nil, false
		}
		if inner == nil {
			b.recordNonNullError(info, path, asts)
			b.failAt(pos)
			return nil, false
		}
		return inner, true
	}

	if isNullish(value) {
		return nil, true
	}

	switch rt := t.(type) {
	case *List:
		resultVal := reflect.ValueOf(value)
		if resultVal.Kind() == reflect.Ptr {
			if resultVal.IsNil() {
				return nil, true
			}
			resultVal = resultVal.Elem()
		}
		if !resultVal.IsValid() || !isIterable(value) {
			parentTypeName := ""
			if info.ParentType != nil {
				parentTypeName = info.ParentType.Name()
			}
			err := fmt.Errorf("User Error: expected iterable, but did not find one for field %v.%v.", parentTypeName, info.FieldName)
			b.recordError(err, path, asts)
			b.failAt(pos)
			return nil, false
		}
		completed := make([]interface{}, resultVal.Len())
		for i := 0; i < resultVal.Len(); i++ {
			idx := i
			itemPos := &batchPosition{
				nullable: !isNonNullType(rt.OfType),
				parent:   pos,
				alive:    true,
				write: func(v interface{}) {
					completed[idx] = v
				},
			}
			item, ok := b.completeValue(fp, itemPos, path.WithKey(idx), asts, info, rt.OfType, resultVal.Index(i).Interface())
			if ok {
				if itemPos.isAlive() {
					itemPos.write(item)
				}
			}
			// The enclosing list's position failed: a non-null item
			// error nulled the list. Its remaining items need no work.
			if !pos.isAlive() {
				return nil, false
			}
		}
		return completed, true

	case *Scalar:
		return completeLeafValue(rt, value), true

	case *Enum:
		return completeLeafValue(rt, value), true

	case *Union:
		return b.completeAbstractValue(fp, pos, path, asts, info, rt, value)

	case *Interface:
		return b.completeAbstractValue(fp, pos, path, asts, info, rt, value)

	case *Object:
		if rt.IsTypeOf != nil {
			ok, err := invokeIsTypeOf(rt.IsTypeOf, IsTypeOfParams{Value: value, Info: info, Context: b.eCtx.Context})
			if err != nil {
				b.recordError(err, path, asts)
				b.failAt(pos)
				return nil, false
			}
			if !ok {
				b.recordError(gqlerrors.NewFormattedError(
					fmt.Sprintf(`Expected value of type "%v" but got: %T.`, rt, value),
				), path, asts)
				b.failAt(pos)
				return nil, false
			}
		}
		return b.newObjectFrame(fp.sub, rt, value, path, pos), true
	}

	err := invariantf(false, `Cannot complete value of unexpected type "%v."`, t)
	if err != nil {
		b.recordError(err, path, asts)
		b.failAt(pos)
	}
	return nil, false
}

func (b *batchExecution) newObjectFrame(sp *selectionPlan, parentType *Object, value interface{}, path *ResponsePath, pos *batchPosition) map[string]interface{} {
	resultMap := map[string]interface{}{}
	if sp != nil && b.frameSink != nil {
		*b.frameSink = append(*b.frameSink, &batchFrame{
			sp:         sp,
			source:     value,
			parentType: parentType,
			path:       path,
			result:     resultMap,
			pos:        pos,
		})
	}
	return resultMap
}

func (b *batchExecution) completeAbstractValue(fp *fieldPlan, pos *batchPosition, path *ResponsePath, asts []*ast.Field, info ResolveInfo, abstractType Abstract, value interface{}) (interface{}, bool) {
	rtParams := ResolveTypeParams{Value: value, Info: info, Context: b.eCtx.Context}
	var runtimeType *Object
	var err error
	switch at := abstractType.(type) {
	case *Union:
		if at.ResolveType != nil {
			runtimeType, err = invokeResolveType(at.ResolveType, rtParams)
		} else {
			runtimeType, err = invokeResolveType(defaultResolveTypeFnValue(rtParams, abstractType), rtParams)
		}
	case *Interface:
		if at.ResolveType != nil {
			runtimeType, err = invokeResolveType(at.ResolveType, rtParams)
		} else {
			runtimeType, err = invokeResolveType(defaultResolveTypeFnValue(rtParams, abstractType), rtParams)
		}
	}
	if err != nil {
		b.recordError(err, path, asts)
		b.failAt(pos)
		return nil, false
	}
	if runtimeType == nil {
		err := invariantf(false,
			`Abstract type %v must resolve to an Object type at runtime for field %v.%v with value "%v", received "%v".`,
			abstractType, info.ParentType, info.FieldName, value, runtimeType)
		if err != nil {
			b.recordError(err, path, asts)
		}
		b.failAt(pos)
		return nil, false
	}
	if !b.eCtx.Schema.IsPossibleType(abstractType, runtimeType) {
		b.recordError(gqlerrors.NewFormattedError(
			fmt.Sprintf(`Runtime Object type "%v" is not a possible type for "%v".`, runtimeType, abstractType),
		), path, asts)
		b.failAt(pos)
		return nil, false
	}
	var sp *selectionPlan
	if b.eCtx.plan != nil {
		sp = b.eCtx.plan.abstractAlternative(fp, runtimeType)
	}
	return b.newObjectFrame(sp, runtimeType, value, path, pos), true
}

// defaultResolveTypeFnValue adapts the existing resolver to the safe
// invocation shape used by the layered executor.
func defaultResolveTypeFnValue(p ResolveTypeParams, abstractType Abstract) ResolveTypeFn {
	return func(ResolveTypeParams) *Object {
		return defaultResolveTypeFn(p, abstractType)
	}
}

func (b *batchExecution) recordError(err interface{}, path *ResponsePath, asts []*ast.Field) {
	located := NewLocatedErrorWithPath(err, FieldASTsToNodeASTs(asts), path.AsArray())
	b.eCtx.Errors = append(b.eCtx.Errors, gqlerrors.FormatError(located))
}

func (b *batchExecution) recordNonNullError(info ResolveInfo, path *ResponsePath, asts []*ast.Field) {
	b.recordError(fmt.Errorf("Cannot return null for non-nullable field %v.%v.", info.ParentType, info.FieldName), path, asts)
}

// failAt nulls the nearest nullable ancestor of pos and cancels that
// subtree. At the root this nulls the entire data payload.
func (b *batchExecution) failAt(pos *batchPosition) {
	p := pos
	for p != nil && !p.nullable {
		p = p.parent
	}
	if p == nil {
		b.dataNull = true
		return
	}
	p.write(nil)
	p.alive = false
}

func isNonNullType(t Type) bool {
	_, ok := t.(*NonNull)
	return ok
}

func toError(r interface{}) error {
	if err, ok := r.(error); ok {
		return err
	}
	return fmt.Errorf("%v", r)
}

func invokeResolve(fn FieldResolveFn, p ResolveParams) (result interface{}, err error) {
	defer func() {
		if r := recover(); r != nil {
			result = nil
			err = toError(r)
		}
	}()
	return fn(p)
}

func invokeThunk(fn func() (interface{}, error)) (result interface{}, err error) {
	defer func() {
		if r := recover(); r != nil {
			result = nil
			err = toError(r)
		}
	}()
	return fn()
}

func invokeBatch(fn BatchResolveFn, params []ResolveParams) (results []BatchResult, err error) {
	deferred := true
	defer func() {
		if deferred {
			if r := recover(); r != nil {
				results = nil
				err = toError(r)
			}
		}
	}()
	results, err = fn(params)
	deferred = false
	return results, err
}

func invokeIsTypeOf(fn IsTypeOfFn, p IsTypeOfParams) (ok bool, err error) {
	deferred := true
	defer func() {
		if deferred {
			if r := recover(); r != nil {
				ok = false
				err = toError(r)
			}
		}
	}()
	ok = fn(p)
	deferred = false
	return ok, nil
}

func invokeResolveType(fn ResolveTypeFn, p ResolveTypeParams) (rt *Object, err error) {
	deferred := true
	defer func() {
		if deferred {
			if r := recover(); r != nil {
				rt = nil
				err = toError(r)
			}
		}
	}()
	rt = fn(p)
	deferred = false
	return rt, nil
}
