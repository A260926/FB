// Copyright 2024 Gin Authors. All rights reserved.
// Use of this source code is governed by a MIT style
// license that can be found in the LICENSE file.

package gin

import (
	"context"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"
)

// buildDispatchEngine builds a router that exercises the documented dispatch
// contract: a parent route dispatches two child routes, then continues its own
// middleware chain. It returns the engine and a pointer collecting what each
// step observed so tests can assert on the parent's restored state.
func buildDispatchEngine(t *testing.T) (r *Engine, observed *[]string) {
	t.Helper()
	r = New()
	var seen []string
	observed = &seen

	r.Use(RecoveryWithWriter(DefaultErrorWriter, func(c *Context, err any) {
		c.String(http.StatusInternalServerError, "recovered: %v", err)
	}))

	v1 := r.Group("/v1", func(c *Context) {
		seen = append(seen, "v1-middleware-before")
		c.Next()
		seen = append(seen, "v1-middleware-after")
	})

	// Parent route. It dispatches a child with params, then a second child
	// with its own params, and finally keeps going in its own chain.
	var indexBeforeDispatch int8
	v1.GET("/parent/:parentID", func(c *Context) {
		seen = append(seen, "parent-enter")
		indexBeforeDispatch = c.index
		first, err := c.Dispatch(http.MethodGet, "/v1/child/"+c.Param("parentID")+"/first")
		require.NoError(t, err)
		seen = append(seen, "parent-after-first:"+first.Params.ByName("childID")+":"+first.FullPath)

		second, err := c.Dispatch("", "/v1/child/"+c.Param("parentID")+"/second?x=1")
		require.NoError(t, err)
		seen = append(seen, "parent-after-second:"+second.Params.ByName("childID")+":"+second.FullPath)

		// The parent's own params and chain index survived both dispatches.
		seen = append(seen, fmt.Sprintf("parent-param:%s,index:%d,index-before:%d,fullpath:%s",
			c.Param("parentID"), c.index, indexBeforeDispatch, c.FullPath()))
		second.MergeErrors(c)
		seen = append(seen, fmt.Sprintf("parent-errors:%d", len(c.Errors)))
	}, func(c *Context) {
		seen = append(seen, "parent-second-handler")
	})

	r.GET("/v1/child/:childID/:part", func(c *Context) {
		seen = append(seen, "child:"+c.FullPath()+":"+c.Param("childID")+":"+c.Param("part"))
		if q := c.Query("x"); q != "" {
			seen = append(seen, "child-query:"+q)
		}
	})

	v1.GET("/target", func(c *Context) {
		seen = append(seen, "target")
	})

	return r, observed
}

func TestDispatchParentCallsTwoChildrenAndRestoresOwnChain(t *testing.T) {
	r, observed := buildDispatchEngine(t)

	w := PerformRequest(r, http.MethodGet, "/v1/parent/p1")
	require.Equal(t, http.StatusOK, w.Code)

	assert.Equal(t, []string{
		"v1-middleware-before",
		"parent-enter",
		"child:/v1/child/:childID/:part:p1:first",
		"parent-after-first:p1:/v1/child/:childID/:part",
		"child:/v1/child/:childID/:part:p1:second",
		"child-query:1",
		"parent-after-second:p1:/v1/child/:childID/:part",
		"parent-param:p1,index:2,index-before:2,fullpath:/v1/parent/:parentID",
		"parent-errors:0",
		"parent-second-handler",
		"v1-middleware-after",
	}, *observed)
}

func TestDispatchNotFound(t *testing.T) {
	r := New()
	r.NoRoute(func(c *Context) {
		c.String(http.StatusNotFound, "custom-404")
	})
	var result *DispatchResult
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodGet, "/does-not-exist")
		require.NoError(t, err)
	})
	w := PerformRequest(r, http.MethodGet, "/parent")

	require.NotNil(t, result)
	assert.Equal(t, http.StatusNotFound, result.Status)
	assert.True(t, result.Written)
	assert.Empty(t, result.FullPath)
	assert.False(t, result.Aborted)
	assert.Equal(t, http.StatusNotFound, w.Code)
	assert.Equal(t, "custom-404", w.Body.String())
}

