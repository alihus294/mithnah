// The producer side of the launcher's log (launcher/client/events.h, launcher/README.md section 4b): small stories in which the REAL supervisor and the
// REAL update applier run over the in-memory file system and a scripted host, and whatever they log is written down the way launcher.log holds it
// (time stamp, event line, CR LF). No Qt: tests/unit/launcher/test_launcher_events.cpp compares the result with the files of
// tests/fixtures/launcher/, and the consumers of the log (the rehearsal, the acceptance run, the soak) are tested against those files.
#pragma once

#include <string>
#include <vector>

namespace mithnah::launcher::test {

struct Scenario {
    std::string name;   ///< the fixture is tests/fixtures/launcher/<name>.log
    std::string title;  ///< one line: what happens
    std::string log;    ///< what update\launcher.log would hold after it
    std::vector<std::string> emits;  ///< the event names this story is there for: each must be in `log` (a story that no longer reaches its line is a failure)
    /// Texts (event name and the first key=value pairs) of the log CALLS this story is there for, where one name has several: each must occur in `log`, as
    /// often as it is listed here. A story that stops reaching its call fails, even if another call writes the same name.
    std::vector<std::string> lines;
};

/// Every scenario, in a fixed order. Deterministic: no clock, no random numbers, no real file system.
std::vector<Scenario> runScenarios();

}  // namespace mithnah::launcher::test
