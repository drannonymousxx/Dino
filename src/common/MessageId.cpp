#include "relayx/common/MessageId.hpp"
#include <sstream>
#include <iomanip>
#include <cctype>

// Use libsodium CSPRNG when available, fall back to std::random_device
#ifdef HAVE_LIBSODIUM
#include <sodium.h>
#else
#include <random>
#endif

namespace relayx {

MessageId::MessageId(std::string uuid) : uuid_(std::move(uuid)) {}

MessageId MessageId::generate() {
    uint64_t w1 = 0;
    uint64_t w2 = 0;

#ifdef HAVE_LIBSODIUM
    randombytes_buf(&w1, sizeof(w1));
    randombytes_buf(&w2, sizeof(w2));
#else
    // Fallback to standard PRNG (not CSPRNG — adequate for Phase 1 IDs)
    static thread_local std::random_device rd;
    static thread_local std::mt19937_64 gen(rd());
    static thread_local std::uniform_int_distribution<uint64_t> dist;
    w1 = dist(gen);
    w2 = dist(gen);
#endif

    // RFC 4122 UUID v4: version nibble = 4, variant bits = 10xx
    // Set 4th nibble of 3rd group (bits 12-15) to 4
    w1 = (w1 & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;
    // Set top 2 bits of 4th group to 10b (variant 1)
    w2 = (w2 & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;

    std::stringstream ss;
    ss << std::hex << std::setfill('0')
       << std::setw(8)  << (w1 >> 32) << "-"
       << std::setw(4)  << ((w1 >> 16) & 0xFFFF) << "-"
       << std::setw(4)  << (w1 & 0xFFFF) << "-"
       << std::setw(4)  << (w2 >> 48) << "-"
       << std::setw(12) << (w2 & 0x0000FFFFFFFFFFFFULL);

    return MessageId(ss.str());
}

bool MessageId::is_valid_uuid(std::string_view uuid) {
    // Standard canonical UUID v4 format: 8-4-4-4-12 = 36 chars
    if (uuid.length() != 36) {
        return false;
    }

    for (std::size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (uuid[i] != '-') return false;
        } else {
            if (!std::isxdigit(static_cast<unsigned char>(uuid[i]))) return false;
        }
    }
    return true;
}

} // namespace relayx
