#include "relayx/crypto/PrivateKey.hpp"
#include <algorithm>
#include <cstring>

#ifdef HAVE_LIBSODIUM
#include <sodium.h>
#endif

namespace relayx {

PrivateKey::PrivateKey(std::vector<uint8_t> key_bytes) : bytes_(std::move(key_bytes)) {}

PrivateKey::PrivateKey(const uint8_t* data, std::size_t size) {
    if (data && size == KEY_SIZE) {
        bytes_.assign(data, data + size);
    }
}

PrivateKey::~PrivateKey() {
    zeroize();
}

PrivateKey::PrivateKey(PrivateKey&& other) noexcept {
    bytes_ = std::move(other.bytes_);
}

PrivateKey& PrivateKey::operator=(PrivateKey&& other) noexcept {
    if (this != &other) {
        zeroize();
        bytes_ = std::move(other.bytes_);
    }
    return *this;
}

void PrivateKey::zeroize() noexcept {
    if (!bytes_.empty()) {
#ifdef HAVE_LIBSODIUM
        sodium_memzero(bytes_.data(), bytes_.size());
#else
        volatile uint8_t* p = bytes_.data();
        std::size_t n = bytes_.size();
        while (n--) *p++ = 0;
#endif
        bytes_.clear();
    }
}

} // namespace relayx
