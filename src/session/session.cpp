/// @file session.cpp
/// @brief Implementation of the Session class.

#include "session/session.hpp"

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace peep {

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

static std::string generate_id() {
    // Simple pseudo-random hex ID (not cryptographic, but sufficient for
    // local session file naming)
    std::mt19937_64 rng{
        static_cast<uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count())};
    std::uniform_int_distribution<uint64_t> dist;
    std::ostringstream oss;
    oss << std::hex << dist(rng) << dist(rng);
    return oss.str();
}

static std::string iso8601_now() {
    using clock = std::chrono::system_clock;
    auto now    = clock::now();
    auto t      = clock::to_time_t(now);
    std::ostringstream oss;
    oss << std::put_time(std::gmtime(&t), "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

// ---------------------------------------------------------------------------
// Session
// ---------------------------------------------------------------------------

Session::Session()
    : id_(generate_id()), created_at_(iso8601_now()) {}

Session::Session(const std::string& config_path)
    : id_(generate_id()), created_at_(iso8601_now()), config_path_(config_path) {}

Session::Session(Session&& other) noexcept
    : id_(std::move(other.id_)),
      created_at_(std::move(other.created_at_)),
      config_path_(std::move(other.config_path_)),
      conversation_(Conversation::from_json(other.conversation_.to_json())) {}

Session& Session::operator=(Session&& other) noexcept {
    if (this != &other) {
        id_          = std::move(other.id_);
        created_at_  = std::move(other.created_at_);
        config_path_ = std::move(other.config_path_);
        conversation_.clear();
        auto history = other.conversation_.get_history();
        for (auto& msg : history) {
            conversation_.add_message(std::move(msg));
        }
    }
    return *this;
}

void Session::add_message(Message msg) {
    conversation_.add_message(std::move(msg));
}

Conversation& Session::conversation() {
    return conversation_;
}

const Conversation& Session::conversation() const {
    return conversation_;
}

void Session::save(const std::string& path) const {
    nlohmann::json doc;
    doc["id"]          = id_;
    doc["created_at"]  = created_at_;
    doc["config_path"] = config_path_;
    doc["messages"]    = conversation_.to_json();

    std::ofstream ofs(path);
    if (!ofs) {
        throw std::runtime_error("Session::save: cannot open file for writing: " + path);
    }
    ofs << doc.dump(2) << std::endl;
}

Session Session::load(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs) {
        throw std::runtime_error("Session::load: cannot open file: " + path);
    }
    nlohmann::json doc;
    try {
        ifs >> doc;
    } catch (const nlohmann::json::parse_error& e) {
        throw std::runtime_error(
            std::string("Session::load: JSON parse error in '") + path + "': " + e.what());
    }

    Session s;
    s.id_          = doc.value("id", "");
    s.created_at_  = doc.value("created_at", "");
    s.config_path_ = doc.value("config_path", "");

    if (doc.contains("messages")) {
        s.conversation_ = Conversation::from_json(doc["messages"]);
    }
    return s;
}

const std::string& Session::id() const {
    return id_;
}

const std::string& Session::created_at() const {
    return created_at_;
}

} // namespace peep
