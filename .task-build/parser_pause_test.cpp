// Scratch verification for the Http1Parser header-boundary pause mechanic.
// Does not bind any socket: drives Http1Parser directly exactly as
// HttpHandler::FeedRecvData does.
#include "Http1Parser.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

using namespace hv;

static int g_fail = 0;
#define CHECK(cond) do { if (!(cond)) { printf("CHECK FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); g_fail = 1; } else { printf("ok %s\n", #cond); } } while (0)

static const char* kWireCL =
    "POST /upload HTTP/1.1\r\n"
    "Host: localhost\r\n"
    "Content-Length: 5\r\n"
    "Expect: 100-continue\r\n"
    "Connection: close\r\n"
    "\r\n"
    "hello";

static const char* kWireChunked =
    "POST /chunk HTTP/1.1\r\n"
    "Host: localhost\r\n"
    "Transfer-Encoding: chunked\r\n"
    "Expect: 100-continue\r\n"
    "\r\n"
    "5\r\n"
    "hello\r\n"
    "0\r\n"
    "\r\n";

// Drive one wire through a parser armed to pause at headers-complete, the
// same way HttpHandler arms from its HP_HEADERS_COMPLETE callback.
static void run_pause_case(const char* wire, const std::string& expect_body,
                            const char* label) {
    printf("== %s ==\n", label);
    size_t total = strlen(wire);
    const char* sep = strstr(wire, "\r\n\r\n");
    CHECK(sep != NULL);
    size_t header_len = (size_t)(sep - wire) + 4;
    CHECK(header_len < total);
    std::string suffix(wire + header_len, total - header_len);

    Http1Parser* p = new Http1Parser(HTTP_SERVER);
    HttpRequestPtr req = std::make_shared<HttpRequest>();
    CHECK(p->InitRequest(req.get()) == 0);
    req->http_cb = [p, req](HttpMessage*, http_parser_state state, const char* data, size_t size) {
        if (state == HP_HEADERS_COMPLETE) {
            p->ArmPauseAtHeaderEnd(); // as HttpHandler::beginBodyAdmission does
            req->ParseUrl();          // as HttpHandler::handleRequestHeaders does
        } else if (state == HP_BODY && data && size) {
            req->body.append(data, size); // as HttpHandler::onBody does for normal handlers
        }
    };

    int n = p->FeedRecvData(wire, total);
    printf("first feed returned %d (header_len=%zu)\n", n, header_len);
    CHECK(n == (int)header_len);

    size_t paused_len = 0;
    bool paused = p->ConsumeHeaderPause(&paused_len);
    CHECK(paused);
    CHECK(paused_len == header_len);
    CHECK(!p->IsComplete());
    CHECK(req->body.empty()); // body must not have been appended

    // Late consume is a no-op.
    CHECK(!p->ConsumeHeaderPause(&paused_len));

    // Resume from the same parser position with the saved suffix.
    int n2 = p->FeedRecvData(suffix.data(), suffix.size());
    printf("resume feed returned %d (suffix=%zu)\n", n2, suffix.size());
    CHECK(n2 == (int)suffix.size());
    CHECK(p->IsComplete());
    CHECK(req->body == expect_body);
    CHECK(req->path == (std::string(label).find("chunked") != std::string::npos ? "/chunk" : "/upload"));
    delete p;
    printf("== %s done ==\n", label);
}

// Unarmed parser keeps legacy one-shot behavior.
static void run_legacy_case() {
    printf("== legacy unarmed ==\n");
    Http1Parser* p = new Http1Parser(HTTP_SERVER);
    HttpRequestPtr req = std::make_shared<HttpRequest>();
    p->InitRequest(req.get());
    int n = p->FeedRecvData(kWireCL, strlen(kWireCL));
    CHECK(n == (int)strlen(kWireCL));
    CHECK(p->IsComplete());
    CHECK(req->body == "hello");
    size_t hl = 999;
    CHECK(!p->ConsumeHeaderPause(&hl));
    delete p;
}

// Pause when headers and body arrive in separate feeds (empty suffix case).
static void run_split_headers_only() {
    printf("== headers-only feed then body ==\n");
    const char* headers =
        "POST /upload HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Length: 5\r\n"
        "Expect: 100-continue\r\n"
        "\r\n";
    size_t hlen = strlen(headers);
    Http1Parser* p = new Http1Parser(HTTP_SERVER);
    HttpRequestPtr req = std::make_shared<HttpRequest>();
    p->InitRequest(req.get());
    req->http_cb = [p, req](HttpMessage*, http_parser_state st, const char* data, size_t size) {
        if (st == HP_HEADERS_COMPLETE) p->ArmPauseAtHeaderEnd();
        else if (st == HP_BODY && data && size) req->body.append(data, size);
    };
    int n = p->FeedRecvData(headers, hlen);
    CHECK(n == (int)hlen);
    size_t pl = 0;
    CHECK(p->ConsumeHeaderPause(&pl) && pl == hlen);
    CHECK(req->body.empty());
    int n2 = p->FeedRecvData("hello", 5);
    CHECK(n2 == 5);
    CHECK(p->IsComplete());
    CHECK(req->body == "hello");
    delete p;
}

int main() {
    run_pause_case(kWireCL, "hello", "coalesced-content-length");
    run_pause_case(kWireChunked, "hello", "coalesced-chunked");
    run_legacy_case();
    run_split_headers_only();
    if (g_fail) { printf("PARSER_PAUSE_TEST FAIL\n"); return 1; }
    printf("PARSER_PAUSE_TEST OK\n");
    return 0;
}
