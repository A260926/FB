// Copyright IBM Corp. 2016, 2026
// SPDX-License-Identifier: MPL-2.0

package plugin

import (
	"context"
	"errors"
	"fmt"
	"net/rpc"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
	"time"

	"github.com/hashicorp/go-hclog"
	grpctest "github.com/hashicorp/go-plugin/test/grpc"
	"google.golang.org/grpc"
)

// generation_demo_test.go contains the end-to-end demonstration requested by
// the task: a real plugin subprocess (the same compiled test binary re-executed
// as a helper process, following the repository's helperProcess pattern) that
// serves a barrier-controlled call over BOTH net/rpc and gRPC. It verifies
// that an old-generation call can stay blocked while a replacement generation
// is published and serves new calls, plus real-subprocess checks for
// handshake failure cleanup, dispense failure cleanup, concurrent candidate
// conflict and process crash isolation.
//
// The deterministic concurrency/barrier matrix (duplicate Release, close
// interleaving, drain timeout, etc.) lives in generation_test.go against the
// fake backend seam.

const gmDemoPluginName = "gen-demo"

// gmDemoWaitBarrier is the server-side barrier used by the helper process.
// The barrier protocol uses two fixed files inside the directory passed as
// the helper argument:
//
//	block.entered  - written by the server when the blocked handler starts
//	block.release  - created by the test to let the blocked handler return
func gmDemoWaitBarrier(dir string) error {
	entered := filepath.Join(dir, "block.entered")
	release := filepath.Join(dir, "block.release")
	if err := os.WriteFile(entered, []byte("1"), 0o644); err != nil {
		return fmt.Errorf("write entered barrier: %w", err)
	}
	deadline := time.Now().Add(90 * time.Second)
	for time.Now().Before(deadline) {
		if _, err := os.Stat(release); err == nil {
			return nil
		}
		time.Sleep(5 * time.Millisecond)
	}
	return errors.New("generation demo barrier timed out")
}

func gmDemoReleaseBarrier(t *testing.T, dir string) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(dir, "block.release"), []byte("go"), 0o644); err != nil {
		t.Fatalf("create release barrier: %v", err)
	}
}

func gmWaitFile(t *testing.T, path string, timeout time.Duration) {
	t.Helper()
	gmWaitFor(t, timeout, func() bool {
		_, err := os.Stat(path)
		return err == nil
	}, "barrier file "+path)
}

func gmE2ELogger() hclog.Logger {
	return hclog.New(&hclog.LoggerOptions{
		Name:   "gm-e2e",
		Level:  hclog.Warn,
		Output: os.Stderr,
	})
}

func gmNewDemoManager(t *testing.T, drainTimeout time.Duration) *GenerationManager {
	t.Helper()
	m, err := NewGenerationManager(GenerationManagerConfig{
		PluginName:   gmDemoPluginName,
		DrainTimeout: drainTimeout,
		Logger:       gmE2ELogger(),
	})
	if err != nil {
		t.Fatalf("NewGenerationManager: %v", err)
	}
	t.Cleanup(func() { _ = m.Close() })
	return m
}

// gmDemoClientFactory builds a manager factory that launches the barrier
// demo helper for the requested protocol and generation label. Every created
// Client is recorded in clients (when non-nil) so tests can simulate crashes
// and assert process reaping.
func gmDemoClientFactory(t *testing.T, proto Protocol, dir string, label int, clients *[]*Client) func(context.Context, uint64) (*Client, error) {
	t.Helper()
	return func(_ context.Context, _ uint64) (*Client, error) {
		var mode string
		var allowed []Protocol
		switch proto {
		case ProtocolGRPC:
			mode = "gen-demo-grpc"
			allowed = []Protocol{ProtocolGRPC}
		default:
			mode = "gen-demo-netrpc"
			allowed = []Protocol{ProtocolNetRPC}
		}
		c := NewClient(&ClientConfig{
			Cmd:              gmDemoHelperCmd(mode, dir, label),
			HandshakeConfig:  testHandshake,
			Plugins:          gmDemoPluginMap(dir, label),
			AllowedProtocols: allowed,
			StartTimeout:     30 * time.Second,
			Logger:           gmE2ELogger(),
		})
		if clients != nil {
			*clients = append(*clients, c)
		}
		return c, nil
	}
}

