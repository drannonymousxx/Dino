#include "relayx/common/DeviceId.hpp"
#include "relayx/common/Constants.hpp"
#include <cctype>

namespace relayx {

DeviceId::DeviceId(std::string id) : id_(std::move(id)) {}

bool DeviceId::is_valid_device_id(std::string_view id) {
    if (id.empty() || id.length() > MAX_DEVICE_ID_LENGTH) {
        return false;
    }

    // Must consist of printable ASCII alphanumeric characters, hyphens, colons, or underscores
    for (char c : id) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != ':') {
            return false;
        }
    }
    return true;
}

} // namespace relayx
