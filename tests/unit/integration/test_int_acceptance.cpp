// The acceptance build's switches (ruling 135, app/integration/acceptance_switches.h). Built only with MITHNAH_ACCEPTANCE_BUILD=ON; the
// shipped build checks the opposite (int_acceptance_names: the exe holds none of the names).
#include <QtTest>

#include <QTemporaryDir>

#include "app_fixture.h"
#include "../update/update_test_support.h"
#include "integration/acceptance_switches.h"

using namespace mithnah;
using namespace mithnah::integration;
using namespace testutil;

namespace {

struct Sink : update::HttpSink {
    update::HttpResponseHead head;
    QByteArray body;
    bool onHead(const update::HttpResponseHead& h) override {
        head = h;
        return true;
    }
    bool onData(const char* d, size_t n) override {
        body.append(d, static_cast<int>(n));
        return true;
    }
};

struct Fixed : common::Clock {
    mutable std::int64_t ms = 1797066000000LL;
    std::int64_t monotonicMs() const override { return ms; }
    common::ClockReading read() const override {
        common::ClockReading r;
        r.utc = common::UtcMs{ms};
        r.osOffsetSeconds = 10800;
        r.wall = common::utcFieldsFromUtcMs(common::UtcMs{ms + 10800000});
        return r;
    }
};

}  // namespace

