#ifndef HV_HTTP1_PARSER_H_
#define HV_HTTP1_PARSER_H_

#include "HttpParser.h"
#include "http_parser.h"

class Http1Parser : public HttpParser {
public:
    static http_parser_settings     cbs;
    http_parser                     parser;
    int                             flags;
    http_parser_state               state;
    HttpMessage*                    submited;
    HttpMessage*                    parsed;
    // tmp
    std::string url;          // for on_url
    std::string header_field; // for on_header_field
    std::string header_value; // for on_header_value
    std::string sendbuf;      // for GetSendData

    // body admission: cooperative pause at the header-block boundary
    bool        header_pause_taken;
    size_t      header_pause_len;

    Http1Parser(http_session_type type = HTTP_CLIENT);
    virtual ~Http1Parser();

    virtual void ArmPauseAtHeaderEnd() {
        parser.pause_at_header_end = 1;
    }

    virtual bool ConsumeHeaderPause(size_t* header_len) {
        if (!header_pause_taken) return false;
        header_pause_taken = false;
        if (header_len) *header_len = header_pause_len;
        return true;
    }

    void handle_header() {
        if (header_field.size() != 0) {
            if (stricmp(header_field.c_str(), "Set-CooKie") == 0 ||
                stricmp(header_field.c_str(), "Cookie") == 0) {
                HttpCookie cookie;
                if (cookie.parse(header_value)) {
                    parsed->cookies.emplace_back(cookie);
                    header_field.clear();
                    header_value.clear();
                    return;
                }
            }
            parsed->headers[header_field] = header_value;
            header_field.clear();
            header_value.clear();
        }
    }

    virtual int GetSendData(char** data, size_t* len) {
        if (!submited) {
            *data = NULL;
            *len = 0;
            return 0;
        }
        sendbuf = submited->Dump(true, true);
        submited = NULL;
        *data = (char*)sendbuf.data();
        *len = sendbuf.size();
        return sendbuf.size();
    }

    virtual int FeedRecvData(const char* data, size_t len) {
        int n = (int)http_parser_execute(&parser, &cbs, data, len);
        if (parser.pause_at_header_end) {
            // The C parser stopped at the real header boundary and returned
            // the exact header length. Latch it for ConsumeHeaderPause();
            // clear the arm so a later feed resumes the body normally.
            parser.pause_at_header_end = 0;
            header_pause_len = (size_t)n;
            header_pause_taken = true;
        }
        return n;
    }

    virtual int  GetState() {
        return (int)state;
    }

    virtual bool WantRecv() {
        return state != HP_MESSAGE_COMPLETE;
    }

    virtual bool WantSend() {
        return state == HP_MESSAGE_COMPLETE;
    }

    virtual bool IsComplete() {
        return state == HP_MESSAGE_COMPLETE;
    }

    virtual bool IsEof() {
        FeedRecvData(NULL, 0);
        return IsComplete();
    }

    virtual int GetError() {
        return parser.http_errno;
    }

    virtual const char* StrError(int error) {
        return http_errno_description((enum http_errno)error);
    }

    // client
    // SubmitRequest -> while(GetSendData) {send} -> InitResponse -> do {recv -> FeedRecvData} while(WantRecv)
    virtual int SubmitRequest(HttpRequest* req) {
        submited = req;
        if (req) {
            if (req->method == HTTP_HEAD) {
                flags |= F_SKIPBODY;
            } else {
                flags &= ~F_SKIPBODY;
            }
        }
        return 0;
    }

    virtual int InitResponse(HttpResponse* res) {
        res->Reset();
        parsed = res;
        http_parser_init(&parser, HTTP_RESPONSE);
        state = HP_START_REQ_OR_RES;
        url.clear();
        header_field.clear();
        header_value.clear();
        return 0;
    }

    // server
    // InitRequest -> do {recv -> FeedRecvData} while(WantRecv) -> SubmitResponse -> while(GetSendData) {send}
    virtual int InitRequest(HttpRequest* req) {
        req->Reset();
        parsed = req;
        http_parser_init(&parser, HTTP_REQUEST);
        state = HP_START_REQ_OR_RES;
        url.clear();
        header_field.clear();
        header_value.clear();
        return 0;
    }

    virtual int SubmitResponse(HttpResponse* res) {
        submited = res;
        return 0;
    }

    // HttpMessage::http_cb
    int invokeHttpCb(const char* data = NULL, size_t size = 0) {
        if (parsed->http_cb == NULL) return -1;
        parsed->http_cb(parsed, state, data, size);
        return 0;
    }
};

#endif // HV_HTTP1_PARSER_H_
