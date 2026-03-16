#pragma once

/// @file temp_file.hpp
/// @brief RAII helper that creates a temporary file and removes it on destruction.

#include <cstdio>
#include <filesystem>
#include <unistd.h>
#include <fstream>
#include <stdexcept>
#include <string>

namespace peep::test {

class TempFile {
public:
    /// Create a temp file with the given content.
    explicit TempFile(const std::string& content = "") {
        char tmpl[] = "/tmp/peep_test_XXXXXX";
        int fd = ::mkstemp(tmpl);
        if (fd == -1) throw std::runtime_error("mkstemp failed");
        ::close(fd);
        path_ = tmpl;
        if (!content.empty()) {
            std::ofstream f{path_};
            f << content;
        }
    }

    ~TempFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    TempFile(const TempFile&)            = delete;
    TempFile& operator=(const TempFile&) = delete;

    const std::string& path() const { return path_; }

private:
    std::string path_;
};

} // namespace peep::test
