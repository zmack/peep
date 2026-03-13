#pragma once

/// @file config.hpp
/// @brief TOML-based configuration loading for peep.
///
/// Exposes a single entry-point `parse_config` that reads a TOML file and
/// returns a fully-populated `AppConfig`.  Supports $ENV_VAR interpolation
/// for the `api_key` field.

#include "core/types.hpp"

#include <stdexcept>
#include <string>

namespace peep {

/// Parse a TOML configuration file and return the application configuration.
///
/// @param path  Filesystem path to the TOML configuration file.
/// @return      Populated AppConfig struct.
/// @throws std::runtime_error if required fields are missing or the file
///         cannot be opened / parsed.
AppConfig parse_config(const std::string& path);

} // namespace peep