func gmDemoHelperCmd(mode, dir string, label int) *exec.Cmd {
	cmd := exec.Command(os.Args[0],
		"-test.run=TestGenerationHelperProcess", "--",
		mode, dir, strconv.Itoa(label))
	cmd.Env = append([]string{"GO_WANT_GEN_DEMO_HELPER=1"}, os.Environ()...)
	return cmd
}

func gmHelperArgs(args []string) []string {
	for len(args) > 0 {
		if args[0] == "--" {
			return args[1:]
		}
		args = args[1:]
	}
	return nil
}

func gmAtoi(s string) int {
	v, err := strconv.Atoi(s)
	if err != nil {
		return 0
	}
	return v
}

// ---------------------------------------------------------------------------
// net/rpc demo plugin
// ---------------------------------------------------------------------------

type gmDemoRPCClient struct{ c *rpc.Client }

// go-plugin serves every dispensed net/rpc plugin under the fixed service
// name "Plugin" (see dispenseServer.Dispense -> serve(conn, "Plugin", impl)).
func (c *gmDemoRPCClient) Label() (string, error) {
	var out string
	err := c.c.Call("Plugin.Label", struct{}{}, &out)
	return out, err
}

func (c *gmDemoRPCClient) Echo(v int) (int, error) {
	var out int
	err := c.c.Call("Plugin.Echo", v, &out)
	return out, err
}

func (c *gmDemoRPCClient) Block() error {
	var out string
	return c.c.Call("Plugin.Block", struct{}{}, &out)
}

type gmDemoRPCServer struct {
	dir   string
	label int
}

func (s *gmDemoRPCServer) Label(_ struct{}, reply *string) error {
	*reply = fmt.Sprintf("v%d", s.label)
	return nil
}

func (s *gmDemoRPCServer) Echo(v int, reply *int) error {
	*reply = v + s.label*100
	return nil
}

func (s *gmDemoRPCServer) Block(_ struct{}, reply *string) error {
	if err := gmDemoWaitBarrier(s.dir); err != nil {
		return err
	}
	*reply = fmt.Sprintf("block-ok-v%d", s.label)
	return nil
}

// ---------------------------------------------------------------------------
// gRPC demo plugin: a small hand-registered service built on the existing
// test proto messages. This adds a test-only service; the go-plugin RPC wire
// format is untouched.
// ---------------------------------------------------------------------------

type gmDemoGRPCServer struct {
	dir   string
	label int32
}

func (s *gmDemoGRPCServer) Label(_ context.Context, _ *grpctest.TestRequest) (*grpctest.TestResponse, error) {
	return &grpctest.TestResponse{Output: s.label}, nil
}

func (s *gmDemoGRPCServer) Echo(_ context.Context, req *grpctest.TestRequest) (*grpctest.TestResponse, error) {
	return &grpctest.TestResponse{Output: req.Input + s.label*100}, nil
}

func (s *gmDemoGRPCServer) Block(ctx context.Context, _ *grpctest.TestRequest) (*grpctest.TestResponse, error) {
	done := make(chan error, 1)
	go func() { done <- gmDemoWaitBarrier(s.dir) }()
	select {
	case err := <-done:
		if err != nil {
			return nil, err
		}
		return &grpctest.TestResponse{Output: s.label}, nil
	case <-ctx.Done():
		return nil, ctx.Err()
	}
}

type gmDemoGRPCClient struct{ conn *grpc.ClientConn }

func (c *gmDemoGRPCClient) Label(ctx context.Context) (string, error) {
	resp := &grpctest.TestResponse{}
	if err := c.conn.Invoke(ctx, "/GenDemo/Label", &grpctest.TestRequest{}, resp); err != nil {
		return "", err
	}
	return fmt.Sprintf("v%d", resp.Output), nil
}

func (c *gmDemoGRPCClient) Echo(ctx context.Context, v int32) (int32, error) {
	resp := &grpctest.TestResponse{}
	if err := c.conn.Invoke(ctx, "/GenDemo/Echo", &grpctest.TestRequest{Input: v}, resp); err != nil {
		return 0, err
	}
	return resp.Output, nil
}

