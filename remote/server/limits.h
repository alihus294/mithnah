// Every number of remote/protocol/README.md section 7 in one place, so a test can shorten a timer and a reader can compare with the
// README. Production uses the defaults unchanged.
#pragma once

#include <QtGlobal>

#include "time/time_source.h"   // kProposalLifetimeMs: the one owner of the length of a time proposal (ruling 554)

namespace mithnah::remote {

struct RemoteLimits {
    // 7.1 sizes
    int maxHeadBytes = 8 * 1024;
    int maxHeaderLines = 64;
    quint64 maxMessageBytes = 8 * 1024;
    // 7.3 connections and timers
    int headTimeoutMs = 5000;           ///< the whole request head, from accept
    int authTimeoutMs = 5000;           ///< the auth message, also from accept (S7)
    int servedTimeoutMs = 10000;        ///< a plain HTTP response must be written by then
    int maxPreAuthPerIp = 4;
    int maxPreAuthTotal = 16;
    int maxAuthed = 8;
    int maxAuthedPerDevice = 2;
    int idleMs = 60000;                 ///< no client message for this long: may be evicted
    int pingIntervalMs = 15000;         ///< dropped after two intervals without a message or a pong, or without reading what waits for it
    qint64 maxQueuedBytes = 512 * 1024; ///< S6: bytesToWrite() above this aborts the connection
    qint64 pushWatermarkBytes = 32 * 1024;  ///< a state push waits (and is coalesced) while more than this is still unsent
    int closeLingerMs = 2000;           ///< a closing socket that does not finish by then is aborted
    /// Connections in their close handshake at once; they hold no other place (ruling 412). 16, as many as pre-auth connections in
    /// total: at most 16 read buffers of 64 KiB and 16 sockets more. Beyond it, the oldest closing connection of the address holding the
    /// most is aborted, the eviction rule of README 7.3 (ruling 452).
    int maxClosing = 16;
    // 7.2 rates (per authenticated connection)
    double allRatePerSec = 10, allBurst = 20;
    double searchRatePerSec = 3, searchBurst = 5;
    double settingsRatePerSec = 1, settingsBurst = 2;
    double timeSyncRatePerSec = 0.1, timeSyncBurst = 1;
    int maxRefusedPer10Sec = 100;       ///< more than this: close 4429
    int maxBadPerMinute = 10;           ///< this many bad messages within 60 s: close 4400 (S12)
    // 3.4 pre-auth failures per source address
    int ipFailures = 5;
    qint64 ipWindowMs = 10 * 60 * 1000;
    qint64 ipBackoffFirstMs = 30 * 1000;
    qint64 ipBackoffMaxMs = 15 * 60 * 1000;
    // 3.2 pairing
    qint64 pairSecretMs = 2 * 60 * 1000;  ///< on the wall; a QR token that time replaced is accepted for one more (ruling 726), the code is not
    int pairCodeAttempts = 5;
    qint64 pairScreenMs = 10 * 60 * 1000;
    int codeTripFailures = 30;          ///< more than this many wrong codes ...
    qint64 codeTripWindowMs = 10 * 60 * 1000;  ///< ... within this window
    qint64 codeTripBlockMs = 60 * 1000;
    // 4.3 time.sync
    /// The life of a phone's time question is core/time's (ruling 554): the number is written there and taken from there, never twice. Valid through
    /// this many ms inclusive, so the server expires a proposal at `age > timeConfirmMs` (README 4.3, ruling 564). A test fails if a default can differ.
    int timeConfirmMs = static_cast<int>(mithnah::time::TimeSource::kProposalLifetimeMs);
    // 4.4 location.setCoords (phase 7 ruling 193): the wall's confirmation prompt goes away unanswered after this long
    int locationConfirmMs = 60 * 1000;
    /// After a decline or an expiry, that device's next coordinates are answered `suppressed` for this long (ruling 202).
    qint64 locationQuietMs = 60 * 1000;
    // S10
    int addressPollMs = 8000;
    int portAttempts = 10;
    int maxAcceptsPerTurn = 16;  ///< per listening address and event-loop turn; the rest waits for the next one
    int acceptRetryMs = 100;  ///< after the OS refused to hand over a connection (out of handles)
};

}  // namespace mithnah::remote
