package integration

// Scoped contract for github.com/samber/do/v2 ProvideScoped / ProvideNamedScoped.
//
// The single top-level test TestScopedContract drives every required behaviour
// through taskcheck.C.Check so the task harness records actual assertions.

import (
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	do "github.com/samber/do/v2"
	"github.com/samber/do/v2/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Test doubles shared by the HTTP tenant contract
// ---------------------------------------------------------------------------

type scopedCloseLog struct {
	mu    sync.Mutex
	order []string
}

func (l *scopedCloseLog) record(event string) {
	l.mu.Lock()
	l.order = append(l.order, event)
	l.mu.Unlock()
}

func (l *scopedCloseLog) snapshot() []string {
	l.mu.Lock()
	defer l.mu.Unlock()
	out := make([]string, len(l.order))
	copy(out, l.order)
	return out
}

func scopedIndexOfEvent(events []string, want string) int {
	for i, e := range events {
		if e == want {
			return i
		}
	}
	return -1
}

type scopedTenantConfig struct {
	Tenant string
}

type scopedUnitOfWork struct {
	Tenant     string
	InstanceID int
	CloseLog   *scopedCloseLog
	Closes     *atomic.Int32
	Healths    *atomic.Int32
}

func (u *scopedUnitOfWork) TenantName() string { return u.Tenant }
func (u *scopedUnitOfWork) UoWID() int         { return u.InstanceID }
func (u *scopedUnitOfWork) HealthCheck() error { u.Healths.Add(1); return nil }
func (u *scopedUnitOfWork) Shutdown() error {
	u.Closes.Add(1)
	u.CloseLog.record("unit-of-work:" + u.Tenant)
	return nil
}

type scopedUoW interface {
	TenantName() string
	UoWID() int
}

type scopedHandler struct {
	Tenant   string
	UoW      *scopedUnitOfWork
	CloseLog *scopedCloseLog
	Closes   *atomic.Int32
	Healths  *atomic.Int32
}

func (h *scopedHandler) HandlerTenant() string          { return h.Tenant }
func (h *scopedHandler) UoWInstance() *scopedUnitOfWork { return h.UoW }
func (h *scopedHandler) HealthCheck() error             { h.Healths.Add(1); return nil }
func (h *scopedHandler) Shutdown() error {
	h.Closes.Add(1)
	h.CloseLog.record("handler:" + h.Tenant)
	return nil
}

type scopedHandlerView interface {
	HandlerTenant() string
	UoWInstance() *scopedUnitOfWork
}

// scopedPageView exercises struct-tag injection as an entry point into
// scoped services.
type scopedPageView struct {
	UoW    *scopedUnitOfWork  `do:""`
	Config scopedTenantConfig `do:""`
}

type scopedCommonConn struct {
	CloseLog *scopedCloseLog
	Closes   *atomic.Int32
}

func (c *scopedCommonConn) Shutdown() error {
	c.Closes.Add(1)
	c.CloseLog.record("common-conn")
	return nil
}

type scopedTenantRuntime struct {
	scope        *do.Scope
	uow          *scopedUnitOfWork
	handler      *scopedHandler
	uowAlias     scopedUoW
	handlerAlias scopedHandlerView
}

type scopedTenantResponse struct {
	Tenant           string `json:"tenant"`
	HandlerTenant    string `json:"handler_tenant"`
	UoWTenant        string `json:"uow_tenant"`
	ConfigTenant     string `json:"config_tenant"`
	UoWID            int    `json:"uow_id"`
	HandlerSameUoW   bool   `json:"handler_same_uow"`
	TypeAliasSame    bool   `json:"type_alias_same"`
	HandlerAliasSame bool   `json:"handler_alias_same"`
	StructUoWSame    bool   `json:"struct_uow_same"`
}

// ---------------------------------------------------------------------------
// Small assertion helpers
// ---------------------------------------------------------------------------

func scopedFindDesc(descs []do.ServiceDescription, service string) (do.ServiceDescription, bool) {
	for _, d := range descs {
		if d.Service == service {
			return d, true
		}
	}
	return do.ServiceDescription{}, false
}

func scopedHasService(descs []do.ServiceDescription, service string) bool {
	_, ok := scopedFindDesc(descs, service)
	return ok
}

func scopedFindDep(deps []do.ExplainServiceDependencyOutput, service string) *do.ExplainServiceDependencyOutput {
	for i := range deps {
		if deps[i].Service == service {
			return &deps[i]
		}
	}
	return nil
}

// scopedRunWait runs fn and fails the check if it does not return within d.
func scopedRunWait(c *taskcheck.C, d time.Duration, msg string, fn func() error) error {
	ch := make(chan error, 1)
	go func() { ch <- fn() }()
	select {
	case err := <-ch:
		return err
	case <-time.After(d):
		c.Check(false, "%s (timeout after %s)", msg, d)
		return fmt.Errorf("timeout")
	}
}

func TestScopedContract(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		scopedContractHTTPTenants(c)
		scopedContractConcurrency(c)
		scopedContractRetry(c)
		scopedContractCaptureRejection(c)
		scopedContractCycle(c)
		scopedContractClone(c)
		scopedContractRootDirectOwnership(c)
	})
}

