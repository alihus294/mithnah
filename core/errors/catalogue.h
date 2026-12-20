// Error catalogue (work order 3D, CONVENTIONS section 3: "Users never see developer messages: friendly Arabic text plus a short support
// code; the detail goes to the log").
//
// Every error code a core module can return (`common::Error::code`, "area.reason") has exactly one entry here: an Arabic title (what
// happened), an Arabic hint (what to do) and a support number the operator can read out over the phone. A test (tests/unit/errors)
// scans core/ for code literals and fails when one has no entry, so a new code cannot ship without its message.
//
// Support numbers are written on each row of the table (messages_ar.cpp), never computed from a position, so they stay stable for ever and the same number
// always means the same code in a support call. They are 4 digits, unique (tested), allocated by area:
//   1xxx storage            2xxx time, zones, TZif, POSIX TZ     3xxx Hijri calendar     4xxx prayer times, regions and a pasted position (geo, 42xx)
//   5xxx events, auto-content    6xxx config (3A)    7xxx security, session (3B)    8xxx legacy import, content, slideshow, tracker
//   9xxx logging, diagnostics, updates, and 9000 = a code the catalogue does not know (describe() never fails)
// Titles and hints contain no digits (the digit script is a presentation decision), no developer terms, and pass common::isWallText.
//
// Presentation note for Phase 4: the support number is Latin digits inside right-to-left text; wrap it in an LTR isolate when painting.
#pragma once

#include <QString>
#include <vector>

#include <string>

#include "common/result.h"

namespace mithnah::errors {

struct Entry {
    std::string code;     ///< "area.reason"
    int supportNumber;    ///< 4 digits, see the allocation above
    QString title;        ///< Arabic: what happened
    QString hint;         ///< Arabic: what to do
    /// The message asks nothing of the person, and what it reports ends by itself or is already over (rulings 753, 761-762): a property decided
    /// here, one entry at a time, never read back from the words of the hint. The toast leaves out its "whom to call" line for these when no
    /// support contact is written. Waiting is not asking (pin_check_busy); a lock that needs a deliberate retry is (pin_locked).
    bool needsNoAction = false;
};

struct ErrorInfo {
    QString title;
    QString hint;
    int supportNumber = 9000;
    bool known = false;   ///< false: the generic message of support number 9000 (the log line has the real code)
    bool needsNoAction = false;   ///< see Entry::needsNoAction
};

/// Message for a code. An unknown code gets the generic entry; this never fails.
ErrorInfo describe(const std::string& code);
inline ErrorInfo describe(const common::Error& error) { return describe(error.code); }

/// The number as text ("1004") for the "رمز الدعم" line.
QString supportNumberText(int supportNumber);

/// True when the code has its own entry.
bool hasEntry(const std::string& code);

/// Every entry (tests, a future help page). Order: by support number.
const std::vector<Entry>& allEntries();

}  // namespace mithnah::errors
