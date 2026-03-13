/// @file tool_registry.cpp
/// @brief Stub implementation of ToolRegistry.

#include "tools/tool_registry.hpp"

#include <future>
#include <stdexcept>
#include <string>

namespace peep {

void ToolRegistry::register_tool(ToolConfig tool) {
    std::string name = tool.name;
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

std::future<std::string> ToolRegistry::execute_tool(
    const std::string& name,
    const std::string& /*arguments_json*/) {
    std::promise<std::string> p;
    p.set_exception(std::make_exception_ptr(
        std::runtime_error("ToolRegistry::execute_tool not yet implemented for tool: " + name)));
    return p.get_future();
}

} // namespace peep
