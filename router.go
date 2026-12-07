// Copyright 2016 Qiang Xue. All rights reserved.
// Use of this source code is governed by a MIT-style
// license that can be found in the LICENSE file.

// Package routing provides high performance and powerful HTTP routing capabilities.
package routing

import (
	"net/http"
	"net/url"
	"sort"
	"strings"
	"sync"
)

type (
	// Handler is the function for handling HTTP requests.
	Handler func(*Context) error

	// Router manages routes and dispatches HTTP requests to the handlers of the matching routes.
	Router struct {
		RouteGroup
		IgnoreTrailingSlash bool // whether to ignore trailing slashes in the end of the request URL
		UseEscapedPath      bool // whether to use encoded URL instead of decoded URL to match routes
		pool                sync.Pool
		routes              []*Route
		namedRoutes         map[string]*Route
		hostScopes          []*hostScope // all host-conditional scopes; the default group lives in RouteGroup.host
		maxParams           int          // maximum number of parameters (path plus host) among all routes
		notFound            []Handler
		notFoundHandlers    []Handler
	}

	// routeStore stores route paths and the corresponding handlers.
	routeStore interface {
		Add(key string, data interface{}) int
		Get(key string, pvalues []string) (data interface{}, pnames []string)
		String() string
	}
)

// Methods lists all supported HTTP methods by Router.
var Methods = []string{
	"CONNECT",
	"DELETE",
	"GET",
	"HEAD",
	"OPTIONS",
	"PATCH",
	"POST",
	"PUT",
	"TRACE",
}

// New creates a new Router object.
func New() *Router {
	r := &Router{
		namedRoutes: make(map[string]*Route),
	}
	r.RouteGroup = *newRouteGroup("", r, make([]Handler, 0))
	r.RouteGroup.host = newHostScope(hostExact, "", "", "")
	r.NotFound(MethodNotAllowedHandler, NotFoundHandler)
	r.pool.New = func() interface{} {
		return &Context{
			pvalues: make([]string, r.maxParams),
			router:  r,
		}
	}
	return r
}

// ServeHTTP handles the HTTP request.
// It is required by http.Handler
func (r *Router) ServeHTTP(res http.ResponseWriter, req *http.Request) {
	c := r.pool.Get().(*Context)
	if len(c.pvalues) < r.maxParams {
		// routes may have been registered after this context was pooled
		c.pvalues = make([]string, r.maxParams)
	}
	c.init(res, req)
	scope, hostParamValue := r.scopeForHost(req.Host)
	path := req.URL.Path
	if r.UseEscapedPath {
		path = r.normalizeRequestPath(req.URL.EscapedPath())
	} else {
		path = r.normalizeRequestPath(path)
	}
	c.handlers, c.pnames = scope.find(req.Method, path, c.pvalues, r.notFoundHandlers)
	if r.UseEscapedPath {
		for i, v := range c.pvalues {
			c.pvalues[i], _ = url.QueryUnescape(v)
		}
	}
	if scope.kind == hostParam && hostParamValue != "" {
		// the host parameter is appended after the path parameters; the name slice is
		// rebuilt per request so a pooled context never keeps parameters of a previous request
		c.pnames = r.withHostParamName(c.pnames, scope.param)
		c.pvalues[len(c.pnames)-1] = hostParamValue
	} else {
		c.pnames = r.copyParamNames(c.pnames)
	}
	c.hostScope = scope
	c.requestPath = path
	if err := c.Next(); err != nil {
		r.handleError(c, err)
	}
	r.pool.Put(c)
}

// withHostParamName returns a fresh parameter-name slice consisting of pnames plus name.
func (r *Router) withHostParamName(pnames []string, name string) []string {
	names := make([]string, 0, len(pnames)+1)
	names = append(names, pnames...)
	return append(names, name)
}

// copyParamNames returns a fresh copy of pnames so that the store-owned
// parameter-name slice is never retained by a pooled context.
func (r *Router) copyParamNames(pnames []string) []string {
	names := make([]string, len(pnames))
	copy(names, pnames)
	return names
}

// Route returns the named route.
// Nil is returned if the named route cannot be found.
func (r *Router) Route(name string) *Route {
	return r.namedRoutes[name]
}

// Routes returns all routes managed by the router.
func (r *Router) Routes() []*Route {
	return r.routes
}

// Use appends the specified handlers to the router and shares them with all routes.
func (r *Router) Use(handlers ...Handler) {
	r.RouteGroup.Use(handlers...)
	r.notFoundHandlers = combineHandlers(r.handlers, r.notFound)
}

