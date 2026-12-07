package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"github.com/gin-gonic/gin"
	"github.com/sosedoff/pgweb/pkg/api"
	"github.com/sosedoff/pgweb/pkg/client"
	"github.com/sosedoff/pgweb/pkg/command"
	"github.com/sosedoff/pgweb/task_support/pgfixture"
	"net/http/httptest"
	"net/url"
	"strings"
)

func check(ok bool, msg string) {
	if !ok {
		panic(msg)
	}
}
func main() {
	gap := flag.Bool("gap", false, "report initial missing timeline routes")
	flag.Parse()
	s, e := pgfixture.Start(func(c *pgfixture.Conn, q string) pgfixture.Reply {
		switch strings.TrimSpace(q) {
		case "SELECT version()":
			return pgfixture.Reply{Columns: []pgfixture.Column{{Name: "version", OID: 25}}, Rows: [][]string{{"PostgreSQL 15.0"}}}
		case "SELECT 42":
			return pgfixture.Reply{Columns: []pgfixture.Column{{Name: "answer", OID: 23}}, Rows: [][]string{{"42"}}}
		case "UPDATE fixture SET n=1":
			return pgfixture.Reply{Tag: "UPDATE 1"}
		default:
			return pgfixture.Reply{ErrorCode: "42601", ErrorMessage: "fixture accepts only documented smoke queries"}
		}
	})
	check(e == nil, fmt.Sprint(e))
	defer s.Close()
	db, e := client.NewFromUrl(s.URL(), nil)
	check(e == nil, fmt.Sprint(e))
	defer db.Close()
	check(db.ServerVersion() == "15.0", "production version initialization")
	r, e := db.Query("SELECT 42")
	check(e == nil && len(r.Rows) == 1 && fmt.Sprint(r.Rows[0][0]) == "42", "production query and result conversion")
	r, e = db.Query("UPDATE fixture SET n=1")
	check(e == nil && fmt.Sprint(r.Rows[0][0]) == "1", "production Exec RowsAffected")
	fmt.Println("CLIENT_OK version=15.0 query=42 affected=1")
	command.Opts.Sessions = false
	command.Opts.Prefix = ""
	gin.SetMode(gin.TestMode)
	api.DbClient = db
	router := gin.New()
	api.SetupRoutes(router)
	body := url.Values{"query": {"SELECT 42"}}.Encode()
	req := httptest.NewRequest("POST", "/api/query", strings.NewReader(body))
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	w := httptest.NewRecorder()
	router.ServeHTTP(w, req)
	var result struct {
		Rows [][]any `json:"rows"`
	}
	e = json.Unmarshal(w.Body.Bytes(), &result)
	check(e == nil && w.Code == 200 && len(result.Rows) == 1 && fmt.Sprint(result.Rows[0][0]) == "42", "real HTTP query route")
	w = httptest.NewRecorder()
	router.ServeHTTP(w, httptest.NewRequest("GET", "/", nil))
	check(w.Code == 200 && strings.Contains(w.Body.String(), "pgweb"), "embedded production home page")
	fmt.Println("HTTP_OK query_status=200 result=42 embedded_home=200")
	if *gap {
		w = httptest.NewRecorder()
		router.ServeHTTP(w, httptest.NewRequest("GET", "/api/timeline", nil))
		check(w.Code == 404, "initial timeline route must be absent")
		fmt.Println("INITIAL_GAP timeline_status=404")
	}
	check(len(s.Queries()) >= 4, "wire query records")
	fmt.Println("WIRE_OK driver=lib/pq offline_peer=true")
}
