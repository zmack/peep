# peep — codebase context

Multi-agent terminal chat app. An orchestrator LLM decides which agent responds next; agents stream their replies via OpenRouter. Written in C++23, built with CMake.

## Build

```bash
cmake -B build && cmake --build build
./build/peep --config config.toml
```

Dependencies are fetched automatically via FetchContent: Asio 1.30.2, FTXUI 5.0.0, nlohmann/json 3.11.3, toml++ 3.4.0. OpenSSL must be present on the system.

API key is read from the `OPENROUTER_API_KEY` environment variable (or `api_key` field in the TOML).

## Directory layout

```
src/
  main.cpp                  — arg parsing, wires everything together, runs App
  config/config.cpp/.hpp    — TOML → AppConfig parsing
  core/
    types.hpp               — all shared structs (Message, ToolCall, StreamEvent, UIEvent…)
    message_queue.hpp       — thread-safe queue used for UIEvent delivery
  agent/
    conversation.cpp/.hpp   — thread-safe message history (shared_mutex)
    agent.cpp/.hpp          — single agent: builds history, calls chat_completion
    orchestrator.cpp/.hpp   — asks an LLM which agent speaks next; returns future<string>
  http/
    http_client.cpp/.hpp    — async HTTPS via Asio + OpenSSL; streaming (SSE) and sync modes
    sse_parser.cpp/.hpp     — incremental SSE parser
  tools/
    tool_registry.cpp/.hpp  — executes shell command templates, timeout via nested threads
  session/
    session.cpp/.hpp        — JSON persistence of conversation + metadata
  ui/
    app.cpp/.hpp            — App::Impl owns all state; handles event loop and agent turn loop
    chat_panel.cpp/.hpp     — scrollable message list; ChatPanelState shared with App
    markdown.cpp/.hpp       — Markdown → FTXUI element renderer (code blocks, headers, bold, etc.)
    input_panel.cpp/.hpp    — text input; disabled while agents are running
    status_bar.cpp/.hpp     — status / session / model line at bottom
```

## Threading model

- **Main thread** — FTXUI event loop (`screen->Loop()`). Only this thread writes to `ChatPanelState` / `StatusBarState` (via `process_events()`).
- **Background thread** (detached per user message) — runs `run_agent_turn()` loop. Communicates back via `post_and_refresh()`.
- **Asio worker threads** (×2) — drive `io_context`. Execute async HTTP handlers and streaming callbacks.
- **Detached threads** in orchestrator and tool_registry for promise bridging and tool execution.

### Cross-thread communication

`post_and_refresh(UIEvent)` is the only safe way to update UI from background/Asio threads:
1. Pushes the `UIEvent` onto `App::Impl::event_queue` (mutex-protected).
2. Calls `screen->PostEvent(ftxui::Event::Custom)` to wake up the FTXUI event loop.
3. The `CatchEvent` handler on the main thread drains the queue via `process_events()` and FTXUI redraws.

**Do NOT** write directly to `chat_state->messages` or `status_state` from any non-main thread — it's a data race with the renderer.

`screen->Post(Task{...})` does NOT wake up the blocking `select()` inside `RunOnce()` on macOS — always use `screen->PostEvent(Event::Custom)` instead.

## Key data flow: user message → screen update

1. User presses Enter → `InputPanel` callback → `App::Impl::handle_user_message()`
2. Message added to `Session::conversation` (write-locks `shared_mutex`)
3. `post_and_refresh(UIUserMessage{...})` → event queue + wake FTXUI
4. Detached thread runs `run_agent_turn()` loop:
   - Calls `orchestrator->decide_next_agent()` (sync HTTP, blocking `future::get()`)
   - Calls `agent.generate_response()` (streaming HTTP, waits on `done_future`)
   - Streaming callback accumulates tokens, calls `post_and_refresh(UITokenEvent{...})` per token
   - On `StreamDone`, fulfils `done_promise` → `done_future.wait()` unblocks
   - Adds assistant message to session, posts `UIAgentFinished`
   - Loops back to orchestrator until it returns `"user"`

