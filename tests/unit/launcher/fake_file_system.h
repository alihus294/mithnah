// In-memory FileSystem for the launcher tests, with fault injection at the N-th mutating operation:
//   CutBefore  power cut: the operation does not happen, the process is dead (every later mutating call fails)
//   CutAfter   power cut: the operation happened, then the process died
//   Torn       power cut in the middle of the operation: removeTree removes about half of the files, copyFile leaves half the bytes,
//              the atomic writes leave a half-written temp file next to the target and do not touch the target, rename stays atomic
//   FailOnce   the operation fails without effect (sharing violation, disk full) and the process goes on
// `afterOp` runs after every mutating operation that changed something (the invariant oracle hooks in here).
#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "launcher/core/file_system.h"
#include "launcher/core/formats.h"
#include "launcher/core/sha512.h"

namespace mithnah::launcher::test {

// The launcher's two clocks in the tests, and the marker an app writes `ago` ms before that moment (README section 3b, written out
// here by hand: the independent statement of the format).
inline constexpr std::int64_t kTestUtcMs = 1900000000000;
inline constexpr std::int64_t kTestUptimeMs = 86400000;
inline ArmClock armNow() { return ArmClock{kTestUtcMs, kTestUptimeMs}; }
inline std::string armedText(const std::string& version, std::int64_t utcAgo = 1000, std::int64_t uptimeAgo = 1000) {
    return "mithnah-armed 1\nversion " + version + "\nutc_ms " + std::to_string(kTestUtcMs - utcAgo) + "\nuptime_ms " +
           std::to_string(kTestUptimeMs - uptimeAgo) + "\n";
}

class FakeFileSystem : public FileSystem {
public:
    enum class Fault { None, CutBefore, CutAfter, Torn, FailOnce };

    std::map<std::string, std::string> files;  // full path -> bytes
    std::set<std::string> dirs;                // explicit directories (parents of files are implicit)

    int ops = 0;  // mutating operations attempted so far
    int faultAt = -1;
    Fault fault = Fault::None;
    bool dead = false;
    std::vector<std::string> opLog;
    std::function<void(const std::string&)> afterOp;
    std::string failPrefix;  // every mutating operation whose description starts with this fails (persistent I/O error)
    std::set<std::string> unreadable;             // these files are there but cannot be read (locked, bad sector)
    std::uint64_t freeSpace = 1ull << 40;         // what freeBytes() answers; kFreeUnknown: an error
    static constexpr std::uint64_t kFreeUnknown = ~0ull;
    std::set<std::string> failOps;  // the same for whole descriptions, several at once
    std::set<std::string> failPrefixes;  // the same as failPrefix, several at once

    void revive() {
        dead = false;
        fault = Fault::None;
        faultAt = -1;
    }

    // ---------------- reads ----------------
    bool exists(const std::string& p) override { return files.count(p) || isDirectory(p); }
    bool isDirectory(const std::string& p) override {
        if (dirs.count(p)) return true;
        const std::string prefix = p + "/";
        auto it = files.lower_bound(prefix);
        if (it != files.end() && it->first.compare(0, prefix.size(), prefix) == 0) return true;
        auto d = dirs.lower_bound(prefix);
        return d != dirs.end() && d->compare(0, prefix.size(), prefix) == 0;
    }
    common::Result<std::vector<std::string>> listFiles(const std::string& dir, bool recursive) override {
        if (!isDirectory(dir)) return common::Error{"fake.not_found", dir};
        std::vector<std::string> out;
        const std::string prefix = dir + "/";
        for (auto it = files.lower_bound(prefix); it != files.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it) {
            const std::string rel = it->first.substr(prefix.size());
            if (!recursive && rel.find('/') != std::string::npos) continue;
            out.push_back(rel);
        }
        return out;
    }
    common::Result<std::string> readFile(const std::string& p) override {
        auto it = files.find(p);
        if (it == files.end()) return common::Error{"fake.not_found", p};
        if (unreadable.count(p)) return common::Error{"fake.unreadable", p};
        return it->second;
    }
    common::Result<std::string> sha512File(const std::string& p, unsigned long long* size) override {
        auto it = files.find(p);
        if (it == files.end()) return common::Error{"fake.not_found", p};
        if (unreadable.count(p)) return common::Error{"fake.unreadable", p};
        Sha512 h;
        h.update(it->second.data(), it->second.size());
        *size = it->second.size();
        return h.finishHex();
    }
    common::Result<std::uint64_t> freeBytes(const std::string&) override {
        if (freeSpace == kFreeUnknown) return common::Error{"fake.free_space", "unknown"};
        return freeSpace;
    }