func TestDispatchMethodNotAllowed(t *testing.T) {
	r := New()
	r.HandleMethodNotAllowed = true
	r.NoMethod(func(c *Context) {
		c.String(http.StatusMethodNotAllowed, "custom-405")
	})
	r.POST("/only-post", func(c *Context) {
		c.String(http.StatusOK, "post")
	})
	var result *DispatchResult
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodGet, "/only-post")
		require.NoError(t, err)
	})
	w := PerformRequest(r, http.MethodGet, "/parent")

	require.NotNil(t, result)
	assert.Equal(t, http.StatusMethodNotAllowed, result.Status)
	assert.True(t, result.Written)
	assert.Equal(t, http.StatusMethodNotAllowed, w.Code)
	assert.Equal(t, "custom-405", w.Body.String())
	assert.Equal(t, "POST", w.Header().Get("Allow"))
}

func TestDispatchChildPanicCaughtByRecovery(t *testing.T) {
	r := New()
	r.Use(RecoveryWithWriter(DefaultErrorWriter, func(c *Context, err any) {
		c.String(http.StatusInternalServerError, "recovered")
	}))
	r.GET("/boom", func(c *Context) {
		panic("sub-route boom")
	})

	var result *DispatchResult
	var parentErr error
	r.GET("/parent/:id", func(c *Context) {
		result, parentErr = c.Dispatch(http.MethodGet, "/boom")
		// The panic was absorbed by Recovery inside the sub-chain, so Dispatch
		// returned normally and the parent keeps running with its own state.
		assert.Equal(t, "parent-id", c.Param("id"))
		assert.Equal(t, "/parent/:id", c.FullPath())
	})
	w := PerformRequest(r, http.MethodGet, "/parent/parent-id")

	require.NoError(t, parentErr)
	require.NotNil(t, result)
	assert.Equal(t, http.StatusInternalServerError, w.Code)
	assert.Equal(t, "recovered", w.Body.String())
}

func TestDispatchSecondLevelNesting(t *testing.T) {
	r := New()
	var order []string
	r.GET("/l0/:id", func(c *Context) {
		order = append(order, "l0:"+c.Param("id")+":"+c.FullPath())
		res, err := c.Dispatch(http.MethodGet, "/l1/"+c.Param("id"))
		require.NoError(t, err)
		order = append(order, "l0-res:"+res.FullPath+":"+c.Param("id")+":"+c.FullPath())
	})
	r.GET("/l1/:id", func(c *Context) {
		order = append(order, "l1:"+c.Param("id")+":"+c.FullPath())
		res, err := c.Dispatch(http.MethodGet, "/l2/"+c.Param("id"))
		require.NoError(t, err)
		order = append(order, "l1-res:"+res.FullPath+":"+c.Param("id")+":"+c.FullPath())
	})
	r.GET("/l2/:id", func(c *Context) {
		order = append(order, "l2:"+c.Param("id")+":"+c.FullPath())
	})

	w := PerformRequest(r, http.MethodGet, "/l0/abc")
	require.Equal(t, http.StatusOK, w.Code)
	assert.Equal(t, []string{
		"l0:abc:/l0/:id",
		"l1:abc:/l1/:id",
		"l2:abc:/l2/:id",
		"l1-res:/l2/:id:abc:/l1/:id",
		"l0-res:/l1/:id:abc:/l0/:id",
	}, order)
}

func TestDispatchLoopDetection(t *testing.T) {
	r := New()

	// A -> B -> A: the inner re-dispatch of /a is rejected, the outer call
	// itself completed normally because B never failed.
	var bToAErr error
	r.GET("/a", func(c *Context) {
		_, err := c.Dispatch(http.MethodGet, "/b")
		require.NoError(t, err)
	})
	r.GET("/b", func(c *Context) {
		_, bToAErr = c.Dispatch(http.MethodGet, "/a")
	})

	// A route dispatching itself is rejected immediately.
	var selfErr error
	r.GET("/self", func(c *Context) {
		_, selfErr = c.Dispatch(http.MethodGet, "/self")
	})

	w := PerformRequest(r, http.MethodGet, "/a")
	assert.Equal(t, http.StatusOK, w.Code)
	require.ErrorIs(t, bToAErr, ErrDispatchLoop)

	w = PerformRequest(r, http.MethodGet, "/self")
	assert.Equal(t, http.StatusOK, w.Code)
	require.ErrorIs(t, selfErr, ErrDispatchLoop)
}

