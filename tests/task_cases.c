/*
 * tests/task_cases.c
 *
 * Body admission (HttpService::bodyAdmission) task suite.
 * Compiled as C++ by task_support/run.sh together with task_support/driver.c
 * and registered in the "normal" / "interaction" / "failure" groups consumed
 * by task_support/check.h.
 *
 * Every case drives a REAL local hv::HttpServer on an ephemeral loopback port
 * with raw socket clients and controllable decision barriers (promises /
 * loop barriers / deadline waits). No case calls the hook directly in place
 * of the server path and no timing assertion relies on a fixed sleep.
 */
#include "../task_support/check.h"

#include "hv/HttpServer.h"
#include "hv/EventLoop.h"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <poll.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <future>
#include <memory>
#include <string>

using namespace hv;

// ---------------------------------------------------------------------------
// Small raw TCP client with deadline-based reads.
// ---------------------------------------------------------------------------
struct RawClient {
    int fd;
    RawClient(int port) : fd(-1) {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return;
        sockaddr_in a;
        std::memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port = htons((uint16_t)port);
        if (::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr) != 1) { ::close(fd); fd = -1; return; }
        if (::connect(fd, (sockaddr*)&a, sizeof(a)) != 0) { ::close(fd); fd = -1; return; }
        timeval tv;
        tv.tv_sec = 8; tv.tv_usec = 0;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    }
    ~RawClient() { close(); }
    bool ok() const { return fd >= 0; }
    void close() { if (fd >= 0) { ::close(fd); fd = -1; } }

    void sendAll(const std::string& s) {
        size_t off = 0;
        while (off < s.size()) {
            ssize_t n = ::send(fd, s.data() + off, s.size() - off, 0);
            if (n <= 0) return;
            off += (size_t)n;
        }
    }

    bool pollReadable(int timeout_ms) {
        struct pollfd p;
        p.fd = fd; p.events = POLLIN; p.revents = 0;
        return ::poll(&p, 1, timeout_ms) > 0 && (p.revents & POLLIN);
    }

    // Read until the peer closes; used for responses that force Connection: close.
    std::string readEof(int timeout_ms = 8000) {
        timeval tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        std::string out;
        char b[4096];
        for (;;) {
            ssize_t n = ::recv(fd, b, sizeof(b), 0);
            if (n > 0) out.append(b, (size_t)n);
            else break;
        }
        return out;
    }

    // Read one complete HTTP response, skipping an interim 100 Continue, and
    // framing the final body by Content-Length.
    std::string readFinal(int timeout_ms = 8000) {
        std::string buf;
        char b[4096];
        auto fill = [&]() -> bool {
            if (!pollReadable(timeout_ms)) return false;
            ssize_t n = ::recv(fd, b, sizeof(b), 0);
            if (n <= 0) return false;
            buf.append(b, (size_t)n);
            return true;
        };
        for (;;) {
            size_t hend = buf.find("\r\n\r\n");
            if (hend == std::string::npos) { if (!fill()) return buf; continue; }
            std::string line = buf.substr(0, buf.find("\r\n"));
            if (line.find(" 100 ") != std::string::npos) {
                buf.erase(0, hend + 4); // interim 100 has no body
                continue;
            }
            std::string head = buf.substr(0, hend);
            long clen = 0;
            const char* p = std::strstr(head.c_str(), "Content-Length:");
            if (!p) p = std::strstr(head.c_str(), "content-length:");
            if (p) clen = std::atol(p + 16);
            size_t body_start = hend + 4;
            while ((long)(buf.size() - body_start) < clen) {
                if (!fill()) break;
            }
            return buf.substr(0, body_start + (size_t)clen);
        }
    }

    // Read just the next header block (e.g. the unique 100 Continue).
    std::string readHeaderBlock(int timeout_ms = 8000) {
        std::string buf;
        char b[4096];
        while (buf.find("\r\n\r\n") == std::string::npos) {
            if (!pollReadable(timeout_ms)) break;
            ssize_t n = ::recv(fd, b, sizeof(b), 0);
            if (n <= 0) break;
            buf.append(b, (size_t)n);
        }
        return buf;
    }

    // True when no byte is available right now (used to prove no 100 leaked
    // before the decision).
    bool recvWouldBlock() {
        char b[256];
        ssize_t n = ::recv(fd, b, sizeof(b), MSG_DONTWAIT);
        return n < 0;
    }
};

