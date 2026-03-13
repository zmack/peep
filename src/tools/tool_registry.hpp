#pragma once

/// @file tool_registry.hpp
/// @brief Registry for all configured tools and their execution logic.
///
/// ToolRegistry stores ToolConfig entries and provides a unified
/// execute_tool() method that shells out the configured command with the
/// parsed JSON arguments substituted as environment variables.

#include "core/types.hpp"

#include <future>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace peep {

/// Central registry for agent tools.
class ToolRegistry {
public:
    ToolRegistry() = default;

    /// Register a single tool. Replaces any previously registered tool
    /// with the same name.
    void register_tool(ToolConfig tool);

    /// Convenience method to bulk-register all tools from a configuration.
    void load_from_config(const std::vector<ToolConfig>& tools);

    /// Look up a tool by its name.
    /// @return The ToolConfig, or std::nullopt if not found.
    [[nodiscard]] std::optional<ToolConfig> find_tool(const std::string& name) const;

    /// Return all registered tools.
    [[nodiscard]] std::vector<ToolConfig> all_tools() const;

    /// Execute a tool asynchronously.
    ///
    /// @param name            The registered tool name.
    /// @param arguments_json  JSON object with parameter values.
    /// @return                A future resolving to the tool's stdout output,
    ///                        or an exception if execution fails / times out.
    std::future<std::string> execute_tool(
        const std::string& name,
        const std::string& arguments_json);

private:
    std::unordered_map<std::string, ToolConfig> tools_;
};

} // namespace peep
