// The launcher's half of the package rules (docs/rebuild/UPDATE-PACKAGE-RULES.md, rulings 446, 447): every row of the shared vectors
// tests/data/update_package_rules.json through the launcher's real code. The device's half is tests/unit/update/test_update_rules.cpp, the
// builder's tests/unit/update/test_update_tools.py. No Qt: a plain executable like test_launcher_events, so it also runs where there is only a
// compiler.
//
//   paths     isSafeRelativePath, and parseManifest of a tree and of a staging list that name the path: equal to "device", never anything else
//   trees     parseManifest of the paths together: equal to "launcher", which is "device" unless the row records the deviation D2
//   limits    parseManifest at each limit (accepted) and one above it (refused)
//   released  every path the project has published is accepted, one by one and as one tree
//
//   test_launcher_rules [vectors.json]
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "launcher/core/formats.h"

#ifndef MITHNAH_RULES_FILE
#define MITHNAH_RULES_FILE ""
#endif

using namespace mithnah::launcher;

namespace {

int failures = 0;
int checks = 0;
void check(bool ok, const std::string& what) {
    ++checks;
    if (ok) return;
    ++failures;
    std::cerr << "FAIL: " << what << "\n";
}

// ---- just enough JSON for the vectors file: objects, arrays, strings with escapes, whole numbers. Anything else is an error. ----
struct Json {
    enum class Kind { None, String, Number, Array, Object } kind = Kind::None;
    std::string text;  // String (UTF-8)
    std::uint64_t number = 0;
    std::vector<Json> items;
    std::map<std::string, Json> members;

    bool has(const std::string& key) const { return members.count(key) != 0; }
    const Json& operator[](const std::string& key) const {
        static const Json none;
        const auto it = members.find(key);
        return it == members.end() ? none : it->second;
    }
};

class Reader {
public:
    explicit Reader(std::string text) : s_(std::move(text)) {}
    bool read(Json* out) {
        if (!value(out)) return false;
        space();
        return at_ == s_.size();
    }

private:
    void space() {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\n' || s_[at_] == '\r' || s_[at_] == '\t')) ++at_;
    }
    bool take(char c) {
        space();
        if (at_ >= s_.size() || s_[at_] != c) return false;
        ++at_;
        return true;
    }
    bool hex4(std::uint32_t* out) {
        if (s_.size() - at_ < 4) return false;
        *out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[at_++];
            std::uint32_t d = 0;
            if (c >= '0' && c <= '9') d = static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') d = static_cast<std::uint32_t>(c - 'a') + 10;
            else return false;
            *out = *out * 16 + d;
        }
        return true;
    }
    static void append(std::uint32_t c, std::string* out) {
        const auto put = [out](std::uint32_t byte) { out->push_back(static_cast<char>(static_cast<unsigned char>(byte))); };
        if (c < 0x80) {
            put(c);
        } else if (c < 0x800) {
            put(0xC0 | (c >> 6));
            put(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            put(0xE0 | (c >> 12));
            put(0x80 | ((c >> 6) & 0x3F));
            put(0x80 | (c & 0x3F));
        } else {
            put(0xF0 | (c >> 18));
            put(0x80 | ((c >> 12) & 0x3F));
            put(0x80 | ((c >> 6) & 0x3F));
            put(0x80 | (c & 0x3F));
        }
    }
    bool string(std::string* out) {
        if (!take('"')) return false;
        while (at_ < s_.size()) {
            const char c = s_[at_++];
            if (c == '"') return true;
            if (c != '\\') {
                out->push_back(c);
                continue;
            }
            if (at_ >= s_.size()) return false;
            const char e = s_[at_++];
            if (e == '"' || e == '\\' || e == '/') out->push_back(e);
            else if (e == 'n') out->push_back('\n');
            else if (e == 'r') out->push_back('\r');
            else if (e == 't') out->push_back('\t');
            else if (e == 'u') {
                std::uint32_t u = 0;
                if (!hex4(&u)) return false;
                if (u >= 0xD800 && u < 0xE000) {  // only a whole pair: a lone surrogate is written as utf8_hex
                    std::uint32_t low = 0;
                    if (u >= 0xDC00 || s_.compare(at_, 2, "\\u") != 0) return false;
                    at_ += 2;
                    if (!hex4(&low) || low < 0xDC00 || low >= 0xE000) return false;
                    u = 0x10000 + ((u - 0xD800) << 10) + (low - 0xDC00);
                }
                append(u, out);
            } else {
                return false;
            }
        }
        return false;
    }
    bool value(Json* out) {
        space();
        if (at_ >= s_.size()) return false;
        const char c = s_[at_];
        if (c == '"') {
            out->kind = Json::Kind::String;
            return string(&out->text);
        }
        if (c >= '0' && c <= '9') {
            out->kind = Json::Kind::Number;
            while (at_ < s_.size() && s_[at_] >= '0' && s_[at_] <= '9') out->number = out->number * 10 + static_cast<std::uint64_t>(s_[at_++] - '0');
            return true;
        }
        if (c == '[') {
            out->kind = Json::Kind::Array;
            ++at_;
            if (take(']')) return true;
            do {
                out->items.emplace_back();
                if (!value(&out->items.back())) return false;
            } while (take(','));
            return take(']');
        }
        if (c == '{') {
            out->kind = Json::Kind::Object;
            ++at_;
            if (take('}')) return true;
            do {
                std::string key;
                if (!string(&key) || !take(':') || out->has(key)) return false;
                if (!value(&out->members[key])) return false;
            } while (take(','));
            return take('}');
        }
        return false;
    }

    std::string s_;
    std::size_t at_ = 0;
};

// The bytes of a "paths" row: "path" (text) or "utf8_hex" (bytes that need not be UTF-8).
bool rowBytes(const Json& row, std::string* out) {
    if (row.has("path") == row.has("utf8_hex")) return false;
    if (row.has("path")) {
        *out = row["path"].text;
        return row["path"].kind == Json::Kind::String;
    }
    const std::string& hex = row["utf8_hex"].text;
    if (hex.empty() || hex.size() % 2 != 0 || hex.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    for (std::size_t i = 0; i < hex.size(); i += 2)
        out->push_back(static_cast<char>(static_cast<unsigned char>(std::stoi(hex.substr(i, 2), nullptr, 16))));
    return true;
}

bool verdict(const Json& v, bool* accept) {
    *accept = v.text == "accept";
    return v.text == "accept" || v.text == "refuse";
}

std::string shown(const std::string& bytes) {
    std::string out;
    char buf[8];
    for (const char c : bytes) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7F) {
            out.push_back(c);
        } else {
            std::snprintf(buf, sizeof(buf), "\\x%02x", static_cast<unsigned>(u));
            out += buf;
        }
    }
    return "'" + out + "'";
}

