#pragma once

#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

// True when the path is a regular, non-empty file.
inline bool fileExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && !ec &&
           std::filesystem::file_size(path, ec) > 0 && !ec;
}

// Removes the file (if any) when it goes out of scope.
class TempFile {
public:
    TempFile() = default;
    explicit TempFile(std::string path) : path_(std::move(path)) {}
    ~TempFile() { remove(); }

    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    void reset(std::string path) {
        remove();
        path_ = std::move(path);
    }

    void remove() {
        if (path_.empty()) return;
        std::error_code ec;
        std::filesystem::remove(path_, ec);
        path_.clear();
    }

    const std::string& path() const { return path_; }

private:
    std::string path_;
};
