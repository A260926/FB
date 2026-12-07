// Copyright 2014-2019 Liu Dong <ddliuhb@gmail.com>.
// Licensed under the MIT license.

// This example runs a login flow that redirects twice and groups all cookies
// produced by the hops into one atomic transaction.
package main

import (
	"fmt"
	"io"
	"net/http"

	"github.com/ddliu/go-httpclient"
)

func main() {
	client := httpclient.NewHttpClient()

	res, err := client.
		Begin().
		WithOption(httpclient.OPT_COOKIE_TRANSACTION, true).
		WithCookie(&http.Cookie{
			Name:  "request-id",
			Value: "abc",
			Path:  "/",
		}).
		Post("http://localhost:8080/login", map[string]string{
			"user": "alice",
		})
	if err != nil {
		// On error nothing from this chain is published.
		panic(err)
	}
	defer res.Body.Close()

	// The transaction's cookies are published before Do returns: they are
	// visible here even though the final body has not been read.
	fmt.Printf("status: %d\n", res.StatusCode)
	fmt.Printf("cookies after commit: %v\n", client.CookieValues("http://localhost:8080/"))

	body, _ := io.ReadAll(res.Body)
	fmt.Printf("body: %s\n", body)
}
