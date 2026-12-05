package do

import (
	"context"
	"fmt"
	"reflect"
	"sync"
	"sync/atomic"
	"time"

	"github.com/samber/do/v2/stacktrace"
)

/////////////////////////////////////////////////////////////////////////////
// 							Request-scoped services
/////////////////////////////////////////////////////////////////////////////

// ProvideScoped registers a request-scoped service using type inference.
//
// The declaration lives in the injector passed as first argument (usually the
// root container), exactly like Provide. The instance, however, is owned by the
// concrete scope from which the service is resolved:
//
//   - All entries resolving the same declaration inside one concrete scope
//     (type invocation, named invocation, explicit aliases and struct-tag
//     injection) share the single successfully constructed instance.
//   - Sibling scopes and parent/child scopes each get their own lazily built
//     instance and never share one.
//   - Resolving the service directly from the root scope makes the root scope
//     the owner of the instance.
//
// The provider receives an injector rooted at the owning scope, so it reads
// configuration overrides registered in that request scope instead of always
// falling back to the scope where the declaration was made.
//
// Scoped instances are shut down together with their owning scope, in
// dependency reverse order, and each actual instance is closed exactly once
// (aliases are mere entries to the same instance).
//
// A root-level ordinary singleton must not capture a scoped instance while it
// is being constructed: such a resolution fails with an error wrapping
// ErrScopedDependency and carrying the dependency chain, before the scoped
// provider runs.
//
// Example:
//
//	root := do.New()
//	do.ProvideValue(root, RequestConfig{Tenant: "default"})
//	do.ProvideScoped(root, func(i do.Injector) (*UnitOfWork, error) {
//	    cfg := do.MustInvoke[RequestConfig](i)
//	    return &UnitOfWork{Config: cfg}, nil
//	})
//	do.ProvideScoped(root, func(i do.Injector) (*Handler, error) {
//	    uow := do.MustInvoke[*UnitOfWork](i)
//	    return &Handler{UoW: uow}, nil
//	})
//	do.MustAs[*UnitOfWork, UnitOfWorkInterface](root)
//
//	reqA := root.Scope("request-tenant-a")
//	do.ProvideValue(reqA, RequestConfig{Tenant: "tenant-a"})
//	handlerA := do.MustInvoke[*Handler](reqA)
func ProvideScoped[T any](i Injector, provider Provider[T]) {
	name := inferServiceName[T]()
	ProvideNamedScoped(i, name, provider)
}

// ProvideNamedScoped registers a request-scoped service with a custom name.
//
// See ProvideScoped for the full semantics. The named declaration can be
// resolved with InvokeNamed and aliased with AsNamed.
//
// Example:
//
//	do.ProvideNamedScoped(root, "request-uow", func(i do.Injector) (*UnitOfWork, error) {
//	    return &UnitOfWork{}, nil
//	})
func ProvideNamedScoped[T any](i Injector, name string, provider Provider[T]) {
	provide(i, name, provider, func(s string, a Provider[T]) serviceWrapper[T] {
		return newServiceScoped(s, a)
	})
}

// Scoped creates a package registration function that registers a scoped
// service using the default type name. It mirrors Lazy/Transient for scoped
// services and can be used with do.Package.
func Scoped[T any](p Provider[T]) func(Injector) {
	return func(injector Injector) {
		ProvideScoped(injector, p)
	}
}

// ScopedNamed creates a package registration function that registers a named
// scoped service. It mirrors LazyNamed/TransientNamed for scoped services and
// can be used with do.Package.
func ScopedNamed[T any](serviceName string, p Provider[T]) func(Injector) {
	return func(injector Injector) {
		ProvideNamedScoped(injector, serviceName, p)
	}
}

// scopedMarker is implemented by every serviceScoped wrapper so the resolution
// pipeline can tell a scoped declaration apart from ordinary wrappers without
// knowing its generic type parameter.
type scopedMarker interface {
	isScopedService()
}

// scopedSlotHandle is the non-generic view of a per-scope instance slot. The
// owning Scope keeps a reverse index of the slots it owns so that health checks
// and shutdown can reach already built scoped instances without touching the
// shared declaration wrapper.
type scopedSlotHandle interface {
	shutdownScoped(context.Context) error
	healthcheckScoped(context.Context) error
	scopedSlotBuilt() bool
}