// ---------------------------------------------------------------------------
// Real local HttpServer on port 0 with worker thread + lifecycle sync.
// ---------------------------------------------------------------------------
struct CaseServer {
    HttpService* svc;
    HttpServer* srv;
    int start_rc;
    std::promise<void> worker_started;
    std::promise<void> connection_closed;

    explicit CaseServer(HttpService* service) : svc(service), srv(new HttpServer(service)), start_rc(-1) {
        srv->setHost("127.0.0.1");
        srv->setPort(0);
        srv->setThreadNum(1);
        srv->onWorkerStart = [this]() {
            try { worker_started.set_value(); } catch (...) {}
        };
        srv->onClose = [this](hio_t*) {
            try { connection_closed.set_value(); } catch (...) {}
        };
        start_rc = srv->run(NULL, false);
    }
    ~CaseServer() { stop(); }

    bool waitStarted() {
        return worker_started.get_future().wait_for(std::chrono::seconds(8)) == std::future_status::ready;
    }
    int port() const { return srv ? srv->port : -1; }
    std::shared_ptr<EventLoop> loop() { return srv ? srv->loop(0) : std::shared_ptr<EventLoop>(); }

    // Run a functor on the server IO loop and wait until it has executed.
    bool barrier() {
        std::promise<void> p;
        std::future<void> f = p.get_future();
        std::shared_ptr<EventLoop> l = loop();
        if (!l) return false;
        l->queueInLoop([&p]() { try { p.set_value(); } catch (...) {} });
        return f.wait_for(std::chrono::seconds(8)) == std::future_status::ready;
    }

    bool waitClosed(int ms = 8000) {
        return connection_closed.get_future().wait_for(std::chrono::milliseconds(ms)) ==
               std::future_status::ready;
    }

    void stop() {
        if (srv) {
            srv->stop();
            delete srv;
            srv = NULL;
        }
    }
};

// ---------------------------------------------------------------------------
// Wire builders.
// ---------------------------------------------------------------------------
static std::string wire_request(const std::string& method, const std::string& path,
                                 const std::string& body, bool keep_alive,
                                 const std::string& extra_headers = "",
                                 bool expect_100 = true) {
    std::string w;
    w += method; w += ' '; w += path; w += " HTTP/1.1\r\n";
    w += "Host: 127.0.0.1\r\n";
    char buf[128];
    std::snprintf(buf, sizeof(buf), "Content-Length: %zu\r\n", body.size());
    w += buf;
    if (expect_100) w += "Expect: 100-continue\r\n";
    w += keep_alive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    w += extra_headers;
    w += "\r\n";
    w += body;
    return w;
}

static std::string wire_chunked(const std::string& path, const std::string& body, bool keep_alive) {
    char h[128];
    std::string w;
    w += "POST "; w += path; w += " HTTP/1.1\r\n";
    w += "Host: 127.0.0.1\r\n";
    w += "Transfer-Encoding: chunked\r\n";
    w += "Expect: 100-continue\r\n";
    w += keep_alive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    w += "\r\n";
    std::snprintf(h, sizeof(h), "%zx\r\n", body.size());
    w += h;
    w += body;
    w += "\r\n0\r\n\r\n";
    return w;
}

static void add_echo_route(HttpService& svc, std::atomic<int>& calls,
                           const char* path = "/upload", const std::string& reply_prefix = "") {
    svc.POST(path, [&calls, reply_prefix](HttpRequest* req, HttpResponse* resp) -> int {
        ++calls;
        resp->body = reply_prefix + req->body;
        return 200;
    });
}

// ===========================================================================
// normal group
// ===========================================================================

