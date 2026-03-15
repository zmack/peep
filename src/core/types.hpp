#pragma once

/// @file types.hpp
/// @brief Shared data types for the peep multi-agent CLI application.

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace peep {

// ---------------------------------------------------------------------------
// Tool / Agent configuration types
// ---------------------------------------------------------------------------

/// Represents a single tool call made by an LLM.
struct ToolCall {
    std::string id;            ///< Unique ID for this tool call (from the model)
    std::string function_name; ///< Name of the function/tool to invoke
    std::string arguments;     ///< JSON-encoded argument string
};

/// A single message in a conversation (user, assistant, tool, system …)
struct Message {
    std::string role;                          ///< "user", "assistant", "tool", "system"
    std::string content;                       ///< Text content of the message
    std::string agent_name;                    ///< Name of the agent that produced this message
    std::string timestamp;                     ///< ISO-8601 timestamp string
    std::optional<std::string> tool_call_id;   ///< Set when role == "tool"
    std::optional<std::vector<ToolCall>> tool_calls; ///< Set when the assistant calls tools
};

/// Per-agent configuration loaded from TOML.
struct AgentConfig {
    std::string name;          ///< Unique agent identifier
    std::string system_prompt; ///< System prompt sent before the conversation
    std::string model;         ///< OpenRouter model identifier
    std::string description;   ///< Human-readable description used by orchestrator
    uint8_t color{0};          ///< FTXUI Color::Palette16 index for display
};

/// Per-tool configuration loaded from TOML.
struct ToolConfig {
    std::string name;              ///< Tool name (must match what the model outputs)
    std::string description;       ///< Tool description provided to the model
    std::string parameters_schema; ///< JSON Schema string describing the tool parameters
    std::string command;           ///< Shell command template to execute the tool
    int timeout_seconds{30};       ///< Max execution time in seconds
    bool confirm_before_execute{false}; ///< Prompt the user before running
};

/// Orchestrator configuration loaded from TOML.
struct OrchestratorConfig {
    std::string model;                   ///< Model used for orchestration decisions
    std::string system_prompt;           ///< System prompt for the orchestrator
    int max_history_messages{50};        ///< Max history messages sent per call
    int min_agent_turns{1};             ///< Minimum agent turns before yielding to user
};

/// Top-level application configuration.
struct AppConfig {
    std::vector<AgentConfig>    agents;       ///< Configured agents
    std::vector<ToolConfig>     tools;        ///< Configured tools
    OrchestratorConfig          orchestrator; ///< Orchestrator settings
    std::string                 api_key;      ///< OpenRouter API key
    std::string                 base_url{"https://openrouter.ai/api/v1"}; ///< API base URL
    std::string                 session_dir{"./sessions"}; ///< Directory for session files
};

// ---------------------------------------------------------------------------
// Streaming event variants
// ---------------------------------------------------------------------------

/// A partial token from a streaming response.
struct TokenDelta {
    std::string content;
};

/// A partial tool-call chunk from a streaming response.
struct ToolCallDelta {
    std::string id;
    std::string name;
    std::string arguments_chunk;
};

/// Usage and cost data from a completed API call.
struct UsageStats {
    int    prompt_tokens{0};
    int    completion_tokens{0};
    double cost{0.0};           ///< Total cost in USD as reported by OpenRouter
};

/// Signals that the stream has completed successfully.
struct StreamDone {};

/// Signals a stream error.
struct StreamError {
    std::string message;
};

/// Usage stats emitted from the final streaming chunk (before StreamDone).
struct StreamUsage {
    UsageStats stats;
};

/// Discriminated union of all possible streaming events.
using StreamEvent = std::variant<TokenDelta, ToolCallDelta, StreamDone, StreamError, StreamUsage>;

// ---------------------------------------------------------------------------
// UI event variants (passed from worker threads to the UI thread)
// ---------------------------------------------------------------------------

/// A partial token ready to display in the chat panel.
struct UITokenEvent {
    std::string agent_name;
    std::string token;
};

/// Notifies the UI that a specific agent has started generating a response.
struct UIAgentStarted {
    std::string agent_name;
};

/// Notifies the UI that an agent has finished and provides the full response.
struct UIAgentFinished {
    std::string agent_name;
    std::string full_response;
};

/// Notifies the UI that an error has occurred.
struct UIError {
    std::string message;
};

/// Notifies the UI of the orchestrator's routing decision.
struct UIOrchestratorDecision {
    std::string agent_name;
    std::string reason;
};

/// Notifies the UI that the user submitted a new message.
struct UIUserMessage {
    std::string content;
};

/// Notifies the UI of a tool execution or result (from a background thread).
struct UIToolMessage {
    std::string content;
    uint8_t color{3}; ///< FTXUI Color::Palette16 index; 3=yellow, 2=green
};

/// Notifies the UI of usage stats for a completed API call.
struct UIUsageEvent {
    std::string agent_name;
    UsageStats  usage;
};

/// Discriminated union of all possible UI events.
using UIEvent = std::variant<
    UITokenEvent,
    UIAgentStarted,
    UIAgentFinished,
    UIError,
    UIOrchestratorDecision,
    UIUserMessage,
    UIToolMessage,
    UIUsageEvent>;

} // namespace peep
