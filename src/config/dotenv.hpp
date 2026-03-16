#pragma once

/// @file dotenv.hpp
/// @brief Minimal .env file loader.
///
/// Reads key=value pairs from a file and calls setenv() for any key that is
/// not already present in the process environment.  This means real env vars
/// always win over the .env file, matching standard dotenv behaviour.
///
/// Supported syntax:
///   KEY=value          plain value
///   KEY="value"        double-quoted (quotes stripped, no escape sequences)
///   KEY='value'        single-quoted (quotes stripped, literal contents)
///   # comment          ignored
///   (blank lines)      ignored

#include <cstdlib>
#include <fstream>
#include <string>

namespace peep {

/// Load @p path as a .env file.  Silently does nothing if the file does not
/// exist.  Keys already set in the environment are not overwritten.
inline void load_dotenv(const std::string& path = ".env") {
    std::ifstream f{path};
    if (!f) return;

    std::string line;
    while (std::getline(f, line)) {
        // Strip leading whitespace
        auto start = line.find_first_not_of(" \t");
        if (start == std::string::npos) continue;
        line = line.substr(start);

        // Skip comments and blank lines
        if (line.empty() || line[0] == '#') continue;

        // Find '='
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key   = line.substr(0, eq);
        std::string value = line.substr(eq + 1);

        // Strip trailing whitespace from key
        auto kend = key.find_last_not_of(" \t");
        if (kend == std::string::npos) continue;
        key = key.substr(0, kend + 1);
        if (key.empty()) continue;

        // Strip inline comments from value (only outside quotes)
        // Strip surrounding quotes
        if (value.size() >= 2 &&
            ((value.front() == '"'  && value.back() == '"') ||
             (value.front() == '\'' && value.back() == '\''))) {
            value = value.substr(1, value.size() - 2);
        } else {
            // Strip trailing whitespace / inline comment for unquoted values
            auto hash = value.find(" #");
            if (hash != std::string::npos) value = value.substr(0, hash);
            auto vend = value.find_last_not_of(" \t\r");
            if (vend != std::string::npos) value = value.substr(0, vend + 1);
        }

        // Don't overwrite an existing env var
        if (::getenv(key.c_str()) == nullptr) {
            ::setenv(key.c_str(), value.c_str(), /*overwrite=*/0);
        }
    }
}

} // namespace peep
