#pragma once

#include "swasthyam/types.hpp"

#include <string_view>

namespace swasthyam {

// Gateway -> nutritiond. user_id comes from the verified MCP token, never from
// the model. Both a matching shared secret and a non-empty user id are required.
bool authorize_internal(std::string_view provided_secret, std::string_view expected_secret,
                        std::string_view user_id);

}  // namespace swasthyam
