// A big read-only file that several threads can read from.
#pragma once
#include "image.h"
#include <filesystem>
#include <fstream>
#include <mutex>

class BigFile {
public:
    explicit BigFile(const std::filesystem::path& p) : f_(p, std::ios::binary) {
        if (f_) { f_.seekg(0, std::ios::end); size_ = uint64_t(std::streamoff(f_.tellg())); }
    }
    bool ok() const { return bool(f_); }
    uint64_t size() const { return size_; }
    Bytes read(uint64_t off, uint64_t n) {
        if (off > size_ || n > size_ - off) throw Error("the file is damaged or cut short");
        Bytes b(static_cast<size_t>(n));
        std::lock_guard<std::mutex> l(m_);
        f_.clear();
        f_.seekg(std::streamoff(off));
        f_.read(reinterpret_cast<char*>(b.data()), std::streamsize(n));
        if (!f_ && n) throw Error("the file could not be read");
        return b;
    }
private:
    std::ifstream f_;
    uint64_t size_ = 0;
    std::mutex m_;
};
