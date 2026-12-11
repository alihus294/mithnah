#include "config/undo.h"

namespace mithnah::config {

bool isUndoExcluded(const QString& leafKey) {
    return leafKey == QLatin1String("onboardingCompleted") || leafKey == QLatin1String("features.kioskLock");
}

QVector<FieldChange> UndoEntry::changes() const {
    QVector<FieldChange> out;
    for (auto it = before.begin(); it != before.end(); ++it) out.append(FieldChange{it.key(), it.value(), after.value(it.key())});
    return out;
}

bool UndoStack::record(const QVector<FieldChange>& changes, common::UtcMs now) {
    FlatConfig before;
    FlatConfig after;
    for (const FieldChange& c : changes) {
        if (isUndoExcluded(c.key)) continue;
        before.insert(c.key, c.before);
        after.insert(c.key, c.after);
    }
    if (before.isEmpty()) return false;

    const bool mayCoalesce = !sealed_;
    sealed_ = false;
    if (mayCoalesce && !entries_.isEmpty()) {
        UndoEntry& last = entries_.last();
        const std::int64_t age = common::diffMs(now, last.at);
        // A clock that went backwards (age < 0) never coalesces: the window is unknowable.
        if (last.before.keys() == before.keys() && age >= 0 && age <= kUndoCoalesceMs) {
            last.after = after;
            last.at = now;
            if (last.after == last.before) entries_.removeLast();
            return true;
        }
    }
    entries_.append(UndoEntry{now, before, after});
    while (entries_.size() > kUndoDepth) entries_.removeFirst();
    return true;
}

}  // namespace mithnah::config
