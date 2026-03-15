/// @file tool_executor.cpp
/// @brief Implementation of execute_tool_calls().

#include "tools/tool_executor.hpp"

#include <string>

namespace peep {

void execute_tool_calls(const std::string&           agent_name,
                        const std::vector<ToolCall>& calls,
                        ToolRegistry&                tools,
                        Session&                     session,
                        IConversationObserver&        observer) {
    for (const auto& tc : calls) {
        auto tool_cfg = tools.find_tool(tc.function_name);
        if (tool_cfg && tool_cfg->confirm_before_execute) {
            if (!observer.on_tool_confirm(tc.function_name, tc.arguments)) {
                Message skip_msg;
                skip_msg.role         = "tool";
                skip_msg.content      = "Tool execution was declined by the user.";
                skip_msg.agent_name   = agent_name;
                skip_msg.tool_call_id = tc.id;
                session.add_message(std::move(skip_msg));
                observer.on_tool_result("Tool execution was declined by the user.");
                continue;
            }
        }

        observer.on_tool_executing(tc.function_name, tc.arguments);

        std::string result;
        try {
            auto fut = tools.execute_tool(tc.function_name, tc.arguments);
            result   = fut.get();
        } catch (const std::exception& ex) {
            result = std::string("Tool error: ") + ex.what();
        }

        Message tool_msg;
        tool_msg.role         = "tool";
        tool_msg.content      = result;
        tool_msg.agent_name   = agent_name;
        tool_msg.tool_call_id = tc.id;
        session.add_message(std::move(tool_msg));

        observer.on_tool_result(result);
    }
}

} // namespace peep