const std::string kHash(128, 'a');
std::string line(const std::string& path, std::uint64_t size = 1) { return "file " + kHash + " " + std::to_string(size) + " " + path + "\n"; }
bool treeOk(const std::string& lines) { return parseManifest("mithnah-tree 1\nversion 1.2.3\n" + lines, ManifestKind::Tree).ok(); }
bool stagingOk(const std::string& lines) { return parseManifest("mithnah-staging 1\nversion 1.2.3\nbase 1.2.2\n" + lines, ManifestKind::Staging).ok(); }

std::string manyFiles(std::uint64_t n, std::uint64_t size = 1) {
    std::string out;
    for (std::uint64_t i = 0; i < n; ++i) out += line("f" + std::to_string(i), size);
    return out;
}

void paths(const Json& rows) {
    for (const Json& row : rows.items) {
        std::string path;
        bool accept = false;
        if (!rowBytes(row, &path) || !verdict(row["device"], &accept)) {
            check(false, "unreadable row of paths");
            continue;
        }
        check(!row.has("launcher"), shown(path) + ": a path row has no launcher deviation");
        const std::string what = row["rule"].text + " " + shown(path) + " must be " + (accept ? "accepted" : "refused");
        check(isSafeRelativePath(path) == accept, "isSafeRelativePath: " + what);
        check(treeOk(line(path)) == accept, "parseManifest (tree): " + what);
        check(stagingOk(line(path)) == accept, "parseManifest (staging): " + what);
    }
}

void trees(const Json& rows) {
    for (const Json& row : rows.items) {
        bool accept = false;
        std::string lines, names;
        for (const Json& p : row["paths"].items) {
            lines += line(p.text);
            names += " " + shown(p.text);
        }
        if (lines.empty() || !verdict(row.has("launcher") ? row["launcher"] : row["device"], &accept)) {
            check(false, "unreadable row of trees");
            continue;
        }
        check(treeOk(lines) == accept, "tree: " + row["rule"].text + names + " must be " + (accept ? "accepted" : "refused"));
        check(stagingOk(lines) == accept, "staging: " + row["rule"].text + names + " must be " + (accept ? "accepted" : "refused"));
    }
}

