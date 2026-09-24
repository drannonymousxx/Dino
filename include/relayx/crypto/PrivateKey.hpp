#ifndef RELAYX_CRYPTO_PRIVATE_KEY_HPP
#define RELAYX_CRYPTO_PRIVATE_KEY_HPP

#include <vector>
#include <cstdint>
#include <cstddef>

namespace relayx {

// SEC-002: 64-byte Ed25519 Secret Key wrapper with secure zeroization
class PrivateKey {
public:
    static constexpr std::size_t KEY_SIZE = 64;

    PrivateKey() = default;
    explicit PrivateKey(std::vector<uint8_t> key_bytes);
    explicit PrivateKey(const uint8_t* data, std::size_t size);
    ~PrivateKey();

    // Move semantics allowed
    PrivateKey(PrivateKey&& other) noexcept;
    PrivateKey& operator=(PrivateKey&& other) noexcept;

    // Copy semantics explicitly disabled for security
    PrivateKey(const PrivateKey&) = delete;
    PrivateKey& operator=(const PrivateKey&) = delete;

    [[nodiscard]] const std::vector<uint8_t>& bytes() const noexcept { return bytes_; }
    [[nodiscard]] const uint8_t* data() const noexcept { return bytes_.data(); }
    [[nodiscard]] uint8_t* data() noexcept { return bytes_.data(); }
    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    [[nodiscard]] bool is_valid() const noexcept { return bytes_.size() == KEY_SIZE; }

    void zeroize() noexcept;

private:
    std::vector<uint8_t> bytes_;
};

} // namespace relayx

#endif // RELAYX_CRYPTO_PRIVATE_KEY_HPP