    // ---------------- mutating ----------------
    common::Status makeDirectories(const std::string& p) override {
        Fault f;
        if (!begin("mkdir " + p, &f)) return fail();
        if (f == Fault::CutBefore) return die();
        if (f == Fault::FailOnce) return injected();
        for (std::size_t s = p.find('/', 1); s != std::string::npos; s = p.find('/', s + 1)) dirs.insert(p.substr(0, s));
        dirs.insert(p);
        return end(f);
    }
    common::Status removeTree(const std::string& p) override {
        Fault f;
        if (!begin("rm " + p, &f)) return fail();
        if (f == Fault::CutBefore) return die();
        if (f == Fault::FailOnce) return injected();
        std::vector<std::string> victims;
        if (files.count(p)) victims.push_back(p);
        const std::string prefix = p + "/";
        for (auto it = files.lower_bound(prefix); it != files.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
            victims.push_back(it->first);
        if (f == Fault::Torn) {
            for (std::size_t i = 0; i < (victims.size() + 1) / 2; ++i) files.erase(victims[i]);
            changed();
            return die();
        }
        for (const std::string& v : victims) files.erase(v);
        for (auto it = dirs.begin(); it != dirs.end();)
            it = (*it == p || it->compare(0, prefix.size(), prefix) == 0) ? dirs.erase(it) : std::next(it);
        return end(f);
    }
    common::Status rename(const std::string& from, const std::string& to) override {
        Fault f;
        if (!begin("mv " + from + " " + to, &f)) return fail();
        if (f == Fault::CutBefore || f == Fault::Torn) return die();  // rename is atomic: torn = did not happen
        if (f == Fault::FailOnce) return injected();
        if (!exists(from) || exists(to)) return common::Status::failure("fake.rename", from + " -> " + to);
        std::map<std::string, std::string> moved;
        const std::string prefix = from + "/";
        for (auto it = files.begin(); it != files.end();) {
            if (it->first == from) {
                moved[to] = it->second;
                it = files.erase(it);
            } else if (it->first.compare(0, prefix.size(), prefix) == 0) {
                moved[to + it->first.substr(from.size())] = it->second;
                it = files.erase(it);
            } else {
                ++it;
            }
        }
        std::set<std::string> movedDirs;
        for (auto it = dirs.begin(); it != dirs.end();) {
            if (*it == from || it->compare(0, prefix.size(), prefix) == 0) {
                movedDirs.insert(to + it->substr(from.size()));
                it = dirs.erase(it);
            } else {
                ++it;
            }
        }
        files.insert(moved.begin(), moved.end());
        dirs.insert(movedDirs.begin(), movedDirs.end());
        return end(f);
    }
    common::Status copyFile(const std::string& from, const std::string& to) override {
        Fault f;
        if (!begin("cp " + from + " " + to, &f)) return fail();
        if (f == Fault::CutBefore) return die();
        if (f == Fault::FailOnce) return injected();
        auto it = files.find(from);
        if (it == files.end() || !isDirectory(parentOf(to))) return common::Status::failure("fake.copy", from);
        if (f == Fault::Torn) {
            files[to] = it->second.substr(0, it->second.size() / 2);
            changed();
            return die();
        }
        files[to] = it->second;
        return end(f);
    }
    common::Status copyFileReplace(const std::string& from, const std::string& to) override {
        Fault f;
        if (!begin("cpr " + from + " " + to, &f)) return fail();
        if (f == Fault::CutBefore) return die();
        if (f == Fault::FailOnce) return injected();
        auto it = files.find(from);
        if (it == files.end() || !isDirectory(parentOf(to))) return common::Status::failure("fake.copy", from);
        if (f == Fault::Torn) {
            files[to + ".launcher-tmp"] = it->second.substr(0, it->second.size() / 2);
            changed();
            return die();
        }
        files[to] = it->second;
        return end(f);
    }
    common::Status writeFileAtomic(const std::string& p, const std::string& data) override {
        Fault f;
        if (!begin("write " + p, &f)) return fail();
        if (f == Fault::CutBefore) return die();
        if (f == Fault::FailOnce) return injected();
        if (!isDirectory(parentOf(p))) return common::Status::failure("fake.write", p);
        if (f == Fault::Torn) {
            files[p + ".launcher-tmp"] = data.substr(0, data.size() / 2);
            changed();
            return die();
        }
        files[p] = data;
        return end(f);
    }

    static std::string parentOf(const std::string& p) {
        const std::size_t s = p.rfind('/');
        return s == std::string::npos ? std::string() : p.substr(0, s);
    }

private:
    // Returns false if the process is dead. Sets *f to the fault that applies to THIS operation.
    bool begin(const std::string& what, Fault* f) {
        *f = Fault::None;
        if (dead) return false;
        const int index = ops++;
        opLog.push_back(what);
        if (index == faultAt) *f = fault;
        if (!failPrefix.empty() && what.compare(0, failPrefix.size(), failPrefix) == 0) *f = Fault::FailOnce;
        if (failOps.count(what)) *f = Fault::FailOnce;
        for (const std::string& p : failPrefixes)
            if (what.compare(0, p.size(), p) == 0) *f = Fault::FailOnce;
        return true;
    }
    common::Status fail() { return common::Status::failure("fake.dead", "process is dead"); }
    common::Status die() {
        dead = true;
        return fail();
    }
    void changed() {
        if (afterOp) afterOp(opLog.back());
    }
    common::Status injected() { return common::Status::failure("fake.injected", opLog.back()); }
    common::Status end(Fault f) {
        changed();
        if (f == Fault::CutAfter) return die();
        return common::Status::success();
    }
};

}  // namespace mithnah::launcher::test