// Headers and the whole body arrive in a single recv: the server must pause at
// the real header boundary, wait for the cross-thread decision, send exactly
// one 100 before the 200, and process the body exactly once.
static int case_normal_coalesced_cl(void) {
    HttpService svc;
    svc.body_admission_timeout_ms = 8000;
    svc.body_admission_pending_limit = 262144;
    std::atomic<int> body_calls{0};
    std::atomic<int> hook_body_empty{0};
    add_echo_route(svc, body_calls);

    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr& ctx, std::function<void(int)> done) {
        hook_body_empty.store(ctx->request->body.empty() ? 1 : 0);
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());
    TASK_CHECK(server.port() > 0);

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "hello", false));

    std::future<std::function<void(int)>> fut = decision.get_future();
    TASK_CHECK(fut.wait_for(std::chrono::seconds(8)) == std::future_status::ready);
    std::function<void(int)> done = fut.get();
    TASK_CHECK(hook_body_empty.load() == 1);

    // Let the IO loop run its queued barrier; the pause/bookkeeping from the
    // triggering recv has fully unwound by then.
    TASK_CHECK(server.barrier());
    TASK_CHECK(body_calls.load() == 0);
    TASK_CHECK(client.recvWouldBlock()); // no 100 / response yet

    done(200); // cross-thread decision
    std::string resp = client.readEof();
    std::size_t p100 = resp.find("100 Continue");
    std::size_t p200 = resp.find("200 OK");
    TASK_CHECK(p100 != std::string::npos);
    TASK_CHECK(p200 != std::string::npos);
    TASK_CHECK(p100 < p200); // unique 100 precedes the final response
    TASK_CHECK(resp.find("hello") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue", p100 + 1) == std::string::npos); // unique 100
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// Chunked transfer encoding coalesced with the headers: the saved suffix is
// the chunk framing; resuming the same parser yields the de-chunked body.
static int case_normal_chunked(void) {
    HttpService svc;
    svc.body_admission_timeout_ms = 8000;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls, "/chunk");

    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_chunked("/chunk", "chunk-hello", false));

    std::function<void(int)> done = decision.get_future().get();
    done(200);

    std::string resp = client.readEof();
    TASK_CHECK(resp.find("100 Continue") != std::string::npos);
    TASK_CHECK(resp.find("200 OK") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") < resp.find("200 OK"));
    TASK_CHECK(resp.find("chunk-hello") != std::string::npos);
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// Headers arrive alone (empty saved suffix); after approval the unique 100 is
// observed before the client releases the body, and a later recv feeds the
// parser through the re-armed read path.
static int case_normal_separate_headers_body(void) {
    HttpService svc;
    svc.body_admission_timeout_ms = 8000;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);

    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    const std::string body = "separate-body";
    std::string headers = wire_request("POST", "/upload", body, false);
    std::size_t body_off = headers.find("\r\n\r\n") + 4;
    client.sendAll(headers.substr(0, body_off)); // headers only

    std::function<void(int)> done = decision.get_future().get();
    done(200);

    std::string interim = client.readHeaderBlock();
    TASK_CHECK(interim.find("HTTP/1.1 100 Continue") != std::string::npos);
    TASK_CHECK(interim.find("200") == std::string::npos);

    client.sendAll(body);
    std::string resp = client.readFinal();
    TASK_CHECK(resp.find("200 OK") != std::string::npos);
    TASK_CHECK(resp.find(body) != std::string::npos);
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// Two sequential keep-alive requests on one connection, each gated: the
// per-request admission state must reset after the first completes.
static int case_normal_keepalive_two(void) {
    HttpService svc;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);
    svc.bodyAdmission = [](const HttpContextPtr&, std::function<void(int)> done) {
        done(200); // synchronous allow inside the hook
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "one", true));
    std::string r1 = client.readFinal();
    TASK_CHECK(r1.find("200 OK") != std::string::npos);
    TASK_CHECK(r1.find("Connection: keep-alive") != std::string::npos);
    TASK_CHECK(r1.find("one") != std::string::npos);

    client.sendAll(wire_request("POST", "/upload", "two", true));
    std::string r2 = client.readFinal();
    TASK_CHECK(r2.find("200 OK") != std::string::npos);
    TASK_CHECK(r2.find("two") != std::string::npos);
    TASK_CHECK(body_calls.load() == 2);
    server.stop();
    return 0;
}