func (c *gmDemoGRPCClient) Block(ctx context.Context) error {
	resp := &grpctest.TestResponse{}
	return c.conn.Invoke(ctx, "/GenDemo/Block", &grpctest.TestRequest{}, resp)
}

// gmDemoMethodHandler adapts a typed handler to grpc.MethodHandler, mirroring
// the generated handler's interceptor support.
func gmDemoMethodHandler(fullMethod string, fn func(*gmDemoGRPCServer, context.Context, *grpctest.TestRequest) (*grpctest.TestResponse, error)) grpc.MethodHandler {
	return func(srv interface{}, ctx context.Context, dec func(interface{}) error, interceptor grpc.UnaryServerInterceptor) (interface{}, error) {
		req := new(grpctest.TestRequest)
		if err := dec(req); err != nil {
			return nil, err
		}
		server := srv.(*gmDemoGRPCServer)
		if interceptor == nil {
			return fn(server, ctx, req)
		}
		info := &grpc.UnaryServerInfo{Server: srv, FullMethod: fullMethod}
		handler := func(ctx context.Context, in interface{}) (interface{}, error) {
			return fn(server, ctx, in.(*grpctest.TestRequest))
		}
		return interceptor(ctx, req, info, handler)
	}
}

// gmDemoGRPCHandler is the service interface implemented by
// gmDemoGRPCServer. ServiceDesc.HandlerType follows the generated-code
// convention of a typed-nil pointer to this interface so grpc's registration
// type check works.
type gmDemoGRPCHandler interface {
	Label(context.Context, *grpctest.TestRequest) (*grpctest.TestResponse, error)
	Echo(context.Context, *grpctest.TestRequest) (*grpctest.TestResponse, error)
	Block(context.Context, *grpctest.TestRequest) (*grpctest.TestResponse, error)
}

var gmDemoGRPCDesc = grpc.ServiceDesc{
	ServiceName: "GenDemo",
	HandlerType: (*gmDemoGRPCHandler)(nil),
	Methods: []grpc.MethodDesc{
		{MethodName: "Label", Handler: gmDemoMethodHandler("/GenDemo/Label", func(s *gmDemoGRPCServer, ctx context.Context, req *grpctest.TestRequest) (*grpctest.TestResponse, error) {
			return s.Label(ctx, req)
		})},
		{MethodName: "Echo", Handler: gmDemoMethodHandler("/GenDemo/Echo", func(s *gmDemoGRPCServer, ctx context.Context, req *grpctest.TestRequest) (*grpctest.TestResponse, error) {
			return s.Echo(ctx, req)
		})},
		{MethodName: "Block", Handler: gmDemoMethodHandler("/GenDemo/Block", func(s *gmDemoGRPCServer, ctx context.Context, req *grpctest.TestRequest) (*grpctest.TestResponse, error) {
			return s.Block(ctx, req)
		})},
	},
}

// gmDemoPlugin implements both Plugin (net/rpc) and GRPCPlugin.
type gmDemoPlugin struct {
	dir   string
	label int
}

var _ Plugin = (*gmDemoPlugin)(nil)
var _ GRPCPlugin = (*gmDemoPlugin)(nil)

func (p *gmDemoPlugin) Server(*MuxBroker) (interface{}, error) {
	return &gmDemoRPCServer{dir: p.dir, label: p.label}, nil
}

func (p *gmDemoPlugin) Client(_ *MuxBroker, c *rpc.Client) (interface{}, error) {
	return &gmDemoRPCClient{c: c}, nil
}

func (p *gmDemoPlugin) GRPCServer(_ *GRPCBroker, s *grpc.Server) error {
	s.RegisterService(&gmDemoGRPCDesc, &gmDemoGRPCServer{dir: p.dir, label: int32(p.label)})
	return nil
}

func (p *gmDemoPlugin) GRPCClient(_ context.Context, _ *GRPCBroker, c *grpc.ClientConn) (interface{}, error) {
	return &gmDemoGRPCClient{conn: c}, nil
}

func gmDemoPluginMap(dir string, label int) PluginSet {
	return PluginSet{gmDemoPluginName: &gmDemoPlugin{dir: dir, label: label}}
}

