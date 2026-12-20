// Protocol v1 envelope, type lists, error codes and close codes (remote/protocol/README.md sections 2-6). Pure functions over text and
// JSON: no sockets, no state. The order of the checks is the caller's (README 3.3); each check here reports one step of it.
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

namespace mithnah::remote {

inline constexpr int kProtocolVersion = 1;
/// README 7.1: the deepest schema-valid phone message has 3 levels; deeper than 4 is bad_envelope.
inline constexpr int kMaxClientDepth = 4;

/// README section 6, same order. codeName() is the wire name.
enum class ErrorCode {
    BadJson, BadEnvelope, UnsupportedVersion, UnknownType, InvalidPayload, TooLarge, AuthRequired, AuthFailed, PairExpired,
    PairCodeLocked, TokenRevoked, AlreadyAuthenticated, WallOnly, RateLimited, NotFound, NoDeck, TrackerClosed, Conflict,
    ConfirmRequired, Busy, TimeTooEarly, ServerFull, Internal,
};
inline constexpr int kErrorCodeCount = static_cast<int>(ErrorCode::Internal) + 1;
const char* codeName(ErrorCode code);
/// The friendly Arabic text of error.messageAr (no digits, no technical words).
QString messageAr(ErrorCode code);
/// Why a refusal happened, when the code alone would mislead (error.reason, ruling 134). Each has one fixed catalogue text that replaces the
/// code's messageAr; nothing of the wall's state goes into it.
enum class ErrorReason {
    None,
    HijriMonthEdge,   ///< hijri.correction.set: the active correction moved the shown day into the neighbouring month (ruling 117)
    Restarting,       ///< busy: an update is armed or the app is exiting (ruling 142); messageAr is catalogue entry update.restarting
    PairingClosed,    ///< pair_expired: the pairing screen is closed, so there is no code or picture to scan (UX-C3); the text says how to open it
    WrongCode,        ///< auth_failed: a pair code was typed and did not match: mistyped, or rotated meanwhile (UX-C4); the text says the code changes
};
/// The wire name of error.reason; null for None.
const char* reasonName(ErrorReason reason);
QString messageAr(ErrorReason reason);

/// WebSocket close codes (README 3.3).
namespace close_code {
inline constexpr int kShutdown = 1001;
inline constexpr int kBinaryFrame = 1003;
inline constexpr int kBadMessage = 4400;
inline constexpr int kAuth = 4401;
inline constexpr int kRevoked = 4403;
inline constexpr int kReplaced = 4409;
inline constexpr int kRateAbuse = 4429;
inline constexpr int kServerFull = 4503;
}  // namespace close_code

struct ClientFrame {
    /// Set: the frame was refused at the JSON or envelope step (BadJson, BadEnvelope, UnsupportedVersion).
    std::optional<ErrorCode> refused;
    QString type;
    /// The message id when it could be read and is well-formed (also for a refused envelope, so the error can carry `re`).
    QString id;
    QJsonObject payload;
};
/// Steps "strict JSON" and "envelope". The payload is not checked against the schema yet, and any type name passes.
ClientFrame parseClientFrame(const QString& text);

enum class TypeClass { Auth, Command, WallOnly, Unknown };
TypeClass classifyType(const QString& type);
/// The reserved wall-only names (README section 5).
const QStringList& wallOnlyTypes();

/// Step "payload against the schema" for a type of $defs/ClientType: nullopt = valid, else the `field` to report (may be empty).
std::optional<QString> checkClientPayload(const QString& type, const QJsonObject& payload);

/// A whole phone frame, every step in one go: nullopt = valid (tests, tools).
std::optional<ErrorCode> checkClientMessage(const QByteArray& utf8);
/// A whole server frame against $defs/ServerMessage plus the strict JSON rules; nullopt = valid, else where it breaks.
std::optional<QString> checkServerMessage(const QByteArray& utf8);

}  // namespace mithnah::remote
