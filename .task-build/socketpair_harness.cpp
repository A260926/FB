// Scratch end-to-end verification of body admission over a socketpair + real
// hv EventLoop/hio path. No bind/listen is used (the sandbox blocks binding);
// this exercises HttpHandler::FeedRecvData -> parser pause -> timer /
// queueInLoop decision -> 100/response writes -> close exactly like
// HttpServer's on_accept/on_recv wiring.
#include "HttpHandler.h"
#include "EventLoop.h"
#include "hloop.h"

#include <sys/socket.h>
#include <unistd.h>
#include <poll.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <atomic>
#include <thread>
#include <future>
#include <functional>

using namespace hv;

static int g_fail = 0;
#define HCHECK(cond) do { if (!(cond)) { printf("HARNESS FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); g_fail = 1; } } while (0)

struct TestHandler : public HttpHandler {
    struct Harness* harness;
    TestHandler(hio_t* io, struct Harness* h) : HttpHandler(io), harness(h) {}
};

struct Harness {
    std::shared_ptr<EventLoop> loop;
    std::thread th;
    int cli = -1;
    int srv = -1;
    hio_t* io = NULL;
    TestHandler* handler = NULL;
    std::promise<void> ready;
    std::promise<void> serverClosed;
    bool stopped = false;

    void onHandlerClosed() {
        try { serverClosed.set_value(); } catch (...) {}
    }

    static void onRecv(hio_t* io, void* buf, int n) {
        HttpHandler* h = (HttpHandler*)hevent_userdata(io);
        if (!h) return;
        int nfeed = h->FeedRecvData((const char*)buf, n);
        if (nfeed != n) hio_close(io);
    }
    static void onSend(hio_t* io, const void* buf, int n) {
        hv::Channel* ch = (hv::Channel*)hio_context(io);
        if (ch && ch->onwrite) { hv::Buffer data((void*)buf, n); ch->onwrite(&data); }
    }
    static void onClose(hio_t* io) {
        TestHandler* h = (TestHandler*)hevent_userdata(io);
        if (!h) return;
        if (h->harness) h->harness->onHandlerClosed();
        hevent_set_userdata(io, NULL);
        delete h;
    }