func TestDispatchDepthLimit(t *testing.T) {
	r := New()
	r.MaxDispatchDepth = 2
	var errs []error
	for i := 0; i < 5; i++ {
		path := fmt.Sprintf("/d%d", i)
		next := fmt.Sprintf("/d%d", i+1)
		idx := i
		r.GET(path, func(c *Context) {
			_, err := c.Dispatch(http.MethodGet, next)
			if err != nil {
				errs = append(errs, errors.Join(fmt.Errorf("at /d%d", idx), err))
			}
		})
	}
	r.GET("/d5", func(c *Context) {})

	w := PerformRequest(r, http.MethodGet, "/d0")
	assert.Equal(t, http.StatusOK, w.Code)

	// Depth 1 -> 2 are allowed; the third active dispatch (/d2 -> /d3) hits
	// the limit.
	require.Len(t, errs, 1)
	require.ErrorIs(t, errs[0], ErrDispatchDepthExceeded)
	assert.Contains(t, errs[0].Error(), "at /d2")
}

func TestDispatchAbortStopsOnlyChildChain(t *testing.T) {
	r := New()
	r.GET("/child", func(c *Context) {
		c.AbortWithStatus(http.StatusUnauthorized)
	}, func(c *Context) {
		t.Error("child handler after abort must not run")
	})

	var result *DispatchResult
	var parentSecondRan bool
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)
		assert.False(t, c.IsAborted(), "child abort must not abort the parent chain")
	}, func(c *Context) {
		// Still runs: the parent chain was never aborted.
		parentSecondRan = true
	})
	w := PerformRequest(r, http.MethodGet, "/parent")

	require.NotNil(t, result)
	assert.True(t, result.Aborted)
	assert.Equal(t, http.StatusUnauthorized, w.Code)
	assert.True(t, parentSecondRan)
}

func TestDispatchDoesNotRetractWrittenResponse(t *testing.T) {
	r := New()
	r.GET("/child", func(c *Context) {
		c.String(http.StatusAccepted, "child-body")
	})
	var result *DispatchResult
	var writtenAfter bool
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)
		writtenAfter = c.Writer.Written()
		// Trying to override the child's status after it committed must fail
		// silently; the child's bytes cannot be retracted.
		c.Status(http.StatusTeapot)
		c.String(http.StatusTeapot, "parent-body")
	})
	w := PerformRequest(r, http.MethodGet, "/parent")

	require.NotNil(t, result)
	assert.True(t, result.Written)
	assert.True(t, writtenAfter)
	assert.Equal(t, http.StatusAccepted, w.Code)
	assert.Equal(t, "child-bodyparent-body", w.Body.String())
}

func TestDispatchKeysAreShallowSnapshot(t *testing.T) {
	r := New()
	r.GET("/child", func(c *Context) {
		assert.Equal(t, "parent-value", c.GetString("shared"))
		c.Set("child-only", "x")
		c.Delete("shared")
		_, deleted := c.Get("shared")
		assert.False(t, deleted)
	})
	r.GET("/parent", func(c *Context) {
		c.Set("shared", "parent-value")
		nested := map[string]string{"k": "v"}
		c.Set("nested", nested)

		_, err := c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)

		assert.Equal(t, "parent-value", c.GetString("shared"), "child Delete must not touch parent map")
		_, childOnly := c.Get("child-only")
		assert.False(t, childOnly, "child Set must not leak into parent map")
		assert.Equal(t, nested, c.MustGet("nested"), "values are shared by reference, not deep-copied")
	})
	w := PerformRequest(r, http.MethodGet, "/parent")
	assert.Equal(t, http.StatusOK, w.Code)
}

func TestDispatchErrorsAreExplicit(t *testing.T) {
	r := New()
	r.GET("/child", func(c *Context) {
		c.Error(errors.New("child-error")) //nolint:errcheck
	})
	var result *DispatchResult
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)
		assert.Empty(t, c.Errors, "child errors must not merge implicitly")
	})
	w := PerformRequest(r, http.MethodGet, "/parent")

	require.NotNil(t, result)
	assert.Equal(t, http.StatusOK, w.Code)
	require.Len(t, result.Errors, 1)
	assert.Equal(t, "child-error", result.Errors[0].Error())

	// A second route can merge explicitly.
	r2 := New()
	var merged int
	r2.GET("/child", func(c *Context) {
		c.Error(errors.New("child-error")) //nolint:errcheck
	})
	r2.GET("/parent", func(c *Context) {
		res, err := c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)
		res.MergeErrors(c)
		merged = len(c.Errors)
	})
	PerformRequest(r2, http.MethodGet, "/parent")
	assert.Equal(t, 1, merged)
}

