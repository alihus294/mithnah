// The one network seam of the app (DIRECTOR-VERDICT "Offline policy": no requests except the optional update check). Deliberately
// thin: one GET with an optional "Range: bytes=N-" header, streamed to a sink. All resume/verify logic lives above it
// (resumable_download.h) so it is tested on every platform; the Windows implementation (wininet_http_client.h) only moves bytes.
// Synchronous: call it on the update worker thread, never on the UI thread.
#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <optional>

#include "common/result.h"

namespace mithnah::update {

struct HttpGet {
    QString url;
    std::optional<qint64> rangeStart;  ///< sends "Range: bytes=<n>-" when set
};

struct HttpResponseHead {
    int status = 0;
    std::optional<qint64> contentLength;
    QByteArray contentRange;  ///< raw Content-Range header value, empty when absent
};

class HttpSink {
public:
    virtual ~HttpSink() = default;
    /// Called once before any body bytes; return false to abort (the client then returns errors::kCancelled).
    virtual bool onHead(const HttpResponseHead& head) = 0;
    /// Body bytes; return false to abort.
    virtual bool onData(const char* data, size_t size) = 0;
};

class HttpClient {
public:
    virtual ~HttpClient() = default;
    /// Ok when the whole body was delivered (any status). errors::kTransport when the connection failed or ended early (body shorter
    /// than Content-Length), errors::kCancelled when the sink aborted.
    virtual common::Result<void> get(const HttpGet& request, HttpSink& sink) = 0;
};

}  // namespace mithnah::update
