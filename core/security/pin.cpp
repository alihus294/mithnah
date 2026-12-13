#include "security/pin.h"

#include "security/pbkdf2.h"

namespace mithnah::security {

bool isValidPinFormat(const QString& pin) {
    if (pin.size() < kPinMinDigits || pin.size() > kPinMaxDigits) return false;
    for (const QChar c : pin) {
        if (c.unicode() < u'0' || c.unicode() > u'9') return false;
    }
    return true;
}

bool isWellFormed(const PinHash& stored) {
    return stored.iterations >= kPinMinIterations && stored.iterations <= kPinMaxIterations &&
           stored.salt.size() == kPinSaltBytes && stored.hash.size() == kPinHashBytes;
}

common::Result<PinHash> makePinHash(const QString& pin, RandomSource& random, int iterations) {
    if (!isValidPinFormat(pin)) return common::Error{kErrPinFormat, "PIN must be 4-8 ASCII digits"};
    if (iterations < kPinMinIterations || iterations > kPinMaxIterations) {
        return common::Error{kErrInternal, "PIN iteration count out of bounds"};
    }
    return makePinHash(pin, random.bytes(kPinSaltBytes), iterations);
}

common::Result<PinHash> makePinHash(const QString& pin, const QByteArray& salt, int iterations) {
    if (!isValidPinFormat(pin)) return common::Error{kErrPinFormat, "PIN must be 4-8 ASCII digits"};
    if (iterations < kPinMinIterations || iterations > kPinMaxIterations) {
        return common::Error{kErrInternal, "PIN iteration count out of bounds"};
    }
    if (salt.size() != kPinSaltBytes) return common::Error{kErrInternal, "random source returned too few bytes"};
    PinHash h;
    h.iterations = iterations;
    h.salt = salt;
    h.hash = pbkdf2HmacSha256(pin.toUtf8(), h.salt, iterations, kPinHashBytes);
    return h;
}

bool pinMatches(const QString& pin, const PinHash& stored) {
    if (!isValidPinFormat(pin) || !isWellFormed(stored)) return false;
    return constantTimeEquals(pbkdf2HmacSha256(pin.toUtf8(), stored.salt, stored.iterations, kPinHashBytes), stored.hash);
}

}  // namespace mithnah::security
