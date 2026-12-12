// The phone page's files (remote/web), compiled into the binary. The map is built once from the resource directory; a request target is
// only ever looked up in it as a whole string, never turned into a path.
#pragma once

#include <QByteArray>
#include <QHash>

namespace mithnah::remote {

struct WebAsset {
    QByteArray contentType;
    QByteArray body;
};

/// Registers the embedded files (page and schema) of this static library; called by everything that reads one.
void ensureRemoteResources();

class WebAssets {
public:
    /// "/" is index.html; every file is also served as "/<name>".
    static WebAssets embedded();

    const WebAsset* find(const QByteArray& target) const {
        const auto it = files_.constFind(target);
        return it == files_.constEnd() ? nullptr : &it.value();
    }
    QList<QByteArray> targets() const { return files_.keys(); }

private:
    QHash<QByteArray, WebAsset> files_;
};

}  // namespace mithnah::remote