// ---------------------------------------------------------------------------
// 1. httptest two-request tenant path: overrides, alias identity, graph
//    attribution, health checks, reverse-order once-only shutdown, isolation.
// ---------------------------------------------------------------------------

func scopedContractHTTPTenants(c *taskcheck.C) {
	root := do.New()
	closeLog := &scopedCloseLog{}
	connCloses := &atomic.Int32{}
	var uowBuilds, handlerBuilds atomic.Int32

	uowName := do.NameOf[*scopedUnitOfWork]()
	handlerName := do.NameOf[*scopedHandler]()
	uowAliasName := do.NameOf[scopedUoW]()
	handlerAliasName := do.NameOf[scopedHandlerView]()
	connName := do.NameOf[*scopedCommonConn]()

	// Root-level shared configuration and a root ordinary singleton.
	do.ProvideValue(root, scopedTenantConfig{Tenant: "root-default"})
	do.Provide(root, func(_ do.Injector) (*scopedCommonConn, error) {
		return &scopedCommonConn{CloseLog: closeLog, Closes: connCloses}, nil
	})

	// Scoped declarations live on the root; instances belong to request scopes.
	do.ProvideScoped(root, func(i do.Injector) (*scopedUnitOfWork, error) {
		cfg := do.MustInvoke[scopedTenantConfig](i)
		seq := uowBuilds.Add(1)
		return &scopedUnitOfWork{
			Tenant:     cfg.Tenant,
			InstanceID: int(seq),
			CloseLog:   closeLog,
			Closes:     &atomic.Int32{},
			Healths:    &atomic.Int32{},
		}, nil
	})
	do.ProvideScoped(root, func(i do.Injector) (*scopedHandler, error) {
		uow := do.MustInvoke[*scopedUnitOfWork](i)
		cfg := do.MustInvoke[scopedTenantConfig](i)
		handlerBuilds.Add(1)
		return &scopedHandler{
			Tenant:   cfg.Tenant,
			UoW:      uow,
			CloseLog: closeLog,
			Closes:   &atomic.Int32{},
			Healths:  &atomic.Int32{},
		}, nil
	})
	c.Check(do.As[*scopedUnitOfWork, scopedUoW](root) == nil, "register UoW interface alias")
	c.Check(do.As[*scopedHandler, scopedHandlerView](root) == nil, "register Handler interface alias")

	// Build the root common connection once before the requests.
	conn := do.MustInvoke[*scopedCommonConn](root)
	c.Check(conn != nil, "root common connection resolved")

	var runtimeMu sync.Mutex
	runtimes := map[string]*scopedTenantRuntime{}

	mux := http.NewServeMux()
	mux.HandleFunc("/tenant", func(w http.ResponseWriter, r *http.Request) {
		tenant := r.URL.Query().Get("tenant")
		defer func() {
			if rec := recover(); rec != nil {
				w.WriteHeader(http.StatusInternalServerError)
				_, _ = fmt.Fprintf(w, "panic: %v", rec)
			}
		}()

		// Every HTTP request gets its own child scope with a config override.
		reqScope := root.Scope("request-" + tenant)
		do.ProvideValue(reqScope, scopedTenantConfig{Tenant: tenant})

		handler := do.MustInvoke[*scopedHandler](reqScope)
		uowByType := do.MustInvoke[*scopedUnitOfWork](reqScope)
		uowByAlias := do.MustInvoke[scopedUoW](reqScope)
		handlerByAlias := do.MustInvoke[scopedHandlerView](reqScope)

		// Struct-tag injection is another entry point into the same scope graph.
		page, err := do.InvokeStruct[scopedPageView](reqScope)
		if err != nil {
			w.WriteHeader(http.StatusInternalServerError)
			_, _ = fmt.Fprintf(w, "invoke struct: %v", err)
			return
		}

		runtimeMu.Lock()
		runtimes[tenant] = &scopedTenantRuntime{
			scope:        reqScope,
			uow:          uowByType,
			handler:      handler,
			uowAlias:     uowByAlias,
			handlerAlias: handlerByAlias,
		}
		runtimeMu.Unlock()

		resp := scopedTenantResponse{
			Tenant:           tenant,
			HandlerTenant:    handler.HandlerTenant(),
			UoWTenant:        uowByType.TenantName(),
			ConfigTenant:     page.Config.Tenant,
			UoWID:            uowByType.UoWID(),
			HandlerSameUoW:   handler.UoWInstance() == uowByType,
			TypeAliasSame:    uowByAlias == uowByType,
			HandlerAliasSame: handlerByAlias == handler,
			StructUoWSame:    page.UoW == uowByType,
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusOK)
		_ = json.NewEncoder(w).Encode(resp)
	})

	responses := map[string]scopedTenantResponse{}
	for _, tenant := range []string{"tenant-a", "tenant-b"} {
		req := httptest.NewRequest(http.MethodGet, "/tenant?tenant="+tenant, nil)
		rec := httptest.NewRecorder()
		mux.ServeHTTP(rec, req)

		c.Check(rec.Code == http.StatusOK, "HTTP %s status=%d body=%s", tenant, rec.Code, rec.Body.String())

		var resp scopedTenantResponse
		c.Check(json.Unmarshal(rec.Body.Bytes(), &resp) == nil, "decode %s response: %s", tenant, rec.Body.String())
		responses[tenant] = resp
	}

	a := responses["tenant-a"]
	b := responses["tenant-b"]
	rtA := runtimes["tenant-a"]
	rtB := runtimes["tenant-b"]
	c.Check(rtA != nil && rtB != nil, "both request scopes recorded")

	// Tenant override values flow through the scoped providers.
	c.Check(a.Tenant == "tenant-a" && a.HandlerTenant == "tenant-a" && a.UoWTenant == "tenant-a" && a.ConfigTenant == "tenant-a",
		"tenant-a sees its override through every entry: %+v", a)
	c.Check(b.Tenant == "tenant-b" && b.HandlerTenant == "tenant-b" && b.UoWTenant == "tenant-b" && b.ConfigTenant == "tenant-b",
		"tenant-b sees its override through every entry: %+v", b)
	c.Check(a.UoWID != b.UoWID, "tenant UoW instances have distinct ids: a=%d b=%d", a.UoWID, b.UoWID)

	// Within one request all entries share the single constructed UoW/Handler.
	c.Check(a.HandlerSameUoW && a.TypeAliasSame && a.HandlerAliasSame && a.StructUoWSame,
		"tenant-a identity chain (handler->uow, type, interface alias, struct): %+v", a)
	c.Check(b.HandlerSameUoW && b.TypeAliasSame && b.HandlerAliasSame && b.StructUoWSame,
		"tenant-b identity chain: %+v", b)
	c.Check(rtA.uow != rtB.uow, "sibling scopes own distinct UnitOfWork instances")
	c.Check(rtA.handler != rtB.handler, "sibling scopes own distinct Handler instances")
	c.Check(uowBuilds.Load() == 2, "UnitOfWork provider executed once per request: builds=%d", uowBuilds.Load())
	c.Check(handlerBuilds.Load() == 2, "Handler provider executed once per request: builds=%d", handlerBuilds.Load())

	// ListInvokedServices attributes scoped instances to their request scope.
	invA := rtA.scope.ListInvokedServices()
	descUoWA, ok := scopedFindDesc(invA, uowName)
	c.Check(ok && descUoWA.ScopeID == rtA.scope.ID(), "ListInvoked A UnitOfWork ScopeID=%s want %s (desc=%+v)", descUoWA.ScopeID, rtA.scope.ID(), descUoWA)
	descHA, ok := scopedFindDesc(invA, handlerName)
	c.Check(ok && descHA.ScopeID == rtA.scope.ID(), "ListInvoked A Handler ScopeID=%s want %s (desc=%+v)", descHA.ScopeID, rtA.scope.ID(), descHA)

	invB := rtB.scope.ListInvokedServices()
	descUoWB, ok := scopedFindDesc(invB, uowName)
	c.Check(ok && descUoWB.ScopeID == rtB.scope.ID(), "ListInvoked B UnitOfWork ScopeID=%s want %s", descUoWB.ScopeID, rtB.scope.ID())
	descHB, ok := scopedFindDesc(invB, handlerName)
	c.Check(ok && descHB.ScopeID == rtB.scope.ID(), "ListInvoked B Handler ScopeID=%s want %s", descHB.ScopeID, rtB.scope.ID())
	c.Check(rtA.scope.ID() != rtB.scope.ID(), "request scope ids differ")

	// The dependency graph exposes the same request-scope attribution.
	exA, foundExplain := do.ExplainService[*scopedHandler](rtA.scope)
	c.Check(foundExplain, "ExplainService Handler A found")
	depUoW := scopedFindDep(exA.Dependencies, uowName)
	c.Check(depUoW != nil && depUoW.ScopeID == rtA.scope.ID(), "graph HandlerA -> UnitOfWork ScopeID=%+v", depUoW)
	exB, _ := do.ExplainService[*scopedHandler](rtB.scope)
	depUoWB := scopedFindDep(exB.Dependencies, uowName)
	c.Check(depUoWB != nil && depUoWB.ScopeID == rtB.scope.ID(), "graph HandlerB -> UnitOfWork ScopeID=%+v", depUoWB)

	// Declaration list still shows the root providers with root attribution.
	providedRoot := root.ListProvidedServices()
	rootUoWDecl, uowDeclOk := scopedFindDesc(providedRoot, uowName)
	c.Check(uowDeclOk && rootUoWDecl.ScopeID == root.ID(), "root ListProvidedServices keeps scoped UnitOfWork declaration at root: %+v", rootUoWDecl)
	rootHandlerDecl, handlerDeclOk := scopedFindDesc(providedRoot, handlerName)
	c.Check(handlerDeclOk && rootHandlerDecl.ScopeID == root.ID(), "root ListProvidedServices keeps scoped Handler declaration at root: %+v", rootHandlerDecl)
	c.Check(scopedHasService(providedRoot, uowAliasName) && scopedHasService(providedRoot, handlerAliasName), "root keeps explicit alias declarations")
	c.Check(scopedHasService(providedRoot, connName), "root keeps ordinary singleton declaration")

	// Health checks observe only the built instances of the checked scope.
	healthA := rtA.scope.HealthCheck()
	c.Check(healthA[uowName] == nil, "health A UnitOfWork error=%v", healthA[uowName])
	c.Check(healthA[handlerName] == nil, "health A Handler error=%v", healthA[handlerName])
	c.Check(rtA.uow.Healths.Load() == 1, "tenant-a UoW health checked once: %d", rtA.uow.Healths.Load())
	c.Check(rtA.handler.Healths.Load() == 1, "tenant-a Handler health checked once: %d", rtA.handler.Healths.Load())
	c.Check(rtB.uow.Healths.Load() == 0 && rtB.handler.Healths.Load() == 0, "tenant-b instances not observed by tenant-a health check")

	healthB := rtB.scope.HealthCheck()
	c.Check(healthB[uowName] == nil && healthB[handlerName] == nil, "health B results clean: %v", healthB)
	c.Check(rtB.uow.Healths.Load() == 1 && rtB.handler.Healths.Load() == 1, "tenant-b health checked once each")
	c.Check(rtA.uow.Healths.Load() == 1 && rtA.handler.Healths.Load() == 1, "tenant-a health counters unchanged by tenant-b check")

	// A never-resolved request scope: health/list/shutdown must not build anything.
	idle := root.Scope("request-idle")
	idleHealth := idle.HealthCheck()
	c.Check(idleHealth[uowName] == nil && idleHealth[handlerName] == nil, "idle scope health does not error for scoped declarations")
	idleInv := idle.ListInvokedServices()
	c.Check(!scopedHasService(idleInv, uowName) && !scopedHasService(idleInv, handlerName), "idle listing has no scoped invocations")
	idleReport := idle.Shutdown()
	c.Check(idleReport.Succeed, "idle scope shutdown succeeds: %s", idleReport.Error())
	c.Check(uowBuilds.Load() == 2 && handlerBuilds.Load() == 2, "idle health/list/shutdown created no scoped instances: uow=%d handler=%d", uowBuilds.Load(), handlerBuilds.Load())
	c.Check(rtA.uow.Healths.Load() == 1 && rtB.uow.Healths.Load() == 1, "idle health did not touch tenant instances")

	// Shut tenant-a: dependency reverse order, each actual instance once.
	repA := rtA.scope.Shutdown()
	c.Check(repA.Succeed, "tenant-a shutdown succeeds: %s", repA.Error())

	events := closeLog.snapshot()
	iHandlerA := scopedIndexOfEvent(events, "handler:tenant-a")
	iUoWA := scopedIndexOfEvent(events, "unit-of-work:tenant-a")
	c.Check(iHandlerA >= 0 && iUoWA >= 0, "tenant-a close events present: %v", events)
	c.Check(iHandlerA < iUoWA, "reverse dependency order: Handler closed before UnitOfWork (handler=%d uow=%d, events=%v)", iHandlerA, iUoWA, events)
	c.Check(rtA.handler.Closes.Load() == 1, "tenant-a Handler closed exactly once: %d", rtA.handler.Closes.Load())
	c.Check(rtA.uow.Closes.Load() == 1, "tenant-a UnitOfWork closed exactly once: %d", rtA.uow.Closes.Load())

	// Tenant-b and the root common connection are unaffected.
	c.Check(rtB.handler.Closes.Load() == 0 && rtB.uow.Closes.Load() == 0, "tenant-b instances not closed by tenant-a shutdown")
	c.Check(connCloses.Load() == 0, "root common connection not closed by request shutdown")

	// Repeated shutdown of the same request scope must not release instances again.
	repA2 := rtA.scope.Shutdown()
	c.Check(repA2.Succeed, "repeat tenant-a shutdown succeeds: %s", repA2.Error())
	c.Check(rtA.handler.Closes.Load() == 1 && rtA.uow.Closes.Load() == 1, "repeat shutdown does not double-close")

	// Shut tenant-b, then the root: remaining instances and the shared connection.
	repB := rtB.scope.Shutdown()
	c.Check(repB.Succeed, "tenant-b shutdown succeeds: %s", repB.Error())
	c.Check(rtB.handler.Closes.Load() == 1 && rtB.uow.Closes.Load() == 1, "tenant-b instances closed exactly once")
	c.Check(rtA.handler.Closes.Load() == 1 && rtA.uow.Closes.Load() == 1, "tenant-a close counts still exactly one")
	c.Check(connCloses.Load() == 0, "root connection still alive before root shutdown")

	repRoot := root.Shutdown()
	c.Check(repRoot.Succeed, "root shutdown succeeds: %s", repRoot.Error())
	c.Check(connCloses.Load() == 1, "root common connection closed once at root shutdown: %d", connCloses.Load())
	c.Check(rtA.handler.Closes.Load() == 1 && rtA.uow.Closes.Load() == 1, "tenant-a instances still closed exactly once after root shutdown")
	c.Check(rtB.handler.Closes.Load() == 1 && rtB.uow.Closes.Load() == 1, "tenant-b instances still closed exactly once after root shutdown")

	// The alias entries must not have produced additional closes: total close
	// events for the two tenants are exactly the four real instances plus conn.
	eventsFinal := closeLog.snapshot()
	c.Check(scopedIndexOfEvent(eventsFinal, "handler:tenant-a") == iHandlerA, "close log stable")
	c.Check(countEvent(eventsFinal, "handler:tenant-a") == 1 && countEvent(eventsFinal, "unit-of-work:tenant-a") == 1,
		"tenant-a each instance logged once: %v", eventsFinal)
	c.Check(countEvent(eventsFinal, "handler:tenant-b") == 1 && countEvent(eventsFinal, "unit-of-work:tenant-b") == 1,
		"tenant-b each instance logged once: %v", eventsFinal)
	c.Check(countEvent(eventsFinal, "common-conn") == 1, "common conn logged once: %v", eventsFinal)
}

