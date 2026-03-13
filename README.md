# Peep

**Peep** is a C++23 multi-agent shared session CLI application.  Multiple
LLM-powered agents collaborate in a single shared conversation, with an
orchestrator deciding who speaks next.  The interface is a rich terminal UI
built with FTXUI.

---

## Features

- Multiple named agents, each with a custom system prompt, model, and colour
- An orchestrator model that routes conversation turns between agents
- Streaming responses via Server-Sent Events (OpenAI-compatible API)
- Tool execution: shell commands, file reading, and more (configurable)
- Persistent sessions: save and resume conversations as JSON files
- Fully configurable via a single TOML file

---

## Building

### Prerequisites

- CMake >= 3.22
- A C++23-capable compiler (GCC 13+, Clang 16+, or Apple Clang 15+)
- OpenSSL development headers
- Internet access (FetchContent downloads dependencies at configure time)

### Steps

```bash
git clone <repo-url> peep
cd peep
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

The resulting binary is `build/peep`.

---

## Configuration

Copy `config/example.toml` and edit it to match your setup:

```bash
cp config/example.toml config/my.toml
$EDITOR config/my.toml
```

### Setting your API key

Either add it directly to the TOML file:

```toml
api_key = "sk-or-..."
```

Or use an environment variable (recommended):

```bash
export OPENROUTER_API_KEY="sk-or-..."
```

The config parser will automatically detect `OPENROUTER_API_KEY` if `api_key`
is not set in the TOML file, or you can use `$ENV_VAR` syntax:

```toml
api_key = "$OPENROUTER_API_KEY"
```

### TOML Schema

| Section | Key | Type | Description |
|---------|-----|------|-------------|
| `[orchestrator]` | `model` | string | Model used for routing decisions |
| `[orchestrator]` | `system_prompt` | string | Orchestrator system prompt |
| `[orchestrator]` | `max_history_messages` | int | Max messages sent per call (default 50) |
| `[[agents]]` | `name` | string | Unique agent identifier |
| `[[agents]]` | `description` | string | Short description for the orchestrator |
| `[[agents]]` | `system_prompt` | string | Agent's system prompt |
| `[[agents]]` | `model` | string | OpenRouter model identifier |
| `[[agents]]` | `color` | int | FTXUI Color::Palette16 index (0–15) |
| `[[tools]]` | `name` | string | Tool name (must match model output) |
| `[[tools]]` | `description` | string | Tool description sent to models |
| `[[tools]]` | `parameters_schema` | string | JSON Schema for the tool's parameters |
| `[[tools]]` | `command` | string | Shell command template |
| `[[tools]]` | `timeout_seconds` | int | Execution timeout (default 30) |
| `[[tools]]` | `confirm_before_execute` | bool | Prompt user before running (default false) |

---

## Usage

```bash
# Start a new session
./peep --config config/my.toml

# Resume an existing session
./peep --config config/my.toml --session sessions/abc123.json
```

### Slash Commands

| Command | Description |
|---------|-------------|
| `/save` | Save the current session to the configured session directory |
| `/load <file>` | Load a previously saved session |
| `/agents` | List all configured agents |
| `/clear` | Clear the current conversation history |
| `/quit` | Exit peep |

---

## Project Structure

```
peep/
├── CMakeLists.txt          # Build system
├── config/
│   └── example.toml        # Example configuration
├── sessions/               # Default session storage directory
├── src/
│   ├── main.cpp
│   ├── core/
│   │   ├── types.hpp       # Shared data types (Message, AgentConfig, …)
│   │   └── message_queue.hpp  # Thread-safe generic queue
│   ├── config/
│   │   ├── config.hpp
│   │   └── config.cpp      # TOML configuration parser
│   ├── http/
│   │   ├── http_client.hpp/cpp  # Async HTTPS client (Asio + OpenSSL)
│   │   └── sse_parser.hpp/cpp   # Server-Sent Events parser
│   ├── agent/
│   │   ├── agent.hpp/cpp        # Individual LLM agent
│   │   ├── orchestrator.hpp/cpp # Routing orchestrator
│   │   └── conversation.hpp/cpp # Thread-safe message history
│   ├── tools/
│   │   └── tool_registry.hpp/cpp  # Tool registration and execution
│   ├── session/
│   │   └── session.hpp/cpp      # Persistent session management
│   └── ui/
│       ├── app.hpp/cpp          # Root TUI application
│       ├── chat_panel.hpp/cpp   # Scrollable chat history
│       ├── input_panel.hpp/cpp  # User input widget
│       └── status_bar.hpp/cpp   # Status line
└── .clang-format           # Code style (Google base, 4-space indent)
```

---

## License

MIT
