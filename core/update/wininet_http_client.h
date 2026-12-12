// HttpClient over Windows' own WinINet (DIRECTOR-VERDICT: "fetched with Windows' own WinINet so we ship no TLS library"). TLS,
// certificate validation, proxies and the https->http redirect refusal are WinINet's defaults (no INTERNET_FLAG_IGNORE_* flag is
// ever set). On Windows 7 without TLS 1.2 the request fails with kTransport and USB stays the way to update.
// Windows only; UNVERIFIED until Windows CI (tests/unit/update/test_update_download.cpp runs it against the local test server).
#pragma once

#ifdef _WIN32

#include "update/http_client.h"

namespace mithnah::update {

class WinInetHttpClient final : public HttpClient {
public:
    /// direct = true bypasses the system proxy (used for the loopback test server); production uses the preconfigured settings.
    explicit WinInetHttpClient(bool direct = false, unsigned timeoutMs = 30000);
    common::Result<void> get(const HttpGet& request, HttpSink& sink) override;

private:
    bool direct_;
    unsigned timeoutMs_;
};

}  // namespace mithnah::update

#endif
