package catalog

import (
	"encoding/json"
	"github.com/graphql-go/graphql"
	"net/http"
)

// Handler is the normal HTTP entry for the catalog page's GraphQL requests.
func (s *Service) Handler(schema graphql.Schema) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		var q struct {
			Query     string                 `json:"query"`
			Variables map[string]interface{} `json:"variables"`
		}
		if err := json.NewDecoder(r.Body).Decode(&q); err != nil {
			http.Error(w, err.Error(), 400)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(s.Run(r.Context(), schema, q.Query, q.Variables))
	})
}
