#include "relayx/crypto/ReplayFilter.hpp"
#include "relayx/common/Constants.hpp"

namespace relayx {

bool MemoryReplayFilter::is_duplicate_or_invalid(const std::string& replay_hash,
                                                 uint64_t created_at,
                                                 uint64_t expires_at,
                                                 uint64_t current_time) const {
    // 1. Check expiration
    if (current_time > expires_at) {
        return true; // Expired packet
    }

    // 2. Check future clock skew tolerance
    if (created_at > current_time + MAX_FUTURE_CLOCK_SKEW_SECONDS) {
        return true; // Timestamp too far in future
    }

    // 3. Check duplicate hash cache
    return seen_hashes_.find(replay_hash) != seen_hashes_.end();
}

void MemoryReplayFilter::mark_seen(const std::string& replay_hash, uint64_t expires_at) {
    if (seen_hashes_.size() >= MAX_REPLAY_ENTRIES) {
        // Enforce upper bound on in-memory replay filter cache to prevent memory exhaustion
        seen_hashes_.erase(seen_hashes_.begin());
    }
    seen_hashes_[replay_hash] = expires_at;
}

void MemoryReplayFilter::purge_expired(uint64_t current_time) {
    for (auto it = seen_hashes_.begin(); it != seen_hashes_.end();) {
        if (current_time > it->second) {
            it = seen_hashes_.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace relayx