// The pending limit is a strict "exceeds" bound: a suffix exactly equal to the
// configured limit is buffered and the request is allowed normally.
static int case_normal_pending_limit_boundary(void) {
    HttpService svc;
    svc.body_admission_pending_limit = 5; // suffix "hello" is exactly 5 bytes
    svc.body_admission_timeout_ms = 8000;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);
    svc.bodyAdmission = [](const HttpContextPtr&, std::function<void(int)> done) {
        done(200);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "hello", false));
    std::string resp = client.readEof();
    TASK_CHECK(resp.find("200 OK") != std::string::npos);
    TASK_CHECK(resp.find("hello") != std::string::npos);
    TASK_CHECK(resp.find("413") == std::string::npos);
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// No bodyAdmission hook configured: the legacy headerHandler/auto-100 path is
// unchanged for Expect: 100-continue uploads.
static int case_normal_no_hook_compat(void) {
    HttpService svc; // bodyAdmission left empty
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "legacy", false));
    std::string resp = client.readEof();
    TASK_CHECK(resp.find("100 Continue") != std::string::npos);
    TASK_CHECK(resp.find("200 OK") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") < resp.find("200 OK"));
    TASK_CHECK(resp.find("legacy") != std::string::npos);
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// ===========================================================================
// interaction group
// ===========================================================================

// The hook may call done() synchronously; the decision is deferred to the loop
// so the executing parser callback is never re-entered.
static int case_interaction_sync_decision(void) {
    HttpService svc;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);
    std::atomic<int> hook_thread_ok{0};
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        hook_thread_ok.store(1);
        done(200);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "sync-body", false));
    std::string resp = client.readEof();
    TASK_CHECK(hook_thread_ok.load() == 1);
    TASK_CHECK(resp.find("HTTP/1.1 100 Continue") != std::string::npos);
    TASK_CHECK(resp.find("200 OK") != std::string::npos);
    TASK_CHECK(resp.find("sync-body") != std::string::npos);
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// Controllable barrier exactly like the fixed consumer: while the decision is
// held, the loop reaches a queued barrier, no 100 is on the wire and the body
// handler has not run; releasing cross-thread orders 100 before 200 and runs
// the handler once.
static int case_interaction_cross_thread_barrier(void) {
    HttpService svc;
    svc.body_admission_timeout_ms = 8000;
    std::atomic<int> body_calls{0};
    std::atomic<int> hook_body_empty{0};
    add_echo_route(svc, body_calls);

    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr& ctx, std::function<void(int)> done) {
        hook_body_empty.store(ctx->request->body.empty() ? 1 : 0);
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "barrier", false));

    std::function<void(int)> done = decision.get_future().get();
    TASK_CHECK(hook_body_empty.load() == 1);
    TASK_CHECK(server.barrier());
    TASK_CHECK(body_calls.load() == 0);
    TASK_CHECK(client.recvWouldBlock());

    done(200);
    std::string resp = client.readEof();
    TASK_CHECK(resp.find("100 Continue") != std::string::npos);
    TASK_CHECK(resp.find("200 OK") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") < resp.find("200 OK"));
    TASK_CHECK(resp.find("barrier") != std::string::npos);
    TASK_CHECK(body_calls.load() == 1);

    // A second decision call after the first is ineffective.
    done(200);
    TASK_CHECK(server.barrier());
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// First effective decision wins even when several are emitted from the caller.
static int case_interaction_first_decision_wins(void) {
    HttpService svc;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);

    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "winner", false));
    std::function<void(int)> done = decision.get_future().get();

    done(200);            // first: allow
    done(403);            // ignored
    done(500);            // ignored
    done(-1);             // ignored
    std::string resp = client.readEof();
    TASK_CHECK(resp.find("200 OK") != std::string::npos);
    TASK_CHECK(resp.find("403") == std::string::npos);
    TASK_CHECK(resp.find("winner") != std::string::npos);
    TASK_CHECK(body_calls.load() == 1);
    server.stop();
    return 0;
}

// Any decision code outside 200 and 400..599 is rejected as 500 and closed,
// with no 100 and no route dispatch.
static int case_interaction_other_code_500(void) {
    HttpService svc;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);
    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "x", false));
    decision.get_future().get()(201); // neither 200 nor 4xx/5xx

    std::string resp = client.readEof();
    TASK_CHECK(resp.find("500") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") == std::string::npos);
    TASK_CHECK(body_calls.load() == 0);
    server.stop();
    return 0;
}

// done(403) on a keep-alive-shaped request: only the final response is sent,
// the connection is forced closed, no 100 and the route handler never runs.
static int case_interaction_reject_403(void) {
    HttpService svc;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);
    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "rejected-body", true)); // no close header
    decision.get_future().get()(403);

    std::string resp = client.readEof();
    TASK_CHECK(resp.find("403 Forbidden") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") == std::string::npos);
    TASK_CHECK(resp.find("Connection: close") != std::string::npos);
    TASK_CHECK(body_calls.load() == 0);
    return 0; // client destructor closes; server stop joins
}

