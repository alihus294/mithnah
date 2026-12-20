// The producer-side test of the launcher's log (rulings 442, 448; launcher/README.md section 4b). No Qt: a plain executable, registered with ctest.
//
//   1. Every name of the table in launcher/client/events.h is written by the real launcher code in at least one story of launcher_scenarios.cpp, and
//      every story writes the names it is there for. A new event with no story, or a story that no longer reaches its line, fails here.
//   2. Every line the stories wrote is a line of launcher.log: stamp, one space, `event=<name>` of the table, CR LF. No other name appears.
//   3. What the stories wrote is, byte for byte, tests/fixtures/launcher/<name>.log, and index.txt lists exactly the stories. Those files are what the
//      consumers of the log are tested against (tools/ci/test/test_launcher_events.py, test_rehearsal*.py, tests/acceptance/test_launcher_log_consumers.py), so
//      nobody types a launcher log line into a test. If the launcher's output changes on purpose:  test_launcher_events --write tests/fixtures/launcher
//      and commit the files.
//
//   test_launcher_events                run the checks (ctest)
//   test_launcher_events --write DIR    write the fixtures into DIR
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "launcher/client/events.h"
#include "launcher_scenarios.h"

#ifndef MITHNAH_FIXTURE_DIR
#error "MITHNAH_FIXTURE_DIR is set by tests/unit/launcher/CMakeLists.txt"
#endif

using mithnah::launcher::test::Scenario;