// All that isSafeRelativePath takes after "a~", over every code point of the BMP that can stand in a path: refused are exactly the ten digits after
// each zero of the list.
void tildeSweep(const Json& zeros) {
    std::map<std::uint32_t, bool> digit;
    for (const Json& z : zeros.items) {
        const std::uint32_t zero = static_cast<std::uint32_t>(std::stoul(z.text, nullptr, 16));
        for (std::uint32_t i = 0; i < 10; ++i) digit[zero + i] = true;
    }
    check(digit.size() == 370, "bmp_decimal_zeros: 37 runs of ten");
    int wrong = 0;
    for (std::uint32_t c = 0x80; c < 0x10000; ++c) {
        if (c >= 0xD800 && c < 0xE000) continue;
        std::string path = "a~";
        if (c >= 0x800) {
            path += static_cast<char>(static_cast<unsigned char>(0xE0 | (c >> 12)));
            path += static_cast<char>(static_cast<unsigned char>(0x80 | ((c >> 6) & 0x3F)));
        } else {
            path += static_cast<char>(static_cast<unsigned char>(0xC0 | (c >> 6)));
        }
        path += static_cast<char>(static_cast<unsigned char>(0x80 | (c & 0x3F)));
        if (isSafeRelativePath(path) == (digit.count(c) != 0)) ++wrong;
    }
    check(wrong == 0, "a~<c>: " + std::to_string(wrong) + " code points of the BMP are judged wrongly");
}

void limits(const Json& l) {
    const std::uint64_t files = l["files"].number, file = l["file_bytes"].number, tree = l["tree_bytes"].number;
    if (files == 0 || file == 0 || tree < file || tree % file != 0) {
        check(false, "unreadable limits");
        return;
    }
    check(treeOk(manyFiles(files)) && stagingOk(manyFiles(files)), "L1: the limit of files must be accepted");
    check(!treeOk(manyFiles(files + 1)) && !stagingOk(manyFiles(files + 1)), "L1: one file more must be refused");
    check(!treeOk(""), "L1: no file must be refused");
    check(treeOk(line("a", file)) && treeOk(line("a", 0)), "L2: 0 bytes and the limit of one file must be accepted");
    check(!treeOk(line("a", file + 1)) && !stagingOk(line("a", file + 1)), "L2: one byte more must be refused");
    check(!treeOk(line("a", 999999999999ULL)), "L2: the largest 12-digit size must be refused");
    const std::uint64_t n = tree / file;
    check(treeOk(manyFiles(n, file)), "L3: the limit of the tree must be accepted");
    check(!treeOk(manyFiles(n, file) + line("last", 1)) && !stagingOk(manyFiles(n, file) + line("last", 1)), "L3: one byte more must be refused");
    // 17 files of the limit are more than 2^32 bytes: a 32-bit sum would wrap round to a small number
    check(!treeOk(manyFiles(17, file)), "L3: more than 4 GiB must be refused");
}

void released(const Json& rows) {
    std::string all;
    for (const Json& p : rows.items) {
        check(isSafeRelativePath(p.text), "released path " + shown(p.text) + " must be accepted");
        all += line(p.text);
    }
    check(treeOk(all) && stagingOk(all), "the released paths must be one good tree");
}

}  // namespace

int main(int argc, char** argv) {
    const std::string file = argc > 1 ? argv[1] : MITHNAH_RULES_FILE;
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Json v;
    if (!in || !Reader(text).read(&v) || v["format"].number != 1) {
        std::cerr << "cannot read the vectors " << file << "\n";
        return 2;
    }
    const std::size_t nPaths = v["paths"].items.size(), nTrees = v["trees"].items.size(), nReleased = v["released"]["paths"].items.size();
    check(nPaths > 0 && nTrees > 0 && nReleased > 0, "no group of the vectors is empty");
    paths(v["paths"]);
    trees(v["trees"]);
    tildeSweep(v["bmp_decimal_zeros"]);
    limits(v["limits"]);
    released(v["released"]["paths"]);
    std::cout << "test_launcher_rules: " << nPaths << " paths, " << nTrees << " trees, " << nReleased << " released paths, " << checks << " checks, "
              << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
