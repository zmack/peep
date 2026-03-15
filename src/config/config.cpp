/// @file config.cpp
/// @brief Implementation of TOML configuration parsing for peep.

#include "config/config.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include <toml++/toml.hpp>

namespace peep {

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

/// Load a system prompt from a TOML table.
///
/// Checks for `system_prompt_file` first (path resolved relative to
/// @p config_dir); falls back to inline `system_prompt`.  Throws if neither
/// is present.  @p context is used in error messages (e.g. "orchestrator").
static std::string load_system_prompt(const toml::table& tbl,
                                      const std::filesystem::path& config_dir,
                                      const std::string& context) {
    if (auto v = tbl.get_as<std::string>("system_prompt_file")) {
        std::filesystem::path file_path{v->get()};
        if (file_path.is_relative()) {
            // Bare filename with no directory: parent_path() is empty, so
            // config_dir / file_path resolves against config_dir (or CWD if
            // the config was given without a directory component).
            file_path = config_dir / file_path;
        }
        std::ifstream ifs{file_path};
        if (!ifs) {
            throw std::runtime_error(
                "Config error: [" + context + "].system_prompt_file: "
                "could not open '" + file_path.string() + "'");
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        return oss.str();
    }

    if (auto v = tbl.get_as<std::string>("system_prompt")) {
        return v->get();
    }

    throw std::runtime_error(
        "Config error: [" + context + "] requires either "
        "'system_prompt' or 'system_prompt_file'");
}

/// Expand a value like "$MY_ENV_VAR" by looking up the environment variable.
/// If the value does not start with '$', it is returned unchanged.
static std::string expand_env(const std::string& value) {
    if (value.empty() || value[0] != '$') {
        return value;
    }
    const std::string var_name = value.substr(1);
    const char* env = std::getenv(var_name.c_str());
    if (env == nullptr) {
        return {}; // env var not set — return empty string
    }
    return std::string{env};
}

// ---------------------------------------------------------------------------
// parse_config
// ---------------------------------------------------------------------------

AppConfig parse_config(const std::string& path) {
    toml::table tbl;
    try {
        tbl = toml::parse_file(path);
    } catch (const toml::parse_error& err) {
        throw std::runtime_error(
            std::string("Failed to parse config file '") + path + "': " + std::string(err.description()));
    }

    const std::filesystem::path config_dir =
        std::filesystem::path(path).parent_path();

    AppConfig cfg;

    // ---- orchestrator -------------------------------------------------------
    if (auto* orch = tbl.get_as<toml::table>("orchestrator")) {
        if (auto v = orch->get_as<std::string>("model")) {
            cfg.orchestrator.model = v->get();
        } else {
            throw std::runtime_error("Config error: [orchestrator].model is required");
        }
        cfg.orchestrator.system_prompt =
            load_system_prompt(*orch, config_dir, "orchestrator");
        if (auto v = orch->get_as<int64_t>("max_history_messages")) {
            cfg.orchestrator.max_history_messages = static_cast<int>(v->get());
        }
        if (auto v = orch->get_as<int64_t>("min_agent_turns")) {
            cfg.orchestrator.min_agent_turns = static_cast<int>(v->get());
        }
    } else {
        throw std::runtime_error("Config error: [orchestrator] section is required");
    }

    // ---- agents -------------------------------------------------------------
    if (auto* agents_arr = tbl.get_as<toml::array>("agents")) {
        for (auto& elem : *agents_arr) {
            auto* agent_tbl = elem.as_table();
            if (!agent_tbl) {
                continue;
            }
            AgentConfig ac;
            if (auto v = agent_tbl->get_as<std::string>("name")) {
                ac.name = v->get();
            } else {
                throw std::runtime_error("Config error: [[agents]] entry missing required field 'name'");
            }
            ac.system_prompt =
                load_system_prompt(*agent_tbl, config_dir, "agents." + ac.name);
            if (auto v = agent_tbl->get_as<std::string>("model")) {
                ac.model = v->get();
            } else {
                throw std::runtime_error(
                    "Config error: [[agents]] entry '" + ac.name + "' missing required field 'model'");
            }
            if (auto v = agent_tbl->get_as<std::string>("description")) {
                ac.description = v->get();
            }
            if (auto v = agent_tbl->get_as<int64_t>("color")) {
                ac.color = static_cast<uint8_t>(v->get());
            }
            cfg.agents.push_back(std::move(ac));
        }
    }

    // ---- tools --------------------------------------------------------------
    if (auto* tools_arr = tbl.get_as<toml::array>("tools")) {
        for (auto& elem : *tools_arr) {
            auto* tool_tbl = elem.as_table();
            if (!tool_tbl) {
                continue;
            }
            ToolConfig tc;
            if (auto v = tool_tbl->get_as<std::string>("name")) {
                tc.name = v->get();
            } else {
                throw std::runtime_error("Config error: [[tools]] entry missing required field 'name'");
            }
            if (auto v = tool_tbl->get_as<std::string>("description")) {
                tc.description = v->get();
            } else {
                throw std::runtime_error(
                    "Config error: [[tools]] entry '" + tc.name + "' missing required field 'description'");
            }
            if (auto v = tool_tbl->get_as<std::string>("parameters_schema")) {
                tc.parameters_schema = v->get();
            }
            if (auto v = tool_tbl->get_as<std::string>("command")) {
                tc.command = v->get();
            }
            if (auto v = tool_tbl->get_as<int64_t>("timeout_seconds")) {
                tc.timeout_seconds = static_cast<int>(v->get());
            }
            if (auto v = tool_tbl->get_as<bool>("confirm_before_execute")) {
                tc.confirm_before_execute = v->get();
            }
            cfg.tools.push_back(std::move(tc));
        }
    }

    // ---- top-level keys (api_key, base_url, session_dir) -------------------
    if (auto v = tbl.get_as<std::string>("api_key")) {
        cfg.api_key = expand_env(v->get());
    }
    // Also allow api_key to be set purely via environment variable
    if (cfg.api_key.empty()) {
        const char* env_key = std::getenv("OPENROUTER_API_KEY");
        if (env_key) {
            cfg.api_key = std::string{env_key};
        }
    }

    if (auto v = tbl.get_as<std::string>("base_url")) {
        cfg.base_url = v->get();
    }
    if (auto v = tbl.get_as<std::string>("session_dir")) {
        cfg.session_dir = v->get();
    }

    return cfg;
}

} // namespace peep
