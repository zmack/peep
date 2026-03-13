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

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void print_usage(const char* prog) {
    std::cerr
        << "Usage: " << prog << " --config <path/to/config.toml> [--session <session.json>]"
        << std::endl
        << std::endl
        << "Options:" << std::endl
        << "  --config  <file>   Path to TOML configuration file (required)" << std::endl
        << "  --session <file>   Resume an existing session from a JSON file" << std::endl
        << "  --help             Show this help message" << std::endl;
}

} // anonymous namespace

int main(int argc, char* argv[]) {
    std::string config_path;
    std::string session_path;

    // --- Parse arguments ----------------------------------------------------
    for (int i = 1; i < argc; ++i) {
        std::string arg{argv[i]};
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return EXIT_SUCCESS;
        } else if ((arg == "--config" || arg == "-c") && i + 1 < argc) {
            config_path = argv[++i];
        } else if ((arg == "--session" || arg == "-s") && i + 1 < argc) {
            session_path = argv[++i];
        } else {
            std::cerr << "Unknown argument: " << arg << std::endl;
            print_usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    if (config_path.empty()) {
        std::cerr << "Error: --config is required" << std::endl << std::endl;
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    // --- Load configuration -------------------------------------------------
    peep::AppConfig cfg;
    try {
        cfg = peep::parse_config(config_path);
    } catch (const std::exception& e) {
        std::cerr << "Configuration error: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }

    // Ensure session directory exists
    try {
        std::filesystem::create_directories(cfg.session_dir);
    } catch (const std::exception& e) {
        std::cerr << "Warning: could not create session directory '"
                  << cfg.session_dir << "': " << e.what() << std::endl;
    }

    // --- Initialise subsystems ----------------------------------------------
    peep::AsyncHttpClient http_client{cfg.api_key, cfg.base_url};
    http_client.start();

    peep::ToolRegistry tools;
    tools.load_from_config(cfg.tools);

    // Load or create session
    peep::Session session;
    if (!session_path.empty()) {
        try {
            session = peep::Session::load(session_path);
        } catch (const std::exception& e) {
            std::cerr << "Failed to load session '" << session_path << "': " << e.what()
                      << " -- Starting a new session instead." << std::endl;
            session = peep::Session{config_path};
        }
    } else {
        session = peep::Session{config_path};
    }

    // --- Run the TUI --------------------------------------------------------
    int exit_code = EXIT_SUCCESS;
    try {
        peep::App app{std::move(cfg), session, http_client, tools};
        app.run();
    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << std::endl;
        exit_code = EXIT_FAILURE;
    }

    http_client.stop();
    return exit_code;
}
