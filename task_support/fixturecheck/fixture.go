// Package fixturecheck checks only the known CRLF fixture layout, not arbitrary MIME.
package fixturecheck

import (
	"bytes"
	"encoding/base64"
	"fmt"
	"io"
	"mime"
	"net/mail"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

// Part returns the complete raw entity between fixed delimiter lines.
// It is deliberately limited to fixtures with no boundary collision or transport padding.
func Part(raw []byte, boundary string, index int) ([]byte, error) {
	sep := []byte("\r\n--" + boundary + "\r\n")
	chunks := bytes.Split(raw, sep)
	if index < 0 || len(chunks) <= index+1 {
		return nil, fmt.Errorf("missing fixture part %s[%d]", boundary, index)
	}
	p := chunks[index+1]
	if end := bytes.Index(p, []byte("\r\n--"+boundary+"--\r\n")); end >= 0 {
		p = p[:end]
	}
	return append([]byte(nil), p...), nil
}
func MustPart(raw []byte, b string, i int) []byte {
	p, e := Part(raw, b, i)
	if e != nil {
		panic(e)
	}
	return p
}
func Type(raw []byte) string {
	m, e := mail.ReadMessage(bytes.NewReader(raw))
	if e != nil {
		return ""
	}
	typ, _, e := mime.ParseMediaType(m.Header.Get("Content-Type"))
	if e != nil {
		return ""
	}
	return typ
}
func Header(raw []byte, name string) string {
	m, e := mail.ReadMessage(bytes.NewReader(raw))
	if e != nil {
		return ""
	}
	return m.Header.Get(name)
}
func Verify(raw []byte, boundary, cert string) error {
	content, e := Part(raw, boundary, 0)
	if e != nil {
		return e
	}
	sig, e := Part(raw, boundary, 1)
	if e != nil {
		return e
	}
	m, e := mail.ReadMessage(bytes.NewReader(sig))
	if e != nil {
		return e
	}
	body, e := io.ReadAll(base64.NewDecoder(base64.StdEncoding, m.Body))
	if e != nil {
		return e
	}
	dir, e := os.MkdirTemp("", "workbench-verify-")
	if e != nil {
		return e
	}
	defer os.RemoveAll(dir)
	if e = os.WriteFile(filepath.Join(dir, "entity"), content, 0600); e != nil {
		return e
	}
	if e = os.WriteFile(filepath.Join(dir, "signature.der"), body, 0600); e != nil {
		return e
	}
	cmd := exec.Command("openssl", "cms", "-verify", "-binary", "-inform", "DER", "-in", filepath.Join(dir, "signature.der"), "-content", filepath.Join(dir, "entity"), "-certfile", cert, "-nointern", "-noverify", "-out", os.DevNull)
	out, e := cmd.CombinedOutput()
	if e != nil {
		return fmt.Errorf("CMS verify: %w: %s", e, strings.TrimSpace(string(out)))
	}
	return nil
}
func VerifyAll(raw []byte, cert string) error {
	outer := MustPart(raw, "envelope-boundary", 0)
	if e := Verify(outer, "outer-boundary", cert); e != nil {
		return e
	}
	bundle := MustPart(outer, "outer-boundary", 0)
	inner := MustPart(bundle, "bundle-boundary", 1)
	if e := Verify(inner, "inner-boundary", cert); e != nil {
		return e
	}
	return Verify(MustPart(raw, "envelope-boundary", 2), "sibling-boundary", cert)
}
