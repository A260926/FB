package endless

import (
	"bufio"
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/pem"
	"fmt"
	"io"
	"math/big"
	"net"
	"net/http"
	"os"
	"os/exec"
	"strings"
	"testing"
	"time"
)

// This probe exercises existing listener inheritance and shutdown, not restart readiness.
func TestBaselineInheritedPair(t *testing.T) {
	var listeners []net.Listener
	var files []*os.File
	var addresses []string
	for i := 0; i < 2; i++ {
		l, err := net.Listen("tcp", "127.0.0.1:0")
		if err != nil {
			t.Fatal(err)
		}
		defer l.Close()
		f, err := l.(*net.TCPListener).File()
		if err != nil {
			t.Fatal(err)
		}
		defer f.Close()
		listeners = append(listeners, l)
		files = append(files, f)
		addresses = append(addresses, l.Addr().String())
	}
	ctx, cancel := context.WithTimeout(context.Background(), 20*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, os.Args[0], "-test.run=^TestBaselineProcessHelper$", "-test.v")
	cmd.Env = append(os.Environ(), "INHERIT_PAIR=1", "ENDLESS_CONTINUE=1", "ENDLESS_SOCKET_ORDER="+strings.Join(addresses, ","))
	cmd.ExtraFiles = files
	cmd.Stderr = os.Stderr
	stdout, err := cmd.StdoutPipe()
	if err != nil {
		t.Fatal(err)
	}
	stdin, err := cmd.StdinPipe()
	if err != nil {
		t.Fatal(err)
	}
	if err = cmd.Start(); err != nil {
		t.Fatal(err)
	}
	defer func() { _ = cmd.Process.Kill(); _ = cmd.Wait() }()
	for _, f := range files {
		_ = f.Close()
	}
	for _, l := range listeners {
		_ = l.Close()
	}
	scan := bufio.NewScanner(stdout)
	waitLine := func(want string) {
		t.Helper()
		for scan.Scan() {
			if scan.Text() == want {
				return
			}
		}
		t.Fatalf("child missing %q: %v", want, scan.Err())
	}
	waitLine("PAIR_READY")
	plain := &http.Client{Timeout: 5 * time.Second, Transport: &http.Transport{DisableKeepAlives: true}}
	secure := &http.Client{Timeout: 5 * time.Second, Transport: &http.Transport{DisableKeepAlives: true, TLSClientConfig: &tls.Config{InsecureSkipVerify: true}}}
	get := func(c *http.Client, url string, want string) {
		t.Helper()
		r, e := c.Get(url)
		if e != nil {
			t.Fatal(e)
		}
		b, e := io.ReadAll(r.Body)
		_ = r.Body.Close()
		if e != nil || r.StatusCode != 200 || string(b) != want {
			t.Fatalf("response %d %q %v", r.StatusCode, b, e)
		}
	}
	get(plain, "http://"+addresses[0]+"/", "plain")
	get(secure, "https://"+addresses[1]+"/", "secure")
	r, err := plain.Get("http://" + addresses[0] + "/hold")
	if err != nil {
		t.Fatal(err)
	}
	defer r.Body.Close()
	prefix := make([]byte, 5)
	if _, err = io.ReadFull(r.Body, prefix); err != nil || string(prefix) != "held:" {
		t.Fatalf("prefix %q %v", prefix, err)
	}
	if _, err = io.WriteString(stdin, "shutdown\n"); err != nil {
		t.Fatal(err)
	}
	waitLine("PAIR_DRAINING")
	for _, addr := range addresses {
		c, e := net.DialTimeout("tcp", addr, time.Second)
		if e == nil {
			_ = c.Close()
			t.Fatalf("listener still accepts: %s", addr)
		}
	}
	if _, err = io.WriteString(stdin, "release\n"); err != nil {
		t.Fatal(err)
	}
	_ = stdin.Close()
	b, err := io.ReadAll(r.Body)
	if err != nil || string(b) != "done" {
		t.Fatalf("held response %q %v", b, err)
	}
	waitLine("PAIR_STOPPED")
	for scan.Scan() {
	}
	if err = scan.Err(); err != nil {
		t.Fatal(err)
	}
	if err = cmd.Wait(); err != nil {
		t.Fatal(err)
	}
	t.Log("BASELINE inherited_fds=2 http=200 tls=200 stopped_accept=2 inflight=held:done child_wait=0")
}

func TestBaselineProcessHelper(t *testing.T) {
	if os.Getenv("INHERIT_PAIR") != "1" {
		t.Skip("subprocess-only helper")
	}
	addresses := strings.Split(os.Getenv("ENDLESS_SOCKET_ORDER"), ",")
	if len(addresses) != 2 {
		t.Fatal("need two inherited listeners")
	}
	DefaultHammerTime = -1
	release := make(chan struct{})
	handler := func(label string) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if r.URL.Path == "/hold" {
				_, _ = io.WriteString(w, "held:")
				w.(http.Flusher).Flush()
				<-release
				_, _ = io.WriteString(w, "done")
				return
			}
			_, _ = io.WriteString(w, label)
		})
	}
	servers := []*endlessServer{NewServer(addresses[0], handler("plain")), NewServer(addresses[1], handler("secure"))}
	key, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	cert := &x509.Certificate{SerialNumber: big.NewInt(1), Subject: pkix.Name{CommonName: "localhost"}, NotBefore: time.Now().Add(-time.Hour), NotAfter: time.Now().Add(time.Hour), KeyUsage: x509.KeyUsageDigitalSignature, ExtKeyUsage: []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth}, IPAddresses: []net.IP{net.ParseIP("127.0.0.1")}}
	der, err := x509.CreateCertificate(rand.Reader, cert, cert, &key.PublicKey, key)
	if err != nil {
		t.Fatal(err)
	}
	kder, err := x509.MarshalPKCS8PrivateKey(key)
	if err != nil {
		t.Fatal(err)
	}
	pair, err := tls.X509KeyPair(pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE", Bytes: der}), pem.EncodeToMemory(&pem.Block{Type: "PRIVATE KEY", Bytes: kder}))
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 2)
	for i, srv := range servers {
		l, e := srv.getListener(addresses[i])
		if e != nil {
			t.Fatal(e)
		}
		// getListener duplicates the inherited descriptor. This fixture owns the
		// original ExtraFiles copy and closes it after restoration.
		if e = os.NewFile(uintptr(3+i), "inherited-listener").Close(); e != nil {
			t.Fatal(e)
		}
		el := newEndlessListener(l, srv)
		if i == 1 {
			srv.tlsInnerListener = el
			srv.EndlessListener = tls.NewListener(el, &tls.Config{Certificates: []tls.Certificate{pair}})
		} else {
			srv.EndlessListener = el
		}
		go func(s *endlessServer) { done <- s.Serve() }(srv)
	}
	fmt.Println("PAIR_READY")
	scan := bufio.NewScanner(os.Stdin)
	if !scan.Scan() || scan.Text() != "shutdown" {
		t.Fatal("missing shutdown")
	}
	for _, srv := range servers {
		srv.shutdown()
	}
	fmt.Println("PAIR_DRAINING")
	if !scan.Scan() || scan.Text() != "release" {
		t.Fatal("missing release")
	}
	close(release)
	for range servers {
		if e := <-done; e == nil {
			t.Fatal("Serve returned nil after listener close")
		}
	}
	fmt.Println("PAIR_STOPPED")
}
