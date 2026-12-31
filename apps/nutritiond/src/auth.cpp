#include "swasthyam/auth.hpp"

namespace swasthyam {

bool authorize_internal(std::string_view provided_secret, std::string_view expected_secret,
                        std::string_view user_id) {
    return !provided_secret.empty() && provided_secret == expected_secret && !user_id.empty();
}

}  // namespace swasthyam
