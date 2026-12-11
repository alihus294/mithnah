#include "security/random_source.h"

#include <QRandomGenerator>
#include <QVector>

#include <cstring>

namespace mithnah::security {

namespace {

class SystemRandom final : public RandomSource {
public:
    QByteArray bytes(int count) override {
        if (count <= 0) return QByteArray();
        QVector<quint32> words((count + 3) / 4);
        QRandomGenerator::system()->fillRange(words.data(), words.size());
        QByteArray out(count, '\0');
        std::memcpy(out.data(), words.constData(), static_cast<size_t>(count));
        // Do not leave a copy of secret bytes in freed heap memory longer than needed.
        std::memset(words.data(), 0, static_cast<size_t>(words.size()) * sizeof(quint32));
        return out;
    }
};

}  // namespace

RandomSource& systemRandom() {
    static SystemRandom instance;
    return instance;
}

}  // namespace mithnah::security
