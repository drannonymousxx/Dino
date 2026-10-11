#ifndef RELAYX_CRYPTO_REPLAY_FILTER_HPP
#define RELAYX_CRYPTO_REPLAY_FILTER_HPP

#include "relayx/common/Result.hpp"

#include <string>
#include <unordered_map>
#include <cstdint>
#include <cstddef>

namespace relayx {

// Max future clock skew allowed (15 minutes = 900 seconds)
inline constexpr uint64_t MAX_FUTURE_CLOCK_SKEW_SECONDS = 900;

// SEC-005: Replay protection interface
class IReplayFilter {
public:
    virtual ~IReplayFilter() = default;

    virtual bool is_duplicate_or_invalid(const std::string& replay_hash,
                                         uint64_t created_at,
                                         uint64_t expires_at,
                                         uint64_t current_time) const = 0;

    virtual void mark_seen(const std::string& replay_hash, uint64_t expires_at) = 0;
};

// PC in-memory sliding window replay filter
class MemoryReplayFilter : public IReplayFilter {
public:
    MemoryReplayFilter() = default;

    bool is_duplicate_or_invalid(const std::string& replay_hash,
                                 uint64_t created_at,
                                 uint64_t expires_at,
                                 uint64_t current_time) const override;

    void mark_seen(const std::string& replay_hash, uint64_t expires_at) override;
    void purge_expired(uint64_t current_time);
    std::size_t size() const { return seen_hashes_.size(); }

private:
    std::unordered_map<std::string, uint64_t> seen_hashes_;
};

} // namespace relayx

#endif // RELAYX_CRYPTO_REPLAY_FILTER_HPP
