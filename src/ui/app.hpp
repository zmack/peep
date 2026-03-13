#pragma once

/// @file app.hpp
/// @brief Top-level TUI application class.
///
/// App owns the FTXUI screen and component tree, runs the event loop, and
/// coordinates between the UI components, the Session, and the backend
/// HTTP client / ToolRegistry.  UIEvents posted from background threads are
/// dispatched here and forwarded to the appropriate UI component.

#include "core/types.hpp"
#include "core/message_queue.hpp"
#include "http/http_client.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"

#include <memory>
#include <functional>

namespace peep {

/// The root application object.  Instantiate once and call run().
class App {
public:
    /// Construct the application.
    ///
    /// @param config   Fully-parsed application configuration.
    /// @param session  Active (possibly freshly created) session.
    /// @param client   Initialised HTTP client (start() already called).
    /// @param tools    Loaded tool registry.
    App(AppConfig     config,
        Session&      session,
        AsyncHttpClient& client,
        ToolRegistry& tools);

    ~App();

    /// Block until the user quits the application.
    void run();

    /// Thread-safe method to post a UIEvent from a background thread.
    void post_event(UIEvent event);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace peep
