#include "errors/catalogue.h"

#include <QHash>

namespace mithnah::errors {

namespace detail {
/// Defined in messages_ar.cpp: the table itself.
std::vector<Entry> buildEntries();
}  // namespace detail

namespace {

struct Index {
    std::vector<Entry> entries;
    QHash<QString, int> byCode;
    Entry generic;
};

const Index& index() {
    static const Index idx = [] {
        Index i;
        i.entries = detail::buildEntries();
        for (int n = 0; n < static_cast<int>(i.entries.size()); ++n) i.byCode.insert(QString::fromStdString(i.entries[n].code), n);
        const int g = i.byCode.value(QStringLiteral("unknown"), -1);
        if (g >= 0) i.generic = i.entries[g];
        return i;
    }();
    return idx;
}

}  // namespace

const std::vector<Entry>& allEntries() { return index().entries; }

bool hasEntry(const std::string& code) { return code != "unknown" && index().byCode.contains(QString::fromStdString(code)); }

ErrorInfo describe(const std::string& code) {
    const Index& idx = index();
    ErrorInfo info;
    const int n = code == "unknown" ? -1 : idx.byCode.value(QString::fromStdString(code), -1);
    const Entry& e = n >= 0 ? idx.entries[n] : idx.generic;
    info.title = e.title;
    info.hint = e.hint;
    info.supportNumber = e.supportNumber;
    info.known = n >= 0;
    return info;
}

bool hintNamesWhomToContact(const QString& hint) {
    // the party is «الدعم» (glossary G04): «تواصل مع الدعم», «اطلب ... من الدعم»; «رمز الدعم» alone is the code, not a person
    return hint.contains(QStringLiteral("مع الدعم")) || hint.contains(QStringLiteral("من الدعم"));
}

QString supportNumberText(int supportNumber) { return QString::number(supportNumber); }

}  // namespace mithnah::errors