// A held gate on one connection must not block other connections sharing the
// single IO loop: a second request whose hook decides synchronously is served.
static int case_interaction_loop_not_blocked(void) {
    HttpService svc;
    std::atomic<int> gate_calls{0};
    std::atomic<int> fast_calls{0};
    svc.POST("/gate", [&](HttpRequest* req, HttpResponse* resp) -> int {
        ++gate_calls; resp->body = req->body; return 200;
    });
    svc.POST("/fast", [&](HttpRequest* req, HttpResponse* resp) -> int {
        ++fast_calls; resp->body = "fast:" + req->body; return 200;
    });
    std::promise<std::function<void(int)>> gate_decision;
    svc.bodyAdmission = [&](const HttpContextPtr& ctx, std::function<void(int)> done) {
        if (ctx->path() == "/gate") {
            gate_decision.set_value(done);
        } else {
            done(200); // /fast is authorized immediately
        }
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient gate_client(server.port());
    TASK_CHECK(gate_client.ok());
    gate_client.sendAll(wire_request("POST", "/gate", "held", false));
    std::function<void(int)> gate_done = gate_decision.get_future().get();

    RawClient fast_client(server.port());
    TASK_CHECK(fast_client.ok());
    fast_client.sendAll(wire_request("POST", "/fast", "now", false));
    std::string fast_resp = fast_client.readEof();
    TASK_CHECK(fast_resp.find("200 OK") != std::string::npos);
    TASK_CHECK(fast_resp.find("fast:now") != std::string::npos);
    TASK_CHECK(fast_calls.load() == 1);
    TASK_CHECK(gate_calls.load() == 0); // gate request still waiting

    gate_done(200);
    std::string gate_resp = gate_client.readEof();
    TASK_CHECK(gate_resp.find("200 OK") != std::string::npos);
    TASK_CHECK(gate_resp.find("held") != std::string::npos);
    TASK_CHECK(gate_calls.load() == 1);
    server.stop();
    return 0;
}

// ===========================================================================
// failure group
// ===========================================================================

// Timeout produces a 408 final response and closes; a done() arriving after
// the timeout is ignored and the server still serves a fresh gated request on
// another connection.
static int case_failure_timeout_408_late_done(void) {
    HttpService svc;
    svc.body_admission_timeout_ms = 400;
    std::atomic<int> hold_calls{0};
    std::atomic<int> ping_calls{0};
    svc.POST("/hold", [&](HttpRequest* req, HttpResponse* resp) -> int {
        ++hold_calls; resp->body = req->body; return 200;
    });
    svc.POST("/ping", [&](HttpRequest*, HttpResponse* resp) -> int {
        ++ping_calls; resp->body = "pong"; return 200;
    });
    std::promise<std::function<void(int)>> hold_decision;
    svc.bodyAdmission = [&](const HttpContextPtr& ctx, std::function<void(int)> done) {
        if (ctx->path() == "/hold") hold_decision.set_value(done);
        else done(200);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/hold", "waiting", false));
    std::function<void(int)> late_done = hold_decision.get_future().get();

    std::string resp = client.readEof(8000);
    TASK_CHECK(resp.find("408 Request Timeout") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") == std::string::npos);
    TASK_CHECK(hold_calls.load() == 0);

    late_done(200); // after timeout: must be a safe no-op
    TASK_CHECK(server.barrier());

    RawClient ping(server.port());
    TASK_CHECK(ping.ok());
    ping.sendAll(wire_request("POST", "/ping", "", false));
    std::string ping_resp = ping.readEof();
    TASK_CHECK(ping_resp.find("200 OK") != std::string::npos);
    TASK_CHECK(ping_resp.find("pong") != std::string::npos);
    TASK_CHECK(ping_calls.load() == 1);
    server.stop();
    return 0;
}

// Peer disconnects while the gate is pending (reads are stopped for
// backpressure; the bounded timeout closes the dead connection). The late
// decision must not write to the closed/reused connection and the server keeps
// serving new connections.
static int case_failure_disconnect_late_done(void) {
    HttpService svc;
    svc.body_admission_timeout_ms = 1000;
    std::atomic<int> drop_calls{0};
    std::atomic<int> ping_calls{0};
    svc.POST("/drop", [&](HttpRequest* req, HttpResponse* resp) -> int {
        ++drop_calls; resp->body = req->body; return 200;
    });
    svc.POST("/ping", [&](HttpRequest*, HttpResponse* resp) -> int {
        ++ping_calls; resp->body = "pong"; return 200;
    });
    std::promise<std::function<void(int)>> drop_decision;
    svc.bodyAdmission = [&](const HttpContextPtr& ctx, std::function<void(int)> done) {
        if (ctx->path() == "/drop") drop_decision.set_value(done);
        else done(200);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());
    std::future<void> closed_fut = server.connection_closed.get_future();

    {
        RawClient client(server.port());
        TASK_CHECK(client.ok());
        client.sendAll(wire_request("POST", "/drop", "bye", false));
        std::function<void(int)> late_done = drop_decision.get_future().get();

        client.close(); // abrupt client gone while waiting
        TASK_CHECK(closed_fut.wait_for(std::chrono::seconds(8)) == std::future_status::ready);

        late_done(200); // late decision after disconnect/close
        TASK_CHECK(server.barrier());
    }

    RawClient ping(server.port());
    TASK_CHECK(ping.ok());
    ping.sendAll(wire_request("POST", "/ping", "", false));
    std::string ping_resp = ping.readEof();
    TASK_CHECK(ping_resp.find("200 OK") != std::string::npos);
    TASK_CHECK(ping_resp.find("pong") != std::string::npos);
    TASK_CHECK(ping_calls.load() == 1);
    TASK_CHECK(drop_calls.load() == 0);
    server.stop();
    return 0;
}

// The already-received suffix beyond body_admission_pending_limit ends the
// request with 413 and closes, even before any decision is applied.
static int case_failure_pending_limit_413(void) {
    HttpService svc;
    svc.body_admission_pending_limit = 3; // "hello" suffix is 5 bytes
    svc.body_admission_timeout_ms = 8000;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);
    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    client.sendAll(wire_request("POST", "/upload", "hello", false));

    std::function<void(int)> done = decision.get_future().get();
    std::string resp = client.readEof();
    TASK_CHECK(resp.find("413 Payload Too Large") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") == std::string::npos);
    TASK_CHECK(body_calls.load() == 0);

    done(200); // overflow already terminal: late allow must not resume
    TASK_CHECK(server.barrier());
    server.stop();
    return 0;
}

// A rejection on a keep-alive request terminates the connection; the abandoned
// residual body is never parsed as the next request (the socket is closed).
static int case_failure_reject_residual_discarded(void) {
    HttpService svc;
    std::atomic<int> body_calls{0};
    add_echo_route(svc, body_calls);
    std::promise<std::function<void(int)>> decision;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        decision.set_value(done);
    };

    CaseServer server(&svc);
    TASK_CHECK(server.start_rc == 0);
    TASK_CHECK(server.waitStarted());

    RawClient client(server.port());
    TASK_CHECK(client.ok());
    // HTTP/1.1 default keep-alive (no Connection header) with the full body
    // coalesced after the headers.
    client.sendAll(wire_request("POST", "/upload", "residual-body", true));
    decision.get_future().get()(400);

    std::string resp = client.readEof();
    TASK_CHECK(resp.find("400 Bad Request") != std::string::npos);
    TASK_CHECK(resp.find("100 Continue") == std::string::npos);
    TASK_CHECK(resp.find("Connection: close") != std::string::npos);
    TASK_CHECK(body_calls.load() == 0);

    // The server closed the socket; a further send gets EPIPE / no response.
    client.sendAll("GET /next HTTP/1.1\r\nHost: x\r\n\r\n");
    std::string after = client.readEof(2000);
    TASK_CHECK(after.find("200 OK") == std::string::npos);
    server.stop();
    return 0;
}

// ---------------------------------------------------------------------------
// Registration (consumed by task_support/driver.c).
// ---------------------------------------------------------------------------
const struct task_case task_cases[] = {
    {"normal", "coalesced_content_length_allow",      case_normal_coalesced_cl},
    {"normal", "chunked_transfer_allow",               case_normal_chunked},
    {"normal", "separate_headers_then_body",          case_normal_separate_headers_body},
    {"normal", "keepalive_two_sequential",             case_normal_keepalive_two},
    {"normal", "pending_limit_exact_boundary",         case_normal_pending_limit_boundary},
    {"normal", "unconfigured_hook_legacy_compat",      case_normal_no_hook_compat},

    {"interaction", "synchronous_decision",           case_interaction_sync_decision},
    {"interaction", "cross_thread_decision_barrier",   case_interaction_cross_thread_barrier},
    {"interaction", "first_decision_wins",             case_interaction_first_decision_wins},
    {"interaction", "invalid_code_becomes_500",        case_interaction_other_code_500},
    {"interaction", "reject_403_closes",               case_interaction_reject_403},
    {"interaction", "single_loop_not_blocked",         case_interaction_loop_not_blocked},

    {"failure", "timeout_408_late_decision",           case_failure_timeout_408_late_done},
    {"failure", "disconnect_late_decision_safe",       case_failure_disconnect_late_done},
    {"failure", "pending_limit_413",                   case_failure_pending_limit_413},
    {"failure", "reject_discards_residual_body",       case_failure_reject_residual_discarded},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
