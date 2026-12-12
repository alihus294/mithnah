#include "pairing/qr_code.h"

#include <QByteArray>

#include <algorithm>

extern "C" {
#include "qrcodegen.h"
}

namespace mithnah::pairing {

std::optional<QrCode> QrCode::encode(const QString& text, Ecc ecc) {
    if (text.isEmpty()) return std::nullopt;
    const QByteArray utf8 = text.toUtf8();
    QByteArray temp(qrcodegen_BUFFER_LEN_MAX, 0), code(qrcodegen_BUFFER_LEN_MAX, 0);
    enum qrcodegen_Ecc level = qrcodegen_Ecc_MEDIUM;
    switch (ecc) {
        case Ecc::Low: level = qrcodegen_Ecc_LOW; break;
        case Ecc::Medium: level = qrcodegen_Ecc_MEDIUM; break;
        case Ecc::Quartile: level = qrcodegen_Ecc_QUARTILE; break;
        case Ecc::High: level = qrcodegen_Ecc_HIGH; break;
    }
    if (!qrcodegen_encodeText(utf8.constData(), reinterpret_cast<uint8_t*>(temp.data()), reinterpret_cast<uint8_t*>(code.data()), level, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        return std::nullopt;
    QrCode q;
    q.size_ = qrcodegen_getSize(reinterpret_cast<const uint8_t*>(code.constData()));
    q.modules_.resize(q.size_ * q.size_);
    for (int y = 0; y < q.size_; ++y)
        for (int x = 0; x < q.size_; ++x) q.modules_[y * q.size_ + x] = qrcodegen_getModule(reinterpret_cast<const uint8_t*>(code.constData()), x, y) ? 1 : 0;
    return q;
}

bool QrCode::dark(int x, int y) const {
    if (x < 0 || y < 0 || x >= size_ || y >= size_) return false;
    return modules_[y * size_ + x] != 0;
}

int QrCode::moduleSizeFor(int side) const { return std::max(1, side / (size_ + 2 * kQuietModules)); }

QRect QrCode::paint(QPainter* p, const QPoint& topLeft, int moduleSize) const {
    const int side = pixelSide(moduleSize);
    p->save();
    p->setRenderHint(QPainter::Antialiasing, false);
    p->fillRect(QRect(topLeft, QSize(side, side)), Qt::white);
    const int origin = kQuietModules * moduleSize;
    for (int y = 0; y < size_; ++y)
        for (int x = 0; x < size_; ++x)
            if (modules_[y * size_ + x]) p->fillRect(QRect(topLeft.x() + origin + x * moduleSize, topLeft.y() + origin + y * moduleSize, moduleSize, moduleSize), Qt::black);
    p->restore();
    return QRect(topLeft, QSize(side, side));
}

}  // namespace mithnah::pairing
