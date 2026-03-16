/// @file web_session_store.cpp

#include "web/web_session_store.hpp"

#include <algorithm>
#include <random>
#include <sstream>
#include <iomanip>

namespace peep::web {

// ---------------------------------------------------------------------------
// WebSession
// ---------------------------------------------------------------------------

WebSession::WebSession(const std::string& session_id, AppConfig cfg)
    : id(session_id)
    , config(std::move(cfg))
    , session(id)
    , http_client(config.api_key, config.base_url)
    , observer(std::make_shared<WebObserver>())
{
    tool_registry.load_from_config(config.tools);
    http_client.start();
}

WebSession::~WebSession() {
    observer->close();
    http_client.stop();
}

// ---------------------------------------------------------------------------
// WebSessionStore
// ---------------------------------------------------------------------------

std::string WebSessionStore::generate_id() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<uint64_t> dist;
    std::ostringstream oss;
    oss << std::hex << std::setw(16) << std::setfill('0') << dist(gen);
    return oss.str();
}

std::string WebSessionStore::create(const AppConfig& base_config) {
    const std::string id = generate_id();
    auto ws = std::make_shared<WebSession>(id, base_config);

    std::unique_lock lock(mutex_);
    sessions_[id] = std::move(ws);
    return id;
}

std::shared_ptr<WebSession> WebSessionStore::get(const std::string& id) const {
    std::shared_lock lock(mutex_);
    auto it = sessions_.find(id);
    return it != sessions_.end() ? it->second : nullptr;
}

bool WebSessionStore::remove(const std::string& id) {
    std::unique_lock lock(mutex_);
    return sessions_.erase(id) > 0;
}

std::size_t WebSessionStore::size() const {
    std::shared_lock lock(mutex_);
    return sessions_.size();
}

} // namespace peep::web