func countEvent(events []string, want string) int {
	n := 0
	for _, e := range events {
		if e == want {
			n++
		}
	}
	return n
}

// ---------------------------------------------------------------------------
// 2. Concurrent first resolution: single provider per scope, shared result;
//    a slow request scope does not block another scope's same service.
// ---------------------------------------------------------------------------

type scopedSlowService struct {
	Scope string
	Seq   int
}

func scopedContractConcurrency(c *taskcheck.C) {
	concRoot := do.New()
	var slowBuilds atomic.Int32

	enterA := make(chan struct{}, 1)
	releaseA := make(chan struct{})
	enterB := make(chan struct{}, 1)
	releaseB := make(chan struct{})

	do.ProvideNamedScoped(concRoot, "slow-svc", func(i do.Injector) (*scopedSlowService, error) {
		name := i.Name()
		seq := int(slowBuilds.Add(1))
		svc := &scopedSlowService{Scope: name, Seq: seq}
		switch name {
		case "conc-a":
			select {
			case enterA <- struct{}{}:
			default:
			}
			<-releaseA
		case "conc-b":
			select {
			case enterB <- struct{}{}:
			default:
			}
			<-releaseB
		}
		return svc, nil
	})

	concA := concRoot.Scope("conc-a")
	concB := concRoot.Scope("conc-b")

	const n = 8
	var wg sync.WaitGroup
	resultsA := make([]*scopedSlowService, n)
	errsA := make([]error, n)
	for idx := 0; idx < n; idx++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			resultsA[i], errsA[i] = do.InvokeNamed[*scopedSlowService](concA, "slow-svc")
		}(idx)
	}

	select {
	case <-enterA:
	case <-time.After(5 * time.Second):
		c.Check(false, "concurrency: slow provider in scope A never started")
	}
	c.Check(slowBuilds.Load() == 1, "concurrency: exactly one provider running for A while gated, builds=%d", slowBuilds.Load())

	// Scope B starts its own first resolution and must be able to finish while A is slow.
	bDone := make(chan struct{})
	var svcB *scopedSlowService
	var errB error
	go func() {
		svcB, errB = do.InvokeNamed[*scopedSlowService](concB, "slow-svc")
		close(bDone)
	}()

	select {
	case <-enterB:
	case <-time.After(5 * time.Second):
		c.Check(false, "concurrency: slow provider in scope B never started")
	}
	close(releaseB)
	select {
	case <-bDone:
	case <-time.After(5 * time.Second):
		c.Check(false, "concurrency: scope B blocked by slow scope A")
	}
	c.Check(errB == nil && svcB != nil && svcB.Scope == "conc-b", "concurrency: B resolved independently: svc=%+v err=%v", svcB, errB)
	c.Check(slowBuilds.Load() == 2, "concurrency: B provider executed separately, builds=%d", slowBuilds.Load())

	// Release A; all concurrent callers share the one constructed instance.
	close(releaseA)
	wgDone := make(chan struct{})
	go func() { wg.Wait(); close(wgDone) }()
	select {
	case <-wgDone:
	case <-time.After(10 * time.Second):
		c.Check(false, "concurrency: A goroutines did not finish after release")
	}

	for _, err := range errsA {
		c.Check(err == nil, "concurrency: A invoke error: %v", err)
	}
	first := resultsA[0]
	c.Check(first != nil && first.Scope == "conc-a", "concurrency: A result present: %+v", first)
	for _, v := range resultsA {
		c.Check(v == first, "concurrency: all A callers share the single instance (%p vs %p)", v, first)
	}
	c.Check(slowBuilds.Load() == 2, "concurrency: provider ran once per scope total, builds=%d", slowBuilds.Load())
	c.Check(svcB != first && svcB.Seq != first.Seq, "concurrency: A and B instances are distinct")

	c.Check(concRoot.Shutdown().Succeed, "concurrency root shutdown")
}

