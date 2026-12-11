#include "security/pbkdf2.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>

namespace mithnah::security {

QByteArray pbkdf2HmacSha256(const QByteArray& password, const QByteArray& salt, int iterations, int keyLength) {
    if (iterations < 1 || keyLength < 1) return QByteArray();
    constexpr int kHashLength = 32;  // SHA-256 output size, hLen in RFC 8018
    QMessageAuthenticationCode mac(QCryptographicHash::Sha256, password);
    QByteArray derived;
    derived.reserve(keyLength);
    const int blocks = (keyLength + kHashLength - 1) / kHashLength;
    for (int block = 1; block <= blocks; ++block) {
        // U1 = PRF(P, S || INT(i)), INT(i) big-endian 32-bit.
        QByteArray counter(4, '\0');
        counter[0] = static_cast<char>((block >> 24) & 0xff);
        counter[1] = static_cast<char>((block >> 16) & 0xff);
        counter[2] = static_cast<char>((block >> 8) & 0xff);
        counter[3] = static_cast<char>(block & 0xff);
        mac.reset();
        mac.addData(salt);
        mac.addData(counter);
        QByteArray u = mac.result();
        QByteArray t = u;
        for (int i = 1; i < iterations; ++i) {
            mac.reset();
            mac.addData(u);
            u = mac.result();
            for (int k = 0; k < kHashLength; ++k) t[k] = static_cast<char>(t[k] ^ u[k]);
        }
        derived.append(t);
    }
    derived.truncate(keyLength);
    return derived;
}

bool constantTimeEquals(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    const char* pa = a.constData();
    const char* pb = b.constData();
    for (int i = 0; i < a.size(); ++i) diff = static_cast<unsigned char>(diff | (static_cast<unsigned char>(pa[i]) ^ static_cast<unsigned char>(pb[i])));
    return diff == 0;
}

}  // namespace mithnah::security
