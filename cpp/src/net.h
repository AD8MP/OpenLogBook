// HTTP(S) through WinHTTP and a plain TCP client through Winsock.
#pragma once
#include "util.h"

struct HttpResult {
    int status = 0;          // 0 = network failure
    Str body;
    Str error;
    bool ok() const { return status >= 200 && status < 300; }
};
// url: http:// or https://. body empty + method GET for downloads.
HttpResult http_request(const Str& method, const Str& url, const Str& body = "",
                        const StrVec& headers = {}, int timeout_ms = 30000);
inline HttpResult http_get(const Str& url, int timeout_ms = 30000) { return http_request("GET", url, "", {}, timeout_ms); }
HttpResult http_post_form(const Str& url, const std::vector<std::pair<Str, Str>>& fields, int timeout_ms = 30000);
// Download to a file; progress(bytes_done, bytes_total_or_0). Returns "" on success or an error message.
Str http_download(const Str& url, const Str& path, std::function<void(int64_t, int64_t)> progress = nullptr,
                  int timeout_ms = 60000);
Str user_agent();

class TcpClient {
public:
    TcpClient() {}
    ~TcpClient() { close(); }
    bool connect(const Str& host, int port, int timeout_ms, Str* err = nullptr);
    bool send_all(const Str& data);
    int recv_some(char* buf, int n, int timeout_ms);   // >0 bytes, 0 closed, -1 error/timeout
    void close();
    bool is_open() const { return sock_ != ~(uintptr_t)0; }
private:
    uintptr_t sock_ = ~(uintptr_t)0;
};
