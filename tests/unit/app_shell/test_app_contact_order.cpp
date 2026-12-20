// The support contact and the typed free text on the wall read telephone numbers in the order they were typed (rulings 581, 585, 629, 630). libfribidi says that Arabic-Indic digits (class AN)
// separated by a space or a hyphen swap their groups even inside an LTR isolate; libfribidi is not the renderer, so these tests lay the
// very strings of the error toast out with the product's own text layout and read where each digit group really stands.
// The F1 callout has the same test in tests/unit/help_ui/test_help_ui.cpp (it needs the help library).
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "fonts/font_set.h"
#include "shell/error_presenter.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"
#include "visual_order.h"

using namespace mithnah;
using namespace mithnah::shell;

namespace {
/// "freeText" or "contact" rows of tests/data/phone_number_vectors.json, the cases shared with the phone page's test.
QJsonArray phoneVectors(const char* group) {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/data/phone_number_vectors.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String(group)).toArray();
}
}  // namespace

class TestAppContactOrder : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    /// Ruling 630: the contact is a right-to-left paragraph with the number kept whole. Every telephone number of the shared "contact" rows has
    /// its groups, and the digits of each group, left to right, in the toast's line and as the second paragraph of the real footer.
    void theToastContactLineKeepsEachNumberInItsTypedOrder_data() {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QVariant>("phones");
        const QJsonArray rows = phoneVectors("contact");
        QVERIFY(rows.size() >= 20);
        for (const QJsonValue v : rows) {
            const QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("phones")).toArray().isEmpty()) continue;
            QTest::newRow(qPrintable(o.value(QStringLiteral("name")).toString())) << o.value(QStringLiteral("input")).toString() << o.value(QStringLiteral("phones")).toVariant();
        }
    }
    void theToastContactLineKeepsEachNumberInItsTypedOrder() {
        QFETCH(QString, typed);
        QFETCH(QVariant, phones);
        const ToastSpec spec = ErrorPresenter::specFor("security.pin_wrong", -1, typed);
        for (const QVariant& phone : phones.toList()) {
            const QString why = testutil::visualOrderProblem(strings::supportContactLine(typed), phone.toStringList());
            QVERIFY2(why.isEmpty(), qPrintable(why));
            const QString inFooter = testutil::visualOrderProblem(spec.footer, phone.toStringList(), 1);   // under the support code
            QVERIFY2(inFooter.isEmpty(), qPrintable(inFooter));
        }
    }

    /// Ruling 630: the name first, then the number. In a right-to-left line the first thing typed stands at the right, so reading from the left
    /// the line is the number's groups (left to right), then the name's words (the last word leftmost), then the label. A Latin name and the number
    /// after it are one left-to-right run, in the typed order («Ali ٠٥٥ ١٢٣ ٤٥٦٧»).
    void theNameStandsFirstAndTheNumberWholeAfterIt() {
        auto check = [](const QString& typed, const QStringList& leftToRight) {
            const QString why = testutil::visualOrderProblem(strings::supportContactLine(typed), leftToRight, 0, false, false);
            QVERIFY2(why.isEmpty(), qPrintable(typed + QStringLiteral(": ") + why));
        };
        const QStringList number{QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")};
        check(QStringLiteral("055 123 4567"), number + QStringList{QStringLiteral("بالدعم")});                                          // a number alone
        check(QStringLiteral("أبو أحمد 055 123 4567"), number + QStringList{QStringLiteral("أحمد"), QStringLiteral("أبو"), QStringLiteral("بالدعم")});   // Arabic name, number
        check(QStringLiteral("Ali 055 123 4567"), QStringList{QStringLiteral("Ali")} + number + QStringList{QStringLiteral("بالدعم")});   // Latin name, number: one left-to-right run, typed order
        check(QStringLiteral("055 123 4567 أبو أحمد"), QStringList{QStringLiteral("أحمد"), QStringLiteral("أبو")} + number + QStringList{QStringLiteral("بالدعم")});   // number, name
    }

    /// A lone group between words is not wrapped: the words keep the reading order of right-to-left text, so from the left the line is «الصيانة ١٤ مكتب».
    /// (Not «الدعم»: the line's own label holds that word too, in «بالدعم», and the search would find the label.)
    void aSingleGroupBetweenWordsKeepsTheWordsInReadingOrder() {
        const QString why = testutil::visualOrderProblem(strings::supportContactLine(QStringLiteral("مكتب 14 الصيانة")),
                                                         {QStringLiteral("الصيانة"), QStringLiteral("١٤"), QStringLiteral("مكتب")}, 0, false, false);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }

    /// Ruling 629 on the wall's free text: every telephone number of the shared rows, in the text as keepPhoneNumbers returns it and laid out as
    /// the wall lays out a name or an announcement (right-to-left, the bundled UI font), has its groups left to right and the digits of each
    /// group left to right. Qt's own layout, not libfribidi.
    void freeTextKeepsATelephoneNumberInItsTypedOrder_data() {
        QTest::addColumn<QString>("shown");
        QTest::addColumn<QVariant>("phones");
        const QJsonArray rows = phoneVectors("freeText");
        QVERIFY(rows.size() >= 30);
        for (const QJsonValue v : rows) {
            const QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("phones")).toArray().isEmpty()) continue;
            QTest::newRow(qPrintable(o.value(QStringLiteral("name")).toString())) << o.value(QStringLiteral("output")).toString() << o.value(QStringLiteral("phones")).toVariant();
        }
    }
    void freeTextKeepsATelephoneNumberInItsTypedOrder() {
        QFETCH(QString, shown);
        QFETCH(QVariant, phones);
        for (const QVariant& phone : phones.toList()) {
            const QString why = testutil::visualOrderProblem(shown, phone.toStringList());
            QVERIFY2(why.isEmpty(), qPrintable(shown + QStringLiteral(": ") + why));
        }
    }

    /// The words around a number keep their order (ruling 629): drawn right to left, the first thing typed stands at the right. And what is not a
    /// telephone number is untouched: a list reads 10, 20, 30 from the right, a range «من 5 - 6» reads from the right.
    void theWordsAroundANumberAndTheListsKeepTheirReadingOrder() {
        auto check = [](const QString& typed, const QStringList& leftToRight) {
            const QString why = testutil::visualOrderProblem(text::keepPhoneNumbers(typed), leftToRight, 0, false, false);
            QVERIFY2(why.isEmpty(), qPrintable(typed + QStringLiteral(": ") + why));
        };
        check(QStringLiteral("للتواصل 055 123 4567"), {QStringLiteral("055"), QStringLiteral("123"), QStringLiteral("4567"), QStringLiteral("للتواصل")});
        check(QStringLiteral("055 123 4567 للتواصل"), {QStringLiteral("للتواصل"), QStringLiteral("055"), QStringLiteral("123"), QStringLiteral("4567")});
        check(QStringLiteral("للتواصل +966 55 123 4567"), {QStringLiteral("966"), QStringLiteral("55"), QStringLiteral("123"), QStringLiteral("4567"), QStringLiteral("للتواصل")});
        check(QStringLiteral("الأيام 10 20 30"), {QStringLiteral("30"), QStringLiteral("20"), QStringLiteral("10"), QStringLiteral("الأيام")});
        check(QStringLiteral("من 5 - 6"), {QStringLiteral("6"), QStringLiteral("5"), QStringLiteral("من")});
    }

    /// The controls: they show that the checks above can see the fault. The old isolate alone, and the raw number in right-to-left text, DO swap the
    /// groups in Qt's own layout. If either stops failing, the fault is gone from Qt and the override is no longer needed.
    void theOldIsolateAloneReallyReversesTheGroupsInQt() {
        const QString old = QStringLiteral("للمساعدة اتصل بالدعم: ") + text::ltrIsolate(text::toArabicIndic(QStringLiteral("055 123 4567")));
        const QString why = testutil::visualOrderProblem(old, {QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")});
        QVERIFY2(!why.isEmpty(), "the old string already reads left to right in Qt: the premise of rulings 581 and 585 is wrong");
    }
    void aRawNumberInRightToLeftTextReallyReversesItsGroupsInQt() {
        for (const QString& raw : {QStringLiteral("للتواصل 055 123 4567"), QStringLiteral("للتواصل ٠٥٥ ١٢٣ ٤٥٦٧")}) {
            const QString why = testutil::visualOrderProblem(raw, {raw.contains(QLatin1Char('0')) ? QStringLiteral("055") : QStringLiteral("٠٥٥"),
                                                                    raw.contains(QLatin1Char('0')) ? QStringLiteral("123") : QStringLiteral("١٢٣"),
                                                                    raw.contains(QLatin1Char('0')) ? QStringLiteral("4567") : QStringLiteral("٤٥٦٧")});
            QVERIFY2(!why.isEmpty(), qPrintable(raw + QStringLiteral(" already reads left to right in Qt: the premise of ruling 629 is wrong")));
        }
    }
};

QTEST_MAIN(TestAppContactOrder)
#include "test_app_contact_order.moc"