namespace {

struct Row {
    const char* name;
    bool fault;
};
const Row kTable[] = {
#define MITHNAH_ROW(id, name, kind) {name, std::strcmp(#kind, "Fault") == 0},
    MITHNAH_LAUNCHER_EVENTS(MITHNAH_ROW)
#undef MITHNAH_ROW
};

int failures = 0;
void fail(const std::string& what) {
    ++failures;
    std::cerr << "FAIL: " << what << "\n";
}

bool readFile(const std::string& path, std::string* out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool writeFile(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << data;
    return static_cast<bool>(f);
}

std::string firstDifference(const std::string& want, const std::string& got) {
    std::size_t line = 1, from = 0;
    while (true) {
        const std::size_t a = want.find('\n', from), b = got.find('\n', from);
        const std::string wl = want.substr(from, a == std::string::npos ? std::string::npos : a + 1 - from);
        const std::string gl = got.substr(from, b == std::string::npos ? std::string::npos : b + 1 - from);
        if (wl != gl || a == std::string::npos || b == std::string::npos) {
            auto shown = [](std::string s) {
                for (char& c : s)
                    if (c == '\r' || c == '\n') c = ' ';
                return s;
            };
            return "line " + std::to_string(line) + ": fixture has '" + shown(wl) + "', the launcher wrote '" + shown(gl) + "'";
        }
        from = a + 1;
        ++line;
    }
}

// "YYYY-MM-DDTHH:MM:SS.mmm event=<name>[ ...]\r\n"; returns the name, or "" if the line is not one.
std::string eventOfLine(const std::string& line) {
    if (line.size() < 4 || line.compare(line.size() - 2, 2, "\r\n") != 0) return "";
    static const char kShape[] = "dddd-dd-ddTdd:dd:dd.ddd event=";
    const std::size_t n = sizeof kShape - 1;
    if (line.size() < n + 1) return "";
    for (std::size_t i = 0; i < n; ++i) {
        const bool digit = line[i] >= '0' && line[i] <= '9';
        if (kShape[i] == 'd' ? !digit : line[i] != kShape[i]) return "";
    }
    const std::string rest = line.substr(n, line.size() - n - 2);
    return rest.substr(0, rest.find(' '));
}

std::string indexOf(const std::vector<Scenario>& all) {
    std::string out;
    for (const Scenario& s : all) out += s.name + "\t" + s.title + "\n";
    return out;
}

int writeAll(const std::string& dir, const std::vector<Scenario>& all) {
    for (const Scenario& s : all)
        if (!writeFile(dir + "/" + s.name + ".log", s.log)) {
            std::cerr << "cannot write " << dir << "/" << s.name << ".log\n";
            return 1;
        }
    if (!writeFile(dir + "/index.txt", indexOf(all))) {
        std::cerr << "cannot write " << dir << "/index.txt\n";
        return 1;
    }
    std::cout << "wrote " << all.size() << " logs and index.txt to " << dir << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<Scenario> all = mithnah::launcher::test::runScenarios();
    if (argc == 3 && std::string(argv[1]) == "--write") return writeAll(argv[2], all);
    if (argc != 1) {
        std::cerr << "usage: test_launcher_events [--write DIR]\n";
        return 2;
    }

    // 2, and the names of 1
    std::set<std::string> table, written;
    for (const Row& r : kTable) table.insert(r.name);
    if (table.size() != sizeof kTable / sizeof kTable[0]) fail("a name occurs twice in MITHNAH_LAUNCHER_EVENTS");
    std::set<std::string> names;
    for (const Scenario& s : all) {
        if (!names.insert(s.name).second) fail("two stories are called " + s.name);
        if (s.log.empty()) fail(s.name + ": the story wrote nothing");
        std::size_t from = 0;
        while (from < s.log.size()) {
            const std::size_t nl = s.log.find('\n', from);
            if (nl == std::string::npos) {
                fail(s.name + ": the log does not end with a line end");
                break;
            }
            const std::string line = s.log.substr(from, nl + 1 - from);
            from = nl + 1;
            const std::string name = eventOfLine(line);
            if (name.empty()) fail(s.name + ": not a launcher.log line: " + line);
            else if (!table.count(name)) fail(s.name + ": an event that the table does not list: " + name);
            else written.insert(name);
        }
        for (const std::string& want : s.emits)
            if (!table.count(want)) fail(s.name + ": expects an event that the table does not list: " + want);
            else if (s.log.find(" event=" + want + " ") == std::string::npos && s.log.find(" event=" + want + "\r\n") == std::string::npos)
                fail(s.name + ": the story no longer writes event=" + want);
        std::map<std::string, int> wanted;
        for (const std::string& l : s.lines) ++wanted[l];
        for (const auto& w : wanted) {
            int have = 0;
            for (std::size_t at = s.log.find(w.first); at != std::string::npos; at = s.log.find(w.first, at + 1)) ++have;
            if (have < w.second) fail(s.name + ": the story reaches '" + w.first + "' " + std::to_string(have) + " time(s), it is there for " + std::to_string(w.second));
        }
    }
    // 1
    for (const std::string& n : table)
        if (!written.count(n)) fail("no story makes the launcher write event=" + n + " (add one to tests/unit/launcher/launcher_scenarios.cpp)");

    // The lines of launcher/main.cpp and the stamp of the Win32 Log::line, spelled out: these texts are read by the rehearsal, tests/acceptance and ci.yml
    // (`event=launcher.data_dir source=appdata$`), by old and new launchers alike, so they are pinned here as literals.
    using namespace mithnah::launcher;
    auto same = [](const std::string& have, const std::string& want) {
        if (have != want) fail("a launcher line changed: wanted '" + want + "', built '" + have + "'");
    };
    same(startLine(544), "event=launcher.start splash_painted_ms=544");
    same(dataDirLine("appdata"), "event=launcher.data_dir source=appdata");
    same(dataDirLine("flag"), "event=launcher.data_dir source=flag");
    same(dataDirLine("fallback"), "event=launcher.data_dir source=fallback");
    same(exitLine(0), "event=launcher.exit code=0");
    same(exitLine(2), "event=launcher.exit code=2");
    same(refusedLine("data_dir_not_absolute"), "event=launcher.refused reason=data_dir_not_absolute");
    same(eventLine(event::AppStarted) + " trial=1", "event=app.started trial=1");
    same(stampedLine(2026, 12, 20, 2, 11, 4, 7, "event=stop"), "2026-12-20T02:11:04.007 event=stop\r\n");

    // 3
    const std::string dir = MITHNAH_FIXTURE_DIR;
    for (const Scenario& s : all) {
        std::string have;
        if (!readFile(dir + "/" + s.name + ".log", &have)) fail(s.name + ".log is missing from the fixtures: run test_launcher_events --write tests/fixtures/launcher");
        else if (have != s.log) fail(s.name + ".log differs from what the launcher writes now: " + firstDifference(have, s.log));
    }
    std::string haveIndex;
    if (!readFile(dir + "/index.txt", &haveIndex)) fail("index.txt is missing from the fixtures");
    else if (haveIndex != indexOf(all)) fail("index.txt differs from the stories: " + firstDifference(haveIndex, indexOf(all)));

    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "ok: " << all.size() << " stories write all " << table.size() << " events of the table; the fixtures are what they wrote\n";
    return 0;
}