    Harness(HttpService* svc) {
        loop = std::make_shared<EventLoop>();
        int sv[2];
        int rc = socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
        HCHECK(rc == 0);
        cli = sv[1]; srv = sv[0];
        timeval tv{5, 0};
        setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        std::promise<void> rdy;
        auto fut = rdy.get_future();
        th = std::thread([this, svc, rdy = std::move(rdy)]() mutable {
            loop->queueInLoop([this, svc, &rdy]() {
                io = hio_get(loop->loop(), srv);
                hio_setcb_close(io, &Harness::onClose);
                hio_setcb_read(io, &Harness::onRecv);
                hio_setcb_write(io, &Harness::onSend);
                hio_read(io);
                TestHandler* hh = new TestHandler(io, this);
                hh->service = svc;
                handler = hh;
                hevent_set_userdata(io, hh);
                rdy.set_value();
            });
            loop->run();
        });
        HCHECK(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    }
    ~Harness() { stop(); }
    void stop() {
        if (stopped) return;
        stopped = true;
        if (cli >= 0) { ::close(cli); cli = -1; }
        if (loop) loop->stop();
        if (th.joinable()) th.join();
    }
    void barrier() {
        std::promise<void> p; auto f = p.get_future();
        loop->queueInLoop([&p]() { p.set_value(); });
        HCHECK(f.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    }
    std::string readEof(int timeoutMs = 5000) {
        timeval tv{timeoutMs/1000, (timeoutMs%1000)*1000};
        setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        std::string out; char b[4096];
        for (;;) {
            ssize_t n = ::recv(cli, b, sizeof(b), 0);
            if (n > 0) out.append(b, n);
            else break;
        }
        return out;
    }
    std::string readFramed() {
        // Read one final HTTP response, skipping any interim 100 Continue.
        std::string buf; char b[4096];
        auto fill = [&]() -> bool {
            struct pollfd pfd{cli, POLLIN, 0};
            int pr = poll(&pfd, 1, 5000);
            if (pr <= 0) return false;
            ssize_t n = ::recv(cli, b, sizeof(b), 0);
            if (n <= 0) return false;
            buf.append(b, n);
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
            const char* p = strstr(head.c_str(), "Content-Length:");
            if (!p) p = strstr(head.c_str(), "content-length:");
            if (p) clen = atol(p + 16);
            size_t bodyStart = hend + 4;
            while ((long)(buf.size() - bodyStart) < clen) {
                if (!fill()) break;
            }
            return buf.substr(0, bodyStart + (size_t)clen);
        }
    }
    void sendAll(const std::string& s) {
        size_t off = 0;
        while (off < s.size()) {
            ssize_t n = ::send(cli, s.data()+off, s.size()-off, 0);
            if (n <= 0) { HCHECK(false); return; }
            off += n;
        }
    }
    bool noDataNonBlocking() {
        char b[256];
        ssize_t n = ::recv(cli, b, sizeof(b), MSG_DONTWAIT);
        return n < 0; // EAGAIN expected
    }
};

static std::string wireCL(const std::string& body = "hello", bool close = true) {
    char hdr[512];
    snprintf(hdr, sizeof(hdr),
        "POST /upload HTTP/1.1\r\nHost: localhost\r\nContent-Length: %zu\r\n"
        "Expect: 100-continue\r\n%s\r\n\r\n",
        body.size(), close ? "Connection: close" : "Connection: keep-alive");
    return std::string(hdr) + body;
}

// Scenario A: coalesced CL + cross-thread allow with barrier, ordering, once.
static void scenario_allow_cross_thread() {
    printf("-- A allow cross-thread coalesced --\n");
    HttpService svc;
    std::atomic<int> bodycalls{0};
    std::promise<std::function<void(int)>> dec;
    svc.bodyAdmission = [&](const HttpContextPtr& ctx, std::function<void(int)> done) {
        HCHECK(ctx->request->body.empty());
        dec.set_value(done);
    };
    svc.body_admission_timeout_ms = 5000;
    svc.POST("/upload", [&](HttpRequest* r, HttpResponse* s) {
        ++bodycalls; s->body = r->body; return 200;
    });
    Harness h(&svc);
    h.sendAll(wireCL("hello", true));
    auto fut = dec.get_future();
    HCHECK(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    auto done = fut.get();
    h.barrier();
    HCHECK(bodycalls.load() == 0);
    HCHECK(h.noDataNonBlocking());
    done(200);
    std::string resp = h.readEof();
    printf("RESP A:\n%s\n", resp.c_str());
    size_t p100 = resp.find("100 Continue");
    size_t p200 = resp.find("200 OK");
    HCHECK(p100 != std::string::npos && p200 != std::string::npos && p100 < p200);
    HCHECK(resp.find("hello") != std::string::npos);
    HCHECK(bodycalls.load() == 1);
}

// Scenario B: chunked coalesced.
static void scenario_chunked() {
    printf("-- B chunked --\n");
    HttpService svc;
    std::atomic<int> bodycalls{0};
    std::promise<std::function<void(int)>> dec;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        dec.set_value(done);
    };
    svc.POST("/chunk", [&](HttpRequest* r, HttpResponse* s) {
        ++bodycalls; s->body = r->body; return 200;
    });
    Harness h(&svc);
    std::string wire =
        "POST /chunk HTTP/1.1\r\nHost: localhost\r\n"
        "Transfer-Encoding: chunked\r\nExpect: 100-continue\r\n"
        "Connection: close\r\n\r\n5\r\nhello\r\n0\r\n\r\n";
    h.sendAll(wire);
    auto done = dec.get_future().get();
    done(200);
    std::string resp = h.readEof();
    HCHECK(resp.find("100 Continue") < resp.find("200 OK"));
    HCHECK(resp.find("hello") != std::string::npos);
    HCHECK(bodycalls.load() == 1);
}

// Scenario C: synchronous done inside the hook.
static void scenario_sync_done() {
    printf("-- C sync done --\n");
    HttpService svc;
    std::atomic<int> bodycalls{0};
    svc.bodyAdmission = [](const HttpContextPtr&, std::function<void(int)> done) {
        done(200); // synchronous: must be queued, not re-enter the parser cb
    };
    svc.POST("/upload", [&](HttpRequest* r, HttpResponse* s) {
        ++bodycalls; s->body = r->body; return 200;
    });
    Harness h(&svc);
    h.sendAll(wireCL("sync-body", true));
    std::string resp = h.readEof();
    HCHECK(resp.find("100 Continue") != std::string::npos);
    HCHECK(resp.find("200 OK") != std::string::npos);
    HCHECK(resp.find("sync-body") != std::string::npos);
    HCHECK(bodycalls.load() == 1);
}

// Scenario D: reject 403 from worker thread style (main thread).
static void scenario_reject() {
    printf("-- D reject 403 --\n");
    HttpService svc;
    std::atomic<int> calls{0};
    std::promise<std::function<void(int)>> dec;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        dec.set_value(done);
    };
    svc.POST("/upload", [&](HttpRequest*, HttpResponse*) { ++calls; return 200; });
    Harness h(&svc);
    h.sendAll(wireCL("hello", false)); // keep-alive requested; server must force close
    auto done = dec.get_future().get();
    done(403);
    std::string resp = h.readEof();
    printf("RESP D:\n%s\n", resp.c_str());
    HCHECK(resp.find("403") != std::string::npos);
    HCHECK(resp.find("100 Continue") == std::string::npos);
    HCHECK(resp.find("Connection: close") != std::string::npos);
    HCHECK(calls.load() == 0);
}

// Scenario E: timeout 408 then late done.
static void scenario_timeout_late() {
    printf("-- E timeout 408 + late done --\n");
    HttpService svc;
    std::atomic<int> calls{0};
    std::promise<std::function<void(int)>> dec;
    svc.body_admission_timeout_ms = 250;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        dec.set_value(done);
    };
    svc.POST("/upload", [&](HttpRequest*, HttpResponse*) { ++calls; return 200; });
    Harness h(&svc);
    h.sendAll(wireCL("hello", true));
    auto done = dec.get_future().get();
    std::string resp = h.readEof(5000);
    HCHECK(resp.find("408") != std::string::npos);
    HCHECK(resp.find("100 Continue") == std::string::npos);
    HCHECK(calls.load() == 0);
    done(200); // late: must be a safe no-op
    h.barrier();
}

