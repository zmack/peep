/// @file headless.cpp
/// @brief Headless (no-TUI) entry point for autonomous testing of peep.
///
/// Runs a multi-turn conversation loop driven by stdin.  After each agent
/// turn the engine yields back to the user; the next line from stdin becomes
/// the next user message.  Slash commands (/quit, /save, /clear, /agents)
/// are honoured.  EOF on stdin exits cleanly.
///
/// Usage — interactive:
///   peep-headless --config config.toml
///
/// Usage — scripted (one message per line):
///   echo -e "What is Rust?\nThanks, bye" | peep-headless --config config.toml
///
/// Usage — single message (positional argument, then EOF):
///   peep-headless --config config.toml "What is Rust?"
///
/// Tool confirmation:
///   By default all tools are auto-approved.  Pass --confirm to require y/N
///   on stdin before any tool with confirm_before_execute = true is run.

#include "backend/conversation_engine.hpp"
#include "config/config.hpp"
#include "config/dotenv.hpp"
#include "core/types.hpp"
#include "http/http_client.hpp"
#include "logging/logger.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"

#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>

namespace {

// ---------------------------------------------------------------------------
// StdoutObserver
// ---------------------------------------------------------------------------

class StdoutObserver : public peep::IConversationObserver {
public:
    explicit StdoutObserver(bool interactive_confirm)
        : interactive_confirm_(interactive_confirm) {}

    double session_cost() const { return session_cost_; }

    void on_orchestrator_deciding() override {
        std::cout << "\n[orchestrator] deciding...\n" << std::flush;
    }

    void on_orchestrator_decision(const std::string& agent_name) override {
        std::cout << "[orchestrator] → " << agent_name << "\n" << std::flush;
    }

    void on_agent_started(const std::string& agent_name) override {
        std::cout << "[" << agent_name << "]:\n" << std::flush;
    }

    void on_token(const std::string& /*agent_name*/, const std::string& token) override {
        std::cout << token << std::flush;
    }

    void on_agent_finished(const std::string& agent_name,
                           const std::string& /*full_response*/) override {
        std::cout << "\n[" << agent_name << " done]\n" << std::flush;
    }

    bool on_tool_confirm(const std::string& tool_name,
                         const std::string& arguments) override {
        if (!interactive_confirm_) return true; // auto-approve

        std::cerr << "[confirm] Run '" << tool_name
                  << "' with: " << arguments << " ? [y/N] " << std::flush;
        std::string answer;
        if (!std::getline(std::cin, answer)) return false;
        return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
    }

    void on_usage(const std::string& agent_name, const peep::UsageStats& usage) override {
        session_cost_ += usage.cost;
        if (agent_name != "orchestrator" && usage.cost > 0.0) {
            std::cout << std::fixed << std::setprecision(4)
                      << "[cost] $" << usage.cost
                      << "  (" << usage.prompt_tokens << " in / "
                      << usage.completion_tokens << " out)\n" << std::flush;
        }
    }

    void on_tool_executing(const std::string& tool_name,
                           const std::string& arguments) override {
        std::cout << "[tool] " << tool_name << "(" << arguments << ")\n" << std::flush;
    }

    void on_tool_result(const std::string& result) override {
        std::cout << "[tool result] " << result << "\n" << std::flush;
    }

    void on_yield_to_user() override {
        // Signal to the REPL that it should read the next input
    }

    void on_error(const std::string& message) override {
        std::cerr << "[error] " << message << "\n" << std::flush;
    }

private:
    bool   interactive_confirm_;
    double session_cost_{0.0};
};

// ---------------------------------------------------------------------------
// Usage
// ---------------------------------------------------------------------------

void print_usage(const char* prog) {
    std::cout
        << "Usage: " << prog
        << " --config <config.toml> [--session <file>] [--confirm] [message]\n"
        << "\n"
        << "  Runs a multi-turn conversation loop on stdin/stdout.\n"
        << "  If [message] is given, it is sent as the first user turn.\n"
        << "  Subsequent turns are read from stdin (one line = one message).\n"
        << "  EOF or /quit exits.\n"
        << "\n"
        << "Options:\n"
        << "  --config   <file>   TOML config file (required)\n"
        << "  --session  <file>   Resume an existing session\n"
        << "  --confirm           Prompt y/N before running confirmed tools\n";
}

} // anonymous namespace

