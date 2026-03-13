/// @file tool_registry.cpp
/// @brief Implementation of ToolRegistry: registration and execution of tools.
///
/// execute_tool() shells out the configured command via popen(), sets each
/// tool argument as an environment variable (TOOL_ARG_<key>=<value>), and
/// enforces a per-tool timeout by running the popen() call in a separate
/// thread that is abandoned (with an error result) if it takes too long.

#include "tools/tool_registry.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

namespace peep {

// ---------------------------------------------------------------------------
// Registry management
// ---------------------------------------------------------------------------

void ToolRegistry::register_tool(ToolConfig tool) {
    std::string name    = tool.name;
    tools_[std::move(name)] = std::move(tool);
}

void ToolRegistry::load_from_config(const std::vector<ToolConfig>& tools) {
    for (const auto& t : tools) {
        register_tool(t);
    }
}

std::optional<ToolConfig> ToolRegistry::find_tool(const std::string& name) const {
    auto it = tools_.find(name);
    if (it == tools_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<ToolConfig> ToolRegistry::all_tools() const {
    std::vector<ToolConfig> result;
    result.reserve(tools_.size());
    for (const auto& [_, v] : tools_) {
        result.push_back(v);
    }
    return result;
}

// ---------------------------------------------------------------------------
// Tool execution
// ---------------------------------------------------------------------------

/// Build an env-var prefix string for popen().
/// For each JSON key "foo" with string value "bar", we prepend
///   TOOL_ARG_foo=bar
/// to the command so the subprocess can read them from the environment.
static std::string build_env_prefix(const std::string& arguments_json) {
    std::string prefix;
    if (arguments_json.empty()) {
        return prefix;
    }

    try {
        auto j = nlohmann::json::parse(arguments_json);
        if (j.is_object()) {
            for (auto& [key, val] : j.items()) {
                // Convert value to a plain string representation.
                std::string str_val;
                if (val.is_string()) {
                    str_val = val.get<std::string>();
                } else {
                    str_val = val.dump();
                }

                // Shell-escape the value by wrapping in single quotes
                // and replacing any embedded single-quote with '\''.
                std::string escaped;
                escaped.reserve(str_val.size() + 2);
                escaped += '\'';
                for (char c : str_val) {
                    if (c == '\'') {
                        escaped += "'\\''";
                    } else {
                        escaped += c;
                    }
                }
                escaped += '\'';

                prefix += "TOOL_ARG_";
                prefix += key;
                prefix += '=';
                prefix += escaped;
                prefix += ' ';
            }
        }
    } catch (const nlohmann::json::exception&) {
        // Ignore parse errors; the tool will run without env vars.
    }

    return prefix;
}

std::future<std::string> ToolRegistry::execute_tool(
    const std::string& name,
    const std::string& arguments_json) {

    // Look up the tool
    auto opt_tool = find_tool(name);
    if (!opt_tool) {
        std::promise<std::string> p;
        p.set_exception(std::make_exception_ptr(
            std::runtime_error("Tool not found: " + name)));
        return p.get_future();
    }

    ToolConfig tool = std::move(*opt_tool);

    // Build the full shell command: env vars + tool command
    std::string env_prefix = build_env_prefix(arguments_json);
    std::string full_cmd   = env_prefix + tool.command;

    auto promise    = std::make_shared<std::promise<std::string>>();
    auto future     = promise->get_future();
    int timeout_sec = tool.timeout_seconds > 0 ? tool.timeout_seconds : 30;

    // Run popen() in a background thread so we can apply a timeout.
    std::thread([prom = std::move(promise), cmd = std::move(full_cmd), timeout_sec]() mutable {
        // Inner promise/future for the actual popen work.
        auto inner_prom   = std::make_shared<std::promise<std::string>>();
        auto inner_future = inner_prom->get_future();

        std::thread worker([cmd, ip = inner_prom]() mutable {
            try {
                std::string output;
                std::array<char, 4096> buf;

                // popen the command, reading stdout.
                FILE* fp = ::popen(cmd.c_str(), "r");
                if (!fp) {
                    ip->set_exception(std::make_exception_ptr(
                        std::runtime_error("popen failed for command: " + cmd)));
                    return;
                }

                while (std::fgets(buf.data(), static_cast<int>(buf.size()), fp) != nullptr) {
                    output += buf.data();
                }

                int rc = ::pclose(fp);
                if (rc != 0) {
                    // Non-zero exit: include the output plus a note about exit code.
                    output += "\n[exit code: " + std::to_string(rc) + "]";
                }

                ip->set_value(std::move(output));
            } catch (...) {
                ip->set_exception(std::current_exception());
            }
        });
        worker.detach();

        // Wait for the worker with a timeout.
        auto status = inner_future.wait_for(std::chrono::seconds(timeout_sec));
        if (status == std::future_status::timeout) {
            // The worker thread is abandoned (we cannot kill a detached thread
            // cleanly without OS support, but the process will be reaped
            // eventually).  Return a timeout error.
            prom->set_exception(std::make_exception_ptr(
                std::runtime_error("Tool execution timed out after " +
                                   std::to_string(timeout_sec) + " seconds")));
            return;
        }

        // Propagate result or exception.
        try {
            prom->set_value(inner_future.get());
        } catch (...) {
            prom->set_exception(std::current_exception());
        }
    }).detach();

    return future;
}

} // namespace peep