// resolutionOwner returns the concrete scope that owns scoped instances for
// the current resolution tree.
//
// A top-level call receives a *Scope (a request scope) or a *RootScope (the
// root itself). Nested calls receive a *virtualScope which inherits the owner
// from the surrounding resolution. The owner is always the exact concrete
// scope the outermost entry was invoked on: slots are never shared between
// sibling scopes or between a parent and a child.
func resolutionOwner(i Injector) *Scope {
	switch v := i.(type) {
	case *virtualScope:
		if v.owner != nil {
			return v.owner
		}
		return scopeFromInjector(v.self)
	case *Scope:
		return v
	case *RootScope:
		return v.self
	default:
		return nil
	}
}

// scopeFromInjector unwraps the concrete *Scope backing an injector.
func scopeFromInjector(i Injector) *Scope {
	switch v := i.(type) {
	case *Scope:
		return v
	case *RootScope:
		return v.self
	case *virtualScope:
		return resolutionOwner(v)
	default:
		return nil
	}
}

// rejectScopedCapture enforces the lifetime boundary: an ordinary lazy
// singleton whose cache lives in a scope different from the scoped owner must
// not construct (and therefore capture) a scoped instance. Such a singleton is
// shared by the whole subtree and would outlive the request scope owning the
// scoped instance. The check runs before the scoped provider is invoked, so no
// slot is created and no failure is cached.
func rejectScopedCapture(vs *virtualScope, owner *Scope, name string) error {
	for _, singletonScope := range vs.singletonScopes {
		if singletonScope == nil || singletonScope == owner {
			continue
		}

		chain := vs.invokerChain
		return fmt.Errorf(
			"%w: scoped service `%s` cannot be captured by singleton cached in scope `%s`; dependency path: %s",
			ErrScopedDependency,
			name,
			singletonScope.Name(),
			humanReadableInvokerChain(chain),
		)
	}

	return nil
}

/////////////////////////////////////////////////////////////////////////////
// 							Per-scope slot
/////////////////////////////////////////////////////////////////////////////

// scopedSlot[T] holds the single instance of a scoped service for one concrete
// owner scope. Its mutex is held across the provider execution, which gives
// single-flight semantics for concurrent first resolutions inside the same
// scope: only one provider runs, and every other caller shares the result.
//
// A failed provider (returned error or panic) leaves built=false, so the next
// resolution retries the provider. The mutex is per slot, so a slow
// construction in one request scope never blocks the same service in another
// scope.
type scopedSlot[T any] struct {
	mu        sync.RWMutex
	name      string
	typeName  string
	provider  Provider[T]
	owner     *Scope
	buildTime time.Duration

	built    bool
	instance T

	invokationFrames        map[stacktrace.Frame]struct{} // map guarantees uniqueness
	invokationFramesCounter uint32
}

func newScopedSlot[T any](name string, typeName string, provider Provider[T], owner *Scope) *scopedSlot[T] {
	return &scopedSlot[T]{
		name:             name,
		typeName:         typeName,
		provider:         provider,
		owner:            owner,
		invokationFrames: map[stacktrace.Frame]struct{}{},
	}
}

// get returns the cached instance, building it once on first success.
func (sl *scopedSlot[T]) get(i Injector) (T, error) {
	// Collect up to 100 invocation frames, mirroring serviceLazy.
	if atomic.AddUint32(&sl.invokationFramesCounter, 1) < MaxInvocationFrames {
		if frame, ok := stacktrace.NewFrameFromCaller(); ok {
			sl.mu.Lock()
			sl.invokationFrames[frame] = struct{}{}
			sl.mu.Unlock()
		}
	}

	sl.mu.Lock()
	defer sl.mu.Unlock()

	if !sl.built {
		start := time.Now()

		instance, err := handleProviderPanic(sl.provider, i)
		if err != nil {
			// Do not cache failures: built stays false and the instance zero.
			return empty[T](), err
		}

		sl.instance = instance
		sl.built = true
		sl.buildTime = time.Since(start)
	}

	return sl.instance, nil
}

func (sl *scopedSlot[T]) scopedSlotBuilt() bool {
	sl.mu.RLock()
	defer sl.mu.RUnlock()
	return sl.built
}

func (sl *scopedSlot[T]) isHealthchecker() bool {
	sl.mu.RLock()
	defer sl.mu.RUnlock()

	if !sl.built {
		return false
	}

	_, ok1 := any(sl.instance).(HealthcheckerWithContext)
	_, ok2 := any(sl.instance).(Healthchecker)
	return ok1 || ok2
}