// Scenario F: disconnect while waiting, then late done. Reads are stopped
// for backpressure while the gate is pending, so the bounded admission timeout
// is the liveness path that closes the dead connection; the late done must
// then be a safe no-op.
static void scenario_disconnect_late() {
    printf("-- F disconnect + late done --\n");
    HttpService svc;
    std::promise<std::function<void(int)>> dec;
    svc.body_admission_timeout_ms = 300;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        dec.set_value(done);
    };
    svc.POST("/upload", [](HttpRequest*, HttpResponse*) { return 200; });
    Harness h(&svc);
    h.sendAll(wireCL("hello", true));
    auto done = dec.get_future().get();
    auto closedFut = h.serverClosed.get_future();
    ::close(h.cli); h.cli = -1;
    HCHECK(closedFut.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    done(200); // late after disconnect/timeout-close: must not touch the connection
    h.barrier();
}

// Scenario G: pending limit exceeded -> 413.
static void scenario_limit_413() {
    printf("-- G pending limit 413 --\n");
    HttpService svc;
    std::atomic<int> calls{0};
    std::promise<std::function<void(int)>> dec;
    svc.body_admission_pending_limit = 3; // suffix "hello" = 5 > 3
    svc.body_admission_timeout_ms = 30000;
    svc.bodyAdmission = [&](const HttpContextPtr&, std::function<void(int)> done) {
        dec.set_value(done); // decision irrelevant: overflow terminates first
    };
    svc.POST("/upload", [&](HttpRequest*, HttpResponse*) { ++calls; return 200; });
    Harness h(&svc);
    h.sendAll(wireCL("hello", true));
    auto done = dec.get_future().get();
    std::string resp = h.readEof();
    HCHECK(resp.find("413") != std::string::npos);
    HCHECK(resp.find("100 Continue") == std::string::npos);
    HCHECK(calls.load() == 0);
    done(200);
}

// Scenario H: no hook configured -> legacy auto 100 + handler.
static void scenario_no_hook() {
    printf("-- H no hook compatibility --\n");
    HttpService svc;
    std::atomic<int> calls{0};
    svc.POST("/upload", [&](HttpRequest* r, HttpResponse* s) {
        ++calls; s->body = r->body; return 200;
    });
    Harness h(&svc);
    h.sendAll(wireCL("legacy", true));
    std::string resp = h.readEof();
    HCHECK(resp.find("100 Continue") < resp.find("200 OK"));
    HCHECK(resp.find("legacy") != std::string::npos);
    HCHECK(calls.load() == 1);
}

// Scenario I: keep-alive sequential two gated requests on one pair.
static void scenario_keepalive_two() {
    printf("-- I keep-alive two sequential --\n");
    HttpService svc;
    std::atomic<int> calls{0};
    svc.bodyAdmission = [](const HttpContextPtr&, std::function<void(int)> done) {
        done(200); // sync allow each request
    };
    svc.POST("/upload", [&](HttpRequest* r, HttpResponse* s) {
        ++calls; s->body = r->body; return 200;
    });
    Harness h(&svc);
    h.sendAll(wireCL("one", false));
    std::string r1 = h.readFramed();
    printf("R1(calls=%d):\n[%s]\n", calls.load(), r1.c_str());
    HCHECK(r1.find("200 OK") != std::string::npos && r1.find("one") != std::string::npos);
    HCHECK(r1.find("Connection: keep-alive") != std::string::npos);
    h.sendAll(wireCL("two", false));
    std::string r2 = h.readFramed();
    printf("R2(calls=%d):\n[%s]\n", calls.load(), r2.c_str());
    HCHECK(r2.find("200 OK") != std::string::npos && r2.find("two") != std::string::npos);
    HCHECK(calls.load() == 2);
}

int main() {
    scenario_allow_cross_thread();
    scenario_chunked();
    scenario_sync_done();
    scenario_reject();
    scenario_timeout_late();
    scenario_disconnect_late();
    scenario_limit_413();
    scenario_no_hook();
    scenario_keepalive_two();
    if (g_fail) { printf("SOCKETPAIR_HARNESS FAIL (%d)\n", g_fail); return 1; }
    printf("SOCKETPAIR_HARNESS_OK\n");
    return 0;
}
