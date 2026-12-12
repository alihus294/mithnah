// Phase 4-6 ruling 11: fdlibm's e_fmod.c is vendored (mithnah_fdlibm_fmod). fmod is exact, so every correct implementation returns
// the same bits: checked against core/prayer's own exact jsRemainder (JavaScript `%`) and the platform's fmod on special values,
// edge cases and 400,000 random pairs over the whole exponent range (subnormals included). Bits are compared, so -0 and +0 differ.
#include <QtTest>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>

#include "fdlibm_api.h"
#include "prayer/detail/js_math.h"

namespace {

std::uint64_t bitsOf(double d) {
    std::uint64_t u;
    std::memcpy(&u, &d, sizeof u);
    return u;
}
bool sameValue(double a, double b) { return (a != a && b != b) || bitsOf(a) == bitsOf(b); }

}  // namespace

class TestFdlibmFmod : public QObject {
    Q_OBJECT
private slots:
    void specialValues() {
        const double inf = std::numeric_limits<double>::infinity();
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double denormMin = std::numeric_limits<double>::denorm_min();
        const double values[] = {0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 2.0, 3.0, -3.0, 360.0, -360.0, 1e-300, -1e-300, denormMin,
                                 -denormMin, 1e300, -1e300, std::numeric_limits<double>::max(), inf, -inf, nan, 7.25, 1.0 / 3.0};
        int checked = 0;
        for (double x : values) {
            for (double y : values) {
                const double f = mithnah_fdlibm_fmod(x, y);
                const double js = mithnah::prayer::js::jsRemainder(x, y);
                QVERIFY2(sameValue(f, js), qPrintable(QStringLiteral("x=%1 y=%2 fdlibm=%3 js=%4").arg(x).arg(y).arg(f).arg(js)));
                ++checked;
            }
        }
        QCOMPARE(checked, 23 * 23);
        // A few by hand: sign of x, exact results.
        QVERIFY(sameValue(mithnah_fdlibm_fmod(-8.0, 4.0), -0.0));
        QVERIFY(sameValue(mithnah_fdlibm_fmod(370.5, 360.0), 10.5));
        QVERIFY(sameValue(mithnah_fdlibm_fmod(-370.5, 360.0), -10.5));
        QVERIFY(std::isnan(mithnah_fdlibm_fmod(1.0, 0.0)));
        QVERIFY(std::isnan(mithnah_fdlibm_fmod(inf, 1.0)));
        QVERIFY(sameValue(mithnah_fdlibm_fmod(5.0, inf), 5.0));
    }

    void randomPairsMatchExactRemainder() {
        std::mt19937_64 gen(20261212);
        std::uniform_int_distribution<std::uint64_t> any;
        int checked = 0, mismatchJs = 0, mismatchLibc = 0;
        for (int i = 0; i < 400000; ++i) {
            std::uint64_t ux = any(gen), uy = any(gen);
            if (i % 2) {  // half of the pairs with close exponents (the long-division path), half anywhere
                uy = (uy & 0x800FFFFFFFFFFFFFull) | ((ux & 0x7FF0000000000000ull) - (std::uint64_t(gen() % 64) << 52));
            }
            double x, y;
            std::memcpy(&x, &ux, sizeof x);
            std::memcpy(&y, &uy, sizeof y);
            const double f = mithnah_fdlibm_fmod(x, y);
            if (!sameValue(f, mithnah::prayer::js::jsRemainder(x, y))) ++mismatchJs;
            if (!sameValue(f, std::fmod(x, y))) ++mismatchLibc;
            ++checked;
        }
        qInfo("event=fdlibm.fmod checked=%d mismatch_js=%d mismatch_libc=%d", checked, mismatchJs, mismatchLibc);
        QCOMPARE(mismatchJs, 0);
        QCOMPARE(mismatchLibc, 0);
    }
};

QTEST_APPLESS_MAIN(TestFdlibmFmod)
#include "test_fdlibm_fmod.moc"
