// SHA-512 against the FIPS 180-4 / NIST CAVP example vectors, and the launcher's text formats (launcher/README.md sections 2, 3, 6, 7):
// round trips and the refusal of every malformed or unsafe input.
#include <QtTest>

#include <string>

#include "launcher/core/formats.h"
#include "launcher/core/sha512.h"

using namespace mithnah::launcher;

namespace {
std::string sha(const std::string& s) {
    Sha512 h;
    h.update(s.data(), s.size());
    return h.finishHex();
}
const std::string kHash(128, 'a');
std::string tree(const std::string& body) { return "mithnah-tree 1\nversion 1.2.3\n" + body; }
}  // namespace

class TestLauncherFormats : public QObject {
    Q_OBJECT

private slots:
    void sha512Vectors() {
        QCOMPARE(sha(""), std::string("cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"));
        QCOMPARE(sha("abc"), std::string("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"));
        QCOMPARE(sha("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu"),
                 std::string("8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909"));
        // one million 'a', fed in uneven chunks (exercises the block buffer)
        Sha512 h;
        const std::string chunk(997, 'a');
        std::size_t left = 1000000;
        while (left > 0) {
            const std::size_t n = left < chunk.size() ? left : chunk.size();
            h.update(chunk.data(), n);
            left -= n;
        }
        QCOMPARE(h.finishHex(), std::string("e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973ebde0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b"));
        // lengths around the padding boundary (111, 112, 127, 128 bytes) match a byte-at-a-time feed
        for (std::size_t n : {111u, 112u, 113u, 127u, 128u, 129u, 239u, 240u}) {
            const std::string s(n, 'x');
            Sha512 one;
            for (char c : s) one.update(&c, 1);
            QCOMPARE(one.finishHex(), sha(s));
        }
    }

    void manifestRoundTrip() {
        TreeManifest m;
        m.version = "1.4.0";
        m.files.push_back({sha("a"), 1, "mithnah.exe"});
        m.files.push_back({sha("bb"), 2, "platforms/qwindows.dll"});
        m.files.push_back({sha("c"), 1, "content/دعاء.txt"});  // UTF-8 path
        Result<TreeManifest> back = parseManifest(serializeTree(m), ManifestKind::Tree);
        QVERIFY(back.ok());
        QCOMPARE(back.value().version, m.version);
        QCOMPARE(back.value().files.size(), std::size_t(3));
        QCOMPARE(back.value().files[2].path, m.files[2].path);
        // CRLF is accepted
        std::string crlf = serializeTree(m);
        for (std::size_t p = crlf.find('\n'); p != std::string::npos; p = crlf.find('\n', p + 2)) crlf.insert(p, "\r");
        QVERIFY(parseManifest(crlf, ManifestKind::Tree).ok());
        // staging header + base
        Result<TreeManifest> st = parseManifest("mithnah-staging 1\nversion 1.4.0\nbase 1.3.9\nfile " + kHash + " 5 a.txt\n", ManifestKind::Staging);
        QVERIFY(st.ok());
        QCOMPARE(st.value().base, std::string("1.3.9"));
    }

    void manifestRefusals_data() {
        QTest::addColumn<QString>("text");
        const QString h = QString::fromStdString(kHash);
        QTest::newRow("empty") << "";
        QTest::newRow("unknown format version") << "mithnah-tree 2\nversion 1\nfile " + h + " 1 a\n";
        QTest::newRow("staging header in tree") << "mithnah-staging 1\nversion 1\nfile " + h + " 1 a\n";
        QTest::newRow("no files") << "mithnah-tree 1\nversion 1\n";
        QTest::newRow("blank line") << "mithnah-tree 1\nversion 1\n\nfile " + h + " 1 a\n";
        QTest::newRow("base in tree") << "mithnah-tree 1\nversion 1\nbase 0\nfile " + h + " 1 a\n";
        QTest::newRow("bad version chars") << "mithnah-tree 1\nversion 1/2\nfile " + h + " 1 a\n";
        QTest::newRow("upper hex") << "mithnah-tree 1\nversion 1\nfile " + h.toUpper() + " 1 a\n";
        QTest::newRow("short hash") << "mithnah-tree 1\nversion 1\nfile abc 1 a\n";
        QTest::newRow("negative size") << "mithnah-tree 1\nversion 1\nfile " + h + " -1 a\n";
        QTest::newRow("huge size") << "mithnah-tree 1\nversion 1\nfile " + h + " 1234567890123 a\n";
        QTest::newRow("double space") << "mithnah-tree 1\nversion 1\nfile " + h + "  1 a\n";
        QTest::newRow("unknown key") << "mithnah-tree 1\nversion 1\nfile " + h + " 1 a\nsig x\n";
        QTest::newRow("duplicate path") << "mithnah-tree 1\nversion 1\nfile " + h + " 1 a\nfile " + h + " 1 a\n";
        QTest::newRow("duplicate path, case") << "mithnah-tree 1\nversion 1\nfile " + h + " 1 Qt5Core.dll\nfile " + h + " 1 qt5core.DLL\n";
        QTest::newRow("file and dir") << "mithnah-tree 1\nversion 1\nfile " + h + " 1 a\nfile " + h + " 1 A/b\n";
        QTest::newRow("two spellings of one directory") << "mithnah-tree 1\nversion 1\nfile " + h + " 1 Plugins/a\nfile " + h + " 1 plugins/b\n";
        QTest::newRow("two spellings, deeper") << "mithnah-tree 1\nversion 1\nfile " + h + " 1 x/Sub/a/1\nfile " + h + " 1 x/sub/b/2\n";
        QTest::newRow("bare CR") << "mithnah-tree 1\rversion 1\nfile " + h + " 1 a\n";
    }
    void manifestRefusals() {
        QFETCH(QString, text);
        QVERIFY(!parseManifest(text.toStdString(), ManifestKind::Tree).ok());
    }

