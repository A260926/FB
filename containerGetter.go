package di

import (
	"fmt"
	"reflect"
	"sync/atomic"
)

// Get retrieves an object from the Container.
// The object has to belong to the Container or one of its parents.
// If the object does not already exist, it is created and saved in the Container.
// If the object can not be created, it panics.
//
// There are different ways to retrieve an object.
//   - From its name: ctn.Get("object-name")
//   - From its definition: ctn.Get(objectDef) or ctn.Get(objectDefPtr) - only with the EnhancedBuilder
//   - From its index: ctn.Get(objectDef.Index()) - only with the EnhancedBuilder
//   - From its type: ctn.Get(reflect.typeOf(MyObject{})) - only if objectDef.Is includes the given type
//     In case there are more than one definition matching the given type,
//     the chosen one is the last definition inserted in the builder.
//
// Concurrent construction cycles between independent Get calls in the same
// actual scope are detected dynamically. In that case Get panics with an error
// that wraps ErrDependencyCycle (see DependencyCycleError), so the panic can be
// recognized with errors.Is after recovery.
func (ctn Container) Get(in interface{}) interface{} {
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
			panic(fmt.Errorf("could not get `%s` because the definition does not exist", v))
		}
	case reflect.Type:
		indexes := ctn.core.indexesByType[v]
		if len(indexes) == 0 {
			panic(fmt.Errorf("could not get type `%s` because it is not defined", v))
		} else {
			index = indexes[len(indexes)-1]
		}
	default:
		panic(fmt.Errorf("could not get `%#v` because the argument is not valid (int, Def, *Def, string or reflect.Type allowed)", in))
	}

	if index < 0 || index >= len(ctn.core.definitionScopeLevels) {
		panic(fmt.Errorf("could not get index `%d` because it does not exist", index))
	}

	// Finding the right core.
	inputCore := ctn.core
	core := ctn.core

	if core.definitionScopeLevels[index] != core.scopeLevel {
		for core.definitionScopeLevels[index] != core.scopeLevel {
			core = core.parent

			if core == nil {
				panic(fmt.Errorf(
					"could not get `%s` because it requires `%s` scope which does not match this container scope or any of its parents scope",
					inputCore.definitions[index].Name,
					inputCore.definitions[index].Scope,
				))
			}
		}
	}

	if atomic.LoadInt32(&core.isBuilt[index]) == 1 {
		return core.objects[index] // Try to fetch an already built object as quickly as possible.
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
				panic(formatCycleError(ctn, index))
			}
		}
	}

	// Handle unshared objects.
	if def.Unshared {
		obj, err := buildObject(def.Build, ctn, index, def.Name)

		if err != nil {
			panic(fmt.Errorf("could not build `%s`: %+v", def.Name, err))
		}

		if def.Close == nil {
			return obj
		}

		core.m.Lock()
		if core.closed {
			core.m.Unlock()
			err := closeObject(obj, def.Close, def.Name)
			panic(formatBuiltOnClosedContainerError(def, err))
		}
		core.unshared = append(core.unshared, obj)
		core.unsharedIndex = append(core.unsharedIndex, index)
		if len(ctn.builtList) == 0 {
			core.dependencies.AddVertex(-len(core.unshared))
		} else {
			core.dependencies.AddEdge(ctn.builtList[len(ctn.builtList)-1], -len(core.unshared))
		}
		core.m.Unlock()

		return obj
	}

	// Handle shared objects.
	core.m.Lock()
	if core.closed {
		core.m.Unlock()
		panic(fmt.Errorf(
			"could not get `%s` because the container has been deleted", def.Name,
		))
	}

	if atomic.LoadInt32(&core.isBuilt[index]) == 1 { // Check again if the object was created, with the lock this time.
		core.m.Unlock()
		return core.objects[index]
	}

	if attempt := core.building[index]; attempt != nil {
		core.m.Unlock()

		// Record the cross-attempt wait relationship and detect a cycle
		// between independent construction calls in the same scope.
		if cycleErr := recordWaitEdge(ctn.attempt, attempt); cycleErr != nil {
			panic(cycleErr)
		}

		// Wait for this exact attempt and receive its result. We must not
		// call Get again here: that would start a new Build for the same
		// name and could recreate the cycle that just failed.
		<-attempt.done
		obj, err := attempt.result()
		if err != nil {
			panic(err)
		}

		return obj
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
		// after propagating the cycle error). Do not cache anything and keep
		// the panic style of Get with the recognizable cycle reason.
		if core.building[index] == attempt {
			core.building[index] = nil
		}
		core.m.Unlock()

		_, attemptErr := attempt.result()
		panic(attemptErr)
	}

	if err != nil {
		// The object could not be created. Remove the building attempt from
		// the container and terminate it so waiters receive this failure.
		// The name stays available for an explicit later Get.
		if core.building[index] == attempt {
			core.building[index] = nil
		}
		core.m.Unlock()

		attempt.finish(nil, err)
		panic(err)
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
		panic(formattedErr)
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

	return obj
}
