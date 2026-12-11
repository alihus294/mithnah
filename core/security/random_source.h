// The one source of secret randomness (salts, device tokens, device ids). Production: QRandomGenerator::system(). Tests inject a
// deterministic source so a whole pairing or PIN scenario is reproducible.
//
// Where QRandomGenerator::system() gets its bytes on our Windows build (Qt 5.15.2 source, src/corelib/global/qrandom.cpp,
// SystemGenerator::generate and fillBuffer, tag v5.15.2): RDSEED/RDRAND first when the CPU has them and Qt's start-up self-test
// (qsimd.cpp checkRdrndWorks) passed; the rest from RtlGenRandom, imported as advapi32!SystemFunction036 (present on Windows 7);
// if that ever returns FALSE, rand_s (which also draws from RtlGenRandom). Never QRandomGenerator::global() (a seeded PRNG).
#pragma once

#include <QByteArray>

namespace mithnah::security {

class RandomSource {
public:
    virtual ~RandomSource() = default;
    /// `count` bytes of secret randomness.
    virtual QByteArray bytes(int count) = 0;
};

/// QRandomGenerator::system(). Stateless; the reference is valid for the whole process.
RandomSource& systemRandom();

}  // namespace mithnah::security