int main(int argc, char* argv[]) {
    try {
        peep::load_dotenv();

        std::string config_path;
        std::string session_path;
        std::string first_message;
        bool        interactive_confirm = false;

        for (int i = 1; i < argc; ++i) {
            std::string arg{argv[i]};
            if ((arg == "--config" || arg == "-c") && i + 1 < argc) {
                config_path = argv[++i];
            } else if ((arg == "--session" || arg == "-s") && i + 1 < argc) {
                session_path = argv[++i];
            } else if (arg == "--confirm") {
                interactive_confirm = true;
            } else if (arg == "--help" || arg == "-h") {
                print_usage(argv[0]);
                return EXIT_SUCCESS;
            } else if (arg[0] != '-') {
                first_message = arg;
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                print_usage(argv[0]);
                return EXIT_FAILURE;
            }
        }

        if (config_path.empty()) {
            std::cerr << "Error: --config is required\n\n";
            print_usage(argv[0]);
            return EXIT_FAILURE;
        }

        // Load config
        peep::AppConfig cfg;
        try {
            cfg = peep::parse_config(config_path);
        } catch (const std::exception& e) {
            std::cerr << "Configuration error: " << e.what() << "\n";
            return EXIT_FAILURE;
        }

        std::error_code ec;
        std::filesystem::create_directories(cfg.session_dir, ec);

        // Initialise subsystems
        peep::AsyncHttpClient http_client{cfg.api_key, cfg.base_url};
        http_client.start();

        peep::ToolRegistry tools;
        tools.load_from_config(cfg.tools);

        // Load or create session
        peep::Session session;
        if (!session_path.empty()) {
            try {
                session = peep::Session::load(session_path);
                std::cerr << "Resumed session: " << session.id() << "\n";
            } catch (const std::exception& e) {
                std::cerr << "Failed to load session: " << e.what()
                          << " — starting fresh.\n";
                session = peep::Session{config_path};
            }
        } else {
            session = peep::Session{config_path};
        }

        // Attach logger
        auto logger = std::make_shared<peep::RequestLogger>();
        try {
            logger->init(session.id(), "logs");
            http_client.set_logger(logger);
        } catch (const std::exception& e) {
            std::cerr << "Warning: could not initialise logger: " << e.what() << "\n";
        }

        StdoutObserver observer{interactive_confirm};

        // ---------------------------------------------------------------------------
        // REPL loop
        // ---------------------------------------------------------------------------

        auto send_message = [&](const std::string& text) -> bool {
            if (text == "/quit" || text == "/exit") return false;

            if (text == "/agents") {
                std::cout << "Available agents:\n";
                for (const auto& ac : cfg.agents)
                    std::cout << "  - " << ac.name << ": " << ac.description << "\n";
                return true;
            }

            if (text == "/clear") {
                session.conversation().clear();
                std::cout << "[cleared]\n";
                return true;
            }

            if (text.rfind("/save", 0) == 0) {
                std::string path = text.size() > 6 ? text.substr(6) : "session.json";
                try {
                    session.save(path);
                    std::cout << "[saved to " << path << "]\n";
                } catch (const std::exception& e) {
                    std::cerr << "[save failed: " << e.what() << "]\n";
                }
                return true;
            }

            // Regular message
            peep::Message msg;
            msg.role       = "user";
            msg.content    = text;
            msg.agent_name = "user";
            session.add_message(msg);

            std::cout << "\n[user] " << text << "\n";

            try {
                peep::ConversationEngine engine{cfg, session, http_client, tools, observer};
                engine.run_turn();
            } catch (const std::exception& e) {
                std::cerr << "[engine error] " << e.what() << "\n";
            }

            return true;
        };

        // Optional first message from command line
        if (!first_message.empty()) {
            if (!send_message(first_message)) {
                http_client.stop();
                return EXIT_SUCCESS;
            }
        }

        // Read remaining turns from stdin
        std::string line;
        while (std::getline(std::cin, line)) {
            if (line.empty()) continue;
            if (!send_message(line)) break;
        }

        // Print session cost total
        if (observer.session_cost() > 0.0) {
            std::cout << std::fixed << std::setprecision(4)
                      << "\n[session total] $" << observer.session_cost() << "\n";
        }

        // Persist session
        try {
            const std::string save_path =
                (std::filesystem::path(cfg.session_dir) /
                 (session.id() + ".json"))
                    .string();
            session.save(save_path);
            std::cerr << "Session saved to: " << save_path << "\n";
        } catch (const std::exception& e) {
            std::cerr << "Warning: could not save session: " << e.what() << "\n";
        }

        http_client.stop();
        return EXIT_SUCCESS;

    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << "\n";
        return EXIT_FAILURE;
    } catch (...) {
        std::cerr << "Unhandled unknown exception\n";
        return EXIT_FAILURE;
    }
}
