#include "update/wininet_http_client.h"

#ifdef _WIN32

#include <QString>

#include <windows.h>
#include <wininet.h>

#include <string>

#include "update/update_errors.h"

namespace mithnah::update {
namespace {

class Handle {
public:
    explicit Handle(HINTERNET h = nullptr) : h_(h) {}
    ~Handle() {
        if (h_) InternetCloseHandle(h_);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HINTERNET get() const { return h_; }

private:
    HINTERNET h_;
};

common::Error transport(const char* what) {
    return common::Error{errors::kTransport, std::string(what) + " failed, GetLastError=" + std::to_string(GetLastError())};
}

}  // namespace

WinInetHttpClient::WinInetHttpClient(bool direct, unsigned timeoutMs) : direct_(direct), timeoutMs_(timeoutMs) {}

common::Result<void> WinInetHttpClient::get(const HttpGet& request, HttpSink& sink) {
    Handle session(InternetOpenW(L"Mithnah-Updater", direct_ ? INTERNET_OPEN_TYPE_DIRECT : INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0));
    if (!session.get()) return transport("InternetOpenW");
    DWORD timeout = timeoutMs_;
    InternetSetOptionW(session.get(), INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
    InternetSetOptionW(session.get(), INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    InternetSetOptionW(session.get(), INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));

    std::wstring headers;
    if (request.rangeStart) headers = L"Range: bytes=" + std::to_wstring(*request.rangeStart) + L"-\r\n";
    const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE | INTERNET_FLAG_NO_COOKIES |
                        INTERNET_FLAG_NO_UI | INTERNET_FLAG_NO_AUTH;
    const std::wstring url = request.url.toStdWString();
    Handle conn(InternetOpenUrlW(session.get(), url.c_str(), headers.empty() ? nullptr : headers.c_str(),
                                 headers.empty() ? 0 : static_cast<DWORD>(-1L), flags, 0));
    if (!conn.get()) return transport("InternetOpenUrlW");

    HttpResponseHead head;
    DWORD status = 0;
    DWORD len = sizeof(status);
    if (!HttpQueryInfoW(conn.get(), HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &len, nullptr)) {
        return transport("HttpQueryInfoW(status)");
    }
    head.status = static_cast<int>(status);
    wchar_t buf[256];
    len = sizeof(buf);
    if (HttpQueryInfoW(conn.get(), HTTP_QUERY_CONTENT_LENGTH, buf, &len, nullptr)) {
        bool ok = false;
        const qint64 n = QString::fromWCharArray(buf, static_cast<int>(len / sizeof(wchar_t))).toLongLong(&ok);
        if (ok && n >= 0) head.contentLength = n;
    }
    len = sizeof(buf);
    if (HttpQueryInfoW(conn.get(), HTTP_QUERY_CONTENT_RANGE, buf, &len, nullptr)) {
        head.contentRange = QString::fromWCharArray(buf, static_cast<int>(len / sizeof(wchar_t))).toLatin1();
    }
    if (!sink.onHead(head)) return common::Error{errors::kCancelled, "sink stopped after head"};

    char data[16 * 1024];  // InternetReadFile waits for a full buffer: smaller = quicker cancel and less lost when the line is cut
    qint64 received = 0;
    for (;;) {
        DWORD got = 0;
        const BOOL readOk = InternetReadFile(conn.get(), data, sizeof(data), &got);
        const common::Error readError = readOk ? common::Error{} : transport("InternetReadFile");
        if (got == 0) {
            if (!readOk) return readError;
            break;
        }
        received += got;
        if (!sink.onData(data, got)) return common::Error{errors::kCancelled, "sink stopped"};
        if (!readOk) return readError;  // the bytes that did arrive are kept for the resume
    }
    if (head.contentLength && received < *head.contentLength) return common::Error{errors::kTransport, "body shorter than Content-Length"};
    return {};
}

}  // namespace mithnah::update

#endif