// ---------------------------------------------------------------------------
// 3. Provider error and panic are not cached: retry succeeds.
// ---------------------------------------------------------------------------

type scopedRetryErrorSvc struct {
	Attempt int
}

type scopedRetryPanicSvc struct {
	OK bool
}

func scopedContractRetry(c *taskcheck.C) {
	retryRoot := do.New()
	retryReq := retryRoot.Scope("retry-req")

	var errAttempts atomic.Int32
	do.ProvideScoped(retryRoot, func(_ do.Injector) (*scopedRetryErrorSvc, error) {
		n := errAttempts.Add(1)
		if n == 1 {
			return nil, errors.New("scoped provider boom")
		}
		return &scopedRetryErrorSvc{Attempt: int(n)}, nil
	})

	v1, err1 := do.Invoke[*scopedRetryErrorSvc](retryReq)
	c.Check(err1 != nil && strings.Contains(err1.Error(), "scoped provider boom"), "retry: first error surfaced: %v", err1)
	c.Check(v1 == nil, "retry: nil value returned on failure")

	v2, err2 := do.Invoke[*scopedRetryErrorSvc](retryReq)
	c.Check(err2 == nil && v2 != nil && v2.Attempt == 2, "retry: second attempt succeeds: v=%+v err=%v", v2, err2)
	c.Check(errAttempts.Load() == 2, "retry: provider attempts=%d want 2", errAttempts.Load())

	v3, err3 := do.Invoke[*scopedRetryErrorSvc](retryReq)
	c.Check(err3 == nil && v3 == v2 && errAttempts.Load() == 2, "retry: successful result cached and shared")

	var panicAttempts atomic.Int32
	do.ProvideNamedScoped(retryRoot, "panic-retry", func(_ do.Injector) (*scopedRetryPanicSvc, error) {
		n := panicAttempts.Add(1)
		if n == 1 {
			panic("scoped panic boom")
		}
		return &scopedRetryPanicSvc{OK: true}, nil
	})

	pv1, perr1 := do.InvokeNamed[*scopedRetryPanicSvc](retryReq, "panic-retry")
	c.Check(pv1 == nil && perr1 != nil && strings.Contains(perr1.Error(), "scoped panic boom"), "panic retry: panic recovered: %v", perr1)
	pv2, perr2 := do.InvokeNamed[*scopedRetryPanicSvc](retryReq, "panic-retry")
	c.Check(perr2 == nil && pv2 != nil && pv2.OK && panicAttempts.Load() == 2, "panic retry: subsequent attempt succeeds: %+v %v", pv2, perr2)

	c.Check(retryRoot.Shutdown().Succeed, "retry root shutdown")
}

