// SHA-512 (FIPS 180-4), streaming. The launcher re-hashes every file of a tree it builds; it links nothing but system DLLs, so it has
// its own small implementation instead of 6B's vendored Monocypher (tested against the FIPS 180-4 / NIST CAVP vectors).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace mithnah::launcher {

class Sha512 {
public:
    Sha512();
    void update(const void* data, std::size_t size);
    /// 128 lowercase hex digits. The object must not be updated afterwards.
    std::string finishHex();

    static std::string hex(const std::string& bytes);

private:
    void block(const unsigned char* p);
    std::uint64_t h_[8];
    unsigned char buf_[128];
    std::size_t used_ = 0;
    std::uint64_t totalBytes_ = 0;
};

}  // namespace mithnah::launcher
