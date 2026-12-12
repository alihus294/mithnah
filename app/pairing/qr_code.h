// A QR code of a text, drawn crisply (work order 4-4; encoder: Project Nayuki QR Code generator 1.8.0, app/third_party/qrcodegen).
// The code is drawn as dark modules on a WHITE card with the 4-module quiet zone the standard asks for (a dark theme must not invert it:
// phone cameras expect dark-on-light), with a whole number of pixels per module and no antialiasing, so the edges stay sharp on the
// weak screens the wall runs on.
#pragma once

#include <QPainter>
#include <QRect>
#include <QString>
#include <QVector>

#include <optional>

namespace mithnah::pairing {

class QrCode {
public:
    enum class Ecc { Low, Medium, Quartile, High };

    /// nullopt when the text does not fit the largest code (or is empty).
    static std::optional<QrCode> encode(const QString& text, Ecc ecc = Ecc::Medium);

    int size() const { return size_; }            ///< modules per side, without the quiet zone
    bool dark(int x, int y) const;                ///< false outside the code
    int version() const { return (size_ - 17) / 4; }

    static constexpr int kQuietModules = 4;
    /// The largest whole pixels-per-module for which the code plus its quiet zone fits `side` pixels; at least 1.
    int moduleSizeFor(int side) const;
    /// Pixels of the full square (code + quiet zone) at `moduleSize`.
    int pixelSide(int moduleSize) const { return (size_ + 2 * kQuietModules) * moduleSize; }
    /// Paints the white card and the modules into `target` (top-left of the square); returns the square drawn.
    QRect paint(QPainter* painter, const QPoint& topLeft, int moduleSize) const;

private:
    int size_ = 0;
    QVector<quint8> modules_;  ///< size_ * size_ bytes, 1 = dark
};

}  // namespace mithnah::pairing