// NotFound specifies the handlers that should be invoked when the router cannot find any route matching a request.
// Note that the handlers registered via Use will be invoked first in this case.
func (r *Router) NotFound(handlers ...Handler) {
	r.notFound = handlers
	r.notFoundHandlers = combineHandlers(r.handlers, r.notFound)
}

// Find determines the handlers and parameters to use for a specified method and path.
// Only the default host group (routes without a host condition) is queried.
func (r *Router) Find(method, path string) (handlers []Handler, params map[string]string) {
	pvalues := make([]string, r.defaultScope().maxParams)
	handlers, pnames := r.defaultScope().find(method, path, pvalues, r.notFoundHandlers)
	params = make(map[string]string, len(pnames))
	for i, n := range pnames {
		params[n] = pvalues[i]
	}
	return handlers, params
}

// handleError is the error handler for handling any unhandled errors.
func (r *Router) handleError(c *Context, err error) {
	if httpError, ok := err.(HTTPError); ok {
		http.Error(c.Response, httpError.Error(), httpError.StatusCode())
	} else {
		http.Error(c.Response, err.Error(), http.StatusInternalServerError)
	}
}

func (r *Router) addRoute(route *Route, handlers []Handler) {
	path := route.group.prefix + route.path

	r.routes = append(r.routes, route)

	scope := r.defaultScope()
	if route.group.host != nil {
		scope = route.group.host
	}
	store := scope.stores[route.method]
	if store == nil {
		store = newStore()
		scope.stores[route.method] = store
	}

	// an asterisk at the end matches any number of characters
	if strings.HasSuffix(path, "*") {
		path = path[:len(path)-1] + "<:.*>"
	}

	if n := store.Add(path, handlers); n > scope.maxParams {
		scope.maxParams = n
	}
	// the host parameter occupies one more value slot in the pooled context
	total := scope.maxParams
	if scope.kind == hostParam {
		total++
	}
	if total > r.maxParams {
		r.maxParams = total
		r.resetPool()
	}
}

// resetPool drops pooled contexts whose parameter value arrays are too small.
func (r *Router) resetPool() {
	r.pool = sync.Pool{New: func() interface{} {
		return &Context{
			pvalues: make([]string, r.maxParams),
			router:  r,
		}
	}}
}

// normalizeRequestPath normalizes the request path according to the router options.
func (r *Router) normalizeRequestPath(path string) string {
	if r.IgnoreTrailingSlash && len(path) > 1 && path[len(path)-1] == '/' {
		for i := len(path) - 2; i > 0; i-- {
			if path[i] != '/' {
				return path[0 : i+1]
			}
		}
		return path[0:1]
	}
	return path
}

// NotFoundHandler returns a 404 HTTP error indicating a request has no matching route.
func NotFoundHandler(*Context) error {
	return NewHTTPError(http.StatusNotFound)
}

// MethodNotAllowedHandler handles the situation when a request has matching route without matching HTTP method.
// In this case, the handler will respond with an Allow HTTP header listing the allowed HTTP methods.
// Otherwise, the handler will do nothing and let the next handler (usually a NotFoundHandler) to handle the problem.
// Only routes within the host scope selected for the request are considered.
func MethodNotAllowedHandler(c *Context) error {
	methods := c.Router().findAllowedMethods(c)
	if len(methods) == 0 {
		return nil
	}
	methods["OPTIONS"] = true
	ms := make([]string, len(methods))
	i := 0
	for method := range methods {
		ms[i] = method
		i++
	}
	sort.Strings(ms)
	c.Response.Header().Set("Allow", strings.Join(ms, ", "))
	if c.Request.Method != "OPTIONS" {
		c.Response.WriteHeader(http.StatusMethodNotAllowed)
	}
	c.Abort()
	return nil
}

// findAllowedMethods returns the methods matching the current request path within
// the host scope selected for the request.
func (r *Router) findAllowedMethods(c *Context) map[string]bool {
	if c.hostScope != nil {
		return c.hostScope.findAllowedMethods(c.requestPath)
	}
	return r.defaultScope().findAllowedMethods(c.requestPath)
}

// HTTPHandlerFunc adapts a http.HandlerFunc into a routing.Handler.
func HTTPHandlerFunc(h http.HandlerFunc) Handler {
	return func(c *Context) error {
		h(c.Response, c.Request)
		return nil
	}
}

// HTTPHandler adapts a http.Handler into a routing.Handler.
func HTTPHandler(h http.Handler) Handler {
	return func(c *Context) error {
		h.ServeHTTP(c.Response, c.Request)
		return nil
	}
}