// ---------------------------------------------------------------------------
// 4. A root ordinary singleton must not capture a request-scoped instance.
// ---------------------------------------------------------------------------

type scopedCapUoW struct{}

type scopedCapSingleton struct {
	UoW *scopedCapUoW
}

func scopedContractCaptureRejection(c *taskcheck.C) {
	capRoot := do.New()
	capReq := capRoot.Scope("cap-request")

	var capScopedBuilds atomic.Int32
	capUoWName := do.NameOf[*scopedCapUoW]()
	capSingletonName := do.NameOf[*scopedCapSingleton]()

	do.ProvideScoped(capRoot, func(_ do.Injector) (*scopedCapUoW, error) {
		capScopedBuilds.Add(1)
		return &scopedCapUoW{}, nil
	})
	do.Provide(capRoot, func(i do.Injector) (*scopedCapSingleton, error) {
		// The root singleton tries to capture a request-scoped dependency.
		uow := do.MustInvoke[*scopedCapUoW](i)
		return &scopedCapSingleton{UoW: uow}, nil
	})

	err := scopedRunWait(c, 5*time.Second, "capture rejection resolution", func() error {
		_, e := do.Invoke[*scopedCapSingleton](capReq)
		return e
	})
	c.Check(err != nil, "capture: root singleton resolving scoped dep returns error")
	c.Check(errors.Is(err, do.ErrScopedDependency), "capture: error wraps ErrScopedDependency: %v", err)
	c.Check(strings.Contains(err.Error(), capSingletonName), "capture: chain contains singleton `%s`: %v", capSingletonName, err)
	c.Check(strings.Contains(err.Error(), capUoWName), "capture: chain contains scoped service `%s`: %v", capUoWName, err)
	c.Check(strings.Contains(err.Error(), " -> "), "capture: error carries rendered dependency chain: %v", err)
	c.Check(capScopedBuilds.Load() == 0, "capture: scoped provider not invoked before rejection builds=%d", capScopedBuilds.Load())

	// The rejection must not poison the scoped declaration: direct resolution
	// from the same request scope still builds its own instance.
	direct, derr := do.Invoke[*scopedCapUoW](capReq)
	c.Check(derr == nil && direct != nil, "capture: direct scoped resolution after rejection works: %v", derr)
	c.Check(capScopedBuilds.Load() == 1, "capture: scoped built once for direct resolve: %d", capScopedBuilds.Load())

	// The root singleton failed to construct, so a later trigger is rejected again
	// rather than caching any promoted short-lived instance.
	err2 := scopedRunWait(c, 5*time.Second, "repeat capture rejection", func() error {
		_, e := do.Invoke[*scopedCapSingleton](capReq)
		return e
	})
	c.Check(errors.Is(err2, do.ErrScopedDependency), "capture: repeat singleton trigger still rejected: %v", err2)
	c.Check(capScopedBuilds.Load() == 1, "capture: no extra scoped construction from rejected singleton: %d", capScopedBuilds.Load())

	c.Check(capRoot.Shutdown().Succeed, "capture root shutdown")
}