func (sl *scopedSlot[T]) isShutdowner() bool {
	sl.mu.RLock()
	defer sl.mu.RUnlock()

	if !sl.built {
		return false
	}

	_, ok1 := any(sl.instance).(ShutdownerWithContextAndError)
	_, ok2 := any(sl.instance).(ShutdownerWithError)
	_, ok3 := any(sl.instance).(ShutdownerWithContext)
	_, ok4 := any(sl.instance).(Shutdowner)
	return ok1 || ok2 || ok3 || ok4
}

func (sl *scopedSlot[T]) healthcheckScoped(ctx context.Context) error {
	sl.mu.RLock()
	defer sl.mu.RUnlock()

	if !sl.built {
		return nil
	}

	switch instance := any(sl.instance).(type) {
	case HealthcheckerWithContext:
		if ctx.Err() != nil {
			return ctx.Err()
		}
		return instance.HealthCheck(ctx)
	case Healthchecker:
		if ctx.Err() != nil {
			return ctx.Err()
		}
		return instance.HealthCheck()
	}

	return nil
}

// shutdownScoped releases the slot's instance exactly once. The built flag and
// instance are reset under the lock, so concurrent or repeated shutdown entry
// points (scope shutdown and alias delegation) never close the same instance
// twice.
func (sl *scopedSlot[T]) shutdownScoped(ctx context.Context) error {
	sl.mu.Lock()

	defer func() {
		sl.built = false
		sl.instance = empty[T]()
		sl.mu.Unlock()
	}()

	if !sl.built {
		return nil
	}

	switch instance := any(sl.instance).(type) {
	case ShutdownerWithContextAndError:
		if ctx.Err() != nil {
			return ctx.Err()
		}
		return instance.Shutdown(ctx)
	case ShutdownerWithError:
		if ctx.Err() != nil {
			return ctx.Err()
		}
		return instance.Shutdown()
	case ShutdownerWithContext:
		if ctx.Err() != nil {
			return ctx.Err()
		}
		instance.Shutdown(ctx)
	case Shutdowner:
		if ctx.Err() != nil {
			return ctx.Err()
		}
		instance.Shutdown()
	}

	return nil
}

/////////////////////////////////////////////////////////////////////////////
// 							Scoped service wrapper
/////////////////////////////////////////////////////////////////////////////

var (
	_ serviceWrapper[int]       = (*serviceScoped[int])(nil)
	_ serviceWrapperHealthcheck = (*serviceScoped[int])(nil)
	_ serviceWrapperShutdown    = (*serviceScoped[int])(nil)
	_ serviceWrapperClone       = (*serviceScoped[int])(nil)
	_ scopedMarker              = (*serviceScoped[int])(nil)
	_ scopedSlotHandle          = (*scopedSlot[int])(nil)
)

// serviceScoped[T] is the declaration-side wrapper stored in the scope where
// ProvideScoped was called (usually the root). It keeps one independent
// scopedSlot[T] per owning concrete scope. The declaration itself is shared
// and remains visible in the declaring scope's service list; the instances are
// owned by the resolution scopes.
type serviceScoped[T any] struct {
	// mu protects the slots map. Slot internals have their own locks.
	mu       sync.RWMutex
	name     string
	typeName string
	provider Provider[T]

	slots map[*Scope]*scopedSlot[T]

	providerFrame stacktrace.Frame
}

func newServiceScoped[T any](name string, provider Provider[T]) *serviceScoped[T] {
	providerFrame, _ := stacktrace.NewFrameFromPC(reflect.ValueOf(provider).Pointer())

	return &serviceScoped[T]{
		name:          name,
		typeName:      inferServiceName[T](),
		provider:      provider,
		slots:         map[*Scope]*scopedSlot[T]{},
		providerFrame: providerFrame,
	}
}

func (s *serviceScoped[T]) isScopedService() {}

func (s *serviceScoped[T]) getName() string {
	return s.name
}

func (s *serviceScoped[T]) getTypeName() string {
	return s.typeName
}

func (s *serviceScoped[T]) getServiceType() ServiceType {
	return ServiceTypeScoped
}

func (s *serviceScoped[T]) getReflectType() reflect.Type {
	return reflect.TypeOf((*T)(nil)).Elem() // if T is a pointer or interface, it returns a typed nil
}

func (s *serviceScoped[T]) getInstanceAny(i Injector) (any, error) {
	return s.getInstance(i)
}

// slotFor returns the slot for owner, creating it on first resolution.
func (s *serviceScoped[T]) slotFor(owner *Scope) *scopedSlot[T] {
	s.mu.RLock()
	slot, ok := s.slots[owner]
	s.mu.RUnlock()
	if ok {
		return slot
	}

	s.mu.Lock()
	defer s.mu.Unlock()

	if slot, ok := s.slots[owner]; ok {
		return slot
	}

	slot = newScopedSlot[T](s.name, s.typeName, s.provider, owner)
	s.slots[owner] = slot
	return slot
}

