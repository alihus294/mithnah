#include "remote/server/http_head.h"

#include <QList>

namespace mithnah::remote {

namespace {

// S9. `connect-src 'self'` covers ws:// to the same host and port only in CSP level 3; older phone browsers (iOS Safari is the suspect,
// not verified on a device) may block the socket with it alone. So the socket's own address is named too: `wsSource` is
// " ws://<host:port>" with a Host value that passed the allow-list, or empty. Never a bare ws: scheme, no inline script.
QByteArray securityHeaders(const QByteArray& wsSource) {
    return "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; "
           "connect-src 'self'" + wsSource + "; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
           "X-Content-Type-Options: nosniff\r\n"
           "Referrer-Policy: no-referrer\r\n"
           "Cache-Control: no-store\r\n"
           "Connection: close\r\n";
}

const char* reasonOf(int status) {
    switch (status) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 421: return "Misdirected Request";
        case 431: return "Request Header Fields Too Large";
        default: return "Error";
    }
}

QByteArray response(int status, const QByteArray& contentType, const QByteArray& body, bool headOnly, const QByteArray& extraHeaders,
                    const QByteArray& wsSource) {
    QByteArray r = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonOf(status) + "\r\n";
    r += "Content-Type: " + contentType + "\r\n";
    r += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    r += securityHeaders(wsSource);
    r += extraHeaders + "\r\n";
    if (!headOnly) r += body;
    return r;
}

/// Headers that must not be repeated: two values would let two readers of the request disagree.
bool mustBeSingle(const QByteArray& name) {
    return name == "host" || name == "origin" || name == "content-length" || name == "transfer-encoding" || name == "upgrade" ||
           name == "sec-websocket-key" || name == "sec-websocket-version";
}

bool isTokenChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c != '\0' && QByteArray("!#$%&'*+-.^_`|~").contains(c));
}

bool isToken(const QByteArray& s) {
    for (const char c : s) {
        if (!isTokenChar(c)) return false;
    }
    return !s.isEmpty();
}

bool listHasToken(const QByteArray& value, const QByteArray& token) {
    const QList<QByteArray> parts = value.toLower().split(',');
    for (const QByteArray& p : parts) {
        if (p.trimmed() == token) return true;
    }
    return false;
}

}  // namespace

QByteArray errorResponse(int status, bool headOnly, const QByteArray& extraHeaders) {
    return response(status, "text/plain; charset=utf-8", QByteArray::number(status) + ' ' + reasonOf(status) + '\n', headOnly, extraHeaders, QByteArray());
}

std::optional<HttpHead> parseHttpHead(const QByteArray& raw, int maxHeaderLines) {
    const QList<QByteArray> lines = raw.split('\n');
    if (lines.size() - 1 > maxHeaderLines) return std::nullopt;
    HttpHead h;
    for (int i = 0; i < lines.size(); ++i) {
        QByteArray line = lines.at(i);
        if (i + 1 < lines.size()) {
            if (!line.endsWith('\r')) return std::nullopt;  // a bare LF
            line.chop(1);
        }
        for (const char c : line) {
            if ((static_cast<unsigned char>(c) < 0x20 && c != '\t') || c == 0x7F) return std::nullopt;
        }
        if (i == 0) {
            const QList<QByteArray> parts = line.split(' ');
            if (parts.size() != 3) return std::nullopt;
            h.method = parts.at(0);
            h.target = parts.at(1);
            h.version = parts.at(2);
            if (!isToken(h.method) || !h.target.startsWith('/')) return std::nullopt;
            if (h.version != "HTTP/1.1" && h.version != "HTTP/1.0") return std::nullopt;
            continue;
        }
        const int colon = line.indexOf(':');
        if (colon <= 0) return std::nullopt;
        const QByteArray name = line.left(colon).toLower();
        if (!isToken(name)) return std::nullopt;  // also refuses a folded line and a blank before the colon
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (h.headers.contains(name)) {
            if (mustBeSingle(name)) return std::nullopt;
            h.headers[name] += ',' + value;
        } else {
            h.headers.insert(name, value);
        }
    }
    return h;
}

HttpDecision routeRequest(const HttpHead& head, const QSet<QByteArray>& allowedHosts, const WebAssets& assets, bool trailingBytes) {
    const bool headOnly = head.method == "HEAD";
    const auto refuse = [&](int status, const QByteArray& extra = QByteArray()) {
        HttpDecision d;
        d.status = status;
        d.response = errorResponse(status, headOnly, extra);
        return d;
    };
    // S8 before any routing: Host (DNS rebinding), then for an upgrade Origin (cross-site WebSocket hijacking).
    if (!head.headers.contains("host")) return refuse(400);
    const QByteArray host = head.headers.value("host").toLower();
    if (!allowedHosts.contains(host)) return refuse(421);
    const bool wantsUpgrade = head.headers.contains("upgrade");
    if (wantsUpgrade && head.headers.value("origin").toLower() != "http://" + host) return refuse(403);

    if (head.target.contains('?') || head.target.contains('#')) return refuse(400);  // T2: nothing secret can ever sit in a query
    if (head.headers.contains("transfer-encoding")) return refuse(400);
    if (head.headers.contains("content-length") && head.headers.value("content-length") != "0") return refuse(413);

    if (wantsUpgrade) {
        const QByteArray key = head.headers.value("sec-websocket-key");
        const auto decoded = QByteArray::fromBase64Encoding(key, QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
        if (head.method != "GET" || head.version != "HTTP/1.1" || head.headers.value("upgrade").toLower() != "websocket" ||
            !listHasToken(head.headers.value("connection"), "upgrade") || trailingBytes) {
            return refuse(400);
        }
        if (head.target != "/ws") return refuse(404);
        if (head.headers.value("sec-websocket-version") != "13" || !decoded || (*decoded).size() != 16) {
            return refuse(400, "Sec-WebSocket-Version: 13\r\n");
        }
        HttpDecision d;
        d.upgrade = true;
        return d;
    }
    if (head.method != "GET" && !headOnly) return refuse(405, "Allow: GET, HEAD\r\n");
    const WebAsset* asset = assets.find(head.target);
    if (asset == nullptr) return refuse(404);
    HttpDecision d;
    d.status = 200;
    d.response = response(200, asset->contentType, asset->body, headOnly, QByteArray(), " ws://" + host);
    return d;
}

}  // namespace mithnah::remote
