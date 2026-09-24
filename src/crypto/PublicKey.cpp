#include "relayx/crypto/PublicKey.hpp"
#include <sstream>
#include <iomanip>
#include <cctype>

namespace relayx {

PublicKey::PublicKey(std::vector<uint8_t> key_bytes) : bytes_(std::move(key_bytes)) {}

PublicKey::PublicKey(const uint8_t* data, std::size_t size) {
    if (data != nullptr && size == KEY_SIZE) {
        bytes_.assign(data, data + size);
    }
}

PublicKey PublicKey::from_hex(std::string_view hex) {
    // Must be exactly 64 hex characters (32 bytes)
    if (hex.length() != KEY_SIZE * 2) {
        return PublicKey();
    }

    // Validate all characters are valid hex before decoding
    for (char c : hex) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) {
            return PublicKey();
        }
    }

    std::vector<uint8_t> bytes;
    bytes.reserve(KEY_SIZE);
    for (std::size_t i = 0; i < hex.length(); i += 2) {
        uint8_t hi = static_cast<uint8_t>(
            std::isdigit(static_cast<unsigned char>(hex[i]))
                ? hex[i] - '0'
                : std::tolower(static_cast<unsigned char>(hex[i])) - 'a' + 10
        );
        uint8_t lo = static_cast<uint8_t>(
            std::isdigit(static_cast<unsigned char>(hex[i + 1]))
                ? hex[i + 1] - '0'
                : std::tolower(static_cast<unsigned char>(hex[i + 1])) - 'a' + 10
        );
        bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return PublicKey(std::move(bytes));
}

std::string PublicKey::to_hex() const {
    if (!is_valid()) return "";
    std::stringstream ss;
    ss << std::hex << std::setfill('0');
    for (uint8_t b : bytes_) {
        ss << std::setw(2) << static_cast<int>(b);
    }
    return ss.str();
}

} // namespace relayx
