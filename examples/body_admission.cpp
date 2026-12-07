/*
 * examples/body_admission.cpp
 *
 * Self-contained local demo of HttpService::bodyAdmission -- an asynchronous
 * authorization gate that runs after headerHandler / path safety / route
 * selection but BEFORE the server sends 100 Continue or releases the request
 * body to the route handler.
 *
 * The program starts a real local HttpServer on an ephemeral loopback port and
 * replays, over raw sockets:
 *   1. an approved upload whose decision arrives from a worker thread
 *      (100 Continue must precede 200 OK, body is processed exactly once);
 *   2. a rejected upload (done(403): only the final response, no 100, the
 *      route handler never runs);
 *   3. an authorization timeout (body_admission_timeout_ms -> 408 + close);
 *   4. a keep-alive connection carrying two gated uploads (normal keep-alive
 *      rules are preserved after approval).
 *
 * It prints ADMISSION_DEMO_OK only after every assertion succeeds and exits
 * non-zero on failure. No external services or packages are used.
 *
 * Build (from the repository root, after task_support/run.sh has built the
 * static library):
 *   c++ -std=c++11 -pthread -Iinclude examples/body_admission.cpp \
 *       .task-build/hv/lib/libhv.a -pthread -lm \
 *       -framework CoreFoundation -framework Security -o /tmp/body_admission
 */
#include "hv/HttpServer.h"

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
#include <string>
#include <thread>
#include <vector>

using namespace hv;

namespace {

#define DEMO_CHECK(cond)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::fprintf(stderr, "DEMO_ASSERT_FAIL %s:%d %s\n", __FILE__,      \
                         __LINE__, #cond);                                     \
            return 1;                                                          \
        }                                                                      \
    } while (0)

struct Client {
    int fd = -1;
    explicit Client(int port) {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return;
        sockaddr_in a;
        std::memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<uint16_t>(port));
        if (::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr) != 1 ||
            ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
            ::close(fd);
            fd = -1;
            return;
        }
        timeval tv{8, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    }
    ~Client() { if (fd >= 0) ::close(fd); }
    bool ok() const { return fd >= 0; }

    void sendAll(const std::string& s) {
        size_t off = 0;
        while (off < s.size()) {
            ssize_t n = ::send(fd, s.data() + off, s.size() - off, 0);
            if (n <= 0) return;
            off += static_cast<size_t>(n);
        }
    }

    bool pollIn(int ms) {
        pollfd p;
        p.fd = fd;
        p.events = POLLIN;
        p.revents = 0;
        return ::poll(&p, 1, ms) > 0 && (p.revents & POLLIN);
    }

    std::string readEof(int timeout_ms = 8000) {
        timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        std::string out;
        char b[4096];
        for (;;) {
            ssize_t n = ::recv(fd, b, sizeof(b), 0);
            if (n > 0) out.append(b, static_cast<size_t>(n));
            else break;
        }
        return out;
    }

    // Read the final response, skipping an interim "HTTP/1.1 100 Continue".
    std::string readFinal(int timeout_ms = 8000) {
        std::string buf;
        char b[4096];
        auto fill = [&]() -> bool {
            if (!pollIn(timeout_ms)) return false;
            ssize_t n = ::recv(fd, b, sizeof(b), 0);
            if (n <= 0) return false;
            buf.append(b, static_cast<size_t>(n));
            return true;
        };
        for (;;) {
            size_t hend = buf.find("\r\n\r\n");
            if (hend == std::string::npos) {
                if (!fill()) return buf;
                continue;
            }
            std::string line = buf.substr(0, buf.find("\r\n"));
            if (line.find(" 100 ") != std::string::npos) {
                buf.erase(0, hend + 4);
                continue;
            }
            std::string head = buf.substr(0, hend);
            long clen = 0;
            const char* p = std::strstr(head.c_str(), "Content-Length:");
            if (!p) p = std::strstr(head.c_str(), "content-length:");
            if (p) clen = std::atol(p + 16);
            size_t body_start = hend + 4;
            while (static_cast<long>(buf.size() - body_start) < clen) {
                if (!fill()) break;
            }
            return buf.substr(0, body_start + static_cast<size_t>(clen));
        }
    }
};