    void unsafePaths_data() {
        QTest::addColumn<QString>("path");
        for (const char* p : {"", "/abs", "../x", "a/../b", "a/./b", "./a", "a//b", "a/", "C:/x", "c:x", "a\\b", "a:stream", "dir/file.",
                              "dir/file ", "CON", "con.txt", "a/Nul.dll", "lpt1", "COM9.log", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b",
                              ".mithnah-tree", ".Mithnah-TREE", "a\tb", "CON .txt", "a/nul  .d", "COM0", "lpt0.x", "a/COM¹", "lpt²", "com³.log",
                              "CONIN$", "a/conout$.txt", "Clock$"})
            QTest::newRow(p[0] ? p : "(empty)") << QString::fromUtf8(p);
        QTest::newRow("control char") << QString::fromUtf8("a\x01" "b");
        QTest::newRow("DEL") << QString::fromUtf8("a\x7f" "b");
        QTest::newRow("too long") << QString(201, QLatin1Char('a'));
    }
    void unsafePaths() {
        QFETCH(QString, path);
        QVERIFY2(!isSafeRelativePath(path.toStdString()), qPrintable(path));
        QVERIFY(!parseManifest(tree("file " + kHash + " 1 " + path.toStdString() + "\n"), ManifestKind::Tree).ok());
    }

    void safePaths() {
        for (const char* p : {"mithnah.exe", "platforms/qwindows.dll", "a/b/c/d.txt", ".hidden", "console.txt", "com10", "lpt", "x.y.z",
                              "content/دعاء كميل.txt", "CONx/a", "COM¹x", "COM⁴", "clock", "conin"})
            QVERIFY2(isSafeRelativePath(p), p);
    }

    // The one reserved-name rule (formats.h), shared with the data-folder rule (data_dir.h).
    void reservedDeviceNames() {
        for (const char* n : {"CON", "con.txt", "CON .txt", "Nul   .x.y", "prn", "AUX.", "COM0", "com9", "LPT0", "lpt5.log", "COM¹", "lpt²", "Com³.txt",
                              "CONIN$", "conout$.x", "CLOCK$"})
            QVERIFY2(isReservedDeviceName(n), n);
        for (const char* n : {"", "co", "conx", "x.con", "COM10", "LPT", "COM⁴", "COM¹x", "clock", "conin", " con", "comA"})
            QVERIFY2(!isReservedDeviceName(n), n);
    }

    void versionOrder() {
        QVERIFY(isNewerVersion("1.10.0", "1.9.0"));
        QVERIFY(!isNewerVersion("1.9.0", "1.10.0"));
        QVERIFY(isNewerVersion("2.0.0", "1.99.99"));
        QVERIFY(isNewerVersion("1.0.1", "1.0.0"));
        QVERIFY(!isNewerVersion("1.0.0", "1.0.0"));
        QVERIFY(!isNewerVersion("01.0.0", "1.0.0"));
        QVERIFY(isNewerVersion("999999999.0.0", "999999998.0.0"));
        QVERIFY(isNewerVersion("0.0.1", "unknown"));
        for (const char* v : {"", "1", "1.0", "1.0.0.0", "1.0.0-rc1", "1..0", ".1.0", "1.0.", "v1.0.0", "1234567890.0.0"}) {
            QVERIFY2(!isOrderedVersion(v), v);
            QVERIFY2(!isNewerVersion(v, "0.0.0") && !isNewerVersion(v, "unknown"), v);
        }
    }