class TestIntAcceptance : public QObject {
    Q_OBJECT
    QTemporaryDir full_;

private slots:
    void initTestCase() {
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), full_.path() + QStringLiteral("/data"));
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), full_.path() + QStringLiteral("/tz"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_INT_PACK), full_.filePath(QStringLiteral("content.pack"))));
    }

    void theSwitchesAreTakenOut() {
        QStringList args{QStringLiteral("mithnah"), QStringLiteral("--test-clock-speed"), QStringLiteral("60"), QStringLiteral("--test-usb-dir=C:/usb"),
                         QStringLiteral("--size"), QStringLiteral("1x1"), QStringLiteral("--test-update-feed"), QStringLiteral("F"),
                         QStringLiteral("--test-update-pub"), QStringLiteral("P")};
        acceptance::Switches s;
        QString error;
        QVERIFY(acceptance::takeSwitches(args, &s, &error));
        QCOMPARE(args, (QStringList{QStringLiteral("mithnah"), QStringLiteral("--size"), QStringLiteral("1x1")}));
        QCOMPARE(*s.clockSpeed, 60.0);
        QCOMPARE(s.usbDir, QStringLiteral("C:/usb"));
        QCOMPARE(s.feed, QStringLiteral("F"));
        QCOMPARE(s.publicKeyFile, QStringLiteral("P"));
        for (const QStringList& bad : {QStringList{QStringLiteral("--test-clock-speed"), QStringLiteral("fast")}, QStringList{QStringLiteral("--test-clock-speed"), QStringLiteral("0.5")},
                                       QStringList{QStringLiteral("--test-update-feed")}, QStringList{QStringLiteral("--test-usb-dir=")}}) {
            QStringList a = bad;
            acceptance::Switches t;
            QVERIFY(!acceptance::takeSwitches(a, &t, &error));
        }
    }
    void theClockRunsFaster() {
        Fixed base;
        acceptance::ScaledClock c(base, 120);
        const std::int64_t start = c.read().utc.ms;
        base.ms += 1000;
        QCOMPARE(c.read().utc.ms - start, std::int64_t(120000));
        QCOMPARE(c.read().wall.minute, base.read().wall.minute + 2);
        QCOMPARE(c.monotonicMs(), base.monotonicMs());   // the 60 s of a phone's question stay 60 s, as in the server
        QVERIFY(!c.judgesJumps());   // not real time: every pair would look like a set clock (M-J plan 2.2)
    }
    void theLoopbackFeedServesItsFolderOnly() {
        QTemporaryDir d;
        writeAll(d.filePath(QStringLiteral("latest.json")), "0123456789");
        acceptance::FolderFeedClient client(d.path());
        Sink s;
        QVERIFY(client.get({acceptance::loopbackFeedUrl(), std::nullopt}, s).ok());
        QCOMPARE(s.head.status, 200);
        QCOMPARE(s.body, QByteArray("0123456789"));
        Sink r;
        QVERIFY(client.get({QStringLiteral("http://127.0.0.1/latest.json"), qint64(4)}, r).ok());
        QCOMPARE(r.head.status, 206);
        QCOMPARE(r.body, QByteArray("456789"));
        Sink m;
        QVERIFY(client.get({QStringLiteral("http://127.0.0.1/none.mup"), std::nullopt}, m).ok());
        QCOMPARE(m.head.status, 404);
        for (const char* bad : {"http://127.0.0.1/../x", "http://127.0.0.1/a/b", "https://127.0.0.1/latest.json", "http://example.com/latest.json",
                                "http://127.0.0.1:8080/latest.json", "file:///etc/passwd"}) {
            Sink b;
            QVERIFY2(!client.get({QString::fromLatin1(bad), std::nullopt}, b).ok(), bad);
        }
    }
    /// The whole route: a signed feed in a folder, the throwaway key from a file, "check now" stages the package.
    void aFeedFolderAndAKeyFileStageAnUpdate() {
        QTemporaryDir data, feed, key;
        seedConfig(data.path());
        const QByteArray exe("new mithnah.exe");
        const QString mup = feed.filePath(QStringLiteral("full.mup"));
        update::test::writePackage(mup, update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)}),
                                   {{QStringLiteral("app/mithnah.exe"), exe}});
        const QByteArray bytes = update::test::readAll(mup);
        const QJsonObject doc{{"format", 1}, {"product", "mithnah"}, {"version", "99.0.0"},
                              {"packages", QJsonArray{QJsonObject{{"kind", "full"}, {"url", "http://127.0.0.1/full.mup"}, {"size", bytes.size()},
                                                                  {"sha512", QString::fromLatin1(update::test::sha512Hex(bytes))}}}}};
        const QByteArray json = update::test::toJson(doc);
        writeAll(feed.filePath(QStringLiteral("latest.json")), json);
        writeAll(feed.filePath(QStringLiteral("latest.json.sig")), update::test::ed25519Sign(update::test::testSeed("test-key-a"), json));
        const update::PublicKey pub = update::test::testPublicKey("test-key-a");
        writeAll(key.filePath(QStringLiteral("acc.pub")), QByteArray(reinterpret_cast<const char*>(pub.data()), int(pub.size())).toHex() + "\n");

        acceptance::Switches s;
        s.feed = QUrl::fromLocalFile(feed.path()).toString();   // the file:// form
        s.publicKeyFile = key.filePath(QStringLiteral("acc.pub"));
        App::Options o = App::defaults();
        o.integration.update.feedUrl.reset();
        QString error;
        QVERIFY2(acceptance::applySwitches(s, o.integration, o.runtime, &error), qPrintable(error));
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        a.integration->updates()->checkNow();
        QTRY_COMPARE(a.integration->updates()->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(a.integration->updates()->status().version, QStringLiteral("99.0.0"));
    }
    /// The USB folder: in from the start, and its question answered without a person.
    void theUsbFolderIsAnsweredWithoutAPerson() {
        QTemporaryDir data, usb;
        seedConfig(data.path());
        const QByteArray exe("new mithnah.exe");
        update::test::writePackage(usb.filePath(QStringLiteral("mithnah-99.0.0.mup")),
                                   update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)}),
                                   {{QStringLiteral("app/mithnah.exe"), exe}});
        acceptance::Switches s;
        s.usbDir = usb.path();
        App::Options o = App::defaults();
        o.integration.update.trusted = update::test::trustA();
        QString error;
        QVERIFY2(acceptance::applySwitches(s, o.integration, o.runtime, &error), qPrintable(error));
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTRY_COMPARE(a.integration->updates()->status().phase, settings::UpdateStatus::Phase::Ready);
    }
};

QTEST_MAIN(TestIntAcceptance)
#include "test_int_acceptance.moc"