std::string uploadWire(const std::string& path, const std::string& body,
                       const std::string& token, bool keep_alive) {
    std::string w;
    w += "POST ";
    w += path;
    w += " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    char buf[128];
    std::snprintf(buf, sizeof(buf), "Content-Length: %zu\r\n", body.size());
    w += buf;
    w += "Expect: 100-continue\r\n";
    w += keep_alive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    if (!token.empty()) {
        w += "X-Auth-Token: ";
        w += token;
        w += "\r\n";
    }
    w += "\r\n";
    w += body;
    return w;
}

} // namespace

int main() {
    HttpService service;
    service.body_admission_timeout_ms = 600;      // ms: unanswered gates -> 408
    service.body_admission_pending_limit = 262144; // bytes: bounded suffix buffer

    std::atomic<int> upload_calls{0};
    std::atomic<int> slow_calls{0};
    std::vector<std::thread> auth_threads;

    service.POST("/upload", [&upload_calls](HttpRequest* req, HttpResponse* resp) -> int {
        ++upload_calls;
        resp->body = "stored:" + req->body;
        return 200;
    });
    service.POST("/slow", [&slow_calls](HttpRequest* req, HttpResponse* resp) -> int {
        ++slow_calls;
        resp->body = req->body;
        return 200;
    });

    // The admission hook implements a tiny simulated authorization service:
    //  - "bad-token"          -> immediate rejection 403;
    //  - "sync-token"         -> synchronous approval (done on the IO thread,
    //                            still marshalled/deferred by the library so
    //                            the parser callback is not re-entered);
    //  - path /slow           -> never decides (authorization backend down),
    //                            the timeout fires 408;
    //  - anything else        -> async worker thread decides after a short
    //                            RPC delay, demonstrating cross-thread done().
    service.bodyAdmission = [&auth_threads](const HttpContextPtr& ctx,
                                            std::function<void(int)> done) {
        const std::string path = ctx->path();
        const std::string token = ctx->header("X-Auth-Token");

        if (path == "/slow") {
            return; // intentionally no decision -> body_admission_timeout_ms
        }
        if (token == "bad-token") {
            done(403);
            return;
        }
        if (token == "sync-token") {
            done(200);
            return;
        }
        auth_threads.emplace_back([done]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
            done(200); // safe from a worker thread; the library posts back to the IO loop
        });
    };

    HttpServer server(&service);
    server.setHost("127.0.0.1");
    server.setPort(0);
    server.setThreadNum(1);
    std::promise<void> started;
    server.onWorkerStart = [&started]() {
        try { started.set_value(); } catch (...) {}
    };
    DEMO_CHECK(server.run(NULL, false) == 0);
    DEMO_CHECK(started.get_future().wait_for(std::chrono::seconds(5)) ==
               std::future_status::ready);
    const int port = server.port;
    std::printf("[demo] body-admission server listening on 127.0.0.1:%d\n", port);

    // ---- Scenario 1: async cross-thread approval, coalesced header+body ----
    {
        Client client(port);
        DEMO_CHECK(client.ok());
        client.sendAll(uploadWire("/upload", "admission-demo-payload", "good-token", false));
        std::string resp = client.readEof();
        std::size_t p100 = resp.find("100 Continue");
        std::size_t p200 = resp.find("200 OK");
        DEMO_CHECK(p100 != std::string::npos && p200 != std::string::npos && p100 < p200);
        DEMO_CHECK(resp.find("stored:admission-demo-payload") != std::string::npos);
        DEMO_CHECK(upload_calls.load() == 1);
        std::printf("[demo] 1/4 approved async upload: 100@%zu before 200@%zu, "
                    "body processed once (calls=%d)\n", p100, p200, upload_calls.load());
    }

    // ---- Scenario 2: rejection -> final 403 only, no 100, handler skipped --
    {
        Client client(port);
        DEMO_CHECK(client.ok());
        client.sendAll(uploadWire("/upload", "must-not-be-stored", "bad-token", false));
        std::string resp = client.readEof();
        DEMO_CHECK(resp.find("403 Forbidden") != std::string::npos);
        DEMO_CHECK(resp.find("100 Continue") == std::string::npos);
        DEMO_CHECK(resp.find("Connection: close") != std::string::npos);
        DEMO_CHECK(upload_calls.load() == 1); // still exactly the one approved call
        std::printf("[demo] 2/4 rejected upload: 403 final response, no 100, "
                    "route handler calls=%d\n", upload_calls.load());
    }

    // ---- Scenario 3: no decision -> 408 timeout and close ----------------
    {
        Client client(port);
        DEMO_CHECK(client.ok());
        client.sendAll(uploadWire("/slow", "slow-data", "", false));
        std::string resp = client.readEof(8000);
        DEMO_CHECK(resp.find("408 Request Timeout") != std::string::npos);
        DEMO_CHECK(resp.find("100 Continue") == std::string::npos);
        DEMO_CHECK(slow_calls.load() == 0);
        std::printf("[demo] 3/4 admission timeout: 408 + close, slow handler calls=%d\n",
                    slow_calls.load());
    }

    // ---- Scenario 4: synchronous approval over keep-alive, two uploads -----
    {
        Client client(port);
        DEMO_CHECK(client.ok());
        client.sendAll(uploadWire("/upload", "keep-alive-one", "sync-token", true));
        std::string r1 = client.readFinal();
        DEMO_CHECK(r1.find("200 OK") != std::string::npos);
        DEMO_CHECK(r1.find("Connection: keep-alive") != std::string::npos);
        DEMO_CHECK(r1.find("stored:keep-alive-one") != std::string::npos);

        client.sendAll(uploadWire("/upload", "keep-alive-two", "sync-token", true));
        std::string r2 = client.readFinal();
        DEMO_CHECK(r2.find("200 OK") != std::string::npos);
        DEMO_CHECK(r2.find("stored:keep-alive-two") != std::string::npos);
        DEMO_CHECK(upload_calls.load() == 3);
        std::printf("[demo] 4/4 keep-alive two uploads after sync approval: "
                    "handler calls=%d, keep-alive rule preserved\n", upload_calls.load());
    }

    for (std::thread& t : auth_threads) {
        if (t.joinable()) t.join();
    }
    server.stop();

    std::printf("\n");
    std::printf("Body admission interface (libhv HttpService):\n");
    std::printf("  service.bodyAdmission = [](const HttpContextPtr& ctx,\n");
    std::printf("                               std::function<void(int)> done) { ... };\n");
    std::printf("  service.body_admission_timeout_ms    = 10000; // default; 408 on expiry\n");
    std::printf("  service.body_admission_pending_limit = 262144; // max buffered header suffix\n");
    std::printf("  done(200)        -> send the unique 100 Continue, resume the same\n");
    std::printf("                      parser at the header boundary, then the route runs\n");
    std::printf("  done(400..599)   -> send that final status and close (no 100/body)\n");
    std::printf("  done(other)      -> rejected as 500 and closed\n");
    std::printf("  done() may be called synchronously or from any worker thread;\n");
    std::printf("  the first effective call wins and the transition is marshalled to\n");
    std::printf("  the owning IO loop. Only HTTP/1.x + Expect: 100-continue with a\n");
    std::printf("  body (Content-Length>0 or chunked) is gated; proxies and HTTP/2\n");
    std::printf("  are untouched and an unset hook keeps the legacy behavior.\n");
    std::printf("\nADMISSION_DEMO_OK\n");
    return 0;
}
