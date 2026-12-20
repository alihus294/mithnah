// Undo stack of the config (DIRECTOR-VERDICT "Single source of truth"; work order 3A). RAM only, at most 10 entries.
//
// An entry holds the before- and after-values of the UNDOABLE leaves one change touched, never a whole snapshot, so undo restores
// exactly those leaves and can never revert anything else (old defect: undo restored the PIN hash and the kiosk lock).
// Never undoable (an entry leaves them out; a change of only these makes no entry): onboardingCompleted, features.kioskLock.
// Coalescing: a change of the same leaf set as the newest entry, within 2 s of that entry's last edit (real time, Clock::monotonicMs()),
// merges into it (oldest before kept); when the merged after equals the before again, the entry is dropped (no phantom entry).
// The store records only changes that were saved; no-ops and failed saves never reach the stack.
#pragma once

#include <QVector>

#include <cstdint>

#include "config/diff.h"

namespace mithnah::config {

constexpr int kUndoDepth = 10;
constexpr std::int64_t kUndoCoalesceMs = 2000;

/// True for onboardingCompleted and features.kioskLock (security and onboarding fields).
bool isUndoExcluded(const QString& leafKey);

struct UndoEntry {
    std::int64_t atMs = 0;  ///< Clock::monotonicMs() at the last change merged into this entry; never a date
    FlatConfig before;
    FlatConfig after;
    QVector<FieldChange> changes() const;
};

class UndoStack {
public:
    /// Records a saved change (undoable leaves only). Returns false when nothing was recorded.
    bool record(const QVector<FieldChange>& changes, std::int64_t nowMs);
    bool isEmpty() const { return entries_.isEmpty(); }
    int size() const { return entries_.size(); }
    /// Newest last.
    const QVector<UndoEntry>& entries() const { return entries_; }
    const UndoEntry& top() const { return entries_.last(); }
    /// Removes the newest entry (after its undo was saved). The next record() never coalesces into the entry now on top.
    void pop() {
        entries_.removeLast();
        sealed_ = true;
    }
    void clear() {
        entries_.clear();
        sealed_ = false;
    }

private:
    QVector<UndoEntry> entries_;
    bool sealed_ = false;
};

}  // namespace mithnah::config
