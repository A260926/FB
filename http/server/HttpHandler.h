#ifndef HV_HTTP_HANDLER_H_
#define HV_HTTP_HANDLER_H_

#include <atomic>
#include <memory>
#include <string>

#include "HttpService.h"
#include "HttpParser.h"
#include "FileCache.h"

#include "WebSocketServer.h"
#include "WebSocketParser.h"

namespace hv { class EventLoop; }

// Shared, thread-safe gate for one body-admission decision. The std::function
// handed to HttpService::bodyAdmission owns a shared_ptr<BodyAdmissionGate>,
// so user code may call done() from any thread even after the connection (and
// its HttpHandler) is gone. The first call claims the decision; the actual
// state transition is marshalled onto the owning IO loop via EventLoop.
struct BodyAdmissionGate {
    hio_t*                          io;            // raw, valid while the loop runs
    uint32_t                        io_id;         // hio generation, detects fd/hio reuse
    std::shared_ptr<hv::EventLoop> loop;          // keeps the loop wrapper reachable
    std::atomic<int>                claimed;       // 0 -> first done() wins
    int                             code;          // claimed decision code

    BodyAdmissionGate() : io(NULL), io_id(0), claimed(0), code(0) {}
};

class HttpHandler {
public:
    enum ProtocolType {
        UNKNOWN,
        HTTP_V1,
        HTTP_V2,
        WEBSOCKET,
    } protocol;

    enum State {
        WANT_RECV,
        HANDLE_BEGIN,
        HANDLE_CONTINUE,
        HANDLE_END,
        WANT_SEND,
        SEND_HEADER,
        SEND_BODY,
        SEND_DONE,
        WANT_CLOSE,
    } state;

    // errno
    int                     error;

    // flags
    unsigned ssl                :1;
    unsigned keepalive          :1;
    unsigned upgrade            :1;
    unsigned proxy              :1;
    unsigned proxy_connected    :1;
    unsigned proxy_ssl          :1;
    unsigned forward_proxy      :1;
    unsigned reverse_proxy      :1;

    // peeraddr
    char                    ip[64];
    int                     port;

    // for log
    long                    pid;
    long                    tid;

    // for http
    hio_t                   *io;
    http_server_t           *server;
    HttpService             *service;
    HttpRequestPtr          req;
    HttpResponsePtr         resp;
    HttpResponseWriterPtr   writer;
    HttpParserPtr           parser;
    HttpContextPtr          ctx;
    http_handler*           api_handler;

    // ---- body admission (async authorization before the body) ----
    // Admission lifecycle for the current request. Touched only on the IO
    // loop thread (the done() closure only atomically claims the gate and
    // posts the transition back).
    enum AdmissionState {
        ADMISSION_INACTIVE = 0, // no gated request in flight
        ADMISSION_WAITING,      // hook invoked; parser paused at header boundary
        ADMISSION_DONE,         // a terminal decision (release/reject/timeout/413) applied
    }                       admission_state;
    std::string             admission_pending;  // bounded unconsumed suffix bytes
    std::shared_ptr<BodyAdmissionGate> admission_gate;
    htimer_t*               admission_timer;

    // for GetSendData
    std::string             header;
    // std::string          body;

    // for websocket
    WebSocketService*       ws_service;
    WebSocketChannelPtr     ws_channel;
    WebSocketParserPtr      ws_parser;
    uint64_t                last_send_ping_time;
    uint64_t                last_recv_pong_time;

    // for sendfile
    FileCache               *files;
    file_cache_ptr          fc;     // cache small file
    struct LargeFile : public HFile {
        HBuf        buf;
        uint64_t    timer;
    }                       *file;  // for large file

    // for proxy
    std::string             proxy_host;
    int                     proxy_port;
    uint64_t                proxy_connect_start_ms;

    HttpHandler(hio_t* io = NULL);
    ~HttpHandler();

    bool Init(int http_version = 1);
    void Reset();
    void Close();

    /* @workflow:
     * HttpServer::on_recv -> HttpHandler::FeedRecvData -> Init -> HttpParser::InitRequest -> HttpRequest::http_cb ->
     * onHeadersComplete -> proxy ? handleProxy -> connectProxy :
     * onMessageComplete -> upgrade ? handleUpgrade : HandleHttpRequest -> HttpParser::SubmitResponse ->
     * SendHttpResponse -> while(GetSendData) hio_write ->
     * keepalive ? Reset : Close -> hio_close
     *
     * @return
     * == len:   ok
     * == 0:     WANT_CLOSE
     * <  0:     error
     */
    int FeedRecvData(const char* data, size_t len);

    /* @workflow:
     * preprocessor -> middleware -> processor -> postprocessor
     *
     * @return status_code
     * == 0:    HANDLE_CONTINUE
     * != 0:    HANDLE_END
     */
    int HandleHttpRequest();

    int GetSendData(char** data, size_t* len);

    int SendHttpResponse(bool submit = true);
    int SendHttpStatusResponse(http_status status_code);

    // HTTP2
    bool SwitchHTTP2();

    // websocket
    bool SwitchWebSocket();
    void WebSocketOnOpen() {
        ws_channel->status = hv::SocketChannel::CONNECTED;
        if (ws_service && ws_service->onopen) {
            ws_service->onopen(ws_channel, req);
        }
    }
    void WebSocketOnClose() {
        ws_channel->status = hv::SocketChannel::DISCONNECTED;
        if (ws_service && ws_service->onclose) {
            ws_service->onclose(ws_channel);
        }
    }

    int SetError(int error_code, http_status status_code = HTTP_STATUS_BAD_REQUEST) {
        error = error_code;
        if (resp) resp->status_code = status_code;
        return error;
    }

private:
    const HttpContextPtr& context();
    void  handleRequestHeaders();
    // Expect: 100-continue
    void  handleExpect100();
    void  addResponseHeaders();

    // body admission
    bool  bodyAdmissionEligible() const;
    void  beginBodyAdmission();
    int   handleHeaderBoundaryPause(const char* data, size_t len, size_t header_len);
    void  onBodyAdmissionDecision(int code);
    void  onBodyAdmissionTimeout();
    void  releaseBodyAdmission();
    void  rejectBodyAdmission(int status_code);
    void  sendAdmissionFinalResponse(int status_code);
    void  cancelAdmissionTimer();
    static void onAdmissionTimer(htimer_t* timer);

    // http_cb
    void onHeadersComplete();
    void onBody(const char* data, size_t size);
    void onMessageComplete();

    // default handlers
    int defaultRequestHandler();
    int defaultStaticHandler();
    int defaultLargeFileHandler(const std::string &filepath);
    int defaultErrorHandler();
    int customHttpHandler(const http_handler& handler);
    int invokeHttpHandler(const http_handler* handler);

    // sendfile
    int  openFile(const char* filepath);
    int  sendFile();
    void closeFile();
    bool isFileOpened();

    // upgrade
    int handleUpgrade(const char* upgrade_protocol);
    int upgradeWebSocket();
    int upgradeHTTP2();

    // proxy
    int handleProxy();
    int handleForwardProxy();
    int handleReverseProxy();
    int connectProxy(const std::string& url);
    int connectProxy(hio_t* upstream_io);
    int closeProxy();
    int sendProxyRequest();
    static void onProxyConnect(hio_t* upstream_io);
    static void onProxyClose(hio_t* upstream_io);
};

#endif // HV_HTTP_HANDLER_H_
