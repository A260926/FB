// Copyright IBM Corp. 2016, 2026
// SPDX-License-Identifier: MPL-2.0

package plugin

import (
	"bytes"
	"context"
	"net"
	"path/filepath"
	"testing"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/test/bufconn"
)

// generation_fixture_test.go verifies the barrier demo fixture used by
// generation_demo_test.go through the REAL go-plugin Dispense paths but over
// in-memory transports (net.Pipe for net/rpc, bufconn for gRPC), so the
// fixture's service naming and registration are checked without binding an OS
// socket. The process-level blue/green behavior is covered by
// generation_test.go (deterministic seam) and generation_demo_test.go (real
// subprocesses with file barriers).

// TestGenerationDemoFixture_NetRPCDispense drives gmDemoPlugin through
// RPCServer.ServeConn + NewRPCClient + Dispense over net.Pipe. In particular
// it pins the fixed "Plugin." service prefix that go-plugin uses for
// dispensed net/rpc implementations.
func TestGenerationDemoFixture_NetRPCDispense(t *testing.T) {
	dir := t.TempDir()
	ps := gmDemoPluginMap(dir, 3)

	server := &RPCServer{Plugins: ps, Stdout: new(bytes.Buffer), Stderr: new(bytes.Buffer)}
	clientConn, serverConn := net.Pipe()
	go server.ServeConn(serverConn)

	rc, err := NewRPCClient(clientConn, ps)
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = rc.Close() }()

	raw, err := rc.Dispense(gmDemoPluginName)
	if err != nil {
		t.Fatalf("Dispense: %v", err)
	}
	cl := raw.(*gmDemoRPCClient)
	if got, err := cl.Label(); err != nil || got != "v3" {
		t.Fatalf("Label = %q, %v", got, err)
	}
	if got, err := cl.Echo(21); err != nil || got != 321 { // 21 + label*100
		t.Fatalf("Echo = %d, %v", got, err)
	}

	done := make(chan error, 1)
	go func() { done <- cl.Block() }()
	gmWaitFile(t, filepath.Join(dir, "block.entered"), 5*time.Second)
	select {
	case err := <-done:
		t.Fatalf("Block returned early: %v", err)
	case <-time.After(150 * time.Millisecond):
	}
	gmDemoReleaseBarrier(t, dir)
	select {
	case err := <-done:
		if err != nil {
			t.Fatalf("Block: %v", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("Block did not return")
	}
}

// TestGenerationDemoFixture_GRPCServerRegistration starts the real
// GRPCServer.Init (health service + the demo GenDemo descriptor) over
// bufconn and exercises Ping, Dispense and the barrier Block call.
func TestGenerationDemoFixture_GRPCServerRegistration(t *testing.T) {
	dir := t.TempDir()
	ps := gmDemoPluginMap(dir, 4)

	lis := bufconn.Listen(1 << 20)
	gs := &GRPCServer{
		Plugins: ps,
		Server:  DefaultGRPCServer,
		Stdout:  new(bytes.Buffer),
		Stderr:  new(bytes.Buffer),
		DoneCh:  make(chan struct{}),
		logger:  gmDiscardLogger(),
	}
	if err := gs.Init(); err != nil {
		t.Fatalf("GRPCServer.Init: %v", err)
	}
	go gs.Serve(lis)
	defer gs.Stop()

	ctx := context.Background()
	conn, err := grpc.NewClient("passthrough:///bufnet",
		grpc.WithContextDialer(func(context.Context, string) (net.Conn, error) { return lis.Dial() }),
		grpc.WithTransportCredentials(insecure.NewCredentials()),
	)
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = conn.Close() }()

	// The manager readiness gate calls Ping on the real GRPCClient.
	gc := &GRPCClient{Conn: conn, Plugins: ps}
	if err := gc.Ping(); err != nil {
		t.Fatalf("Ping: %v", err)
	}

	raw, err := gc.Dispense(gmDemoPluginName)
	if err != nil {
		t.Fatalf("Dispense: %v", err)
	}
	cl := raw.(*gmDemoGRPCClient)
	if got, err := cl.Label(ctx); err != nil || got != "v4" {
		t.Fatalf("Label = %q, %v", got, err)
	}
	if got, err := cl.Echo(ctx, 21); err != nil || got != 421 { // 21 + label*100
		t.Fatalf("Echo = %d, %v", got, err)
	}

	bctx, cancel := context.WithTimeout(ctx, 30*time.Second)
	defer cancel()
	done := make(chan error, 1)
	go func() { done <- cl.Block(bctx) }()
	gmWaitFile(t, filepath.Join(dir, "block.entered"), 5*time.Second)
	select {
	case err := <-done:
		t.Fatalf("Block returned early: %v", err)
	case <-time.After(150 * time.Millisecond):
	}
	gmDemoReleaseBarrier(t, dir)
	select {
	case err := <-done:
		if err != nil {
			t.Fatalf("Block: %v", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("Block did not return")
	}
}
