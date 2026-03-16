/// @file main.cpp
/// @brief Entry point for the peep multi-agent shared session CLI.
///
/// Parses command-line arguments, loads configuration, initialises the HTTP
/// client, tool registry, and session, then hands control to the App.

#include "config/dotenv.hpp"
#include "agent/agent.hpp"
#include "agent/conversation.hpp"
#include "agent/orchestrator.hpp"
#include "config/config.hpp"
#include "core/message_queue.hpp"
#include "core/types.hpp"
#include "http/http_client.hpp"
#include "logging/logger.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"
#include "ui/app.hpp"

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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

// ---------------------------------------------------------------------------
// Sample configuration template (embedded as a raw string literal).
// ---------------------------------------------------------------------------
const char* k_sample_config = R"toml(# Peep Configuration

[orchestrator]
model = "openai/gpt-4o"
system_prompt = """You are the orchestrator for a multi-agent conversation. Given the conversation history and list of available agents, decide which agent should respond next. Output ONLY valid JSON: {"next_agent": "agent_name", "reason": "brief reason"}. Output {"next_agent": "user", "reason": "..."} to yield back to the user for input."""
max_history_messages = 50

[[agents]]
name = "researcher"
description = "Expert at finding and synthesizing information"
system_prompt = "You are a research specialist. You find, analyze, and synthesize information thoroughly and accurately."
model = "openai/gpt-4o"
color = 2  # green

[[agents]]
name = "critic"
description = "Reviews and challenges ideas for quality"
system_prompt = "You are a critical thinker. You review ideas, find flaws, and suggest improvements. Be constructive but thorough."
model = "openai/gpt-4o"
color = 3  # yellow

[[agents]]
name = "writer"
description = "Crafts clear, well-structured text"
system_prompt = "You are a skilled writer. You take ideas and feedback and produce clear, well-structured, engaging text."
model = "openai/gpt-4o"
color = 4  # blue

[[tools]]
name = "shell"
description = "Execute a shell command and return its output"
parameters_schema = '{"type": "object", "properties": {"command": {"type": "string", "description": "The shell command to execute"}}, "required": ["command"]}'
command = 'sh -c "$TOOL_ARG_command"'
timeout_seconds = 30
confirm_before_execute = true

[[tools]]
name = "read_file"
description = "Read the contents of a file"
parameters_schema = '{"type": "object", "properties": {"path": {"type": "string", "description": "Path to the file to read"}}, "required": ["path"]}'
command = 'cat "$TOOL_ARG_path"'
timeout_seconds = 10
confirm_before_execute = false
)toml";

// ---------------------------------------------------------------------------
// Write sample config to stdout (no path) or to a file (with path).
// ---------------------------------------------------------------------------
int generate_config(const std::string& output_path) {
    if (output_path.empty()) {
        std::cout << k_sample_config;
    } else {
        std::ofstream ofs{output_path};
        if (!ofs) {
            std::cerr << "Error: could not open '" << output_path << "' for writing\n";
            return EXIT_FAILURE;
        }
        ofs << k_sample_config;
        std::cerr << "Sample configuration written to: " << output_path << "\n";
    }
    return EXIT_SUCCESS;
}

void print_usage(const char* prog) {
    std::cout
        << "Usage: " << prog
        << " --config <path/to/config.toml> [--session <session.json>] [--new]\n"
        << "\n"
        << "Options:\n"
        << "  --config           <file>   Path to TOML configuration file (required)\n"
        << "  --session          <file>   Resume an existing session from a JSON file\n"
        << "  --new                       Start a fresh session (ignore any previous auto-save)\n"
        << "  --generate-config  [file]   Write a sample config to stdout (or to file if given)\n"
        << "  --help                      Show this help message\n";
}

} // anonymous namespace

int main(int argc, char* argv[]) {
    try {
        // Load .env before anything else (does not overwrite real env vars).
        peep::load_dotenv();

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
            } else if (arg == "--generate-config") {
                // Optional path: consume next arg only if it doesn't look like a flag.
                std::string out_path;
                if (i + 1 < argc && argv[i + 1][0] != '-') {
                    out_path = argv[++i];
                }
                return generate_config(out_path);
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

        // Attach request/response logger now that we have the session ID.
        auto logger = std::make_shared<peep::RequestLogger>();
        try {
            logger->init(session.id(), "logs");
            http_client.set_logger(logger);
        } catch (const std::exception& e) {
            std::cerr << "Warning: could not initialise request logger: " << e.what() << "\n";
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
