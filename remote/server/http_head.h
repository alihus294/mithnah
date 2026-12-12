// The HTTP side of the one port (README section 1, S8, S9): a strict request-head parser and the routing decision. Pure functions: no
// socket, no file. Only GET/HEAD of fixed embedded resources and the WebSocket upgrade of /ws exist.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QSet>

#include <optional>

#include "remote/server/web_assets.h"

namespace mithnah::remote {

struct HttpHead {
    QByteArray method;
    QByteArray target;
    QByteArray version;
    QHash<QByteArray, QByteArray> headers;  ///< lower-case names; repeated list headers are joined with ','
};

/// `raw`: the head without its final CRLF CRLF. nullopt: malformed (bare LF, NUL or other control character, folded line, blank before
/// the colon, a repeated Host/Origin/..., too many lines, not HTTP/1.x, a target that is not a plain absolute path).
std::optional<HttpHead> parseHttpHead(const QByteArray& raw, int maxHeaderLines);

struct HttpDecision {
    bool upgrade = false;        ///< hand the connection to the WebSocket handshake; nothing else is set
    QByteArray response;         ///< the complete response bytes otherwise
    int status = 0;
};

/// `allowedHosts`: the exact Host values accepted ("192.168.1.20:3100", "127.0.0.1:3100", "localhost:3100").
/// `trailingBytes`: something followed the head in the same read. Harmless on a plain request; on an upgrade it is refused, because a
/// client may not send frames before the 101.
HttpDecision routeRequest(const HttpHead& head, const QSet<QByteArray>& allowedHosts, const WebAssets& assets, bool trailingBytes);

/// The page and its files (200) carry `connect-src 'self' ws://<the validated Host>`; errors, which run nothing, `connect-src 'self'`.
/// A complete error response (also used for a head that could not be parsed or is too large).
QByteArray errorResponse(int status, bool headOnly = false, const QByteArray& extraHeaders = QByteArray());

}  // namespace mithnah::remote