    void journalRoundTripAndRefusals() {
        Journal j;
        j.phase = Phase::Trial;
        j.version = "1.1.0";
        j.previous = "1.0.0";
        j.attempts = 2;
        Result<Journal> back = parseJournal(serializeJournal(j));
        QVERIFY(back.ok());
        QCOMPARE(int(back.value().phase), int(Phase::Trial));
        QCOMPARE(back.value().attempts, 2);
        QCOMPARE(back.value().reason, std::string("-"));
        j.phase = Phase::Rollback;
        j.reason = "trial.no_healthy";
        QCOMPARE(parseJournal(serializeJournal(j)).value().reason, std::string("trial.no_healthy"));
        QVERIFY(!parseJournal(serializeJournal(j)).value().restored);
        j.restored = true;
        back = parseJournal(serializeJournal(j));
        QVERIFY(back.ok() && back.value().restored && back.value().marker.empty());
        j.marker = "1900000000000 86400000";
        back = parseJournal(serializeJournal(j));
        QVERIFY(back.ok() && back.value().restored);
        QCOMPARE(back.value().marker, j.marker);
        j.interrupted = 3;
        back = parseJournal(serializeJournal(j));
        QVERIFY(back.ok() && back.value().restored && back.value().marker == j.marker);
        QCOMPARE(back.value().interrupted, 3);
        const std::string plain = "mithnah-journal 1\nphase rollback\nversion 1\nprevious unknown\nattempts 0\nreason -\n";
        QVERIFY(parseJournal(plain).ok());
        for (const char* tail : {"restored no\n", "restored yes\nrestored yes\n", "restored yes\nmarker 1 2\n", "marker 1\n", "marker 1 2 3\n",
                                 "interrupted x\n", "interrupted -1\n", "interrupted 9999999\n", "interrupted 1\nmarker 1 2\n",
                                 "restored yes\ninterrupted 1\n", "marker x 2\n", "marker 1 2\nmarker 1 2\n", "other 1\n", "marker 1 2\nrestored yes\nother 1\n"})
            QVERIFY2(!parseJournal(plain + tail).ok(), tail);
        for (const char* bad : {"", "mithnah-journal 2\nphase build\nversion 1\nprevious unknown\nattempts 0\nreason -\n",
                                "mithnah-journal 1\nphase swim\nversion 1\nprevious unknown\nattempts 0\nreason -\n",
                                "mithnah-journal 1\nphase build\nversion 1\nprevious unknown\nattempts x\nreason -\n",
                                "mithnah-journal 1\nphase build\nversion 1\nprevious unknown\nattempts 0\n",
                                "mithnah-journal 1\nphase build\nversion 1\nprevious unknown\nattempts 0\nreason A B\n",
                                "mithnah-journal 1\nphase sw"})
            QVERIFY2(!parseJournal(bad).ok(), bad);
    }

    void badVersionsAndLastResult() {
        QCOMPARE(parseBadVersions(serializeBadVersions({"1.0.1", "1.2.0"})), (std::vector<std::string>{"1.0.1", "1.2.0"}));
        QVERIFY(parseBadVersions("garbage").empty());
        QVERIFY(parseBadVersions("").empty());
        // Every line that is a version counts, each once; nothing else does (ruling 48).
        const std::vector<std::string> both{"1.0.1", "1.2.0"};
        for (const char* text : {"mithnah-bad-versions 1\n1.0.1\ngarbage\n1.2.0\n", "mithnah-bad-versions 1\n\n1.0.1\n\n\n1.2.0",
                                 "mithnah-bad-versions 1\r\n1.0.1\r\n\r\n1.2.0\r\n", "\x01\x02\n1.0.1\n 1.2.0\t\n1.0.1\n1.0\n1.0.1.2\nunknown\n",
                                 "1.0.1\n1.2.0", "mithnah-bad-versions 1\n1.0.1\nx\ry\n1.2.0\n"})
            QVERIFY2(parseBadVersions(text) == both, text);
        QCOMPARE(parseBadVersions(std::string("\0\0\n1.0.1\n\0\n1.2.0\n\0\0", 18)), both);
        LastResult r{"rolled-back", "1.1.0", "trial.crash"};
        Result<LastResult> back = parseLastResult(serializeLastResult(r));
        QVERIFY(back.ok());
        QCOMPARE(back.value().reason, r.reason);
        QCOMPARE(back.value().count, 0);
        QVERIFY(!parseLastResult("mithnah-update-result 1\nresult x\n").ok());
        const std::string cut = serializeLastResult({"postponed", "1.1.0", kBuildInterrupted, 2});
        QCOMPARE(cut, std::string("mithnah-update-result 1\nresult postponed\nversion 1.1.0\nreason build_interrupted\ncount 2\n"));
        QCOMPARE(parseLastResult(cut).value().count, 2);
        for (const char* tail : {"count 2\n", "count x\n", "other 2\n"}) QVERIFY2(!parseLastResult(cut + tail).ok(), tail);
        QVERIFY(!parseLastResult("mithnah-update-result 1\nresult postponed\nversion 1.1.0\nreason x\ncount -2\n").ok());
    }
};

QTEST_GUILESS_MAIN(TestLauncherFormats)
#include "test_launcher_formats.moc"
