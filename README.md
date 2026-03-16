# Peep

**Peep** is a C++23 multi-agent terminal chat application. Multiple LLM-powered agents collaborate in a single shared conversation; an orchestrator LLM decides who speaks next. The interface is a rich terminal UI built with FTXUI, plus a headless binary for scripted or automated use.

---

## Features

- Multiple named agents, each with its own system prompt, model, and colour
- Orchestrator model routes conversation turns between agents, enforcing a minimum number of agent exchanges before yielding back to the user
- Agents are aware of each other — messages from other agents appear as `[name]: ...` in their context
- Streaming responses via Server-Sent Events (OpenAI-compatible API via [OpenRouter](https://openrouter.ai))
- Tool execution: shell commands with per-tool confirmation and timeout
- Persistent sessions: save and resume conversations as JSON files
- Per-turn and session-total cost display
- `.env` file support for the API key
- Headless binary (`peep-headless`) for scripting and testing
- Fully configurable via a single TOML file; agent prompts can be stored in separate files

---

## Building

### Prerequisites

- CMake >= 3.22
- C++23-capable compiler (GCC 13+, Clang 16+)
- OpenSSL development headers
- Internet access (FetchContent fetches Asio, FTXUI, nlohmann/json, toml++ at configure time)

### Steps

```bash
cmake -B build
cmake --build build -j$(nproc)
```

Produces:
- `build/peep` — full TUI binary
- `build/peep-headless` — headless binary for scripting

---

## API key

Create a `.env` file in the working directory (never commit it):

```
OPENROUTER_API_KEY=sk-or-v1-...
```

Or export it before running:

```bash
export OPENROUTER_API_KEY=sk-or-v1-...
```

The env var takes precedence over `.env`.

---

## Usage

```bash
# Start a new session (TUI)
./build/peep --config config.toml

# Resume an existing session
./build/peep --config config.toml --session sessions/abc123.json

# Headless — interactive (one message per line on stdin)
./build/peep-headless --config config.toml

# Headless — single message then exit
./build/peep-headless --config config.toml "What is Rust?"

# Headless — scripted
echo -e "Tell me about Rust\nThanks" | ./build/peep-headless --config config.toml

# Headless — require y/N confirmation before tools run
./build/peep-headless --config config.toml --confirm
```

### Slash commands

| Command | Description |
|---------|-------------|
| `/agents` | List all configured agents |
| `/save [path]` | Save the session (default: `session.json`) |
| `/load <path>` | Load a previously saved session |
| `/clear` | Clear the conversation history |
| `/quit` | Exit |

---

## Configuration

```toml
[orchestrator]
model = "anthropic/claude-sonnet-4-5"
system_prompt = "..."
max_history_messages = 50   # messages sent per orchestrator call
min_agent_turns = 3         # minimum agent exchanges before yielding to user

[[agents]]
name = "researcher"
description = "Used by the orchestrator to decide routing"
system_prompt = "You are a research specialist..."
# system_prompt_file = "prompts/researcher.md"  # alternative: load from file
model = "anthropic/claude-haiku-4.5"
color = 2   # FTXUI Color::Palette16 index (0–15)

[[tools]]
name = "shell"
description = "Run a shell command"
parameters_schema = '{"type":"object","properties":{"command":{"type":"string"}},"required":["command"]}'
command = 'sh -c "$TOOL_ARG_command"'
timeout_seconds = 30
confirm_before_execute = true
```

Tool arguments are injected as env vars: `TOOL_ARG_<key>=<value>` (shell-escaped).

### FTXUI Color::Palette16 quick reference

| Index | Colour | Index | Colour |
|-------|--------|-------|--------|
| 1 | Red | 9 | Bright Red |
| 2 | Green | 10 | Bright Green |
| 3 | Yellow | 11 | Bright Yellow |
| 4 | Blue | 12 | Bright Blue |
| 5 | Magenta | 13 | Bright Magenta |
| 6 | Cyan | 14 | Bright Cyan |
| 8 | Dark Grey | 15 | White |

---

## Testing

```bash
cmake -B build && cmake --build build
cd build && ctest --output-on-failure
```

67 tests across 6 modules (SSEParser, Conversation, Session, dotenv, ToolRegistry, tool execution pipeline). All run in under 0.5 s with no network access required.

---

## Project structure

```
src/
  main.cpp                        TUI entry point
  headless.cpp                    Headless entry point (no FTXUI)
  backend/
    observer.hpp                  IConversationObserver interface
    conversation_engine.hpp/cpp   Agent-turn loop (UI-free)
  config/
    config.hpp/cpp                TOML → AppConfig parser
    dotenv.hpp                    .env loader (header-only)
  core/
    types.hpp                     Shared structs (Message, ToolCall, StreamEvent, UIEvent…)
    message_queue.hpp             Thread-safe queue for UIEvent delivery
  agent/
    conversation.hpp/cpp          Thread-safe message history
    agent.hpp/cpp                 Single agent: builds history, calls API
    orchestrator.hpp/cpp          Routing orchestrator
  http/
    http_client.hpp/cpp           Async HTTPS client (Asio + OpenSSL, SSE streaming)
    sse_parser.hpp/cpp            Incremental SSE parser
  tools/
    tool_registry.hpp/cpp         Tool registration and shell execution
    tool_executor.hpp/cpp         execute_tool_calls() — confirm, run, inject results
  session/
    session.hpp/cpp               JSON session persistence
  logging/
    logger.hpp/cpp                Per-session request logger
  ui/
    app.hpp/cpp                   App::Impl — FTXUI event loop + observer
    chat_panel.hpp/cpp            Scrollable message list with Markdown rendering
    input_panel.hpp/cpp           Text input (disabled while agents run)
    status_bar.hpp/cpp            Status / model / cost line
    markdown.hpp/cpp              Markdown → FTXUI element renderer
tests/
  helpers/
    temp_file.hpp                 RAII temp file
    env_guard.hpp                 RAII env var save/restore
  test_sse_parser.cpp
  test_conversation.cpp
  test_session.cpp
  test_dotenv.cpp
  test_tool_registry.cpp
  test_tool_calls.cpp
```

---

## Threading model

- **Main thread** — FTXUI event loop. Only thread that writes to UI state.
- **Background thread** (detached per user message) — runs the agent-turn loop via `ConversationEngine::run_turn()`.
- **Asio worker threads** (×2) — drive the HTTP `io_context`.

Cross-thread UI updates go through `post_and_refresh(UIEvent)` → `screen->PostEvent(Event::Custom)` → `CatchEvent` handler drains the queue on the main thread.

---

## License

MIT