// ---------------------------------------------------------------------------
// Client-side call adapters used by the tests.
// ---------------------------------------------------------------------------

func gmDemoLabel(ctx context.Context, proto Protocol, obj interface{}) (string, error) {
	switch proto {
	case ProtocolGRPC:
		return obj.(*gmDemoGRPCClient).Label(ctx)
	default:
		return obj.(*gmDemoRPCClient).Label()
	}
}

func gmDemoEcho(ctx context.Context, proto Protocol, obj interface{}, v int32) (int32, error) {
	switch proto {
	case ProtocolGRPC:
		return obj.(*gmDemoGRPCClient).Echo(ctx, v)
	default:
		out, err := obj.(*gmDemoRPCClient).Echo(int(v))
		return int32(out), err
	}
}

func gmDemoBlock(ctx context.Context, proto Protocol, obj interface{}) error {
	switch proto {
	case ProtocolGRPC:
		return obj.(*gmDemoGRPCClient).Block(ctx)
	default:
		return obj.(*gmDemoRPCClient).Block()
	}
}

// TestGenerationHelperProcess is the re-executed helper process entry point.
// It is a no-op unless GO_WANT_GEN_DEMO_HELPER is set, exactly like the
// repository's TestHelperProcess.
func TestGenerationHelperProcess(t *testing.T) {
	if os.Getenv("GO_WANT_GEN_DEMO_HELPER") != "1" {
		return
	}
	defer os.Exit(0)

	args := gmHelperArgs(os.Args)
	if len(args) == 0 {
		fmt.Fprintln(os.Stderr, "gen-demo helper: no command")
		os.Exit(2)
	}
	mode := args[0]
	rest := args[1:]

	switch mode {
	case "gen-demo-netrpc":
		if len(rest) < 2 {
			fmt.Fprintln(os.Stderr, "gen-demo-netrpc requires dir and label")
			os.Exit(2)
		}
		Serve(&ServeConfig{
			HandshakeConfig: testHandshake,
			Plugins:         gmDemoPluginMap(rest[0], gmAtoi(rest[1])),
		})
		os.Exit(0)
	case "gen-demo-grpc":
		if len(rest) < 2 {
			fmt.Fprintln(os.Stderr, "gen-demo-grpc requires dir and label")
			os.Exit(2)
		}
		Serve(&ServeConfig{
			HandshakeConfig: testHandshake,
			Plugins:         gmDemoPluginMap(rest[0], gmAtoi(rest[1])),
			GRPCServer:      DefaultGRPCServer,
		})
		os.Exit(0)
	case "gen-bad-handshake":
		// A well-formed protocol line whose negotiated API version the
		// client does not support: the readiness handshake gate fails.
		fmt.Printf("%d|99|tcp|127.0.0.1:0|netrpc\n", CoreProtocolVersion)
		_ = os.Stdout.Sync()
		select {}
	default:
		fmt.Fprintf(os.Stderr, "gen-demo helper: unknown mode %q\n", mode)
		os.Exit(2)
	}
}

