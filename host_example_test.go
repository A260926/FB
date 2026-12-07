package routing_test

import (
	"fmt"
	"net/http/httptest"
	"strings"

	routing "github.com/go-ozzo/ozzo-routing/v2"
)

// ExampleRouter_hostGroups shows one router serving an admin site and two tenant
// sites, plus the default site for hosts without a dedicated group.
func ExampleRouter_hostGroups() {
	r := routing.New()

	// the admin site only exposes a health check
	admin := r.HostGroup("admin.example.test")
	admin.Get("/health", func(c *routing.Context) error {
		_, err := fmt.Fprint(c.Response, "admin site is healthy")
		return err
	})

	// every tenant gets the same routes under its own subdomain
	tenant := r.HostGroup("<tenant>.example.test")
	tenant.Get("/docs/<id>", func(c *routing.Context) error {
		_, err := fmt.Fprintf(c.Response, "tenant %s serves document %s", c.Param("tenant"), c.Param("id"))
		return err
	})

	// routes without a host condition form the default site
	r.Get("/docs/<id>", func(c *routing.Context) error {
		_, err := fmt.Fprint(c.Response, "default site serves document "+c.Param("id"))
		return err
	})

	request := func(method, host, target string) {
		req := httptest.NewRequest(method, target, nil)
		req.Host = host
		w := httptest.NewRecorder()
		r.ServeHTTP(w, req)
		fmt.Printf("%s %s%s -> %d %s\n", method, host, target, w.Code, strings.TrimSpace(w.Body.String()))
	}

	request("GET", "admin.example.test", "/health")
	request("GET", "blue.example.test", "/docs/7")
	request("GET", "green.example.test", "/docs/9")
	// the admin scope has no /docs route, so this is a hard 404 with no cross-site fallback
	request("GET", "admin.example.test", "/docs/7")
	// an unknown host is handled by the default group
	request("GET", "www.example.org", "/docs/7")

	// Output:
	// GET admin.example.test/health -> 200 admin site is healthy
	// GET blue.example.test/docs/7 -> 200 tenant blue serves document 7
	// GET green.example.test/docs/9 -> 200 tenant green serves document 9
	// GET admin.example.test/docs/7 -> 404 Not Found
	// GET www.example.org/docs/7 -> 200 default site serves document 7
}
