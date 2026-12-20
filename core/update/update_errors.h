// Stable error codes of core/update (common::Error::code). Every verification failure is a denial (fail closed, CONVENTIONS
// section 3): a package or feed that produced any of these is never staged or applied.
#pragma once

namespace mithnah::update::errors {

// Package (.mup) and manifest
constexpr const char* kOpenFailed = "update.open_failed";            // file missing / unreadable
constexpr const char* kNotAPackage = "update.not_a_package";         // not a readable zip, or zip features we refuse
constexpr const char* kTooLarge = "update.too_large";                // a size limit in limits.h was exceeded
constexpr const char* kUnsigned = "update.unsigned";                 // no signature entry (CI builds unsigned packages, ruling 14)
constexpr const char* kNoTrustedKey = "update.no_trusted_key";       // this build trusts no key at all
constexpr const char* kBadSignature = "update.bad_signature";        // signature does not verify with any trusted key
constexpr const char* kBadManifest = "update.bad_manifest";          // manifest is not the format-1 JSON we expect
constexpr const char* kBadPath = "update.bad_path";                  // a manifest path or zip entry name is unsafe (path_rules.h)
constexpr const char* kWrongProduct = "update.wrong_product";        // product is not "mithnah"
constexpr const char* kNotNewer = "update.not_newer";                // version <= installed version (downgrade or same)
constexpr const char* kBadVersion = "update.bad_version";            // version was marked bad by the launcher after a rollback
constexpr const char* kWrongBase = "update.wrong_base";              // delta for another base version, or installed base files differ
constexpr const char* kPackageMismatch = "update.package_mismatch";  // zip entries are not exactly the manifest's payload files
constexpr const char* kHashMismatch = "update.hash_mismatch";        // payload size or SHA-512 differs from the manifest
constexpr const char* kIo = "update.io";                             // writing to staging failed
constexpr const char* kCancelled = "update.cancelled";
constexpr const char* kNotConfirmed = "update.not_confirmed";        // a good package, but not the version the person said yes to (ruling 618)

// Feed (latest.json) and download
constexpr const char* kBadFeed = "update.bad_feed";                  // latest.json malformed
constexpr const char* kNoPackage = "update.no_package";              // feed offers nothing newer / usable for this install
constexpr const char* kUrlRefused = "update.url_refused";            // not https (plain http only to loopback when a test allows it)
constexpr const char* kHttpStatus = "update.http_status";            // unexpected HTTP status
constexpr const char* kTransport = "update.transport";               // connection failed or was cut (retryable)
constexpr const char* kDownloadMismatch = "update.download_mismatch";  // downloaded size/SHA-512 differs from the signed feed

}  // namespace mithnah::update::errors
