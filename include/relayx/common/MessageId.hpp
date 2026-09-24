#ifndef RELAYX_COMMON_MESSAGE_ID_HPP
#define RELAYX_COMMON_MESSAGE_ID_HPP

#include <string>
#include <string_view>
#include <compare>

namespace relayx {

// PROTO-002: Unique message identification via RFC 4122 UUID v4
class MessageId {
public:
    MessageId() = default;
    explicit MessageId(std::string uuid);

    // Factory to generate a pseudo-random UUID v4 string
    static MessageId generate();

    // Factory to create from string if valid
    static bool is_valid_uuid(std::string_view uuid);

    [[nodiscard]] const std::string& value() const noexcept { return uuid_; }
    [[nodiscard]] const std::string& to_string() const noexcept { return uuid_; }
    [[nodiscard]] bool is_valid() const noexcept { return is_valid_uuid(uuid_); }
    [[nodiscard]] bool empty() const noexcept { return uuid_.empty(); }

    auto operator<=>(const MessageId& other) const = default;

private:
    std::string uuid_;
};

} // namespace relayx

#endif // RELAYX_COMMON_MESSAGE_ID_HPP
