// Deterministic RandomSource for tests: SHA-256(seed || counter) blocks, so every scenario is reproducible and two seeds differ.
#pragma once

#include <QCryptographicHash>

#include <utility>

#include "security/random_source.h"

namespace mithnah::security::test {

class SeededRandom final : public RandomSource {
public:
    explicit SeededRandom(QByteArray seed) : seed_(std::move(seed)) {}
    QByteArray bytes(int count) override {
        QByteArray out;
        while (out.size() < count) {
            out.append(QCryptographicHash::hash(seed_ + QByteArray::number(counter_++), QCryptographicHash::Sha256));
        }
        out.truncate(count);
        return out;
    }

private:
    QByteArray seed_;
    int counter_ = 0;
};

}  // namespace mithnah::security::test