// TestGenerationManager_DemoOldCallBlockedNewGeneration is the headline
// demonstration, run against both wire protocols: an old-generation call is
// blocked on a file barrier while a replacement is prepared and published;
// new Acquire calls land on the new generation and succeed; only after the
// old barrier is released and the old lease returned does the old process
// stop.
func TestGenerationManager_DemoOldCallBlockedNewGeneration(t *testing.T) {
	for _, proto := range []Protocol{ProtocolNetRPC, ProtocolGRPC} {
		t.Run(string(proto), func(t *testing.T) {
			ctx := context.Background()
			dir := t.TempDir()
			m := gmNewDemoManager(t, 15*time.Second)

			var clients []*Client
			c1, err := m.Prepare(ctx, gmDemoClientFactory(t, proto, dir, 1, &clients))
			if err != nil {
				t.Fatalf("prepare generation 1: %v", err)
			}
			g1, err := m.Publish(c1)
			if err != nil {
				t.Fatalf("publish generation 1: %v", err)
			}

			// Acquire the old-generation lease and start a call that blocks
			// inside the old plugin process behind the barrier.
			leaseOld, err := m.Acquire(ctx)
			if err != nil {
				t.Fatalf("acquire old lease: %v", err)
			}
			defer leaseOld.Release()
			if leaseOld.GenerationID() != g1.ID() {
				t.Fatalf("old lease generation = %d, want %d", leaseOld.GenerationID(), g1.ID())
			}

			blockDone := make(chan error, 1)
			go func() { blockDone <- gmDemoBlock(ctx, proto, leaseOld.Plugin()) }()
			gmWaitFile(t, filepath.Join(dir, "block.entered"), 30*time.Second)

			// Prepare and publish the replacement while the old call is in
			// flight. Preparation runs without holding the manager lock.
			c2, err := m.Prepare(ctx, gmDemoClientFactory(t, proto, dir, 2, &clients))
			if err != nil {
				t.Fatalf("prepare generation 2: %v", err)
			}
			g2, err := m.Publish(c2)
			if err != nil {
				t.Fatalf("publish generation 2: %v", err)
			}

			// New acquires route to the new generation.
			leaseNew, err := m.Acquire(ctx)
			if err != nil {
				t.Fatalf("acquire new lease: %v", err)
			}
			if leaseNew.GenerationID() != g2.ID() {
				t.Fatalf("new lease generation = %d, want %d", leaseNew.GenerationID(), g2.ID())
			}
			label, err := gmDemoLabel(ctx, proto, leaseNew.Plugin())
			if err != nil {
				t.Fatalf("new generation Label: %v", err)
			}
			if label != "v2" {
				t.Fatalf("new generation label = %q, want v2", label)
			}
			echo, err := gmDemoEcho(ctx, proto, leaseNew.Plugin(), 21)
			if err != nil {
				t.Fatalf("new generation Echo: %v", err)
			}
			if echo != 221 { // 21 + label*100
				t.Fatalf("new generation Echo = %d, want 221", echo)
			}
			leaseNew.Release()

			// The old call is still blocked and the old process is alive.
			select {
			case err := <-blockDone:
				t.Fatalf("old blocked call returned before barrier release: %v", err)
			case <-time.After(300 * time.Millisecond):
			}
			if clients[0].Exited() {
				t.Fatal("old generation process exited while its lease was held")
			}

			// Release the old call barrier; the original call completes.
			gmDemoReleaseBarrier(t, dir)
			select {
			case err := <-blockDone:
				if err != nil {
					t.Fatalf("old blocked call failed after barrier release: %v", err)
				}
			case <-time.After(30 * time.Second):
				t.Fatal("old blocked call did not return after barrier release")
			}

			// Return the old lease; the last-lease release drains the old gen.
			leaseOld.Release()
			gmWaitChan(t, g1.g.doneCh, 30*time.Second, "old generation drained and stopped")
			if clients[0].Exited() {
				t.Fatal("old generation client still reports running after drain")
			}

			if err := m.Close(); err != nil {
				t.Fatalf("Close: %v", err)
			}
			if _, err := m.Acquire(ctx); !errors.Is(err, ErrGenerationClosed) {
				t.Fatalf("Acquire after Close err = %v, want ErrGenerationClosed", err)
			}
			// The new generation was cleaned up by Close as well.
			gmWaitFor(t, 10*time.Second, clients[1].Exited, "new generation process reaped by Close")
		})
	}
}

