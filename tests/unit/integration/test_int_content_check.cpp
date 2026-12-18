// Ruling 440 (N2): the update health gate (content_check.h contentProblems) checks every data file the shipped tree must contain. The list is
// tools/ci/stage-required.txt (its app/content/data entries, which test_check_stage.py keeps complete against the readers): removing any one
// of them from a full content folder must be reported, so a damaged package cannot pass its trial.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "integration/content_check.h"

using namespace mithnah;
using namespace mithnah::integration;

namespace {

QStringList stageRequiredDataFiles() {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tools/ci/stage-required.txt"));
    QStringList out;
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QString prefix = QStringLiteral("app/content/data/");
    for (const QByteArray& raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(prefix)) out << line.mid(prefix.size());
    }
    return out;
}

void copyDir(const QString& from, const QString& to) {
    QVERIFY(QDir().mkpath(to));
    for (const QString& name : QDir(from).entryList(QDir::Files)) QVERIFY(QFile::copy(from + QLatin1Char('/') + name, to + QLatin1Char('/') + name));
}

QStringList dataProblems(const QStringList& all) {
    QStringList out;
    for (const QString& p : all)
        if (p.startsWith(QLatin1String("data."))) out << p;
    return out;
}

}  // namespace

class TestIntContentCheck : public QObject {
    Q_OBJECT
private slots:
    void everyStageRequiredDataFileIsChecked() {
        const QStringList required = stageRequiredDataFiles();
        QVERIFY2(required.size() >= 9, qPrintable(required.join(QLatin1Char(' '))));   // the list was read (nine files today)
        QVERIFY(required.contains(QStringLiteral("countries-ar.json")));                // read by name in app/shell/place_text.cpp
        QTemporaryDir root;
        copyDir(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), root.filePath(QStringLiteral("full/data")));
        QCOMPARE(dataProblems(contentProblems(root.filePath(QStringLiteral("full")), QString())), QStringList());   // the source tree is complete
        for (const QString& name : required) {
            const QString dir = root.filePath(QStringLiteral("without-") + name);
            copyDir(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), dir + QStringLiteral("/data"));
            QVERIFY(QFile::remove(dir + QStringLiteral("/data/") + name));
            QVERIFY2(contentProblems(dir, QString()).contains(QStringLiteral("data.missing:") + name), qPrintable(name));
        }
    }
};

QTEST_GUILESS_MAIN(TestIntContentCheck)
#include "test_int_content_check.moc"
