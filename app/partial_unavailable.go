//go:build !partial_target

package app

import "net/http"

func partialHandler(w http.ResponseWriter, r *http.Request) {
	http.Error(w, "partial evaluation is not implemented", http.StatusNotImplemented)
}