// TestGenerationManager_SubprocessHandshakeFailure checks that a candidate
// whose protocol handshake fails is cleaned up and the current generation
// keeps serving, for both wire protocols.
func TestGenerationManager_SubprocessHandshakeFailure(t *testing.T) {
	for _, proto := range []Protocol{ProtocolNetRPC, ProtocolGRPC} {
		t.Run(string(proto), func(t *testing.T) {
			ctx := context.Background()
			dir := t.TempDir()
			m := gmNewDemoManager(t, 10*time.Second)

			var clients []*Client
			c1, err := m.Prepare(ctx, gmDemoClientFactory(t, proto, dir, 1, &clients))
			if err != nil {
				t.Fatalf("prepare healthy generation: %v", err)
			}
			if _, err := m.Publish(c1); err != nil {
				t.Fatalf("publish: %v", err)
			}
			lease, err := m.Acquire(ctx)
			if err != nil {
				t.Fatalf("acquire healthy: %v", err)
			}
			if label, err := gmDemoLabel(ctx, proto, lease.Plugin()); err != nil || label != "v1" {
				t.Fatalf("healthy label = %q, %v", label, err)
			}
			lease.Release()

			badFactory := func(_ context.Context, _ uint64) (*Client, error) {
				return NewClient(&ClientConfig{
					Cmd:              gmDemoHelperCmd("gen-bad-handshake", "", 0),
					HandshakeConfig:  testHandshake,
					Plugins:          gmDemoPluginMap(dir, 1),
					AllowedProtocols: []Protocol{proto},
					StartTimeout:     10 * time.Second,
					Logger:           gmE2ELogger(),
				}), nil
			}
			if _, err := m.Prepare(ctx, badFactory); err == nil {
				t.Fatal("expected handshake failure for bad candidate")
			}

			// The current generation still serves.
			lease2, err := m.Acquire(ctx)
			if err != nil {
				t.Fatalf("current generation should survive failed candidate: %v", err)
			}
			if label, err := gmDemoLabel(ctx, proto, lease2.Plugin()); err != nil || label != "v1" {
				t.Fatalf("surviving label = %q, %v", label, err)
			}
			lease2.Release()

			if err := m.Close(); err != nil {
				t.Fatalf("Close: %v", err)
			}
			gmWaitFor(t, 10*time.Second, clients[0].Exited, "current generation reaped")
		})
	}
}

// TestGenerationManager_SubprocessDispenseFailure checks the third readiness
// gate with a real subprocess: a healthy handshake/Ping but an unknown plugin
// name fails Prepare and the candidate process is cleaned up.
func TestGenerationManager_SubprocessDispenseFailure(t *testing.T) {
	for _, proto := range []Protocol{ProtocolNetRPC, ProtocolGRPC} {
		t.Run(string(proto), func(t *testing.T) {
			ctx := context.Background()
			dir := t.TempDir()
			m, err := NewGenerationManager(GenerationManagerConfig{
				PluginName:   "plugin-that-does-not-exist",
				DrainTimeout: 5 * time.Second,
				Logger:       gmE2ELogger(),
			})
			if err != nil {
				t.Fatal(err)
			}
			t.Cleanup(func() { _ = m.Close() })

			var bad *Client
			_, err = m.Prepare(ctx, func(_ context.Context, _ uint64) (*Client, error) {
				mode := "gen-demo-netrpc"
				allowed := []Protocol{ProtocolNetRPC}
				if proto == ProtocolGRPC {
					mode = "gen-demo-grpc"
					allowed = []Protocol{ProtocolGRPC}
				}
				bad = NewClient(&ClientConfig{
					Cmd:              gmDemoHelperCmd(mode, dir, 1),
					HandshakeConfig:  testHandshake,
					Plugins:          gmDemoPluginMap(dir, 1),
					AllowedProtocols: allowed,
					StartTimeout:     30 * time.Second,
					Logger:           gmE2ELogger(),
				})
				return bad, nil
			})
			if err == nil {
				t.Fatal("expected dispense failure")
			}
			if !strings.Contains(err.Error(), "unknown plugin type") {
				t.Fatalf("error should mention unknown plugin type, got: %v", err)
			}
			gmWaitFor(t, 10*time.Second, bad.Exited, "failed-dispense candidate process cleaned up")
		})
	}
}

