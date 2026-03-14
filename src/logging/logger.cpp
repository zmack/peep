/// @file logger.cpp
/// @brief Implementation of RequestLogger.

#include "logging/logger.hpp"

#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace peep {

void RequestLogger::init(const std::string& session_id, const std::string& log_dir) {
    dir_ = std::filesystem::path(log_dir) / session_id;
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    if (ec) {
        throw std::runtime_error(
            "RequestLogger: cannot create log directory '" +
            dir_.string() + "': " + ec.message());
    }
    open_ = true;
}

int RequestLogger::next_index() {
    return ++counter_;
}

static std::string index_str(int idx) {
    std::ostringstream oss;
    oss << std::setw(3) << std::setfill('0') << idx;
    return oss.str();
}

void RequestLogger::write_request(int index, const std::string& json) {
    if (!open_) return;
    std::ofstream ofs(dir_ / (index_str(index) + "_request.json"));
    if (ofs) ofs << json << '\n';
}

void RequestLogger::write_response(int index, const std::string& body) {
    if (!open_) return;
    std::ofstream ofs(dir_ / (index_str(index) + "_response.txt"));
    if (ofs) ofs << body;
}

} // namespace peep
