/// @file main.cpp
/// @brief Entry point for the peep multi-agent shared session CLI.
///
/// Parses command-line arguments, loads configuration, initialises the HTTP
/// client, tool registry, and session, then hands control to the App.

#include "agent/agent.hpp"
#include "agent/conversation.hpp"
#include "agent/orchestrator.hpp"
#include "config/config.hpp"
#include "core/message_queue.hpp"
#include "core/types.hpp"
#include "http/http_client.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"
#include "ui/app.hpp"

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

// ---------------------------------------------------------------------------
// SIGINT handler — set a flag; the App loop checks it via screen->Exit().
// ---------------------------------------------------------------------------
namespace {

volatile sig_atomic_t g_interrupted = 0; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

void sigint_handler(int /*sig*/) {
    g_interrupted = 1;
}

void print_usage(const char* prog) {
    std::cout
        << "Usage: " << prog
        << " --config <path/to/config.toml> [--session <session.json>] [--new]\n"
        << "\n"
        << "Options:\n"
        << "  --config  <file>   Path to TOML configuration file (required)\n"
        << "  --session <file>   Resume an existing session from a JSON file\n"
        << "  --new              Start a fresh session (ignore any previous auto-save)\n"
        << "  --help             Show this help message\n";
}

} // anonymous namespace

int main(int argc, char* argv[]) {
    try {
        // Install SIGINT handler so Ctrl+C exits cleanly.
        std::signal(SIGINT, sigint_handler);

        std::string config_path;
        std::string session_path;
        bool        force_new = false;

        // --- Parse arguments ------------------------------------------------
        for (int i = 1; i < argc; ++i) {
            std::string arg{argv[i]};
            if (arg == "--help" || arg == "-h") {
                print_usage(argv[0]);
                return EXIT_SUCCESS;
            } else if ((arg == "--config" || arg == "-c") && i + 1 < argc) {
                config_path = argv[++i];
            } else if ((arg == "--session" || arg == "-s") && i + 1 < argc) {
                session_path = argv[++i];
            } else if (arg == "--new" || arg == "-n") {
                force_new = true;
            } else {
                std::cerr << "Unknown argument: " << arg << "\n\n";
                print_usage(argv[0]);
                return EXIT_FAILURE;
            }
        }

        if (config_path.empty()) {
            std::cerr << "Error: --config is required\n\n";
            print_usage(argv[0]);
            return EXIT_FAILURE;
        }

        // --- Load configuration ---------------------------------------------
        peep::AppConfig cfg;
        try {
            cfg = peep::parse_config(config_path);
        } catch (const std::exception& e) {
            std::cerr << "Configuration error: " << e.what() << "\n";
            return EXIT_FAILURE;
        }

        // Ensure session directory exists
        std::error_code ec;
        std::filesystem::create_directories(cfg.session_dir, ec);
        if (ec) {
            std::cerr << "Warning: could not create session directory '"
                      << cfg.session_dir << "': " << ec.message() << "\n";
        }

        // --- Initialise subsystems ------------------------------------------
        peep::AsyncHttpClient http_client{cfg.api_key, cfg.base_url};
        http_client.start();

        peep::ToolRegistry tools;
        tools.load_from_config(cfg.tools);

        // Load or create session
        peep::Session session;
        if (!force_new && !session_path.empty()) {
            try {
                session = peep::Session::load(session_path);
                std::cerr << "Resumed session: " << session.id() << "\n";
            } catch (const std::exception& e) {
                std::cerr << "Failed to load session '" << session_path
                          << "': " << e.what()
                          << " -- Starting a new session instead.\n";
                session = peep::Session{config_path};
            }
        } else {
            session = peep::Session{config_path};
        }

        // --- Run the TUI ----------------------------------------------------
        int exit_code = EXIT_SUCCESS;
        try {
            // Keep a copy of the session id before handing it to App
            // (App stores a reference, not ownership).
            peep::App app{cfg, session, http_client, tools};
            app.run();
        } catch (const std::exception& e) {
            std::cerr << "Fatal error: " << e.what() << "\n";
            exit_code = EXIT_FAILURE;
        }

        // --- Persist session ------------------------------------------------
        try {
            const std::string save_path =
                (std::filesystem::path(cfg.session_dir) /
                 (session.id() + ".json"))
                    .string();
            session.save(save_path);
        } catch (const std::exception& e) {
            std::cerr << "Warning: could not save session: " << e.what() << "\n";
        }

        // --- Shut down HTTP client ------------------------------------------
        http_client.stop();

        return exit_code;

    } catch (const std::exception& e) {
        std::cerr << "Unhandled exception: " << e.what() << "\n";
        return EXIT_FAILURE;
    } catch (...) {
        std::cerr << "Unhandled unknown exception\n";
        return EXIT_FAILURE;
    }
}
