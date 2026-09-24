#ifndef RELAYX_COMMON_DEVICE_ID_HPP
#define RELAYX_COMMON_DEVICE_ID_HPP

#include <string>
#include <string_view>
#include <compare>

namespace relayx {

// Strong domain type for device identification
class DeviceId {
public:
    DeviceId() = default;
    explicit DeviceId(std::string id);

    static bool is_valid_device_id(std::string_view id);

    [[nodiscard]] const std::string& value() const noexcept { return id_; }
    [[nodiscard]] const std::string& to_string() const noexcept { return id_; }
    [[nodiscard]] bool is_valid() const noexcept { return is_valid_device_id(id_); }
    [[nodiscard]] bool empty() const noexcept { return id_.empty(); }

    auto operator<=>(const DeviceId& other) const = default;

private:
    std::string id_;
};

} // namespace relayx

#endif // RELAYX_COMMON_DEVICE_ID_HPP
