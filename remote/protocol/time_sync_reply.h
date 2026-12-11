// How the remote server answers time.sync for each core outcome (README 4.3; Phase 3 ruling 6). Header-only so that the mapping is
// fixed and tested (tests/unit/time/test_time_sync_reply.cpp checks every value against remote-protocol.schema.json) before the
// Phase 5 server exists. The wire shape is the schema's: `time.synced {offsetMs, outcome}` or `error {code}`. There is no "applied"
// (README 4.2): time.sync never changes the clock by itself.
#pragma once

#include "time/time_source.h"

namespace mithnah::remote {

struct TimeSyncReply {
    /// true: reply `time.synced {offsetMs: proposal.deltaMs, outcome}`; false: reply `error {code}`.
    bool synced = false;
    /// `time.synced.outcome` ("ignored" | "wall_confirm" | "suppressed") when synced, else the `error.code`.
    const char* value = "";
};

constexpr TimeSyncReply timeSyncReply(time::ProposalOutcome outcome) {
    switch (outcome) {
    case time::ProposalOutcome::IgnoredSmall: return {true, "ignored"};
    case time::ProposalOutcome::NeedsConfirmation: return {true, "wall_confirm"};
    case time::ProposalOutcome::Suppressed: return {true, "suppressed"};
    case time::ProposalOutcome::RejectedBeforeBuild: return {false, "time_too_early"};
    // Unreachable through the schema (TimeSyncUtcMs caps phoneUtcMs at 2100-01-01); answered like any payload the server refuses.
    case time::ProposalOutcome::RejectedOutOfRange: return {false, "invalid_payload"};
    }
    return {false, "internal"};
}

}  // namespace mithnah::remote