// TestDispatchRestoresStateAfterPanicOutsideRecovery checks that even if the
// panic escapes all the way out (no Recovery inside the sub-chain), the parent
// Context keeps its params and chain index when control returns to the caller.
func TestDispatchRestoresStateAfterPanicOutsideRecovery(t *testing.T) {
	r := New()
	r.GET("/boom", func(c *Context) {
		panic("boom")
	})
	var params, fullPath string
	var index int8
	r.GET("/parent/:id", func(c *Context) {
		defer func() {
			if rec := recover(); rec != nil {
				params = c.Param("id")
				fullPath = c.FullPath()
				index = c.index
			}
		}()
		_, _ = c.Dispatch(http.MethodGet, "/boom")
	})
	PerformRequest(r, http.MethodGet, "/parent/kept")
	assert.Equal(t, "kept", params)
	assert.Equal(t, "/parent/:id", fullPath)
	assert.Equal(t, int8(0), index)
}

// TestDispatchPooledContextReuse makes sure the dispatch chain state is cleared
// when a Context is recycled by the engine pool, so a later request cannot see
// stale visited entries or a stale depth counter.
func TestDispatchPooledContextReuse(t *testing.T) {
	r := New()
	var depths []int
	r.GET("/parent", func(c *Context) {
		res, err := c.Dispatch(http.MethodGet, "/a")
		require.NoError(t, err)
		_ = res
		depths = append(depths, c.dispatchState.depth)
	})
	r.GET("/a", func(c *Context) {
		_, err := c.Dispatch(http.MethodGet, "/b")
		require.NoError(t, err)
	})
	r.GET("/b", func(c *Context) {})

	// Prime the pool with a dispatch chain.
	PerformRequest(r, http.MethodGet, "/parent")

	// Reuse pooled contexts for requests that dispatch again. If dispatchState
	// survived reset(), the visited set would still contain the earlier chain.
	var secondDepth int
	var secondErr error
	r.GET("/fresh", func(c *Context) {
		require.Nil(t, c.dispatchState, "pooled context must start a fresh chain")
		_, secondErr = c.Dispatch(http.MethodGet, "/b")
		secondDepth = c.dispatchState.depth
	})

	// Force pool round-trips: ServeHTTP gets a context and puts it back.
	for i := 0; i < 4; i++ {
		PerformRequest(r, http.MethodGet, "/fresh")
	}
	require.NoError(t, secondErr)
	assert.Equal(t, 0, secondDepth)
	// The depth counter is back to zero once the route's dispatches returned.
	assert.Equal(t, []int{0}, depths)
}

func TestDispatchSharesRequestContext(t *testing.T) {
	r := New()
	type key struct{}
	var deadlineOK, valuesOK bool
	req := httptest.NewRequest(http.MethodGet, "/parent", nil)
	ctx, cancel := context.WithTimeout(req.Context(), time.Hour)
	defer cancel()
	req = req.WithContext(context.WithValue(ctx, key{}, "shared"))

	r.GET("/child", func(c *Context) {
		_, valuesOK = c.Request.Context().Value(key{}).(string)
		_, deadlineOK = c.Request.Context().Deadline()
	})
	r.GET("/parent", func(c *Context) {
		_, err := c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)
	})

	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	assert.Equal(t, http.StatusOK, w.Code)
	assert.True(t, valuesOK, "child must see the Request.Context values")
	assert.True(t, deadlineOK, "child must share the Request.Context deadline")
}

func TestDispatchInvalidTarget(t *testing.T) {
	r := New()
	var dispatchErr error
	r.GET("/parent", func(c *Context) {
		_, dispatchErr = c.Dispatch(http.MethodGet, "no-leading-slash")
	})
	w := PerformRequest(r, http.MethodGet, "/parent")
	assert.Equal(t, http.StatusOK, w.Code)
	assert.Error(t, dispatchErr)
}

func TestDispatchDoesNotUseNewEngine(t *testing.T) {
	// Dispatch must run through the same engine, so group middleware attached
	// to the route is applied to the child too.
	var groupRuns int
	r := New()
	g := r.Group("/api", func(c *Context) {
		groupRuns++
	})
	g.GET("/parent", func(c *Context) {
		_, err := c.Dispatch(http.MethodGet, "/api/child")
		require.NoError(t, err)
	})
	g.GET("/child", func(c *Context) {})

	w := PerformRequest(r, http.MethodGet, "/api/parent")
	assert.Equal(t, http.StatusOK, w.Code)
	assert.Equal(t, 2, groupRuns, "child must run the same group middleware as the parent")
}

