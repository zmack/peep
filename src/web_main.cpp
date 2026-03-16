/// @file web_main.cpp
/// @brief peep-web entry point.
///
/// Starts a plain-HTTP server that serves a browser UI and exposes a REST +
/// SSE API backed by ConversationEngine.
///
/// Usage:
///   peep-web --config config.toml [--port 8080] [--host 127.0.0.1]

#include "config/config.hpp"
#include "config/dotenv.hpp"
#include "web/web_server.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void print_usage(const char* prog) {
    std::cout
        << "Usage: " << prog
        << " --config <config.toml> [--port 8080] [--host 127.0.0.1]\n"
        << "\n"
        << "Options:\n"
        << "  --config  <file>   TOML config file (required)\n"
        << "  --port    <n>      TCP port to listen on (default: 8080)\n"
        << "  --host    <addr>   Bind address (default: 127.0.0.1)\n";
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        peep::load_dotenv();

        std::string config_path;
        std::string host = "127.0.0.1";
        int port = 8080;

        for (int i = 1; i < argc; ++i) {
            std::string arg{argv[i]};
            if ((arg == "--config" || arg == "-c") && i + 1 < argc) {
                config_path = argv[++i];
            } else if (arg == "--port" && i + 1 < argc) {
                port = std::stoi(argv[++i]);
            } else if (arg == "--host" && i + 1 < argc) {
                host = argv[++i];
            } else if (arg == "--help" || arg == "-h") {
                print_usage(argv[0]);
                return EXIT_SUCCESS;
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

        peep::AppConfig cfg;
        try {
            cfg = peep::parse_config(config_path);
        } catch (const std::exception& e) {
            std::cerr << "Configuration error: " << e.what() << "\n";
            return EXIT_FAILURE;
        }

        std::cout << "peep-web listening on http://" << host << ":" << port << "\n"
                  << "Open your browser at http://" << host << ":" << port << "\n";

        peep::web::WebServer server{cfg};
        server.listen(host, port);

        return EXIT_SUCCESS;

    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << "\n";
        return EXIT_FAILURE;
    } catch (...) {
        std::cerr << "Unhandled unknown exception\n";
        return EXIT_FAILURE;
    }
}