// ---------------------------------------------------------------------------
// 5. Circular dependencies among scoped services still fail fast.
// ---------------------------------------------------------------------------

type scopedCycleA struct {
	B *scopedCycleB
}

type scopedCycleB struct {
	A *scopedCycleA
}

func scopedContractCycle(c *taskcheck.C) {
	cycleRoot := do.New()
	cycleReq := cycleRoot.Scope("cycle-req")

	do.ProvideNamedScoped(cycleRoot, "cyc-a", func(i do.Injector) (*scopedCycleA, error) {
		return &scopedCycleA{B: do.MustInvokeNamed[*scopedCycleB](i, "cyc-b")}, nil
	})
	do.ProvideNamedScoped(cycleRoot, "cyc-b", func(i do.Injector) (*scopedCycleB, error) {
		return &scopedCycleB{A: do.MustInvokeNamed[*scopedCycleA](i, "cyc-a")}, nil
	})

	err := scopedRunWait(c, 5*time.Second, "circular scoped resolution", func() error {
		_, e := do.InvokeNamed[*scopedCycleA](cycleReq, "cyc-a")
		return e
	})
	c.Check(err != nil, "cycle: circular scoped graph returns error")
	c.Check(errors.Is(err, do.ErrCircularDependency), "cycle: error wraps ErrCircularDependency: %v", err)
	c.Check(strings.Contains(err.Error(), "cyc-a") && strings.Contains(err.Error(), "cyc-b"), "cycle: chain names present: %v", err)

	// After a cycle failure the services remain retryable (failure not cached).
	// Break the cycle expectation is not required; just ensure the container is
	// still usable for an independent scoped service.
	do.ProvideScoped(cycleRoot, func(_ do.Injector) (*scopedTenantConfig, error) {
		return &scopedTenantConfig{Tenant: "cycle-ok"}, nil
	})
	cfg, cerr := do.Invoke[*scopedTenantConfig](cycleReq)
	c.Check(cerr == nil && cfg != nil && cfg.Tenant == "cycle-ok", "cycle: container still resolves unrelated scoped service: %v", cerr)

	c.Check(cycleRoot.Shutdown().Succeed, "cycle root shutdown")
}

