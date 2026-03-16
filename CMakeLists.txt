cmake_minimum_required(VERSION 3.22)
project(peep LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile command so clangd is happy
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Compiler warnings
add_compile_options(-Wall -Wextra -Wpedantic)

# Find OpenSSL (required for TLS)
find_package(OpenSSL REQUIRED)

# FetchContent for dependencies
include(FetchContent)

# Standalone Asio (header-only, no Boost)
FetchContent_Declare(
    asio
    GIT_REPOSITORY https://github.com/chriskohlhoff/asio.git
    GIT_TAG        asio-1-30-2
)
FetchContent_MakeAvailable(asio)

# FTXUI (TUI framework)
FetchContent_Declare(
    ftxui
    GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
    GIT_TAG        v5.0.0
)
FetchContent_MakeAvailable(ftxui)

# nlohmann/json
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

# toml++ (tomlplusplus)
FetchContent_Declare(
    tomlplusplus
    GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
    GIT_TAG        v3.4.0
)
FetchContent_MakeAvailable(tomlplusplus)

# cpp-httplib (header-only HTTP/HTTPS server+client)
FetchContent_Declare(
    cpp_httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG        v0.15.3
)
FetchContent_MakeAvailable(cpp_httplib)

# Backend sources shared between peep and peep-headless (no FTXUI)
set(PEEP_BACKEND_SOURCES
    src/config/config.cpp
    src/http/http_client.cpp
    src/logging/logger.cpp
    src/http/sse_parser.cpp
    src/agent/agent.cpp
    src/agent/orchestrator.cpp
    src/agent/conversation.cpp
    src/tools/tool_registry.cpp
    src/tools/tool_executor.cpp
    src/session/session.cpp
    src/backend/conversation_engine.cpp
)

# Full TUI binary
set(PEEP_SOURCES
    src/main.cpp
    ${PEEP_BACKEND_SOURCES}
    src/ui/app.cpp
    src/ui/chat_panel.cpp
    src/ui/markdown.cpp
    src/ui/input_panel.cpp
    src/ui/status_bar.cpp
)

add_executable(peep ${PEEP_SOURCES})

target_include_directories(peep PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${asio_SOURCE_DIR}/asio/include
)

target_compile_definitions(peep PRIVATE
    ASIO_STANDALONE
    ASIO_NO_DEPRECATED
)

target_link_libraries(peep PRIVATE
    OpenSSL::SSL
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
    ftxui::screen
    ftxui::dom
    ftxui::component
)

# Headless binary — no FTXUI, suitable for automated testing
set(PEEP_HEADLESS_SOURCES
    src/headless.cpp
    ${PEEP_BACKEND_SOURCES}
)

add_executable(peep-headless ${PEEP_HEADLESS_SOURCES})

target_include_directories(peep-headless PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${asio_SOURCE_DIR}/asio/include
)

target_compile_definitions(peep-headless PRIVATE
    ASIO_STANDALONE
    ASIO_NO_DEPRECATED
)

target_link_libraries(peep-headless PRIVATE
    OpenSSL::SSL
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)

# ===========================================================================
# Tests (Catch2 v3)
# ===========================================================================

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)

enable_testing()
include(CTest)
include(Catch)

# Sources that are safe to test without OpenSSL / HTTP / FTXUI
set(PEEP_TESTABLE_SOURCES
    src/http/sse_parser.cpp
    src/agent/conversation.cpp
    src/session/session.cpp
    src/tools/tool_registry.cpp
    src/tools/tool_executor.cpp
)

function(peep_test target_name source)
    add_executable(${target_name} ${source} ${PEEP_TESTABLE_SOURCES})
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${asio_SOURCE_DIR}/asio/include
    )
    target_compile_definitions(${target_name} PRIVATE
        ASIO_STANDALONE
        ASIO_NO_DEPRECATED
    )
    target_link_libraries(${target_name} PRIVATE
        Catch2::Catch2WithMain
        nlohmann_json::nlohmann_json
        tomlplusplus::tomlplusplus
    )
    catch_discover_tests(${target_name})
endfunction()

peep_test(test_sse_parser    tests/test_sse_parser.cpp)
peep_test(test_conversation  tests/test_conversation.cpp)
peep_test(test_session       tests/test_session.cpp)
peep_test(test_dotenv        tests/test_dotenv.cpp)
peep_test(test_tool_registry tests/test_tool_registry.cpp)
peep_test(test_tool_calls    tests/test_tool_calls.cpp)

# ---------------------------------------------------------------------------
# Web layer tests (need OpenSSL + cpp-httplib in addition to Catch2)
# ---------------------------------------------------------------------------

# WebObserver only — no OpenSSL, no backend
add_executable(test_web_observer tests/test_web_observer.cpp src/web/web_observer.cpp)
target_include_directories(test_web_observer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(test_web_observer PRIVATE
    Catch2::Catch2WithMain
    nlohmann_json::nlohmann_json
)
catch_discover_tests(test_web_observer)

# WebSessionStore — needs full backend + OpenSSL
add_executable(test_web_session_store
    tests/test_web_session_store.cpp
    src/web/web_session_store.cpp
    src/web/web_observer.cpp
    ${PEEP_BACKEND_SOURCES}
)
target_include_directories(test_web_session_store PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${asio_SOURCE_DIR}/asio/include
)
target_compile_definitions(test_web_session_store PRIVATE
    ASIO_STANDALONE
    ASIO_NO_DEPRECATED
)
target_link_libraries(test_web_session_store PRIVATE
    Catch2::Catch2WithMain
    OpenSSL::SSL
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
catch_discover_tests(test_web_session_store)

# WebServer — needs everything including cpp-httplib
add_executable(test_web_server
    tests/test_web_server.cpp
    src/web/web_server.cpp
    src/web/web_session_store.cpp
    src/web/web_observer.cpp
    ${PEEP_BACKEND_SOURCES}
)
target_include_directories(test_web_server PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${asio_SOURCE_DIR}/asio/include
    ${cpp_httplib_SOURCE_DIR}
)
target_compile_definitions(test_web_server PRIVATE
    ASIO_STANDALONE
    ASIO_NO_DEPRECATED
)
target_link_libraries(test_web_server PRIVATE
    Catch2::Catch2WithMain
    OpenSSL::SSL
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
catch_discover_tests(test_web_server)

# ===========================================================================
# peep-web — browser UI binary (no FTXUI)
# ===========================================================================

set(PEEP_WEB_SOURCES
    src/web_main.cpp
    src/web/web_server.cpp
    src/web/web_observer.cpp
    src/web/web_session_store.cpp
    ${PEEP_BACKEND_SOURCES}
)

add_executable(peep-web ${PEEP_WEB_SOURCES})

target_include_directories(peep-web PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${asio_SOURCE_DIR}/asio/include
    ${cpp_httplib_SOURCE_DIR}
)

target_compile_definitions(peep-web PRIVATE
    ASIO_STANDALONE
    ASIO_NO_DEPRECATED
)

target_link_libraries(peep-web PRIVATE
    OpenSSL::SSL
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    tomlplusplus::tomlplusplus
)
