// Resumable download of one file whose size and SHA-512 come from the signed feed (feed.h). Portable logic over HttpClient:
//   - bytes go to `partPath`; an existing part file is resumed with "Range: bytes=<size>-" (also across app restarts);
//   - 206 is accepted only when Content-Range starts at our offset and its total equals the expected size, otherwise the part is
//     discarded and the next attempt starts from zero; 200 means the server ignored Range: the part is truncated and rewritten;
//     416 or a body that would exceed the expected size: the part is discarded; any other status: errors::kHttpStatus (no retry);
//   - a cut connection keeps the part and retries (up to maxAttempts requests per call); still incomplete afterwards: kTransport,
//     the part stays for the next call;
//   - complete: size and SHA-512 must equal the feed; a mismatch discards the part and retries once from zero, then
//     errors::kDownloadMismatch. Only a verified file is renamed to `finalPath`;
//   - a file already at `finalPath` with the size and SHA-512 of the feed is the download: no request (stats.requests is 0). Any other file
//     there is worth nothing and is replaced.
#pragma once

#include <QByteArray>
#include <QString>

#include <atomic>
#include <functional>

#include "common/result.h"
#include "update/http_client.h"

namespace mithnah::update {

struct DownloadTarget {
    QString url;
    qint64 size = 0;
    QByteArray sha512;  ///< raw 64 bytes
    QString partPath;
    QString finalPath;
};

struct DownloadOptions {
    int maxAttempts = 4;
    bool allowLoopbackHttp = false;  ///< tests only (feed.h checkUrl)
    const std::atomic<bool>* cancel = nullptr;
    std::function<void(qint64 done, qint64 total)> progress;
};

struct DownloadStats {
    int requests = 0;        ///< HTTP requests made in this call
    int resumedRequests = 0; ///< of which carried a Range header
    int restartsFromZero = 0;
};

common::Result<DownloadStats> downloadResumable(HttpClient& client, const DownloadTarget& target, const DownloadOptions& options);

/// Small whole-body GET (latest.json and its signature): status must be 200 and the body at most maxBytes.
common::Result<QByteArray> fetchSmall(HttpClient& client, const QString& url, qint64 maxBytes, bool allowLoopbackHttp);

}  // namespace mithnah::update