// ---------------------------------------------------------------------------
// 6. Scope clone inherits declarations, rebuilds scoped instances lazily and
//    isolates lifetimes between the original tree and the clone.
// ---------------------------------------------------------------------------

type scopedCloneSvc struct {
	Tag    string
	ID     int
	Log    *scopedCloseLog
	Closes *atomic.Int32
}

func (s *scopedCloneSvc) Shutdown() error {
	s.Closes.Add(1)
	s.Log.record("clone-svc:" + s.Tag)
	return nil
}

func scopedContractClone(c *taskcheck.C) {
	cloneRoot := do.New()
	cloneLog := &scopedCloseLog{}
	var cloneBuilds atomic.Int32
	cloneName := do.NameOf[*scopedCloneSvc]()

	do.ProvideScoped(cloneRoot, func(i do.Injector) (*scopedCloneSvc, error) {
		seq := cloneBuilds.Add(1)
		return &scopedCloneSvc{
			Tag:    i.Name(),
			ID:     int(seq),
			Log:    cloneLog,
			Closes: &atomic.Int32{},
		}, nil
	})

	origReq := cloneRoot.Scope("clone-orig")
	origSvc, err := do.Invoke[*scopedCloneSvc](origReq)
	c.Check(err == nil && origSvc != nil && origSvc.Tag == "clone-orig", "clone: original tree resolves scoped svc: %+v err=%v", origSvc, err)

	cloned := cloneRoot.Clone()
	clonedProvided := cloned.ListProvidedServices()
	c.Check(scopedHasService(clonedProvided, cloneName), "clone: inherited scoped declaration: %+v", clonedProvided)
	c.Check(len(clonedProvided) > 0, "clone: declaration list non-empty")

	cloneReq := cloned.Scope("clone-copy")
	copySvc, err := do.Invoke[*scopedCloneSvc](cloneReq)
	c.Check(err == nil && copySvc != nil && copySvc.Tag == "clone-copy", "clone: clone tree rebuilds scoped svc: %+v err=%v", copySvc, err)
	c.Check(copySvc != origSvc, "clone: instances are not shared between original and clone")
	c.Check(cloneBuilds.Load() == 2, "clone: provider executed again in clone builds=%d", cloneBuilds.Load())

	// Original request shutdown releases only the original instance.
	c.Check(origReq.Shutdown().Succeed, "clone: original request shutdown")
	c.Check(origSvc.Closes.Load() == 1, "clone: original instance closed once: %d", origSvc.Closes.Load())
	c.Check(copySvc.Closes.Load() == 0, "clone: clone instance unaffected by original shutdown")

	c.Check(cloneReq.Shutdown().Succeed, "clone: clone request shutdown")
	c.Check(copySvc.Closes.Load() == 1, "clone: clone instance closed once: %d", copySvc.Closes.Load())
	c.Check(origSvc.Closes.Load() == 1, "clone: original instance still closed once")

	c.Check(cloneRoot.Shutdown().Succeed, "clone: original root shutdown")
	c.Check(cloned.Shutdown().Succeed, "clone: cloned root shutdown")
	c.Check(origSvc.Closes.Load() == 1 && copySvc.Closes.Load() == 1, "clone: both trees released their own instance exactly once")

	events := cloneLog.snapshot()
	c.Check(countEvent(events, "clone-svc:clone-orig") == 1 && countEvent(events, "clone-svc:clone-copy") == 1,
		"clone: close log has one event per tree: %v", events)
}

