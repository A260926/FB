package jsonrpc2_test

import (
	"context"
	"encoding/json"
	"github.com/sourcegraph/jsonrpc2"
	"net"
	"testing"
	"time"
)

// Existing single-object transport and reverse calls, without batch support.
func TestSeedTransportRoundTrip(t *testing.T) {
	codecs := []struct {
		name  string
		codec jsonrpc2.ObjectCodec
	}{
		{"plain", jsonrpc2.PlainObjectCodec{}},
		{"varint", jsonrpc2.VarintObjectCodec{}},
		{"vscode", jsonrpc2.VSCodeObjectCodec{}},
	}
	for _, item := range codecs {
		t.Run(item.name, func(t *testing.T) {
			ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancel()
			x, y := net.Pipe()
			inner := jsonrpc2.HandlerWithError(func(ctx context.Context, c *jsonrpc2.Conn, r *jsonrpc2.Request) (interface{}, error) {
				var n int
				if err := json.Unmarshal(*r.Params, &n); err != nil {
					return nil, err
				}
				return n + 1, nil
			})
			outer := jsonrpc2.HandlerWithError(func(ctx context.Context, c *jsonrpc2.Conn, r *jsonrpc2.Request) (interface{}, error) {
				var n int
				err := c.Call(ctx, "inner", 41, &n)
				return n, err
			})
			a := jsonrpc2.NewConn(ctx, jsonrpc2.NewBufferedStream(x, item.codec), jsonrpc2.AsyncHandler(inner))
			b := jsonrpc2.NewConn(ctx, jsonrpc2.NewBufferedStream(y, item.codec), jsonrpc2.AsyncHandler(outer))
			defer a.Close()
			defer b.Close()
			var n int
			if err := a.Call(ctx, "outer", nil, &n); err != nil {
				t.Fatal(err)
			}
			if n != 42 {
				t.Fatalf("reverse call = %d, want 42", n)
			}
		})
	}
}
