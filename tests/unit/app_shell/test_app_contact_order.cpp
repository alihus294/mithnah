// The support contact on the wall reads in the order it was typed (rulings 581, 585). libfribidi says that Arabic-Indic digits (class AN)
// separated by a space or a hyphen swap their groups even inside an LTR isolate; libfribidi is not the renderer, so these tests lay the
// very strings of the error toast out with the product's own text layout and read where each digit group really stands.
// The F1 callout has the same test in tests/unit/help_ui/test_help_ui.cpp (it needs the help library).
#include <QtTest>

#include "fonts/font_set.h"
#include "shell/error_presenter.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"
#include "visual_order.h"

using namespace mithnah;
using namespace mithnah::shell;

class TestAppContactOrder : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    void theToastContactLineKeepsTheTypedOrderOfItsGroups_data() {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QStringList>("groups");
        QTest::newRow("spaced") << QStringLiteral("055 123 4567") << QStringList{QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")};
        QTest::newRow("dashed") << QStringLiteral("055-123-4567") << QStringList{QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")};
        QTest::newRow("plus966") << QStringLiteral("+966 55 123 4567")
                                 << QStringList{QStringLiteral("٩٦٦"), QStringLiteral("٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")};
        QTest::newRow("brackets") << QStringLiteral("(011) 123-4567") << QStringList{QStringLiteral("٠١١"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")};
        QTest::newRow("nameThenNumber") << QStringLiteral("أبو أحمد 055 123 4567") << QStringList{QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")};
        QTest::newRow("numberThenName") << QStringLiteral("055 123 4567 أبو أحمد") << QStringList{QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")};
        QTest::newRow("twoNumbers") << QStringLiteral("055 123 4567، 050 111 2222")
                                    << QStringList{QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧"), QStringLiteral("٠٥٠"), QStringLiteral("١١١"), QStringLiteral("٢٢٢٢")};
        QTest::newRow("persianDigits") << QStringLiteral("أبو أحمد ۰۵۵ ۱۲۳ ۴۵۶۷") << QStringList{QStringLiteral("۰۵۵"), QStringLiteral("۱۲۳"), QStringLiteral("۴۵۶۷")};
    }
    void theToastContactLineKeepsTheTypedOrderOfItsGroups() {
        QFETCH(QString, typed);
        QFETCH(QStringList, groups);
        // the line the toast shows (one paragraph) ...
        const QString why = testutil::visualOrderProblem(strings::supportContactLine(typed), groups);
        QVERIFY2(why.isEmpty(), qPrintable(why));
        // ... and as the second paragraph of the real footer, under the support code
        const ToastSpec spec = ErrorPresenter::specFor("security.pin_wrong", -1, typed);
        const QString inFooter = testutil::visualOrderProblem(spec.footer, groups, 1);
        QVERIFY2(inFooter.isEmpty(), qPrintable(inFooter));
    }

    /// A lone group between words is not wrapped (ruling 585's phone rule): the words keep the reading order of right-to-left text, so from the
    /// left the line is «الدعم ١٤ مكتب».
    void aSingleGroupBetweenWordsKeepsTheWordsInReadingOrder() {
        const QString why = testutil::visualOrderProblem(strings::supportContactLine(QStringLiteral("مكتب 14 الدعم")),
                                                         {QStringLiteral("الدعم"), QStringLiteral("١٤"), QStringLiteral("مكتب")}, 0, false);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }

    /// The control: the isolate alone, as the toast had it, DOES swap the groups in Qt's own layout. If this ever stops failing the
    /// fault is gone from Qt and the override is no longer needed; until then it shows that the check above can see the fault.
    void theOldIsolateAloneReallyReversesTheGroupsInQt() {
        const QString old = QStringLiteral("للمساعدة اتصل بالدعم: ") + text::ltrIsolate(text::toArabicIndic(QStringLiteral("055 123 4567")));
        const QString why = testutil::visualOrderProblem(old, {QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")});
        QVERIFY2(!why.isEmpty(), "the old string already reads left to right in Qt: the premise of rulings 581 and 585 is wrong");
    }
};

QTEST_MAIN(TestAppContactOrder)
#include "test_app_contact_order.moc"
