#include "remote/server/protocol.h"

#include "errors/catalogue.h"
#include "remote/server/schema_validator.h"
#include "remote/server/strict_json.h"

namespace mithnah::remote {

namespace {

struct CodeRow {
    ErrorCode code;
    const char* name;
    const char* ar;
};

// Same order as the enum (checked by the unit test against $defs/ErrorCode).
constexpr CodeRow kCodes[] = {
    {ErrorCode::BadJson, "bad_json", "تعذّر فهم الطلب. أغلق الصفحة ثم افتحها من جديد."},
    {ErrorCode::BadEnvelope, "bad_envelope", "تعذّر فهم الطلب. أغلق الصفحة ثم افتحها من جديد."},
    {ErrorCode::UnsupportedVersion, "unsupported_version", "صفحة الجوال قديمة. أغلقها ثم افتحها من جديد."},
    {ErrorCode::UnknownType, "unknown_type", "هذا الطلب غير معروف. أغلق الصفحة ثم افتحها من جديد."},
    {ErrorCode::InvalidPayload, "invalid_payload", "القيمة المدخلة غير مقبولة. راجعها ثم حاول مرة أخرى."},
    {ErrorCode::TooLarge, "too_large", "الطلب أكبر من المسموح."},
    {ErrorCode::AuthRequired, "auth_required", "يلزم إقران الجوال بالشاشة أولاً."},
    {ErrorCode::AuthFailed, "auth_failed", "لم يُقبل الإقران. افتح شاشة الإقران في المسجد وحاول مرة أخرى."},
    {ErrorCode::PairExpired, "pair_expired", "انتهت صلاحية الصورة أو الرمز. امسح الصورة الظاهرة الآن على الشاشة أو اكتب الرمز الجديد."},
    {ErrorCode::PairCodeLocked, "pair_code_locked", "كثرت المحاولات الخاطئة. أدخل الرمز الجديد الظاهر على الشاشة."},
    {ErrorCode::TokenRevoked, "token_revoked", "أُلغي إقران هذا الجوال من شاشة المسجد."},
    {ErrorCode::AlreadyAuthenticated, "already_authenticated", "هذا الجوال مقترن بالفعل."},
    {ErrorCode::WallOnly, "wall_only", "هذا الإجراء متاح من شاشة المسجد فقط."},
    {ErrorCode::RateLimited, "rate_limited", "طلبات كثيرة متتابعة. انتظر قليلاً ثم حاول مرة أخرى."},
    {ErrorCode::NotFound, "not_found", "العنصر المطلوب غير موجود."},
    {ErrorCode::NoDeck, "no_deck", "لا يوجد عرض مفتوح على الشاشة الآن."},
    {ErrorCode::TrackerClosed, "tracker_closed", "متابعة الصلاة مغلقة على الشاشة الآن."},
    {ErrorCode::Conflict, "conflict", "تغيّر العرض قبل وصول طلبك. راجع الحالة الجديدة ثم حاول مرة أخرى."},
    {ErrorCode::ConfirmRequired, "confirm_required", "الموقع الجديد بعيد عن الموقع الحالي. أكّد التغيير إن كان صحيحاً."},
    {ErrorCode::Busy, "busy", "الشاشة مشغولة الآن. حاول مرة أخرى بعد قليل."},
    {ErrorCode::TimeTooEarly, "time_too_early", "وقت الجوال غير صحيح. اضبط ساعة الجوال أولاً."},
    {ErrorCode::ServerFull, "server_full", "عدد الجوالات المتصلة بلغ الحد. حاول مرة أخرى بعد قليل."},
    {ErrorCode::Internal, "internal", "حدث خلل في شاشة المسجد. حاول مرة أخرى، وإن تكرّر فاتصل بالدعم."},
};
static_assert(sizeof(kCodes) / sizeof(kCodes[0]) == static_cast<std::size_t>(kErrorCodeCount), "one row per ErrorCode");

bool isMessageId(const QJsonValue& v) { return v.isString() && !SchemaValidator::builtIn().check(QStringLiteral("MsgId"), v); }

}  // namespace

const char* reasonName(ErrorReason reason) {
    switch (reason) {
        case ErrorReason::None: return nullptr;
        case ErrorReason::HijriMonthEdge: return "hijri_month_edge";
        case ErrorReason::Restarting: return "restarting";
        case ErrorReason::PairingClosed: return "pairing_closed";
        case ErrorReason::WrongCode: return "wrong_code";
    }
    return nullptr;
}

QString messageAr(ErrorReason reason) {
    switch (reason) {
        case ErrorReason::None: return QString();
        case ErrorReason::HijriMonthEdge:
            return QStringLiteral("التصحيح الحالي نقل التاريخ إلى الشهر المجاور، فلا يُغيَّر من الجوال اليوم. غيّره من إعدادات الشاشة.");
        case ErrorReason::Restarting: return errors::describe(std::string("update.restarting")).title;
        // The two texts are in remote/protocol/vectors.json (pairingMessages); a server test holds them equal.
        case ErrorReason::PairingClosed: return QStringLiteral("شاشة الإقران مغلقة. على الشاشة اضغط «القائمة» ثم «إقران الجوال»، ثم امسح الصورة أو اكتب الرمز الجديد.");
        case ErrorReason::WrongCode: return QStringLiteral("الرمز غير صحيح. اكتب الرمز الظاهر الآن على الشاشة؛ فرمز جديد يظهر كل دقيقتين.");
    }
    return QString();
}

const char* codeName(ErrorCode code) { return kCodes[static_cast<int>(code)].name; }
QString messageAr(ErrorCode code) { return QString::fromUtf8(kCodes[static_cast<int>(code)].ar); }

ClientFrame parseClientFrame(const QString& text) {
    ClientFrame f;
    const StrictJson json = parseStrictJson(text, kMaxClientDepth);
    if (!json.ok) {
        f.refused = ErrorCode::BadJson;
        return f;
    }
    const QJsonObject o = json.value.toObject();
    if (isMessageId(o.value(QStringLiteral("id")))) f.id = o.value(QStringLiteral("id")).toString();
    const QJsonValue v = o.value(QStringLiteral("v"));
    const QJsonValue type = o.value(QStringLiteral("type"));
    const QJsonValue payload = o.value(QStringLiteral("payload"));
    // Exactly the four members (a fifth one, such as `token`, makes the count differ), each of the right JSON type.
    if (!json.value.isObject() || json.tooDeep || o.size() != 4 || !v.isDouble() || !type.isString() || f.id.isEmpty() || !payload.isObject()) {
        f.refused = ErrorCode::BadEnvelope;
        return f;
    }
    if (SchemaValidator::builtIn().check(QStringLiteral("ProtocolVersion"), v)) {
        f.refused = ErrorCode::UnsupportedVersion;
        return f;
    }
    f.type = type.toString();
    f.payload = payload.toObject();
    return f;
}

const QStringList& wallOnlyTypes() {
    static const QStringList kTypes = {
        QStringLiteral("pin.set"), QStringLiteral("pin.change"), QStringLiteral("pin.clear"), QStringLiteral("pin.verify"),
        QStringLiteral("config.import"), QStringLiteral("config.export"), QStringLiteral("app.quit"), QStringLiteral("kiosk.unlock"),
        QStringLiteral("update.check"), QStringLiteral("update.install"), QStringLiteral("pairing.open"), QStringLiteral("device.list"),
        QStringLiteral("device.revoke"), QStringLiteral("config.set"), QStringLiteral("pin.reset"), QStringLiteral("diagnostics.export")};
    return kTypes;
}

TypeClass classifyType(const QString& type) {
    static const QStringList kClientTypes = SchemaValidator::builtIn().enumStrings(QStringLiteral("ClientType"));
    if (type == QLatin1String("auth.pair") || type == QLatin1String("auth.resume")) return TypeClass::Auth;
    if (kClientTypes.contains(type)) return TypeClass::Command;
    return wallOnlyTypes().contains(type) ? TypeClass::WallOnly : TypeClass::Unknown;
}

std::optional<QString> checkClientPayload(const QString& type, const QJsonObject& payload) {
    const std::optional<Violation> v = SchemaValidator::builtIn().check(QStringLiteral("ClientPayload.") + type, payload);
    if (!v) return std::nullopt;
    return v->path;
}

std::optional<ErrorCode> checkClientMessage(const QByteArray& utf8) {
    if (!parseStrictJsonUtf8(utf8, kMaxClientDepth).ok) return ErrorCode::BadJson;
    const ClientFrame f = parseClientFrame(QString::fromUtf8(utf8));
    if (f.refused) return f.refused;
    switch (classifyType(f.type)) {
        case TypeClass::WallOnly: return ErrorCode::WallOnly;
        case TypeClass::Unknown: return ErrorCode::UnknownType;
        case TypeClass::Auth:
        case TypeClass::Command: break;
    }
    if (checkClientPayload(f.type, f.payload)) return ErrorCode::InvalidPayload;
    return std::nullopt;
}

std::optional<QString> checkServerMessage(const QByteArray& utf8) {
    const StrictJson json = parseStrictJsonUtf8(utf8, 16);
    if (!json.ok || json.tooDeep) return QString::fromLatin1(json.ok ? "too deep" : json.error);
    const std::optional<Violation> v = SchemaValidator::builtIn().check(QStringLiteral("ServerMessage"), json.value);
    if (!v) return std::nullopt;
    return v->path.isEmpty() ? QStringLiteral("(message)") : v->path;
}

}  // namespace mithnah::remote