// ---------------------------------------------------------------------------
// 7. Resolving a scoped service directly from the root makes the root its owner.
// ---------------------------------------------------------------------------

type scopedRootOwned struct {
	Closes *atomic.Int32
}

func (s *scopedRootOwned) Shutdown() error { s.Closes.Add(1); return nil }

func scopedContractRootDirectOwnership(c *taskcheck.C) {
	rootOwn := do.New()
	svcName := do.NameOf[*scopedRootOwned]()

	do.ProvideScoped(rootOwn, func(_ do.Injector) (*scopedRootOwned, error) {
		return &scopedRootOwned{Closes: &atomic.Int32{}}, nil
	})

	svc, err := do.Invoke[*scopedRootOwned](rootOwn)
	c.Check(err == nil && svc != nil, "root-direct: scoped service resolved: %v", err)

	inv := rootOwn.ListInvokedServices()
	desc, ok := scopedFindDesc(inv, svcName)
	c.Check(ok && desc.ScopeID == rootOwn.ID(), "root-direct: invocation attributed to root scope %s (desc=%+v)", rootOwn.ID(), desc)

	c.Check(rootOwn.Shutdown().Succeed, "root-direct: root shutdown succeeds")
	c.Check(svc.Closes.Load() == 1, "root-direct: root-owned scoped instance closed once at root shutdown: %d", svc.Closes.Load())
}
