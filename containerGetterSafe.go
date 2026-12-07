package di

import (
	"fmt"
	"reflect"
	"sync/atomic"
)

// SafeGet retrieves an object from the Container.
// The object has to belong to the Container or one of its parents.
// If the object does not already exist, it is created and saved in the Container.
// If the object can not be created, it returns an error.
//
// There are different ways to retrieve an object.
//   - From its name: ctn.SafeGet("object-name")
//   - From its definition: ctn.SafeGet(objectDef) or ctn.SafeGet(objectDefPtr) - only with the EnhancedBuilder
//   - From its index: ctn.SafeGet(objectDef.Index()) - only with the EnhancedBuilder
//   - From its type: ctn.SafeGet(reflect.typeOf(MyObject{})) - only if objectDef.Is includes the given type
//     In case there are more than one definition matching the given type,
//     the chosen one is the last definition inserted in the builder.
//
// A concurrent construction cycle in the same actual scope is returned as an
// error wrapping ErrDependencyCycle (see DependencyCycleError). Callers
// waiting on the same failed attempt receive that attempt's error; they do
// not restart the Build themselves. A later explicit SafeGet retries the
// construction in a fresh attempt.
func (ctn Container) SafeGet(in interface{}) (interface{}, error) {
	var index int

	switch v := in.(type) {
	case int:
		index = v
	case Def:
		index = v.Index()
	case *Def:
		index = v.Index()
	case string:
		var ok bool
		index, ok = ctn.core.indexesByName[v]
		if !ok {
			return nil, fmt.Errorf("could not get `%s` because the definition does not exist", v)
		}
	case reflect.Type:
		indexes := ctn.core.indexesByType[v]
		if len(indexes) == 0 {
			return nil, fmt.Errorf("could not get type `%s` because it is not defined", v)
		}
		index = indexes[len(indexes)-1]
	}

	if index < 0 || index >= len(ctn.core.definitionScopeLevels) {
		return nil, fmt.Errorf("could not get index `%d` because it does not exist", index)
	}

	// Finding the right core.
	inputCore := ctn.core
	core := ctn.core

	if core.definitionScopeLevels[index] != core.scopeLevel {
		for core.definitionScopeLevels[index] != core.scopeLevel {
			core = core.parent

			if core == nil {
				return nil, fmt.Errorf(
					"could not get `%s` because it requires `%s` scope which does not match this container scope or any of its parents scope",
					inputCore.definitions[index].Name,
					inputCore.definitions[index].Scope,
				)
			}
		}
	}

	if atomic.LoadInt32(&core.isBuilt[index]) == 1 {
		return core.objects[index], nil // Try to fetch an already built object as quickly as possible.
	}

	if inputCore != core {
		ctn.core = core
		ctn.builtList = make([]int, 0, 10) // Reset the builtList if the scope changed.
	}

	// Make this retrieval chain independent of the shared root builtList
	// backing array so concurrent calls on the same Container can not race
	// or corrupt each other's synchronous cycle chain.
	ctn.builtList = privateBuiltList(ctn.builtList)

	// Retrieve the definition.
	def := core.definitions[index]

	// Synchronous recursive cycle detection on this call chain.
	if len(ctn.builtList) > 0 {
		for _, builtIndex := range ctn.builtList {
			if builtIndex == index {
				return nil, formatCycleError(ctn, index)
			}
		}
	}

	// Handle unshared objects.
	if def.Unshared {
		obj, err := buildObject(def.Build, ctn, index, def.Name)

		if err != nil {
			return nil, fmt.Errorf("could not build `%s`: %+v", def.Name, err)
		}

		if def.Close == nil {
			return obj, nil
		}

		core.m.Lock()
		if core.closed {
			core.m.Unlock()
			err := closeObject(obj, def.Close, def.Name)
			return nil, formatBuiltOnClosedContainerError(def, err)
		}
		core.unshared = append(core.unshared, obj)
		core.unsharedIndex = append(core.unsharedIndex, index)
		if len(ctn.builtList) == 0 {
			core.dependencies.AddVertex(-len(core.unshared))
		} else {
			core.dependencies.AddEdge(ctn.builtList[len(ctn.builtList)-1], -len(core.unshared))
		}
		core.m.Unlock()

		return obj, nil
	}

	// Handle shared objects.
	core.m.Lock()
	if core.closed {
		core.m.Unlock()
		return nil, fmt.Errorf(
			"could not get `%s` because the container has been deleted", def.Name,
		)
	}

	if atomic.LoadInt32(&core.isBuilt[index]) == 1 { // Check again if the object was created, with the lock this time.
		core.m.Unlock()
		return core.objects[index], nil
	}

	if attempt := core.building[index]; attempt != nil {
		core.m.Unlock()

		// Record the cross-attempt wait relationship and detect a cycle
		// between independent construction calls in the same scope.
		if cycleErr := recordWaitEdge(ctn.attempt, attempt); cycleErr != nil {
			return nil, cycleErr
		}

		// Wait for this exact attempt and return its result. This caller is
		// attached to the current construction try: if it fails, the same
		// failure is returned here instead of re-running the Build. A fresh
		// attempt only starts on a later explicit Get/SafeGet.
		<-attempt.done
		return attempt.result()
	}

	attempt := newBuildAttempt(index, core)
	core.building[index] = attempt // Mark the object as building.
	core.m.Unlock()                // And release the lock as it can take a while to create the object.

	// This attempt is the current construction for the Container passed to
	// the Build function. Nested Get/SafeGet calls made by the factory can
	// therefore attribute their cross-attempt waits to this attempt.
	ctn.attempt = attempt

	// Building the shared object.
	obj, err := buildObject(def.Build, ctn, index, def.Name)

	core.m.Lock()

	if attempt.isFinalized() {
		// The attempt was aborted by concurrent cycle detection while its
		// Build function was running. The build has since returned (usually
		// after propagating the cycle error). Do not cache anything and
		// return the recognizable cycle reason.
		if core.building[index] == attempt {
			core.building[index] = nil
		}
		core.m.Unlock()

		return attempt.result()
	}

	if err != nil {
		// The object could not be created. Remove the building attempt from
		// the container and terminate it so all waiters receive this failure.
		// The name is not permanently marked as failed: an explicit later
		// SafeGet creates a new attempt.
		if core.building[index] == attempt {
			core.building[index] = nil
		}
		core.m.Unlock()

		attempt.finish(nil, err)
		return nil, err
	}

	if core.closed {
		// The container has been deleted while the object was being built.
		// The newly created object needs to be closed, and it will not be returned.
		if core.building[index] == attempt {
			core.building[index] = nil
		}
		core.m.Unlock()

		closeErr := closeObject(obj, def.Close, def.Name)
		formattedErr := formatBuiltOnClosedContainerError(def, closeErr)
		attempt.finish(nil, formattedErr)
		return nil, formattedErr
	}

	if len(ctn.builtList) == 0 {
		core.dependencies.AddVertex(index)
	} else {
		core.dependencies.AddEdge(ctn.builtList[len(ctn.builtList)-1], index)
	}
	core.objects[index] = obj
	atomic.StoreInt32(&core.isBuilt[index], 1)
	if core.building[index] == attempt {
		core.building[index] = nil
	}
	core.m.Unlock()

	attempt.finish(obj, nil)

	return obj, nil
}