// TestGenerationManager_SubprocessCandidateConflict exercises the optimistic
// publish compare with real processes: two candidates prepared against the
// same current generation; the first publish wins, the second returns
// ErrGenerationConflict and its live process is destroyed.
func TestGenerationManager_SubprocessCandidateConflict(t *testing.T) {
	for _, proto := range []Protocol{ProtocolNetRPC, ProtocolGRPC} {
		t.Run(string(proto), func(t *testing.T) {
			ctx := context.Background()
			dir := t.TempDir()
			m := gmNewDemoManager(t, 10*time.Second)

			var clients []*Client
			c1c, err := m.Prepare(ctx, gmDemoClientFactory(t, proto, dir, 1, &clients))
			if err != nil {
				t.Fatalf("prepare gen1: %v", err)
			}
			if _, err := m.Publish(c1c); err != nil {
				t.Fatalf("publish gen1: %v", err)
			}

			cA, err := m.Prepare(ctx, gmDemoClientFactory(t, proto, dir, 2, &clients))
			if err != nil {
				t.Fatalf("prepare candidate A: %v", err)
			}
			cB, err := m.Prepare(ctx, gmDemoClientFactory(t, proto, dir, 3, &clients))
			if err != nil {
				t.Fatalf("prepare candidate B: %v", err)
			}

			gA, err := m.Publish(cA)
			if err != nil {
				t.Fatalf("publish A: %v", err)
			}
			if gA.ID() != 2 {
				t.Fatalf("winner id = %d, want 2", gA.ID())
			}

			_, err = m.Publish(cB)
			if !errors.Is(err, ErrGenerationConflict) {
				t.Fatalf("publish B err = %v, want ErrGenerationConflict", err)
			}

			// clients: [0]=gen1, [1]=A(winner), [2]=B(stale).
			gmWaitFor(t, 20*time.Second, clients[2].Exited, "stale candidate process destroyed")
			if clients[1].Exited() {
				t.Fatal("winning candidate process must stay alive")
			}

			lease, err := m.Acquire(ctx)
			if err != nil {
				t.Fatalf("acquire winner: %v", err)
			}
			if label, err := gmDemoLabel(ctx, proto, lease.Plugin()); err != nil || label != "v2" {
				t.Fatalf("winner label = %q, %v", label, err)
			}
			lease.Release()

			if err := m.Close(); err != nil {
				t.Fatalf("Close: %v", err)
			}
			for i, c := range clients {
				gmWaitFor(t, 10*time.Second, c.Exited, fmt.Sprintf("client %d reaped", i))
			}
		})
	}
}

// TestGenerationManager_SubprocessCrash verifies with a real subprocess that
// killing the current generation is detected, Acquire returns
// ErrGenerationUnavailable, the manager does not roll back to an older
// generation, and Close still completes.
func TestGenerationManager_SubprocessCrash(t *testing.T) {
	for _, proto := range []Protocol{ProtocolNetRPC, ProtocolGRPC} {
		t.Run(string(proto), func(t *testing.T) {
			ctx := context.Background()
			dir := t.TempDir()
			m := gmNewDemoManager(t, 5*time.Second)

			var clients []*Client
			c1, err := m.Prepare(ctx, gmDemoClientFactory(t, proto, dir, 1, &clients))
			if err != nil {
				t.Fatalf("prepare: %v", err)
			}
			g1, err := m.Publish(c1)
			if err != nil {
				t.Fatalf("publish: %v", err)
			}
			lease, err := m.Acquire(ctx)
			if err != nil {
				t.Fatalf("acquire: %v", err)
			}
			if label, err := gmDemoLabel(ctx, proto, lease.Plugin()); err != nil || label != "v1" {
				t.Fatalf("label = %q, %v", label, err)
			}
			lease.Release()

			// Simulate an unexpected crash (SIGKILL) rather than graceful Kill.
			if clients[0].runner == nil {
				t.Fatal("client runner missing")
			}
			if err := clients[0].runner.Kill(context.Background()); err != nil {
				t.Fatalf("kill runner: %v", err)
			}

			gmWaitFor(t, 15*time.Second, func() bool {
				cur := m.Current()
				return cur != nil && cur.g.stateGet() == genCrashed
			}, "crash state observed")

			if _, err := m.Acquire(ctx); !errors.Is(err, ErrGenerationUnavailable) {
				t.Fatalf("Acquire after crash err = %v, want ErrGenerationUnavailable", err)
			}
			if cur := m.Current(); cur == nil || cur.ID() != g1.ID() {
				t.Fatalf("current = %v, want crashed generation %d without resurrection", cur, g1.ID())
			}

			closeDone := make(chan struct{})
			go func() {
				_ = m.Close()
				close(closeDone)
			}()
			select {
			case <-closeDone:
			case <-time.After(30 * time.Second):
				t.Fatal("Close hung after current generation crash")
			}
		})
	}
}