## Known bugs fixed this session

### SIGABRT on first message (root cause)
`HttpsConnection::on_eof()` was firing twice for chunked HTTP responses:
- First from `process_body_chunk()` when the terminal zero-length chunk was decoded
- Second when the actual TCP EOF arrived (since `is_complete()` always returns false for chunked)

Second `on_eof()` → `finish_sync()` → `set_value()` throws `future_error` → caught as `std::exception` → `fail_sync()` → `set_exception()` throws again → **uncaught through Asio worker thread** → `std::terminate()` → SIGABRT.

Fix: `finished_` bool guard on `on_eof()` and `on_error()` (`http_client.cpp`). Also wrapped `io_context.run()` in try/catch in Asio worker threads, and wrapped `run_agent_turn()` in try/catch in the background thread.

### Screen not refreshing without keypress
`screen->Post(Task{...})` writes to the task channel; `RunOnce()` blocks on the event channel. The task pipe does not wake up the blocking `select()`. Fixed by switching to `screen->PostEvent(Event::Custom)` and handling it in `CatchEvent`.

### Agent history confusion
`get_history_for_agent()` was sending ALL messages as `role: "assistant"` regardless of which agent produced them. Each agent thought it had said the other agents' replies. Fixed: messages from other agents are remapped to `role: "user"` with a `[agent_name]:` prefix.

### Unbounded recursion in run_agent_turn
Was calling itself recursively at the end. Converted to a `while(true)` loop.

### Data race in handle_tool_calls
Direct writes to `chat_state->messages` from the background thread. Fixed by routing through `post_and_refresh(UIToolMessage{...})`.

## Conversation history format

`Conversation` stores raw `Message` objects. `get_history_for_agent(agent)` transforms them for API submission:
- Prepends the agent's `system_prompt` as a `system` message
- Messages from the *current* agent: sent as-is (`role: "assistant"`)
- Messages from *other* agents: remapped to `role: "user"` with `[name]: ` prefix
- User and tool messages: sent as-is

## HTTP client notes

- `chat_completion()` — streaming, calls callback for each `StreamEvent` variant
- `chat_completion_sync()` — non-streaming, returns `future<string>` with extracted content
- Both create a new `HttpsConnection` per request (no connection reuse)
- SSL context uses system CA paths (`SSL_CTX_set_default_verify_paths`)
- Chunked transfer-encoding is decoded manually before SSE parsing
- `finished_` guard prevents double-completion when both terminal chunk and TCP EOF fire `on_eof()`

## UI component notes

- `ChatPanelState::auto_scroll` — true by default; cleared when user presses ↑/PageUp, restored on ↓/PageDown and on each new `UIAgentStarted` event
- Markdown renderer (`markdown.cpp`): code fences → green gutter block, `#` headers → bold+colored, `**bold**` / `` `code` ``, bullet/numbered lists. Plain lines use `paragraph()` for word-wrap; inline-formatted lines use `hbox` (no wrap).
- `input_enabled` (bool in `App::Impl`) gates input; set false when agent turn starts, true when orchestrator returns `"user"` or on any error

## Slash commands

`/quit`, `/exit`, `/save [path]`, `/load <path>`, `/agents`, `/clear`

## Config format (config.toml)

```toml
[orchestrator]
model = "openai/gpt-4o"
system_prompt = "..."
max_history_messages = 50

[[agents]]
name = "researcher"
description = "..."
system_prompt = "..."
model = "openai/gpt-4o"
color = 2   # ftxui Color::Palette16 index

[[tools]]
name = "shell"
description = "..."
parameters_schema = '{"type":"object",...}'
command = 'sh -c "$TOOL_ARG_command"'
timeout_seconds = 30
confirm_before_execute = true
```

Tool arguments are injected as env vars: `TOOL_ARG_<key>=<value>` (shell-escaped).
