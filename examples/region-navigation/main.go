// Command region-navigation is a database-free Fir example: a color picker
// whose filter links update only the themes region through GET navigation,
// while the address bar, browser history and the favorite/input controls
// outside the region keep working as normal.
package main

import (
	"fmt"
	"log"
	"net"
	"net/http"

	"github.com/livefir/fir"
)

// palette is a fixed, in-memory color scheme. No database is involved.
type palette struct {
	Key    string
	Label  string
	Colors []string
}

var palettes = map[string]palette{
	"sunset": {
		Key:    "sunset",
		Label:  "Sunset",
		Colors: []string{"#ff6b6b", "#feca57", "#ff9ff3"},
	},
	"ocean": {
		Key:    "ocean",
		Label:  "Ocean",
		Colors: []string{"#0abde3", "#54a0ff", "#5f27cd"},
	},
	"forest": {
		Key:    "forest",
		Label:  "Forest",
		Colors: []string{"#1dd1a1", "#10ac84", "#222f3e"},
	},
}

var paletteOrder = []string{"sunset", "ocean", "forest"}

func main() {
	controller := fir.NewController("region-navigation-example", fir.WithDisableWebsocket())
	mux := http.NewServeMux()

	mux.HandleFunc("/fir.js", func(w http.ResponseWriter, r *http.Request) {
		http.ServeFile(w, r, "alpinejs-plugin/dist/fir.min.js")
	})
	mux.HandleFunc("/alpine.js", func(w http.ResponseWriter, r *http.Request) {
		http.ServeFile(w, r, "task_support/static/alpine.min.js")
	})

	mux.Handle("/", controller.RouteFunc(func() fir.RouteOptions {
		return fir.RouteOptions{
			fir.ID("region-navigation"),
			fir.Content("examples/region-navigation/templates/page.html"),
			// the error template intentionally omits the region root, so a
			// navigation GET for an unknown theme is a non-2xx response.
			fir.ErrorContent("examples/region-navigation/templates/error.html"),
			fir.NavigationRegion("themes"),
			fir.OnLoad(func(ctx fir.RouteContext) error {
				key := ctx.Request().URL.Query().Get("theme")
				if key == "" {
					key = "sunset"
				}
				selected, ok := palettes[key]
				if !ok {
					// a navigation GET for an unknown theme renders the error
					// page without the region, so the client gets a non-2xx
					// navigation response and keeps the previous content.
					return ctx.Status(http.StatusNotFound, fmt.Errorf("unknown theme %q", key))
				}
				return ctx.Data(map[string]any{
					"selected": selected,
					"palettes": paletteOrder,
					"labels":   palettes,
				})
			}),
			fir.OnEvent("favorite", func(ctx fir.RouteContext) error {
				return ctx.State(map[string]any{"favorited": true})
			}),
		}
	}))

	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		log.Fatal(err)
	}
	fmt.Printf("REGION_NAV_SERVER http://%s\n", listener.Addr())
	log.Fatal(http.Serve(listener, mux))
}