// slotForExisting returns the slot for owner without creating one. It is used
// by health checks so that merely observing a declaration never constructs it.
func (s *serviceScoped[T]) slotForExisting(owner *Scope) *scopedSlot[T] {
	s.mu.RLock()
	defer s.mu.RUnlock()
	return s.slots[owner]
}

func (s *serviceScoped[T]) snapshotSlots() []*scopedSlot[T] {
	s.mu.RLock()
	defer s.mu.RUnlock()

	slots := make([]*scopedSlot[T], 0, len(s.slots))
	for _, slot := range s.slots {
		slots = append(slots, slot)
	}
	return slots
}

func (s *serviceScoped[T]) getInstance(i Injector) (T, error) {
	vs, _ := i.(*virtualScope)
	owner := resolutionOwner(i)
	if owner == nil {
		// Defensive fallback: the resolution pipeline always attaches a concrete
		// scope, but keep the wrapper usable if invoked directly.
		owner = scopeFromInjector(i)
	}
	if owner == nil {
		owner = DefaultRootScope.self
	}

	// Lifetime-boundary guard, evaluated before any slot or provider exists.
	if vs != nil {
		if err := rejectScopedCapture(vs, owner, s.name); err != nil {
			return empty[T](), err
		}
	}

	slot := s.slotFor(owner)

	// Register the slot with its owning scope so scope-level health checks and
	// shutdown can reach the instance. Registration never constructs the
	// provider by itself; the slot is built lazily inside get.
	owner.addScopedRef(s.name, slot)

	// The provider must resolve dependencies from the owning request scope
	// (seeing its overrides), while keeping the invocation chain for cycle
	// detection and the singleton ancestry for the capture guard.
	providerInjector := Injector(i)
	if vs != nil {
		providerInjector = &virtualScope{
			self:            owner,
			invokerChain:    vs.invokerChain,
			owner:           owner,
			singletonScopes: vs.singletonScopes,
		}
	}

	return slot.get(providerInjector)
}

func (s *serviceScoped[T]) isHealthchecker() bool {
	for _, slot := range s.snapshotSlots() {
		if slot.isHealthchecker() {
			return true
		}
	}
	return false
}

// healthcheck is the wrapper-level entry used when the declaring scope
// enumerates the shared declaration directly (for example via an alias
// delegation). A scoped wrapper has no single instance, so the per-owner
// health check goes through healthcheckForScope; this method reports nothing
// rather than fanning out across every request tenant.
func (s *serviceScoped[T]) healthcheck(_ context.Context) error {
	return nil
}

// healthcheckForScope runs the health check of the instance owned by scope,
// if that slot has been built. Unbuilt declarations are never instantiated.
func (s *serviceScoped[T]) healthcheckForScope(ctx context.Context, owner *Scope) error {
	slot := s.slotForExisting(owner)
	if slot == nil {
		return nil
	}
	return slot.healthcheckScoped(ctx)
}

func (s *serviceScoped[T]) isShutdowner() bool {
	for _, slot := range s.snapshotSlots() {
		if slot.isShutdowner() {
			return true
		}
	}
	return false
}

// shutdown releases every slot still alive. It is invoked when the declaring
// scope (typically root) shuts down the shared declaration or when an alias
// delegates shutdown to its target. Per-scope shutdowns already reset their
// slots, so this is a no-op for request-owned instances that were closed with
// their scope.
func (s *serviceScoped[T]) shutdown(ctx context.Context) error {
	var firstErr error
	for _, slot := range s.snapshotSlots() {
		if err := slot.shutdownScoped(ctx); err != nil && firstErr == nil {
			firstErr = err
		}
	}
	return firstErr
}

// clone returns a fresh declaration with empty per-scope slots. Clones inherit
// the provider and declaration metadata but never share constructed instances
// with the original tree; scoped instances are rebuilt lazily in the clone.
func (s *serviceScoped[T]) clone(_ Injector) any {
	return &serviceScoped[T]{
		mu:            sync.RWMutex{},
		name:          s.name,
		typeName:      s.typeName,
		provider:      s.provider,
		slots:         map[*Scope]*scopedSlot[T]{},
		providerFrame: s.providerFrame,
	}
}

func (s *serviceScoped[T]) source() (stacktrace.Frame, []stacktrace.Frame) {
	return s.providerFrame, []stacktrace.Frame{}
}
