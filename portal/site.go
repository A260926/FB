// Package portal is a reusable login application mounted by its host service.
package portal

import (
	"fmt"
	"github.com/go-zoo/bone"
	"net/http"
)

type Mount func(*bone.Mux, string, bone.Router) *bone.Route

func Legacy(m *bone.Mux, p string, r bone.Router) *bone.Route { return m.SubRoute(p, r) }
func Child() *bone.Mux {
	c := bone.New()
	c.GetFunc("/login", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "login portal") })
	c.GetFunc("/start", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Location", "/login?return=%2Fdocs#top")
		w.WriteHeader(302)
	})
	c.GetFunc("/external", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Location", "https://identity.example/login?x=1")
		w.WriteHeader(302)
	})
	c.GetFunc("/encoded", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Location", "/files/a%2Fb?q=%2B#frag")
		w.WriteHeader(307)
	})
	return c
}
func Host(mount Mount) *bone.Mux {
	root, tenant, child := bone.New(), bone.New(), Child()
	mount(tenant, "/console", child)
	mount(root, "/tenant", tenant)
	mount(root, "/embed", child)
	root.GetFunc("/tenant-old/start", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "sibling") })
	return root
}