func TestDispatchResponseWriterIsShared(t *testing.T) {
	r := New()
	var childWriter, parentWriter ResponseWriter
	r.GET("/child", func(c *Context) {
		childWriter = c.Writer
	})
	var result *DispatchResult
	r.GET("/parent", func(c *Context) {
		parentWriter = c.Writer
		var err error
		result, err = c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)
	})
	PerformRequest(r, http.MethodGet, "/parent")
	require.NotNil(t, result)
	assert.Equal(t, parentWriter, childWriter, "child and parent share the same ResponseWriter")
	assert.Equal(t, parentWriter.Status(), result.Status)
}

func TestDispatchDefault404Body(t *testing.T) {
	r := New()
	var result *DispatchResult
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodGet, "/missing")
		require.NoError(t, err)
	})
	w := PerformRequest(r, http.MethodGet, "/parent")
	require.NotNil(t, result)
	assert.Equal(t, http.StatusNotFound, w.Code)
	assert.Equal(t, "404 page not found", w.Body.String())
}

func TestDispatchDefault405Body(t *testing.T) {
	r := New()
	r.HandleMethodNotAllowed = true
	r.GET("/exists", func(c *Context) {})
	var result *DispatchResult
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodPost, "/exists")
		require.NoError(t, err)
	})
	w := PerformRequest(r, http.MethodGet, "/parent")
	require.NotNil(t, result)
	assert.Equal(t, http.StatusMethodNotAllowed, w.Code)
	assert.Equal(t, "405 method not allowed", w.Body.String())
	assert.Equal(t, "GET", w.Header().Get("Allow"))
}

func TestDispatchEmptyMethodUsesRequestMethod(t *testing.T) {
	r := New()
	var seenMethod string
	r.POST("/child", func(c *Context) {
		seenMethod = c.Request.Method
	})
	r.POST("/parent", func(c *Context) {
		_, err := c.Dispatch("", "/child")
		require.NoError(t, err)
	})
	PerformRequest(r, http.MethodPost, "/parent")
	assert.Equal(t, http.MethodPost, seenMethod)
}

// TestDispatchParentUsesWrittenToDecide covers the documented pattern where a
// parent inspects c.Writer.Written() after a child and chooses what to do next.
// A child that produced no body leaves the writer open; one that committed a
// response cannot be undone.
func TestDispatchParentUsesWrittenToDecide(t *testing.T) {
	r := New()
	r.GET("/empty", func(c *Context) {
		c.Status(http.StatusNoContent) // sets a status but writes no body
	})
	r.GET("/written", func(c *Context) {
		c.String(http.StatusCreated, "child")
	})

	var openResult, committedResult *DispatchResult
	var openWritten, committedWritten bool
	r.GET("/parent", func(c *Context) {
		var err error
		openResult, err = c.Dispatch(http.MethodGet, "/empty")
		require.NoError(t, err)
		openWritten = c.Writer.Written()
		if !openWritten {
			// The child only set a status; the parent is free to decide the
			// final status when it actually writes.
			c.Status(http.StatusOK)
		}

		committedResult, err = c.Dispatch(http.MethodGet, "/written")
		require.NoError(t, err)
		committedWritten = c.Writer.Written()
		if !committedWritten {
			c.Status(http.StatusOK)
		}
	})
	w := PerformRequest(r, http.MethodGet, "/parent")

	require.NotNil(t, openResult)
	require.NotNil(t, committedResult)
	assert.False(t, openWritten)
	assert.True(t, committedWritten)
	assert.Equal(t, http.StatusCreated, w.Code)
	assert.Equal(t, "child", w.Body.String())
}

// TestDispatchChildRunsSameMiddlewareChain asserts the child route resolves
// through the engine's own trees, so its registered middleware (including the
// Recovery used by the tests) is present without building a fresh Engine.
func TestDispatchChildRunsSameMiddlewareChain(t *testing.T) {
	r := New()
	var middleware, recovered int
	r.Use(func(c *Context) {
		middleware++
		c.Next()
	}, RecoveryWithWriter(DefaultErrorWriter, func(c *Context, err any) {
		recovered++
		c.Status(http.StatusInternalServerError)
	}))
	r.GET("/child", func(c *Context) {
		panic("child middleware panic")
	})
	var result *DispatchResult
	r.GET("/parent", func(c *Context) {
		var err error
		result, err = c.Dispatch(http.MethodGet, "/child")
		require.NoError(t, err)
	})
	w := PerformRequest(r, http.MethodGet, "/parent")

	require.NotNil(t, result)
	// One middleware pass for the parent chain and one for the child chain.
	assert.Equal(t, 2, middleware)
	assert.Equal(t, 1, recovered)
	assert.Equal(t, http.StatusInternalServerError, w.Code)
}
