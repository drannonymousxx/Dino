#ifndef RELAYX_CRYPTO_PUBLIC_KEY_HPP
#define RELAYX_CRYPTO_PUBLIC_KEY_HPP

#include <vector>
#include <string>
#include <string_view>
#include <cstdint>
#include <cstddef>

namespace relayx {

// SEC-001: 32-byte Ed25519 Public Key wrapper
class PublicKey {
public:
    static constexpr std::size_t KEY_SIZE = 32;

    PublicKey() = default;
    explicit PublicKey(std::vector<uint8_t> key_bytes);
    explicit PublicKey(const uint8_t* data, std::size_t size);

    static PublicKey from_hex(std::string_view hex);

    [[nodiscard]] const std::vector<uint8_t>& bytes() const noexcept { return bytes_; }
    [[nodiscard]] const uint8_t* data() const noexcept { return bytes_.data(); }
    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    [[nodiscard]] bool is_valid() const noexcept { return bytes_.size() == KEY_SIZE; }

    [[nodiscard]] std::string to_hex() const;

    bool operator==(const PublicKey& other) const noexcept { return bytes_ == other.bytes_; }
    bool operator!=(const PublicKey& other) const noexcept { return bytes_ != other.bytes_; }

private:
    std::vector<uint8_t> bytes_;
};

} // namespace relayx

#endif // RELAYX_CRYPTO_PUBLIC_KEY_HPP
