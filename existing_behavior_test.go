package message_test

import (
	"bytes"
	message "github.com/emersion/go-message"
	fc "github.com/emersion/go-message/task_support/fixturecheck"
	"io"
	"os"
	"testing"
)

// baselineRebuild exercises the existing decoded-tree writer; it is not an editor.
func baselineRebuild(e *message.Entity) (*message.Entity, error) {
	r := e.MultipartReader()
	if r == nil {
		b, err := io.ReadAll(e.Body)
		if err != nil {
			return nil, err
		}
		return &message.Entity{Header: e.Header.Copy(), Body: bytes.NewReader(b)}, nil
	}
	var children []*message.Entity
	for {
		p, err := r.NextPart()
		if err == io.EOF {
			break
		}
		if err != nil {
			return nil, err
		}
		child, err := baselineRebuild(p)
		if err != nil {
			return nil, err
		}
		children = append(children, child)
	}
	return message.NewMultipart(e.Header.Copy(), children)
}
func TestBaseline(t *testing.T) {
	raw, e := os.ReadFile("fixtures/draft.eml")
	if e != nil {
		t.Fatal(e)
	}
	entity, e := message.Read(bytes.NewReader(raw))
	if e != nil {
		t.Fatal(e)
	}
	if entity.Header.Get("Subject") != "Signed draft" {
		t.Fatal("wrong subject")
	}
	var b bytes.Buffer
	if e = entity.WriteTo(&b); e != nil {
		t.Fatal(e)
	}
	if !bytes.Equal(raw, b.Bytes()) {
		t.Fatal("existing opaque multipart passthrough changed fixture")
	}
	entity, e = message.Read(bytes.NewReader(raw))
	if e != nil {
		t.Fatal(e)
	}
	leaves, signed := 0, 0
	seen := false
	e = entity.Walk(func(path []int, p *message.Entity, err error) error {
		if err != nil {
			return err
		}
		typ, _, err := p.Header.ContentType()
		if err != nil {
			return err
		}
		if typ == "multipart/signed" {
			signed++
		}
		if p.MultipartReader() == nil {
			leaves++
			body, err := io.ReadAll(p.Body)
			if err != nil {
				return err
			}
			if string(body) == "original plain\nline 2" {
				seen = true
			}
		}
		return nil
	})
	if e != nil {
		t.Fatal(e)
	}
	if leaves != 8 || signed != 3 || !seen {
		t.Fatalf("walk leaves=%d signed=%d decoded=%v", leaves, signed, seen)
	}
	if e = fc.VerifyAll(raw, "fixtures/public-cert.pem"); e != nil {
		t.Fatal(e)
	}
	entity, e = message.Read(bytes.NewReader(raw))
	if e != nil {
		t.Fatal(e)
	}
	rebuilt, e := baselineRebuild(entity)
	if e != nil {
		t.Fatal(e)
	}
	b.Reset()
	if e = rebuilt.WriteTo(&b); e != nil {
		t.Fatal(e)
	}
	if bytes.Equal(raw, b.Bytes()) {
		t.Fatal("fixture does not expose existing reconstruction normalization")
	}
	if e = fc.VerifyAll(b.Bytes(), "fixtures/public-cert.pem"); e == nil {
		t.Fatal("fixture did not expose signed-byte change")
	}
	t.Log("BASELINE exact opaque roundtrip, 8 decoded leaves, 3 CMS signatures PASS")
	t.Log("BASELINE existing decoded-tree rebuild changes protected bytes and fails CMS as expected")
}
