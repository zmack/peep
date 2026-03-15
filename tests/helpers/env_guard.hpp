#pragma once

/// @file env_guard.hpp
/// @brief RAII helper that saves/restores (or unsets) an environment variable.

#include <cstdlib>
#include <optional>
#include <string>

namespace peep::test {

class EnvGuard {
public:
    explicit EnvGuard(const std::string& key) : key_(key) {
        const char* v = ::getenv(key.c_str());
        if (v) original_ = v;
    }

    ~EnvGuard() {
        if (original_) {
            ::setenv(key_.c_str(), original_->c_str(), /*overwrite=*/1);
        } else {
            ::unsetenv(key_.c_str());
        }
    }

    EnvGuard(const EnvGuard&)            = delete;
    EnvGuard& operator=(const EnvGuard&) = delete;

    void set(const std::string& value) {
        ::setenv(key_.c_str(), value.c_str(), /*overwrite=*/1);
    }

    void unset() {
        ::unsetenv(key_.c_str());
    }

private:
    std::string                key_;
    std::optional<std::string> original_;
};

} // namespace peep::test
