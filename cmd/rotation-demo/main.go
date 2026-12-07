// Application example, not part of upstream SCS. It drives the real
// app.NewDemo HTTP routes through an HTTP client with a cookie jar, rotates the
// stored-session keys and records the observable results.
package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/cookiejar"
	"net/http/httptest"
	"net/url"
	"os"
	"path/filepath"

	"github.com/alexedwards/scs/v2"
	"github.com/alexedwards/scs/v2/app"
)

func main() {
	amber := bytes.Repeat([]byte{0x21}, 32)
	blue := bytes.Repeat([]byte{0x42}, 32)

	codec, err := scs.NewRotatingCodec("amber", map[string][]byte{"amber": amber}, true)
	if err != nil {
		fail(err)
	}
	demo := app.NewDemo(codec)

	jar, err := cookiejar.New(nil)
	if err != nil {
		fail(err)
	}
	client := &http.Client{Jar: jar, Transport: &handlerTransport{handler: demo.Handler}}

	token := ""

	// 1. Create the record through the real login route. The session cookie is
	// kept by the client's cookie jar.
	body, header, err := request(client, "/login")
	if err != nil {
		fail(err)
	}
	if body != "signed in" {
		fail(fmt.Errorf("login body = %q", body))
	}
	for _, c := range header["Set-Cookie"] {
		token = cookieValue(c)
	}
	storedBefore, found, err := demo.Store.Find(token)
	if err != nil || !found {
		fail(fmt.Errorf("login record missing: %v %v", found, err))
	}
	originalDeadline, originalValues, err := codec.Decode(storedBefore)
	if err != nil {
		fail(err)
	}
	if originalValues["user"] != "mira" || originalValues["visits"] != 1 {
		fail(fmt.Errorf("unexpected login values %v", originalValues))
	}

	// 2. Rotate keys. The browser keeps the same session cookie.
	if err := codec.ReplaceKeys("blue", map[string][]byte{"amber": amber, "blue": blue}); err != nil {
		fail(err)
	}

	// 3. Read-only profile access migrates the stored ciphertext lazily,
	// without a new cookie and without renewing the session deadline.
	profile, readHeader, err := request(client, "/profile")
	if err != nil {
		fail(err)
	}
	if profile != "mira:1" {
		fail(fmt.Errorf("profile body = %q", profile))
	}
	setCookieOnRead := len(readHeader["Set-Cookie"])

	storedAfter, found, err := demo.Store.Find(token)
	if err != nil || !found {
		fail(fmt.Errorf("migrated record missing: %v %v", found, err))
	}
	if !bytes.HasPrefix(storedAfter, []byte("SCSENC1\x00")) {
		fail(fmt.Errorf("stored record is not an envelope"))
	}
	idLen := int(storedAfter[8])
	storedPrimary := string(storedAfter[9 : 9+idLen])
	deadlineAfter, valuesAfter, err := codec.Decode(storedAfter)
	if err != nil {
		fail(err)
	}
	if !deadlineAfter.Equal(originalDeadline) {
		fail(fmt.Errorf("migration moved the deadline from %v to %v", originalDeadline, deadlineAfter))
	}
	if valuesAfter["user"] != "mira" || valuesAfter["visits"] != 1 {
		fail(fmt.Errorf("migration changed values %v", valuesAfter))
	}

	// Cookie value must be unchanged after the read.
	cookieToken := tokenFromJar(jar, demo)
	tokenUnchanged := cookieToken == token

	// 4. A business write goes through the normal primary-key Commit path.
	visits, _, err := request(client, "/visit")
	if err != nil {
		fail(err)
	}
	if visits != "2" {
		fail(fmt.Errorf("visit body = %q", visits))
	}
	visitsAfterWrite := 2

	// 5. Logout deletes the stored record with the unchanged token.
	if _, _, err := request(client, "/logout"); err != nil {
		fail(err)
	}
	_, found, err = demo.Store.Find(token)
	if err != nil {
		fail(err)
	}
	logoutDeleted := !found

	out := map[string]interface{}{
		"profile":            profile,
		"token_unchanged":    tokenUnchanged,
		"set_cookie_on_read": setCookieOnRead,
		"stored_primary":     storedPrimary,
		"visits_after_write": visitsAfterWrite,
		"logout_deleted":     logoutDeleted,
	}
	if err := os.MkdirAll(".task-output", 0755); err != nil {
		fail(err)
	}
	path := filepath.Join(".task-output", "rotation.json")
	b, err := json.MarshalIndent(out, "", "  ")
	if err != nil {
		fail(err)
	}
	if err := os.WriteFile(path, append(b, '\n'), 0644); err != nil {
		fail(err)
	}
	fmt.Printf("ROTATION_DEMO %s\n", path)
}

// handlerTransport executes requests directly against an http.Handler without
// opening a local socket. Requests and cookies are still real net/http
// requests, responses and header values.
type handlerTransport struct {
	handler http.Handler
}

func (h *handlerTransport) RoundTrip(r *http.Request) (*http.Response, error) {
	w := httptest.NewRecorder()
	h.handler.ServeHTTP(w, r)
	resp := w.Result()
	resp.Request = r
	return resp, nil
}

func request(client *http.Client, path string) (string, http.Header, error) {
	req, err := http.NewRequest(http.MethodGet, "http://demo.local"+path, nil)
	if err != nil {
		return "", nil, err
	}
	resp, err := client.Do(req)
	if err != nil {
		return "", nil, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return "", resp.Header, fmt.Errorf("%s: status %d", path, resp.StatusCode)
	}
	b, err := io.ReadAll(resp.Body)
	if err != nil {
		return "", resp.Header, err
	}
	return string(b), resp.Header, nil
}

func tokenFromJar(jar http.CookieJar, d *app.Demo) string {
	u := &url.URL{Scheme: "http", Host: "demo.local", Path: "/"}
	cookies := jar.Cookies(u)
	for _, c := range cookies {
		if c.Name == d.Manager.Cookie.Name {
			return c.Value
		}
	}
	return ""
}

func cookieValue(setCookie string) string {
	parts := bytes.Split([]byte(setCookie), []byte(";"))
	if len(parts) == 0 {
		return ""
	}
	kv := bytes.SplitN(parts[0], []byte("="), 2)
	if len(kv) != 2 {
		return ""
	}
	return string(kv[1])
}

func fail(err error) {
	fmt.Fprintln(os.Stderr, "rotation-demo:", err)
	os.Exit(1)
}
